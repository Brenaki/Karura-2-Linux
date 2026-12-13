#include "config.h"

#include "keys.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace karura2 {

QString configPath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/karura2/config.json";
}

Config defaultConfig() {
    Config config;
    config.profiles.append(Profile{"Default", {}, {}});
    return config;
}

Config loadConfig(const QString &path, QString *error) {
    QFile file(path);
    if (!file.exists())
        return defaultConfig();
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QString("Can't read %1: %2").arg(path, file.errorString());
        return defaultConfig();
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!doc.isObject()) {
        if (error)
            *error = QString("%1 is not valid JSON: %2").arg(path, parseError.errorString());
        return defaultConfig();
    }
    const QJsonObject root = doc.object();
    Config config;
    if (root.value("geometry").toString() == "ansi")
        config.geometry = "ansi";
    for (const QJsonValue &value : root.value("profiles").toArray()) {
        const QJsonObject object = value.toObject();
        Profile profile;
        profile.name = object.value("name").toString().trimmed();
        for (const QJsonValue &app : object.value("apps").toArray())
            if (!app.toString().trimmed().isEmpty())
                profile.apps.append(app.toString().trimmed());
        const QJsonObject remap = object.value("remap").toObject();
        for (auto it = remap.begin(); it != remap.end(); ++it) {
            const int from = keyCode(it.key());
            const int to = keyCode(it.value().toString());
            // A key this version doesn't know is skipped rather than failing
            // the whole file, so one typo doesn't drop every remap.
            if (from > 0 && to >= 0)
                profile.remap.insert(from, to);
        }
        if (profile.name.isEmpty())
            profile.name = config.profiles.isEmpty() ? "Default" : QString("Profile %1").arg(config.profiles.size() + 1);
        config.profiles.append(profile);
    }
    if (config.profiles.isEmpty())
        config.profiles = defaultConfig().profiles;
    // The default applies everywhere, so it has no apps of its own.
    config.profiles[0].apps.clear();
    return config;
}

bool saveConfig(const QString &path, const Config &config, QString *error) {
    QJsonArray profiles;
    for (const Profile &profile : config.profiles) {
        QJsonObject remap;
        for (auto it = profile.remap.cbegin(); it != profile.remap.cend(); ++it)
            remap.insert(keyName(it.key()), keyName(it.value()));
        profiles.append(QJsonObject{
            {"name", profile.name},
            {"apps", QJsonArray::fromStringList(profile.apps)},
            {"remap", remap},
        });
    }
    const QJsonObject root{{"geometry", config.geometry}, {"profiles", profiles}};

    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        if (error)
            *error = QString("Can't create the folder for %1").arg(path);
        return false;
    }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QString("Can't write %1: %2").arg(path, file.errorString());
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        if (error)
            *error = QString("Can't write %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

static bool appMatches(const QString &pattern, const QString &appClass) {
    const QRegularExpression expression(QRegularExpression::anchoredPattern(pattern),
                                        QRegularExpression::CaseInsensitiveOption);
    if (!expression.isValid())
        return pattern.compare(appClass, Qt::CaseInsensitive) == 0;
    return expression.match(appClass).hasMatch();
}

int profileFor(const Config &config, const QString &appClass) {
    if (appClass.isEmpty())
        return 0;
    for (int i = 1; i < config.profiles.size(); ++i)
        for (const QString &app : config.profiles[i].apps)
            if (appMatches(app, appClass))
                return i;
    return 0;
}

QMap<int, int> effectiveRemap(const Config &config, int profile) {
    if (config.profiles.isEmpty())
        return {};
    QMap<int, int> remap = config.profiles[0].remap;
    if (profile > 0 && profile < config.profiles.size()) {
        const QMap<int, int> &own = config.profiles[profile].remap;
        for (auto it = own.cbegin(); it != own.cend(); ++it)
            remap.insert(it.key(), it.value());
    }
    // A key mapped back to itself is how a profile undoes a default remap;
    // it needs no entry once merged.
    for (auto it = remap.begin(); it != remap.end();)
        it = it.key() == it.value() ? remap.erase(it) : std::next(it);
    return remap;
}

void remapKey(Config &config, int profile, int code, int target) {
    if (profile < 0 || profile >= config.profiles.size() || code <= 0 || target < 0)
        return;
    QMap<int, int> &remap = config.profiles[profile].remap;
    const int fallback = profile == 0 ? code : config.profiles[0].remap.value(code, code);
    if (target == fallback)
        remap.remove(code);
    else
        remap.insert(code, target);
}

int profileIndex(const Config &config, const QString &name) {
    for (int i = 0; i < config.profiles.size(); ++i)
        if (config.profiles[i].name.compare(name.trimmed(), Qt::CaseInsensitive) == 0)
            return i;
    return -1;
}

} // namespace karura2
