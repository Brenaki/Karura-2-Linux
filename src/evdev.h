#pragma once

#include "remapper.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

class QSocketNotifier;
class QTimer;

namespace karura2 {

constexpr quint16 KeyboardVendor = 0x0c45;
constexpr quint16 KeyboardProduct = 0x7603;

// The Karura 2's event nodes (/dev/input/eventN): the keys, the media keys,
// the power keys, and the anti-ghosting keys, each a node of its own. Found
// by vendor and product in sysfs; sysRoot is for the tests.
QStringList findKeyboardNodes(const QString &sysRoot = "/sys/class/input", const QString &devRoot = "/dev/input");

// Where events come from: one of the keyboard's nodes.
class Source : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // Lights Caps Lock and the others, as the compositor asks.
    virtual void setLeds(const QVector<InputEvent> &leds) { Q_UNUSED(leds) }

signals:
    void events(const QVector<InputEvent> &events);
    // The node is gone: the keyboard was unplugged.
    void lost();
};

// Where remapped events go: the virtual keyboard everyone else reads.
class Sink : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void send(const QVector<InputEvent> &events) = 0;

signals:
    // The compositor set the lock lights on the virtual keyboard.
    void leds(const QVector<InputEvent> &leds);
};

// A real node, held exclusively (EVIOCGRAB) so only the remapped keys reach
// the desktop.
class EvdevSource : public Source {
    Q_OBJECT
public:
    // Opens the node, and grabs it as soon as no key on it is down: grabbing
    // under a held key hides its release from the compositor, which then
    // sees it stuck down.
    static EvdevSource *open(const QString &path, QString *error, QObject *parent = nullptr);
    ~EvdevSource() override;
    void setLeds(const QVector<InputEvent> &leds) override;
    QString path() const { return m_path; }

private:
    EvdevSource(int fd, const QString &path, QObject *parent);
    void tryGrab();
    void readEvents();

    int m_fd;
    QString m_path;
    bool m_grabbed = false;
    QSocketNotifier *m_notifier;
    QTimer *m_grabRetry;
};

// The virtual keyboard, made through /dev/uinput with every key code.
class UinputSink : public Sink {
    Q_OBJECT
public:
    static UinputSink *create(QString *error, QObject *parent = nullptr);
    ~UinputSink() override;
    void send(const QVector<InputEvent> &events) override;

private:
    UinputSink(int fd, QObject *parent);
    void readLeds();

    int m_fd;
    QSocketNotifier *m_notifier;
};

} // namespace karura2
