#pragma once

#include "config.h"
#include "evdev.h"
#include "remapper.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>

#include <functional>

class QFileSystemWatcher;
class QLocalServer;
class QLocalSocket;

namespace karura2 {

class HyprlandEvents;

// $XDG_RUNTIME_DIR/karura2.sock, where the service tells its state.
QString statusSocketPath();

// How the service reaches the hardware; the tests put fakes here.
struct Hardware {
    std::function<QStringList()> find = [] { return findKeyboardNodes(); };
    std::function<Source *(const QString &path, QString *error)> open =
        [](const QString &path, QString *error) -> Source * { return EvdevSource::open(path, error); };
    std::function<Sink *(QString *error)> createSink = [](QString *error) -> Sink * { return UinputSink::create(error); };
    // The folder whose changes mean a keyboard came or went.
    QString devRoot = "/dev/input";
};

// The remapping service: holds the Karura 2, sends its keys through the
// virtual keyboard as the profile for the window in front says, follows the
// config file, and tells its state on the status socket, one JSON object a
// line, to everyone connected.
class Daemon : public QObject {
    Q_OBJECT
public:
    Daemon(const QString &configFile, Hardware hardware = {}, QObject *parent = nullptr);
    ~Daemon() override;

    // Starts listening; false when another service already runs.
    bool start(QString *error);
    // Follows the window in front from Hyprland's events.
    void followHyprland(HyprlandEvents *events);

    void setActiveApp(const QString &appClass);
    QJsonObject status() const;

signals:
    // Both Ctrl keys and Esc: the service let the keyboard go and should end.
    void panicked();

private:
    void reloadConfig();
    void rescan();
    void dropAll();
    void apply();
    void handle(Source *source, const QVector<InputEvent> &events);
    void publish();

    QString m_configFile;
    Hardware m_hardware;
    Config m_config;
    QString m_configError;
    QString m_app;
    int m_profile = 0;
    Remapper m_remapper;
    QHash<QString, QPointer<Source>> m_sources;
    QString m_problem;
    int m_retries = 0;
    Sink *m_sink = nullptr;
    QFileSystemWatcher *m_watcher;
    QLocalServer *m_server;
    QList<QLocalSocket *> m_clients;
    QByteArray m_lastStatus;
};

} // namespace karura2
