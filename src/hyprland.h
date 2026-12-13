#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVector>

#include <functional>

class QFileSystemWatcher;
class QLocalSocket;
class QTimer;

namespace karura2 {

// One Hyprland key binding, as `hyprctl binds -j` lists it.
struct Bind {
    int modmask = 0;
    QString key;     // a keysym name ("I", "SPACE", "comma"), or empty
    int keycode = 0; // an XKB keycode (evdev code + 8) when bound by code
    QString description;
    QString dispatcher;
    QString arg;
    QString submap;
};

QVector<Bind> parseBinds(const QByteArray &json);

// "Super+Shift+" for a modmask, empty for none.
QString modifiersText(int modmask);

// What a bind does, for people: its description, or its dispatcher and
// argument when it has none.
QString bindAction(const Bind &bind);

// The running Hyprland's socket folder, or empty without Hyprland: from
// HYPRLAND_INSTANCE_SIGNATURE, else the newest instance under
// $XDG_RUNTIME_DIR/hypr, which covers a service started without it.
QString hyprlandSocketDir();

// Sends one command ("j/binds") to Hyprland's command socket and calls done
// with the reply, or with an empty array when Hyprland isn't there.
void hyprlandRequest(QObject *context, const QString &command, std::function<void(QByteArray)> done);

// Hyprland's event socket: which window is in front, and when the config
// was reloaded. Reconnects by itself when Hyprland restarts.
class HyprlandEvents : public QObject {
    Q_OBJECT
public:
    explicit HyprlandEvents(QObject *parent = nullptr);
    void start();
    bool connected() const;

signals:
    // The window class in front, empty for none (an empty workspace).
    void activeAppChanged(const QString &appClass);
    void configReloaded();
    void connectedChanged();

private:
    void connectNow();
    void readLines();

    QLocalSocket *m_socket;
    QTimer *m_retry;
    QFileSystemWatcher *m_watcher;
    QByteArray m_buffer;
};

} // namespace karura2
