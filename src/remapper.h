#pragma once

#include <QHash>
#include <QMap>
#include <QSet>
#include <QVector>

namespace karura2 {

// One Linux input event, as read from /dev/input and written to uinput.
struct InputEvent {
    quint16 type;
    quint16 code;
    qint32 value;
    bool operator==(const InputEvent &o) const { return type == o.type && code == o.code && value == o.value; }
};

// Turns the keyboard's events into the remapped ones.
//
// A key is translated when it goes down, and its repeat and release follow
// that translation even if the map changes in between (a window switch while
// it is held), so no key is ever left stuck down.
class Remapper {
public:
    void setRemap(const QMap<int, int> &remap) { m_remap = remap; }
    const QMap<int, int> &remap() const { return m_remap; }

    // The events to send for one read from the keyboard.
    QVector<InputEvent> feed(const InputEvent &event);

    // Releases for every key still down, for before letting the keyboard go.
    QVector<InputEvent> releaseAll();

    // True once both Ctrl keys are held and Esc is pressed, on the keys
    // themselves whatever they are remapped to: the way out if a remap makes
    // the keyboard unusable.
    bool panicked() const { return m_panicked; }

private:
    QMap<int, int> m_remap;
    // Each key that is down, and what it was sent as.
    QHash<int, int> m_down;
    QSet<int> m_physical;
    bool m_panicked = false;
};

} // namespace karura2
