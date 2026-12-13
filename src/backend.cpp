#include "backend.h"

#include "daemon.h"
#include "keys.h"
#include "servicestatus.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>

#include <linux/input-event-codes.h>

#include <cmath>

using namespace karura2;

Backend::Backend(const QString &configFile, bool live, QObject *parent)
    : QObject(parent), m_configFile(configFile), m_selected(KEY_CAPSLOCK), m_keymap(std::make_unique<Keymap>("us")) {
    m_config = m_saved = loadConfig(configFile, &m_loadError);
    if (!live)
        return;
    m_status = new ServiceStatus(statusSocketPath(), this);
    connect(m_status, &ServiceStatus::changed, this, [this] { setServiceStatus(m_status->status().toVariantMap()); });
    setServiceStatus(m_status->status().toVariantMap());
    m_events = new HyprlandEvents(this);
    // A reload may change the binds or the layout.
    connect(m_events, &HyprlandEvents::configReloaded, this, &Backend::fetchHyprland);
    m_events->start();
    fetchHyprland();
}

Backend::~Backend() = default;

void Backend::fetchHyprland() {
    hyprlandRequest(this, "j/binds", [this](const QByteArray &json) { setBinds(parseBinds(json)); });
    hyprlandRequest(this, "j/getoption input:kb_layout", [this](const QByteArray &layout) {
        hyprlandRequest(this, "j/getoption input:kb_variant", [this, layout](const QByteArray &variant) {
            const QString l = QJsonDocument::fromJson(layout).object().value("str").toString();
            const QString v = QJsonDocument::fromJson(variant).object().value("str").toString();
            if (!l.isEmpty())
                setLayout(l, v);
        });
    });
}

void Backend::setBinds(const QVector<Bind> &binds) {
    m_binds = binds;
    emit keysChanged();
}

void Backend::setLayout(const QString &layout, const QString &variant) {
    if (m_keymap && m_keymap->layout() == layout && m_variant == variant)
        return;
    m_keymap = std::make_unique<Keymap>(layout, variant);
    m_variant = variant;
    emit labelsChanged();
    emit keysChanged();
}

void Backend::setServiceStatus(const QVariantMap &status) {
    if (status == m_service)
        return;
    m_service = status;
    emit serviceChanged();
}

QVariantMap Backend::service() const {
    return m_service;
}

QStringList Backend::profiles() const {
    QStringList names;
    for (const Profile &profile : m_config.profiles)
        names << profile.name;
    return names;
}

void Backend::setProfile(int index) {
    index = qBound(0, index, int(m_config.profiles.size()) - 1);
    if (index == m_profile)
        return;
    m_profile = index;
    emit profileChanged();
    emit configChanged();
    emit keysChanged();
}

QStringList Backend::apps() const {
    return m_config.profiles.value(m_profile).apps;
}

double Backend::keyboardWidth() const {
    double width = 0;
    for (const Keycap &cap : keyboardGeometry(m_config.geometry))
        width = std::max(width, cap.x + cap.w);
    return width;
}

QVariantList Backend::keys() const {
    const QMap<int, int> remap = effectiveRemap(m_config, m_profile);
    const QMap<int, int> &own = m_config.profiles.value(m_profile).remap;
    QVariantList list;
    for (const Keycap &cap : keyboardGeometry(m_config.geometry)) {
        const int target = cap.code > 0 ? remap.value(cap.code, cap.code) : cap.code;
        list.append(QVariantMap{
            {"code", cap.code}, {"x", cap.x}, {"y", cap.y}, {"w", cap.w}, {"h", cap.h},
            {"label", m_keymap->label(cap.code)},
            {"target", target},
            {"targetLabel", m_keymap->label(target)},
            {"remapped", cap.code > 0 && target != cap.code},
            // In an app profile, a change that comes from the default.
            {"inherited", m_profile > 0 && cap.code > 0 && !own.contains(cap.code) && target != cap.code},
        });
    }
    return list;
}

void Backend::select(int code) {
    if (code <= 0 || code == m_selected)
        return;
    m_selected = code;
    emit keysChanged();
}

QVariantList Backend::bindsFor(int code) const {
    QVariantList list;
    if (code <= 0)
        return list;
    for (const Bind &bind : m_binds) {
        if (!m_keymap->sets(bind, code))
            continue;
        list.append(QVariantMap{
            {"keys", modifiersText(bind.modmask) + m_keymap->label(code)},
            {"action", bindAction(bind)},
        });
    }
    return list;
}

QVariantMap Backend::selection() const {
    const int code = m_selected;
    const QMap<int, int> remap = effectiveRemap(m_config, m_profile);
    const int target = remap.value(code, code);
    const bool own = m_config.profiles.value(m_profile).remap.contains(code);
    QVariantMap map{
        {"code", code},
        {"name", keyName(code)},
        {"label", m_keymap->label(code)},
        {"target", target},
        {"targetName", keyName(target)},
        {"targetLabel", m_keymap->label(target)},
        {"remapped", target != code},
        {"inherited", m_profile > 0 && !own && target != code},
        // Changed here, so Reset has something to undo.
        {"own", own},
        // The shortcuts the key sets off as it is now, and those it set off
        // before the remap (still there on other keyboards).
        {"binds", bindsFor(target)},
        {"lostBinds", target != code ? bindsFor(code) : QVariantList()},
    };
    // A modifier is in shortcuts by its bit, not by its name.
    static const QHash<int, std::pair<int, const char *>> modifiers = {
        {KEY_LEFTMETA, {64, "Super"}}, {KEY_RIGHTMETA, {64, "Super"}},
        {KEY_LEFTCTRL, {4, "Ctrl"}}, {KEY_RIGHTCTRL, {4, "Ctrl"}},
        {KEY_LEFTALT, {8, "Alt"}}, {KEY_LEFTSHIFT, {1, "Shift"}}, {KEY_RIGHTSHIFT, {1, "Shift"}},
    };
    if (const auto it = modifiers.constFind(code); it != modifiers.cend()) {
        int uses = 0;
        for (const Bind &bind : m_binds)
            if (bind.modmask & it->first)
                ++uses;
        map.insert("modifier", QString::fromLatin1(it->second));
        map.insert("modifierUses", uses);
    }
    return map;
}

QVariantList Backend::targets() const {
    QVariantList list;
    for (const Key &key : allKeys()) {
        if (key.code >= CommonKeyLimit)
            break;
        list.append(QVariantMap{{"code", key.code}, {"name", QString::fromLatin1(key.name)}, {"label", m_keymap->label(key.code)}});
    }
    return list;
}

void Backend::edit(const std::function<void(Config &)> &change) {
    Config next = m_config;
    change(next);
    if (next == m_config)
        return;
    m_undo.append(m_config);
    m_redo.clear();
    m_config = next;
    m_profile = qBound(0, m_profile, int(m_config.profiles.size()) - 1);
    emit configChanged();
    emit keysChanged();
}

void Backend::setTarget(int target) {
    const int code = m_selected;
    if (target < 0 || code <= 0)
        return;
    edit([&](Config &config) { remapKey(config, m_profile, code, target); });
}

void Backend::resetKey() {
    edit([&](Config &config) { config.profiles[m_profile].remap.remove(m_selected); });
}

void Backend::move(int dx, int dy) {
    const QVector<Keycap> &caps = keyboardGeometry(m_config.geometry);
    const auto current = std::find_if(caps.cbegin(), caps.cend(), [&](const Keycap &c) { return c.code == m_selected; });
    if (current == caps.cend()) {
        select(KEY_ESC);
        return;
    }
    const double cx = current->x + current->w / 2, cy = current->y + current->h / 2;
    int best = 0;
    double bestScore = 1e9;
    for (const Keycap &cap : caps) {
        if (cap.code <= 0 || cap.code == m_selected)
            continue;
        const double ox = cap.x + cap.w / 2 - cx, oy = cap.y + cap.h / 2 - cy;
        // Ahead in the direction asked, and as little off to the side as can be.
        const double ahead = dx ? ox * dx : oy * dy;
        const double aside = dx ? std::abs(oy) : std::abs(ox);
        if (ahead <= 0.1)
            continue;
        // Moving along a row, another row is a last resort.
        if (dx && aside > 0.6)
            continue;
        const double score = ahead + aside * 3;
        if (score < bestScore) {
            bestScore = score;
            best = cap.code;
        }
    }
    if (best)
        select(best);
}

static QStringList splitApps(const QString &text) {
    static const QRegularExpression separators("[,\\s]+");
    return text.split(separators, Qt::SkipEmptyParts);
}

bool Backend::addProfile(const QString &name, const QString &apps) {
    if (name.trimmed().isEmpty() || profileIndex(m_config, name) >= 0)
        return false;
    edit([&](Config &config) { config.profiles.append(Profile{name.trimmed(), splitApps(apps), {}}); });
    setProfile(m_config.profiles.size() - 1);
    return true;
}

void Backend::removeProfile() {
    if (m_profile == 0)
        return;
    const int removed = m_profile;
    m_profile = removed - 1;
    edit([&](Config &config) { config.profiles.removeAt(removed); });
    emit profileChanged();
}

bool Backend::renameProfile(const QString &name) {
    const int taken = profileIndex(m_config, name);
    if (name.trimmed().isEmpty() || (taken >= 0 && taken != m_profile))
        return false;
    edit([&](Config &config) { config.profiles[m_profile].name = name.trimmed(); });
    return true;
}

void Backend::setApps(const QString &apps) {
    if (m_profile == 0)
        return;
    edit([&](Config &config) { config.profiles[m_profile].apps = splitApps(apps); });
}

void Backend::setGeometry(const QString &geometry) {
    edit([&](Config &config) { config.geometry = geometry == "ansi" ? "ansi" : "abnt2"; });
}

bool Backend::save() {
    QString error;
    if (!saveConfig(m_configFile, m_config, &error)) {
        emit failed(error);
        return false;
    }
    m_saved = m_config;
    emit configChanged();
    emit saved();
    return true;
}

void Backend::undo() {
    if (m_undo.isEmpty())
        return;
    m_redo.append(m_config);
    m_config = m_undo.takeLast();
    m_profile = qBound(0, m_profile, int(m_config.profiles.size()) - 1);
    emit profileChanged();
    emit configChanged();
    emit keysChanged();
}

void Backend::redo() {
    if (m_redo.isEmpty())
        return;
    m_undo.append(m_config);
    m_config = m_redo.takeLast();
    m_profile = qBound(0, m_profile, int(m_config.profiles.size()) - 1);
    emit profileChanged();
    emit configChanged();
    emit keysChanged();
}

void Backend::startService() {
    auto *process = new QProcess(this);
    connect(process, &QProcess::finished, this, [this, process](int code) {
        if (code != 0)
            emit failed(QString::fromLocal8Bit(process->readAllStandardError()).trimmed());
        process->deleteLater();
    });
    process->start("systemctl", {"--user", "enable", "--now", "karura2.service"});
}

void Backend::copy(const QString &text) {
    if (auto *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
}
