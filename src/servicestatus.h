#pragma once

#include <QJsonObject>
#include <QObject>

class QFileSystemWatcher;
class QLocalSocket;

namespace karura2 {

// What the service last said about itself, kept current: whether it runs,
// whether it holds the keyboard, which app and profile are in effect.
// {"running": false} while it isn't running.
class ServiceStatus : public QObject {
    Q_OBJECT
public:
    explicit ServiceStatus(const QString &socketPath, QObject *parent = nullptr);
    QJsonObject status() const { return m_status; }

    // Asks once and waits, for the command line.
    static QJsonObject read(const QString &socketPath, int timeoutMs = 1000);

signals:
    void changed();

private:
    void connectNow();
    void setStatus(const QJsonObject &status);

    QString m_path;
    QLocalSocket *m_socket;
    QFileSystemWatcher *m_watcher;
    QByteArray m_buffer;
    QJsonObject m_status{{"running", false}};
};

} // namespace karura2
