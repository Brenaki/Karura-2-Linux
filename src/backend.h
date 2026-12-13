#pragma once

#include "config.h"
#include "hyprland.h"
#include "keycaps.h"

#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

namespace karura2 {
class ServiceStatus;
class HyprlandEvents;
}

// The window's state: the profiles being edited, the key picked, what the
// service is doing, and the Hyprland shortcuts each key sets off. Edits stay
// here until saved; the service picks up the saved file by itself.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList profiles READ profiles NOTIFY configChanged)
    Q_PROPERTY(int profile READ profile WRITE setProfile NOTIFY profileChanged)
    Q_PROPERTY(QStringList apps READ apps NOTIFY configChanged)
    Q_PROPERTY(QString geometry READ geometry NOTIFY configChanged)
    Q_PROPERTY(QVariantList keys READ keys NOTIFY keysChanged)
    Q_PROPERTY(double keyboardWidth READ keyboardWidth NOTIFY configChanged)
    Q_PROPERTY(int selected READ selected WRITE select NOTIFY keysChanged)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY keysChanged)
    Q_PROPERTY(QVariantList targets READ targets NOTIFY labelsChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY configChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY configChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY configChanged)
    Q_PROPERTY(QVariantMap service READ service NOTIFY serviceChanged)
    Q_PROPERTY(QString loadError READ loadError CONSTANT)
    Q_PROPERTY(QString configFile READ configFile CONSTANT)

public:
    // live: follow Hyprland and the service; the tests leave both out and
    // hand in binds and a layout themselves.
    explicit Backend(const QString &configFile = karura2::configPath(), bool live = true, QObject *parent = nullptr);
    ~Backend() override;

    QStringList profiles() const;
    int profile() const { return m_profile; }
    void setProfile(int index);
    QStringList apps() const;
    QString geometry() const { return m_config.geometry; }
    QVariantList keys() const;
    double keyboardWidth() const;
    int selected() const { return m_selected; }
    void select(int code);
    QVariantMap selection() const;
    QVariantList targets() const;
    bool dirty() const { return m_config != m_saved; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QVariantMap service() const;
    QString loadError() const { return m_loadError; }
    QString configFile() const { return m_configFile; }

    // The picked key, in the current profile, sends target instead.
    Q_INVOKABLE void setTarget(int target);
    // The picked key does what the default profile says (in the default
    // profile: what it says on it).
    Q_INVOKABLE void resetKey();
    Q_INVOKABLE void disableKey() { setTarget(0); }
    // Moves the pick to the nearest key that way, for the arrow keys.
    Q_INVOKABLE void move(int dx, int dy);

    // A profile for these apps (window classes, separated by commas or
    // spaces), picked at once. False when the name is empty or taken.
    Q_INVOKABLE bool addProfile(const QString &name, const QString &apps);
    Q_INVOKABLE void removeProfile();
    Q_INVOKABLE bool renameProfile(const QString &name);
    Q_INVOKABLE void setApps(const QString &apps);
    Q_INVOKABLE void setGeometry(const QString &geometry);

    Q_INVOKABLE bool save();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    // Runs `systemctl --user enable --now karura2`.
    Q_INVOKABLE void startService();
    Q_INVOKABLE void copy(const QString &text);

    // For the tests: what Hyprland would say.
    void setBinds(const QVector<karura2::Bind> &binds);
    void setLayout(const QString &layout, const QString &variant = {});
    void setServiceStatus(const QVariantMap &status);

signals:
    void configChanged();
    void profileChanged();
    void keysChanged();
    void labelsChanged();
    void serviceChanged();
    void saved();
    void failed(const QString &reason);

private:
    void edit(const std::function<void(karura2::Config &)> &change);
    void fetchHyprland();
    QVariantList bindsFor(int code) const;

    QString m_configFile;
    karura2::Config m_config;
    karura2::Config m_saved;
    QString m_loadError;
    QVector<karura2::Config> m_undo;
    QVector<karura2::Config> m_redo;
    int m_profile = 0;
    int m_selected;
    std::unique_ptr<karura2::Keymap> m_keymap;
    QString m_variant;
    QVector<karura2::Bind> m_binds;
    QVariantMap m_service{{"running", false}};
    karura2::ServiceStatus *m_status = nullptr;
    karura2::HyprlandEvents *m_events = nullptr;
};
