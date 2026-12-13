#include "evdev.h"

#include "keys.h"

#include <QDir>
#include <QFile>
#include <QSocketNotifier>
#include <QTimer>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace karura2 {

static QString readTrimmed(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromLatin1(file.readAll()).trimmed();
}

QStringList findKeyboardNodes(const QString &sysRoot, const QString &devRoot) {
    QStringList nodes;
    const QStringList entries = QDir(sysRoot).entryList({"event*"}, QDir::Dirs | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &entry : entries) {
        const QString id = sysRoot + "/" + entry + "/device/id/";
        if (readTrimmed(id + "vendor").toUInt(nullptr, 16) == KeyboardVendor
            && readTrimmed(id + "product").toUInt(nullptr, 16) == KeyboardProduct
            && readTrimmed(id + "bustype").toUInt(nullptr, 16) == BUS_USB)
            nodes.append(devRoot + "/" + entry);
    }
    return nodes;
}

EvdevSource *EvdevSource::open(const QString &path, QString *error, QObject *parent) {
    // Read-write, so the lock lights can be set on it too.
    int fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        if (error)
            *error = QString::fromLocal8Bit(std::strerror(errno));
        return nullptr;
    }
    return new EvdevSource(fd, path, parent);
}

EvdevSource::EvdevSource(int fd, const QString &path, QObject *parent)
    : Source(parent), m_fd(fd), m_path(path),
      m_notifier(new QSocketNotifier(fd, QSocketNotifier::Read, this)),
      m_grabRetry(new QTimer(this)) {
    connect(m_notifier, &QSocketNotifier::activated, this, &EvdevSource::readEvents);
    // Only runs while a key is held at startup, and stops at the grab.
    m_grabRetry->setInterval(50);
    connect(m_grabRetry, &QTimer::timeout, this, &EvdevSource::tryGrab);
    tryGrab();
}

EvdevSource::~EvdevSource() {
    if (m_grabbed)
        ioctl(m_fd, EVIOCGRAB, 0);
    ::close(m_fd);
}

void EvdevSource::tryGrab() {
    unsigned char down[KEY_MAX / 8 + 1] = {};
    if (ioctl(m_fd, EVIOCGKEY(sizeof down), down) >= 0) {
        for (unsigned char byte : down) {
            if (byte) {
                m_grabRetry->start();
                return;
            }
        }
    }
    m_grabRetry->stop();
    m_grabbed = ioctl(m_fd, EVIOCGRAB, 1) == 0;
}

void EvdevSource::readEvents() {
    input_event raw[64];
    QVector<InputEvent> batch;
    for (;;) {
        const ssize_t n = ::read(m_fd, raw, sizeof raw);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR)
                break;
            // ENODEV: unplugged.
            m_notifier->setEnabled(false);
            if (!batch.isEmpty() && m_grabbed)
                emit events(batch);
            emit lost();
            return;
        }
        if (n == 0)
            break;
        for (size_t i = 0; i < size_t(n) / sizeof(input_event); ++i)
            batch.append({raw[i].type, raw[i].code, raw[i].value});
    }
    // Until the grab, the compositor reads the keys itself; sending them too
    // would type each one twice.
    if (!batch.isEmpty() && m_grabbed)
        emit events(batch);
}

void EvdevSource::setLeds(const QVector<InputEvent> &leds) {
    QVector<input_event> raw;
    for (const InputEvent &e : leds) {
        input_event r{};
        r.type = e.type;
        r.code = e.code;
        r.value = e.value;
        raw.append(r);
    }
    if (!raw.isEmpty() && ::write(m_fd, raw.constData(), raw.size() * sizeof(input_event)) < 0) {
        // A node without lights refuses; nothing to do about it.
    }
}

UinputSink *UinputSink::create(QString *error, QObject *parent) {
    const int fd = ::open("/dev/uinput", O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        if (error)
            *error = QString("/dev/uinput: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
        return nullptr;
    }
    bool ok = ioctl(fd, UI_SET_EVBIT, EV_KEY) == 0 && ioctl(fd, UI_SET_EVBIT, EV_SYN) == 0
              && ioctl(fd, UI_SET_EVBIT, EV_REP) == 0 && ioctl(fd, UI_SET_EVBIT, EV_LED) == 0;
    for (const Key &key : allKeys())
        ok = ok && ioctl(fd, UI_SET_KEYBIT, key.code) == 0;
    for (int led : {LED_NUML, LED_CAPSL, LED_SCROLLL, LED_COMPOSE, LED_KANA})
        ok = ok && ioctl(fd, UI_SET_LEDBIT, led) == 0;

    uinput_setup setup{};
    // Not the keyboard's own ids, so karura2 never finds and grabs its own
    // virtual keyboard.
    setup.id.bustype = BUS_VIRTUAL;
    setup.id.vendor = KeyboardVendor;
    setup.id.product = KeyboardProduct;
    std::strncpy(setup.name, "Karura 2 (karura2)", UINPUT_MAX_NAME_SIZE - 1);
    ok = ok && ioctl(fd, UI_DEV_SETUP, &setup) == 0 && ioctl(fd, UI_DEV_CREATE) == 0;
    if (!ok) {
        if (error)
            *error = QString("/dev/uinput: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
        ::close(fd);
        return nullptr;
    }
    return new UinputSink(fd, parent);
}

UinputSink::UinputSink(int fd, QObject *parent)
    : Sink(parent), m_fd(fd), m_notifier(new QSocketNotifier(fd, QSocketNotifier::Read, this)) {
    connect(m_notifier, &QSocketNotifier::activated, this, &UinputSink::readLeds);
}

UinputSink::~UinputSink() {
    ioctl(m_fd, UI_DEV_DESTROY);
    ::close(m_fd);
}

void UinputSink::send(const QVector<InputEvent> &events) {
    QVector<input_event> raw;
    raw.reserve(events.size());
    for (const InputEvent &e : events) {
        input_event r{};
        r.type = e.type;
        r.code = e.code;
        r.value = e.value;
        raw.append(r);
    }
    if (!raw.isEmpty() && ::write(m_fd, raw.constData(), raw.size() * sizeof(input_event)) < 0) {
        // uinput only refuses events it was not set up for, which the
        // remapper never makes.
    }
}

void UinputSink::readLeds() {
    input_event raw[16];
    QVector<InputEvent> lights;
    ssize_t n;
    while ((n = ::read(m_fd, raw, sizeof raw)) > 0) {
        for (size_t i = 0; i < size_t(n) / sizeof(input_event); ++i)
            if (raw[i].type == EV_LED)
                lights.append({raw[i].type, raw[i].code, raw[i].value});
    }
    if (!lights.isEmpty()) {
        lights.append({EV_SYN, SYN_REPORT, 0});
        emit leds(lights);
    }
}

} // namespace karura2
