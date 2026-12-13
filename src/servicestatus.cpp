#include "servicestatus.h"

#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QLocalSocket>

namespace karura2 {

ServiceStatus::ServiceStatus(const QString &socketPath, QObject *parent)
    : QObject(parent), m_path(socketPath), m_socket(new QLocalSocket(this)), m_watcher(new QFileSystemWatcher(this)) {
    connect(m_socket, &QLocalSocket::readyRead, this, [this] {
        m_buffer.append(m_socket->readAll());
        int end;
        while ((end = m_buffer.indexOf('\n')) >= 0) {
            const QJsonObject status = QJsonDocument::fromJson(m_buffer.left(end)).object();
            m_buffer.remove(0, end + 1);
            if (!status.isEmpty())
                setStatus(status);
        }
    });
    connect(m_socket, &QLocalSocket::disconnected, this, [this] { setStatus({{"running", false}}); });
    // The service makes its socket when it starts: try then, not on a timer.
    m_watcher->addPath(QFileInfo(m_path).absolutePath());
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &ServiceStatus::connectNow);
    connectNow();
}

void ServiceStatus::connectNow() {
    if (m_socket->state() != QLocalSocket::UnconnectedState || !QFileInfo::exists(m_path))
        return;
    m_buffer.clear();
    m_socket->connectToServer(m_path);
}

void ServiceStatus::setStatus(const QJsonObject &status) {
    if (status == m_status)
        return;
    m_status = status;
    emit changed();
}

QJsonObject ServiceStatus::read(const QString &socketPath, int timeoutMs) {
    QLocalSocket socket;
    socket.connectToServer(socketPath);
    if (!socket.waitForConnected(timeoutMs))
        return {{"running", false}};
    QByteArray line;
    while (!line.contains('\n') && socket.waitForReadyRead(timeoutMs))
        line += socket.readAll();
    const QJsonObject status = QJsonDocument::fromJson(line.left(line.indexOf('\n'))).object();
    return status.isEmpty() ? QJsonObject{{"running", false}} : status;
}

} // namespace karura2
