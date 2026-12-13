#pragma once

#include <QString>
#include <QVector>

namespace karura2 {

// A key as Linux names it in <linux/input-event-codes.h>, without the KEY_
// prefix and in lower case: "capslock", "leftmeta", "volumeup".
struct Key {
    int code;
    const char *name;
};

// Every key code Linux defines, in code order.
const QVector<Key> &allKeys();

// The code for a name: "capslock", "KEY_CAPSLOCK" and "CapsLock" all work,
// as do a few everyday aliases ("caps", "super", "enter", "del") and a
// number such as 0x3a ("1" is the 1 key, by name). "none" is 0, a key that does nothing. -1 when there is no such key.
int keyCode(const QString &name);

// The name of a code, "none" for 0, or the number when Linux has no name.
QString keyName(int code);

// Codes up to here are the keys of keyboards and their media keys; those
// above are remote controls, phones and the like, still usable by name.
constexpr int CommonKeyLimit = 0xf8;

} // namespace karura2
