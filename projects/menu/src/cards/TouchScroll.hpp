#pragma once
// A list that follows the finger, as on a phone (3.1). Shared by every list
// that moves: it starts without a jump, goes on after a flick, resists past
// its ends and comes back, and stops when touched. Pure: no libnx, no GPU.
//
//   touchDown  -> down(at, now)
//   isTouching -> if (drag(at, now, scroll, most)) ... it is moving the list
//   touchUp    -> if (up(now)) return;  // it was moving the list: not a tap
//   each frame -> glide(dt, scroll, most)
//
// `at` is the finger along the list, in pixels; `most` the furthest scroll.

#include <algorithm>
#include <cmath>

namespace cards {

class TouchScroll {
public:
    static constexpr float kSlop = 9.f;    // travel that turns a tap into a drag
    static constexpr float kView = 520.f;  // about what is on screen: how much it stretches

    void down(float at, float now) {
        m_wasMoving = std::abs(m_v) > 40.f; // that touch only stops it
        m_v = 0.f;
        m_held = true;
        m_moved = false;
        m_start = m_last = at;
        m_n = 0;
        note(at, now);
    }
    /// True while the finger moves the list; `scroll` follows it.
    bool drag(float at, float now, float& scroll, float most) {
        if (!m_held) return false;
        note(at, now);
        if (!m_moved) {
            if (std::abs(at - m_start) <= kSlop) return false;
            m_moved = true;
            m_last = m_start + (at > m_start ? kSlop : -kSlop); // from there on: no jump
            m_raw = unstretch(scroll, most);
        }
        m_raw -= at - m_last;
        m_last = at;
        scroll = stretch(m_raw, most);
        return true;
    }
    /// The finger left. True: it was not a tap.
    bool up(float now) {
        const bool moved = m_moved, stopped = m_wasMoving;
        if (m_moved) {
            // How fast it went in its last tenth of a second.
            int from = -1;
            const int last = (m_n - 1) % kNotes;
            for (int i = 0; i < std::min(m_n, kNotes); ++i) {
                const int k = (m_n - 1 - i) % kNotes;
                if (now - m_t[k] > 0.10f) break;
                from = k;
            }
            if (from >= 0 && from != last && m_t[last] - m_t[from] > 0.008f)
                m_v = std::clamp(-(m_at[last] - m_at[from]) / (m_t[last] - m_t[from]), -6500.f, 6500.f);
            if (std::abs(m_v) < 60.f) m_v = 0.f;
        }
        m_held = m_moved = m_wasMoving = false;
        return moved || stopped;
    }
    /// On its own, after the finger. True while it moves.
    bool glide(float dt, float& scroll, float most) {
        if (m_held) return m_moved;
        dt = std::min(dt, 0.05f);
        const float end = std::clamp(scroll, 0.f, std::max(0.f, most));
        if (scroll != end) { // past an end: what speed it had dies at once, and it comes back
            m_v *= std::exp(-dt * 18.f);
            if ((scroll > end) != (m_v > 0.f)) m_v = 0.f;
            scroll += m_v * dt * 0.5f;
            scroll += (end - scroll) * (1.f - std::exp(-dt * 11.f));
            if (std::abs(end - scroll) < 0.4f && std::abs(m_v) < 60.f) {
                scroll = end;
                m_v = 0.f;
            }
            return true;
        }
        if (m_v == 0.f) return false;
        scroll += m_v * dt;
        m_v *= std::exp(-dt / 0.42f);
        if (std::abs(m_v) < 18.f) m_v = 0.f;
        return true;
    }
    /// A button moves the list now.
    void stop() { m_v = 0.f; m_held = m_moved = m_wasMoving = false; }
    bool held() const { return m_held; }
    bool moved() const { return m_moved; }
    bool moving() const { return m_moved || m_v != 0.f; }
    float speed() const { return m_v; }
    void fling(float v) { m_v = v; }

private:
    static constexpr int kNotes = 12;
    static float stretch(float raw, float most) {
        most = std::max(0.f, most);
        const auto soft = [](float d) { return kView * (1.f - 1.f / (d * 0.55f / kView + 1.f)); };
        return raw < 0.f ? -soft(-raw) : raw > most ? most + soft(raw - most) : raw;
    }
    static float unstretch(float shown, float most) {
        most = std::max(0.f, most);
        const auto hard = [](float d) { d = std::min(d, kView * 0.9f); return (1.f / (1.f - d / kView) - 1.f) * kView / 0.55f; };
        return shown < 0.f ? -hard(-shown) : shown > most ? most + hard(shown - most) : shown;
    }
    void note(float at, float now) {
        m_at[m_n % kNotes] = at;
        m_t[m_n % kNotes] = now;
        ++m_n;
    }
    float m_at[kNotes]{}, m_t[kNotes]{};
    int m_n = 0;
    float m_start = 0.f, m_last = 0.f, m_raw = 0.f, m_v = 0.f;
    bool m_held = false, m_moved = false, m_wasMoving = false;
};

} // namespace cards
