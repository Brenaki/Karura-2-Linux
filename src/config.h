#pragma once

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

namespace karura2 {

// One set of remapped keys. The first profile is the default, used for every
// window; another applies on top of it while a window of one of its apps is
// in front, so it only lists what it changes.
struct Profile {
    QString name;
    // Hyprland window classes, as `hyprctl activewindow` shows them. Each is
    // a regular expression for the whole class, case ignored, so "steam_app_.*"
    // covers every Steam game; a plain name matches only itself.
    QStringList apps;
    // Key code to key code; 0 means the key does nothing.
    QMap<int, int> remap;

    bool operator==(const Profile &other) const {
        return name == other.name && apps == other.apps && remap == other.remap;
    }
};

struct Config {
    QVector<Profile> profiles;
    // Which keyboard the window draws: "abnt2" (Brazilian, with Ç) or "ansi".
    QString geometry = "abnt2";

    bool operator==(const Config &other) const {
        return profiles == other.profiles && geometry == other.geometry;
    }
    bool operator!=(const Config &other) const { return !(*this == other); }
};

// $XDG_CONFIG_HOME/karura2/config.json.
QString configPath();

// A config with only the default profile and nothing remapped.
Config defaultConfig();

// Reads the config; a missing file is the default config, not an error.
// An unreadable or malformed one is an error, and the result is the default.
Config loadConfig(const QString &path, QString *error = nullptr);

// Writes the config atomically, creating its folder.
bool saveConfig(const QString &path, const Config &config, QString *error = nullptr);

// The profile for a window class: the first other profile with a matching
// app, or 0, the default.
int profileFor(const Config &config, const QString &appClass);

// What each key does under a profile: the default's remaps, with the
// profile's own on top.
QMap<int, int> effectiveRemap(const Config &config, int profile);

// Makes a key send target under a profile. An entry that would only repeat
// what the key does anyway (itself, or the default's remap in another
// profile) is removed instead, so profiles list only real changes.
void remapKey(Config &config, int profile, int code, int target);

// The index of a profile by name, case ignored, or -1.
int profileIndex(const Config &config, const QString &name);

} // namespace karura2
