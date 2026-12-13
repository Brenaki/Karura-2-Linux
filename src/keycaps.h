#pragma once

#include "hyprland.h"

#include <QString>
#include <QVector>

struct xkb_context;
struct xkb_keymap;
struct xkb_state;

namespace karura2 {

// One key in the drawing of the keyboard, in key units (a letter key is 1×1).
// The Fn key has code -1: the keyboard keeps it to itself, so it can't be
// remapped.
struct Keycap {
    int code;
    double x, y, w, h;
};

// The Karura 2's 104 keys (ANSI) or 107 keys (ABNT2) in their places.
const QVector<Keycap> &keyboardGeometry(const QString &geometry);

// What each key means under the desktop's keyboard layout ("br", "us"):
// its label, and which Hyprland binds it sets off.
class Keymap {
public:
    explicit Keymap(const QString &layout = "us", const QString &variant = {});
    ~Keymap();
    Keymap(const Keymap &) = delete;
    Keymap &operator=(const Keymap &) = delete;

    QString layout() const { return m_layout; }

    // What the key shows: "A", "Ç", "Esc", "Shift", "Vol+". Key names are
    // the same in every language, as on the keys themselves.
    QString label(int code) const;

    // True when pressing the key sets off the bind (modifiers aside).
    bool sets(const Bind &bind, int code) const;

private:
    unsigned keysym(int code) const;

    QString m_layout;
    xkb_context *m_context = nullptr;
    xkb_keymap *m_keymap = nullptr;
    xkb_state *m_state = nullptr;
    xkb_state *m_numlock = nullptr;
};

} // namespace karura2
