#include "daemon.h"

#include "hyprland.h"

#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QTimer>

#include <linux/input-event-codes.h>

namespace karura2 {

QString statusSocketPath() {
    QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtime.isEmpty())
        runtime = QDir::tempPath();
    return runtime + "/karura2.sock";
}

Daemon::Daemon(const QString &configFile, Hardware hardware, QObject *parent)
    : QObject(parent), m_configFile(configFile), m_hardware(std::move(hardware)),
      m_watcher(new QFileSystemWatcher(this)), m_server(new QLocalServer(this)) {
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &path) {
        if (path == m_configFile)
            reloadConfig();
    });
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &path) {
        if (path == m_hardware.devRoot) {
            m_retries = 0;
            rescan();
        }
        else
            reloadConfig();
    });
    connect(m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *client = m_server->nextPendingConnection()) {
            m_clients.append(client);
            connect(client, &QLocalSocket::disconnected, this, [this, client] {
                m_clients.removeAll(client);
                client->deleteLater();
            });
            client->write(m_lastStatus);
        }
    });
}

Daemon::~Daemon() {
    dropAll();
}

bool Daemon::start(QString *error) {
    const QString path = statusSocketPath();
    // A socket someone answers on is another service; one nobody answers on
    // is left from a service that died, and is replaced.
    QLocalSocket probe;
    probe.connectToServer(path);
    if (probe.waitForConnected(300)) {
        if (error)
            *error = "karura2 is already running.";
        return false;
    }
    QLocalServer::removeServer(path);
    if (!m_server->listen(path)) {
        if (error)
            *error = QString("Can't listen on %1: %2").arg(path, m_server->errorString());
        return false;
    }
    if (QFileInfo::exists(m_hardware.devRoot))
        m_watcher->addPath(m_hardware.devRoot);
    reloadConfig();
    rescan();
    return true;
}

void Daemon::followHyprland(HyprlandEvents *events) {
    connect(events, &HyprlandEvents::activeAppChanged, this, &Daemon::setActiveApp);
    events->start();
}

void Daemon::setActiveApp(const QString &appClass) {
    if (appClass == m_app)
        return;
    m_app = appClass;
    apply();
}

void Daemon::reloadConfig() {
    m_configError.clear();
    m_config = loadConfig(m_configFile, &m_configError);
    // Saving replaces the file, which ends the watch on it; watch it again,
    // and its folder for when it doesn't exist yet.
    const QString folder = QFileInfo(m_configFile).absolutePath();
    QDir().mkpath(folder);
    if (!m_watcher->directories().contains(folder))
        m_watcher->addPath(folder);
    if (QFileInfo::exists(m_configFile) && !m_watcher->files().contains(m_configFile))
        m_watcher->addPath(m_configFile);
    apply();
}

void Daemon::apply() {
    m_profile = profileFor(m_config, m_app);
    m_remapper.setRemap(effectiveRemap(m_config, m_profile));
    publish();
}

void Daemon::rescan() {
    const QStringList nodes = m_hardware.find();
    // Forget nodes that are gone.
    for (auto it = m_sources.begin(); it != m_sources.end();) {
        if (!nodes.contains(it.key()) || it.value().isNull()) {
            delete it.value().data();
            it = m_sources.erase(it);
        } else {
            ++it;
        }
    }
    m_problem.clear();
    for (const QString &node : nodes) {
        if (m_sources.contains(node))
            continue;
        if (!m_sink) {
            QString error;
            m_sink = m_hardware.createSink(&error);
            if (!m_sink) {
                m_problem = error;
                break;
            }
            m_sink->setParent(this);
            connect(m_sink, &Sink::leds, this, [this](const QVector<InputEvent> &leds) {
                for (const auto &source : std::as_const(m_sources))
                    if (source)
                        source->setLeds(leds);
            });
        }
        QString error;
        Source *source = m_hardware.open(node, &error);
        if (!source) {
            m_problem = QString("%1: %2").arg(node, error);
            continue;
        }
        source->setParent(this);
        m_sources.insert(node, source);
        connect(source, &Source::events, this, [this, source](const QVector<InputEvent> &events) { handle(source, events); });
        connect(source, &Source::lost, this, &Daemon::rescan, Qt::QueuedConnection);
    }
    // A node that just appeared belongs to root until udev has given it to
    // the person at the seat, a moment later; that moment has no event of
    // its own, so try a few more times.
    if (!m_problem.isEmpty() && m_retries < 5) {
        ++m_retries;
        QTimer::singleShot(1000, this, &Daemon::rescan);
    }
    if (m_sources.isEmpty() && m_sink) {
        // Without the keyboard there's nothing to type for; the virtual one
        // goes too, so it doesn't sit in the device list.
        if (m_sink)
            m_sink->send(m_remapper.releaseAll());
        delete m_sink;
        m_sink = nullptr;
    }
    publish();
}

void Daemon::handle(Source *source, const QVector<InputEvent> &events) {
    Q_UNUSED(source)
    QVector<InputEvent> out;
    for (const InputEvent &event : events)
        out += m_remapper.feed(event);
    if (m_sink && !out.isEmpty())
        m_sink->send(out);
    if (m_remapper.panicked()) {
        dropAll();
        emit panicked();
    }
}

void Daemon::dropAll() {
    if (m_sink)
        m_sink->send(m_remapper.releaseAll());
    qDeleteAll(m_sources);
    m_sources.clear();
    delete m_sink;
    m_sink = nullptr;
}

QJsonObject Daemon::status() const {
    QString keyboard = "missing";
    if (!m_sources.isEmpty())
        keyboard = "connected";
    else if (!m_problem.isEmpty())
        keyboard = "error";
    QJsonObject status{
        {"running", true},
        {"keyboard", keyboard},
        {"app", m_app},
        {"profile", m_config.profiles.value(m_profile).name},
        {"remapped", m_remapper.remap().size()},
    };
    if (!m_problem.isEmpty())
        status.insert("problem", m_problem);
    if (!m_configError.isEmpty())
        status.insert("configError", m_configError);
    return status;
}

void Daemon::publish() {
    const QByteArray line = QJsonDocument(status()).toJson(QJsonDocument::Compact) + "\n";
    if (line == m_lastStatus)
        return;
    m_lastStatus = line;
    for (QLocalSocket *client : std::as_const(m_clients))
        client->write(line);
}

} // namespace karura2
