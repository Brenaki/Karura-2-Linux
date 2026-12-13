#include "keys.h"

#include <QHash>

namespace karura2 {

const QVector<Key> &allKeys() {
    static const QVector<Key> keys = {
#include "keynames.inc"
    };
    return keys;
}

int keyCode(const QString &given) {
    static const QHash<QString, int> byName = [] {
        QHash<QString, int> names;
        for (const Key &key : allKeys())
            names.insert(QString::fromLatin1(key.name), key.code);
        // What people call keys when they don't think in Linux's names.
        const QHash<QString, QString> aliases = {
            {"caps", "capslock"}, {"escape", "esc"}, {"return", "enter"},
            {"del", "delete"}, {"ins", "insert"}, {"pgup", "pageup"}, {"pgdn", "pagedown"},
            {"super", "leftmeta"}, {"win", "leftmeta"}, {"meta", "leftmeta"},
            {"ctrl", "leftctrl"}, {"shift", "leftshift"}, {"alt", "leftalt"},
            {"altgr", "rightalt"}, {"menu", "compose"}, {"prtsc", "sysrq"}, {"print", "sysrq"},
        };
        for (auto it = aliases.cbegin(); it != aliases.cend(); ++it)
            names.insert(it.key(), names.value(it.value()));
        names.insert("none", 0);
        names.insert("disabled", 0);
        return names;
    }();
    QString name = given.trimmed().toLower();
    if (name.startsWith("key_"))
        name = name.mid(4);
    // Names first: "1" is the 1 key, not code 1 (Esc).
    if (const auto it = byName.constFind(name); it != byName.cend())
        return *it;
    bool number = false;
    const int code = name.toInt(&number, 0);
    return number && code >= 0 && code < 0x300 ? code : -1;
}

QString keyName(int code) {
    if (code == 0)
        return "none";
    for (const Key &key : allKeys())
        if (key.code == code)
            return QString::fromLatin1(key.name);
    return QString::number(code);
}

} // namespace karura2
