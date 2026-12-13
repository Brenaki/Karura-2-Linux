#include "hyprland.h"

#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QTimer>

namespace karura2 {

QVector<Bind> parseBinds(const QByteArray &json) {
    QVector<Bind> binds;
    for (const QJsonValue &value : QJsonDocument::fromJson(json).array()) {
        const QJsonObject o = value.toObject();
        if (o.value("mouse").toBool())
            continue;
        Bind bind;
        bind.modmask = o.value("modmask").toInt();
        bind.key = o.value("key").toString();
        bind.keycode = o.value("keycode").toInt();
        bind.description = o.value("description").toString();
        bind.dispatcher = o.value("dispatcher").toString();
        bind.arg = o.value("arg").toVariant().toString();
        bind.submap = o.value("submap").toString();
        // Lid switches and the like are not keys.
        if (bind.key.startsWith("switch:"))
            continue;
        binds.append(bind);
    }
    return binds;
}

QString modifiersText(int modmask) {
    QString text;
    // Hyprland's (and X11's) modifier bits.
    if (modmask & 64) text += "Super+";
    if (modmask & 4) text += "Ctrl+";
    if (modmask & 8) text += "Alt+";
    if (modmask & 1) text += "Shift+";
    if (modmask & 128) text += "AltGr+";
    return text;
}

QString bindAction(const Bind &bind) {
    if (!bind.description.isEmpty())
        return bind.description;
    QString dispatcher = bind.dispatcher;
    // Newer Hyprland writes "HL.Dispatcher(exec_cmd)".
    if (dispatcher.startsWith("HL.Dispatcher(") && dispatcher.endsWith(')'))
        dispatcher = dispatcher.mid(14).chopped(1);
    if (dispatcher.startsWith("function:"))
        return bind.arg;
    return bind.arg.isEmpty() ? dispatcher : dispatcher + " " + bind.arg;
}

QString hyprlandSocketDir() {
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtime.isEmpty())
        return {};
    const QString signature = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    if (!signature.isEmpty() && QFileInfo::exists(runtime + "/hypr/" + signature + "/.socket2.sock"))
        return runtime + "/hypr/" + signature;
    const QFileInfoList instances = QDir(runtime + "/hypr").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (const QFileInfo &instance : instances)
        if (QFileInfo::exists(instance.filePath() + "/.socket2.sock"))
            return instance.filePath();
    return {};
}

void hyprlandRequest(QObject *context, const QString &command, std::function<void(QByteArray)> done) {
    const QString dir = hyprlandSocketDir();
    if (dir.isEmpty()) {
        QTimer::singleShot(0, context, [done] { done({}); });
        return;
    }
    auto *socket = new QLocalSocket(context);
    // The reply gathers on the socket itself, so it goes with the socket if
    // the context is destroyed first.
    auto finish = [socket, done] {
        if (socket->property("finished").toBool())
            return;
        socket->setProperty("finished", true);
        done(socket->property("reply").toByteArray() + socket->readAll());
        socket->deleteLater();
    };
    QObject::connect(socket, &QLocalSocket::connected, socket, [socket, command] { socket->write(command.toUtf8()); });
    QObject::connect(socket, &QLocalSocket::readyRead, socket, [socket] {
        socket->setProperty("reply", socket->property("reply").toByteArray() + socket->readAll());
    });
    // Hyprland closes the connection once it has answered.
    QObject::connect(socket, &QLocalSocket::disconnected, socket, finish);
    QObject::connect(socket, &QLocalSocket::errorOccurred, socket, finish);
    socket->connectToServer(dir + "/.socket.sock");
}

HyprlandEvents::HyprlandEvents(QObject *parent)
    : QObject(parent), m_socket(new QLocalSocket(this)), m_retry(new QTimer(this)),
      m_watcher(new QFileSystemWatcher(this)) {
    connect(m_socket, &QLocalSocket::readyRead, this, &HyprlandEvents::readLines);
    connect(m_socket, &QLocalSocket::connected, this, [this] {
        emit connectedChanged();
        // The event socket only says what changes; ask once what is in front now.
        hyprlandRequest(this, "j/activewindow", [this](const QByteArray &json) {
            emit activeAppChanged(QJsonDocument::fromJson(json).object().value("class").toString());
        });
    });
    connect(m_socket, &QLocalSocket::disconnected, this, [this] {
        emit connectedChanged();
        m_retry->start();
    });
    connect(m_socket, &QLocalSocket::errorOccurred, this, [this] {
        if (m_socket->state() == QLocalSocket::UnconnectedState)
            m_retry->start();
    });
    // While Hyprland is away (restarting), try again now and then, and at
    // once when a new instance's folder appears.
    m_retry->setSingleShot(true);
    m_retry->setInterval(3000);
    connect(m_retry, &QTimer::timeout, this, &HyprlandEvents::connectNow);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (m_socket->state() == QLocalSocket::UnconnectedState)
            connectNow();
    });
}

void HyprlandEvents::start() {
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!runtime.isEmpty() && QFileInfo::exists(runtime + "/hypr"))
        m_watcher->addPath(runtime + "/hypr");
    connectNow();
}

bool HyprlandEvents::connected() const {
    return m_socket->state() == QLocalSocket::ConnectedState;
}

void HyprlandEvents::connectNow() {
    if (m_socket->state() != QLocalSocket::UnconnectedState)
        return;
    const QString dir = hyprlandSocketDir();
    if (dir.isEmpty()) {
        m_retry->start();
        return;
    }
    m_buffer.clear();
    m_socket->connectToServer(dir + "/.socket2.sock");
}

void HyprlandEvents::readLines() {
    m_buffer.append(m_socket->readAll());
    int end;
    while ((end = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(end);
        m_buffer.remove(0, end + 1);
        if (line.startsWith("activewindow>>")) {
            // "activewindow>>class,title": the class has no commas.
            const QByteArray rest = line.mid(14);
            const int comma = rest.indexOf(',');
            emit activeAppChanged(QString::fromUtf8(comma < 0 ? rest : rest.left(comma)));
        } else if (line.startsWith("configreloaded>>")) {
            emit configReloaded();
        }
    }
}

} // namespace karura2
