#include "keycaps.h"

#include "keys.h"

#include <QHash>

#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon.h>

namespace karura2 {

namespace {

// A row of keys from x, each {code, width}; code 0 is a gap.
void row(QVector<Keycap> &keys, double y, double x, std::initializer_list<std::pair<int, double>> caps) {
    for (const auto &[code, w] : caps) {
        if (code != 0)
            keys.append({code, x, y, w, 1});
        x += w;
    }
}

QVector<Keycap> build(bool abnt2) {
    QVector<Keycap> k;
    // Function row, then the main block from 1.5 down, the navigation block
    // from x 15.25 and the keypad from x 18.5.
    row(k, 0, 0, {{KEY_ESC, 1}, {0, 1}, {KEY_F1, 1}, {KEY_F2, 1}, {KEY_F3, 1}, {KEY_F4, 1}, {0, .5},
                  {KEY_F5, 1}, {KEY_F6, 1}, {KEY_F7, 1}, {KEY_F8, 1}, {0, .5},
                  {KEY_F9, 1}, {KEY_F10, 1}, {KEY_F11, 1}, {KEY_F12, 1}, {0, .25},
                  {KEY_SYSRQ, 1}, {KEY_SCROLLLOCK, 1}, {KEY_PAUSE, 1}});
    row(k, 1.5, 0, {{KEY_GRAVE, 1}, {KEY_1, 1}, {KEY_2, 1}, {KEY_3, 1}, {KEY_4, 1}, {KEY_5, 1}, {KEY_6, 1},
                    {KEY_7, 1}, {KEY_8, 1}, {KEY_9, 1}, {KEY_0, 1}, {KEY_MINUS, 1}, {KEY_EQUAL, 1},
                    {KEY_BACKSPACE, 2}, {0, .25}, {KEY_INSERT, 1}, {KEY_HOME, 1}, {KEY_PAGEUP, 1}, {0, .25},
                    {KEY_NUMLOCK, 1}, {KEY_KPSLASH, 1}, {KEY_KPASTERISK, 1}, {KEY_KPMINUS, 1}});
    row(k, 2.5, 0, {{KEY_TAB, 1.5}, {KEY_Q, 1}, {KEY_W, 1}, {KEY_E, 1}, {KEY_R, 1}, {KEY_T, 1}, {KEY_Y, 1},
                    {KEY_U, 1}, {KEY_I, 1}, {KEY_O, 1}, {KEY_P, 1}, {KEY_LEFTBRACE, 1}, {KEY_RIGHTBRACE, 1}});
    row(k, 2.5, 15.25, {{KEY_DELETE, 1}, {KEY_END, 1}, {KEY_PAGEDOWN, 1}, {0, .25}, {KEY_KP7, 1}, {KEY_KP8, 1}, {KEY_KP9, 1}});
    row(k, 3.5, 0, {{KEY_CAPSLOCK, 1.75}, {KEY_A, 1}, {KEY_S, 1}, {KEY_D, 1}, {KEY_F, 1}, {KEY_G, 1}, {KEY_H, 1},
                    {KEY_J, 1}, {KEY_K, 1}, {KEY_L, 1}, {KEY_SEMICOLON, 1}, {KEY_APOSTROPHE, 1}});
    row(k, 3.5, 18.5, {{KEY_KP4, 1}, {KEY_KP5, 1}, {KEY_KP6, 1}});
    if (abnt2) {
        // The ISO Enter spans two rows; ] sits left of it on the home row.
        k.append({KEY_BACKSLASH, 12.75, 3.5, 1, 1});
        k.append({KEY_ENTER, 13.75, 2.5, 1.25, 2});
        row(k, 4.5, 0, {{KEY_LEFTSHIFT, 1.25}, {KEY_102ND, 1}, {KEY_Z, 1}, {KEY_X, 1}, {KEY_C, 1}, {KEY_V, 1},
                        {KEY_B, 1}, {KEY_N, 1}, {KEY_M, 1}, {KEY_COMMA, 1}, {KEY_DOT, 1}, {KEY_SLASH, 1},
                        {KEY_RO, 1}, {KEY_RIGHTSHIFT, 1.75}});
        // ABNT2's keypad has + and the dot key one row each.
        k.append({KEY_KPPLUS, 21.5, 2.5, 1, 1});
        k.append({KEY_KPCOMMA, 21.5, 3.5, 1, 1});
    } else {
        k.append({KEY_BACKSLASH, 13.5, 2.5, 1.5, 1});
        k.append({KEY_ENTER, 12.75, 3.5, 2.25, 1});
        row(k, 4.5, 0, {{KEY_LEFTSHIFT, 2.25}, {KEY_Z, 1}, {KEY_X, 1}, {KEY_C, 1}, {KEY_V, 1}, {KEY_B, 1},
                        {KEY_N, 1}, {KEY_M, 1}, {KEY_COMMA, 1}, {KEY_DOT, 1}, {KEY_SLASH, 1}, {KEY_RIGHTSHIFT, 2.75}});
        k.append({KEY_KPPLUS, 21.5, 2.5, 1, 2});
    }
    k.append({KEY_UP, 16.25, 4.5, 1, 1});
    row(k, 4.5, 18.5, {{KEY_KP1, 1}, {KEY_KP2, 1}, {KEY_KP3, 1}});
    k.append({KEY_KPENTER, 21.5, 4.5, 1, 2});
    row(k, 5.5, 0, {{KEY_LEFTCTRL, 1.25}, {KEY_LEFTMETA, 1.25}, {KEY_LEFTALT, 1.25}, {KEY_SPACE, 6.25},
                    {KEY_RIGHTALT, 1.25}, {-1, 1.25}, {KEY_COMPOSE, 1.25}, {KEY_RIGHTCTRL, 1.25}, {0, .25},
                    {KEY_LEFT, 1}, {KEY_DOWN, 1}, {KEY_RIGHT, 1}, {0, .25}, {KEY_KP0, 2}, {KEY_KPDOT, 1}});
    return k;
}

} // namespace

const QVector<Keycap> &keyboardGeometry(const QString &geometry) {
    static const QVector<Keycap> abnt2 = build(true);
    static const QVector<Keycap> ansi = build(false);
    return geometry == "ansi" ? ansi : abnt2;
}

Keymap::Keymap(const QString &layout, const QString &variant) : m_layout(layout.isEmpty() ? "us" : layout) {
    m_context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!m_context)
        return;
    const QByteArray layoutName = m_layout.section(',', 0, 0).toUtf8();
    const QByteArray variantName = variant.section(',', 0, 0).toUtf8();
    const xkb_rule_names names{"evdev", "pc105", layoutName.constData(), variantName.constData(), nullptr};
    m_keymap = xkb_keymap_new_from_names(m_context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!m_keymap) {
        // An unknown layout falls back to US rather than leaving keys blank.
        const xkb_rule_names us{"evdev", "pc105", "us", "", nullptr};
        m_keymap = xkb_keymap_new_from_names(m_context, &us, XKB_KEYMAP_COMPILE_NO_FLAGS);
    }
    if (m_keymap) {
        m_state = xkb_state_new(m_keymap);
        m_numlock = xkb_state_new(m_keymap);
        const xkb_mod_index_t numlock = xkb_keymap_mod_get_index(m_keymap, XKB_MOD_NAME_NUM);
        if (numlock != XKB_MOD_INVALID)
            xkb_state_update_mask(m_numlock, 0, 0, 1u << numlock, 0, 0, 0);
    }
}

Keymap::~Keymap() {
    if (m_state)
        xkb_state_unref(m_state);
    if (m_numlock)
        xkb_state_unref(m_numlock);
    if (m_keymap)
        xkb_keymap_unref(m_keymap);
    if (m_context)
        xkb_context_unref(m_context);
}

unsigned Keymap::keysym(int code) const {
    if (!m_state || code <= 0)
        return XKB_KEY_NoSymbol;
    return xkb_state_key_get_one_sym(m_state, xkb_keycode_t(code + 8));
}

QString Keymap::label(int code) const {
    if (code < 0)
        return "Fn";
    if (code == 0)
        return QString::fromUtf8("—");
    // Keys whose names are words, written as keyboards print them.
    static const QHash<int, QString> named = {
        {KEY_ESC, "Esc"}, {KEY_TAB, "Tab"}, {KEY_CAPSLOCK, "Caps"}, {KEY_LEFTSHIFT, "Shift"},
        {KEY_RIGHTSHIFT, "Shift"}, {KEY_LEFTCTRL, "Ctrl"}, {KEY_RIGHTCTRL, "Ctrl"},
        {KEY_LEFTMETA, "Super"}, {KEY_RIGHTMETA, "Super"}, {KEY_LEFTALT, "Alt"}, {KEY_RIGHTALT, "AltGr"},
        {KEY_COMPOSE, "Menu"}, {KEY_ENTER, "Enter"}, {KEY_KPENTER, "Enter"}, {KEY_BACKSPACE, "Backspace"},
        {KEY_SPACE, "Space"}, {KEY_SYSRQ, "PrtSc"}, {KEY_SCROLLLOCK, "ScrLk"}, {KEY_PAUSE, "Pause"},
        {KEY_INSERT, "Ins"}, {KEY_DELETE, "Del"}, {KEY_HOME, "Home"}, {KEY_END, "End"},
        {KEY_PAGEUP, "PgUp"}, {KEY_PAGEDOWN, "PgDn"}, {KEY_NUMLOCK, "Num"},
        {KEY_UP, QString::fromUtf8("↑")}, {KEY_DOWN, QString::fromUtf8("↓")},
        {KEY_LEFT, QString::fromUtf8("←")}, {KEY_RIGHT, QString::fromUtf8("→")},
        {KEY_KPSLASH, "/"}, {KEY_KPASTERISK, "*"}, {KEY_KPMINUS, "-"}, {KEY_KPPLUS, "+"},
        {KEY_KP0, "0"}, {KEY_KP1, "1"}, {KEY_KP2, "2"}, {KEY_KP3, "3"}, {KEY_KP4, "4"},
        {KEY_KP5, "5"}, {KEY_KP6, "6"}, {KEY_KP7, "7"}, {KEY_KP8, "8"}, {KEY_KP9, "9"},
        {KEY_VOLUMEUP, "Vol+"}, {KEY_VOLUMEDOWN, QString::fromUtf8("Vol−")}, {KEY_MUTE, "Mute"},
        {KEY_PLAYPAUSE, "Play"}, {KEY_NEXTSONG, "Next"}, {KEY_PREVIOUSSONG, "Prev"},
        {KEY_STOPCD, "Stop"}, {KEY_CALC, "Calc"}, {KEY_MAIL, "Mail"}, {KEY_HOMEPAGE, "Web"},
        {KEY_FILE, "Files"}, {KEY_SEARCH, "Search"}, {KEY_BRIGHTNESSUP, "Bright+"},
        {KEY_BRIGHTNESSDOWN, QString::fromUtf8("Bright−")}, {KEY_SLEEP, "Sleep"}, {KEY_POWER, "Power"},
        {KEY_WAKEUP, "Wake"},
    };
    if (const auto it = named.constFind(code); it != named.cend())
        return *it;
    if (code >= KEY_F1 && code <= KEY_F10)
        return QString("F%1").arg(code - KEY_F1 + 1);
    if (code == KEY_F11 || code == KEY_F12)
        return QString("F%1").arg(code == KEY_F11 ? 11 : 12);

    // The keypad's keys print their Num Lock meaning: "," on ABNT2's.
    unsigned sym = keysym(code);
    if (m_numlock) {
        const unsigned withNumlock = xkb_state_key_get_one_sym(m_numlock, xkb_keycode_t(code + 8));
        if (xkb_keysym_to_utf32(withNumlock) > 0x20 && xkb_keysym_to_utf32(sym) == 0)
            sym = withNumlock;
    }
    // Dead keys print nothing by themselves, but their accent is on the key.
    static const QHash<unsigned, QString> dead = {
        {XKB_KEY_dead_acute, QString::fromUtf8("´")}, {XKB_KEY_dead_grave, "`"},
        {XKB_KEY_dead_tilde, "~"}, {XKB_KEY_dead_circumflex, "^"},
        {XKB_KEY_dead_diaeresis, QString::fromUtf8("¨")}, {XKB_KEY_dead_cedilla, QString::fromUtf8("¸")},
    };
    if (const auto it = dead.constFind(sym); it != dead.cend())
        return *it;
    const uint32_t character = xkb_keysym_to_utf32(sym);
    if (character > 0x20 && character != 0x7f)
        return QString::fromUcs4(reinterpret_cast<const char32_t *>(&character), 1).toUpper();
    // Anything else goes by its Linux name, "Kpdot" rather than nothing.
    QString name = keyName(code);
    name[0] = name[0].toUpper();
    return name;
}

bool Keymap::sets(const Bind &bind, int code) const {
    if (code <= 0)
        return false;
    if (bind.keycode > 0)
        return bind.keycode == code + 8;
    if (bind.key.isEmpty())
        return false;
    const unsigned wanted = xkb_keysym_from_name(bind.key.toUtf8().constData(), XKB_KEYSYM_CASE_INSENSITIVE);
    const unsigned sym = keysym(code);
    return wanted != XKB_KEY_NoSymbol && sym != XKB_KEY_NoSymbol
           && xkb_keysym_to_lower(wanted) == xkb_keysym_to_lower(sym);
}

} // namespace karura2
