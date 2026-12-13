#include "remapper.h"

#include <linux/input-event-codes.h>

namespace karura2 {

QVector<InputEvent> Remapper::feed(const InputEvent &event) {
    // The keyboard's scan codes describe the physical key, which is no longer
    // the one sent; they would only confuse whoever reads them.
    if (event.type == EV_MSC)
        return {};
    if (event.type != EV_KEY)
        return {event};

    const int code = event.code;
    if (event.value == 1) {
        m_physical.insert(code);
        if (code == KEY_ESC && m_physical.contains(KEY_LEFTCTRL) && m_physical.contains(KEY_RIGHTCTRL))
            m_panicked = true;
        // A key pressed again without a release (it can't, but a lost event
        // could make it look so) first lets go of what it sent before.
        QVector<InputEvent> out;
        if (const int previous = m_down.value(code, -1); previous > 0)
            out.append({EV_KEY, quint16(previous), 0});
        const int to = m_remap.value(code, code);
        m_down.insert(code, to);
        if (to > 0)
            out.append({EV_KEY, quint16(to), 1});
        return out;
    }

    if (event.value == 0)
        m_physical.remove(code);
    if (!m_down.contains(code)) {
        // A release or repeat of a key that went down before we had the
        // keyboard: whoever saw it go down saw it from the keyboard itself.
        return {};
    }
    const int to = m_down.value(code);
    if (event.value == 0)
        m_down.remove(code);
    if (to <= 0)
        return {};
    return {{EV_KEY, quint16(to), event.value}};
}

QVector<InputEvent> Remapper::releaseAll() {
    QVector<InputEvent> out;
    for (auto it = m_down.cbegin(); it != m_down.cend(); ++it)
        if (it.value() > 0)
            out.append({EV_KEY, quint16(it.value()), 0});
    m_down.clear();
    m_physical.clear();
    if (!out.isEmpty())
        out.append({EV_SYN, SYN_REPORT, 0});
    return out;
}

} // namespace karura2
