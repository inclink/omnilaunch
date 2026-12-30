#pragma once
// A finger that comes in from the edge of the screen, as on a phone (4.8):
// from the bottom, HOME; from a side, back. Pure: no libnx, no GPU.
//
// What begins at an edge is held back until it is known what it is: going
// inwards, it is this gesture and nobody else sees that finger; anything else
// (a tap, along the edge, staying there) is handed over from its beginning, a
// moment later. Input feeds it with each frame's finger.

#include <algorithm>
#include <cmath>

namespace nxui {

class EdgeSwipe {
public:
    enum class Side { None, Left, Right, Bottom };
    static constexpr float kWide = 1280.f, kTall = 720.f;
    static constexpr float kZone = 26.f;    // about 3 mm of the console's screen
    static constexpr float kTake = 14.f;    // this far inwards: it is the gesture
    static constexpr float kWait = 0.20f;   // still at the edge: a finger for what is there
    static constexpr float kBack = 90.f;    // let go this far in: back
    static constexpr float kHome = 120.f;   // ... HOME
    static constexpr float kFlick = 750.f;  // px per second: quick, and much less is enough

    /// Which ones do something now. One that no longer does is dropped halfway.
    void allow(bool sides, bool bottom) {
        m_sides = sides;
        m_bottom = bottom;
        if (m_state == State::Swiping && !(m_side == Side::Bottom ? bottom : sides)) cancel();
    }
    /// The finger of this frame; `on`, `x` and `y` become what the others see.
    void feed(bool& on, float& x, float& y, bool second, float dt) {
        m_back = m_home = false;
        m_clock += dt;
        const bool was = m_on;
        m_on = on;
        if (m_gap) { // the frame between a tap handed over and what comes next
            m_gap = false;
            on = false;
            m_on = false;
            return;
        }
        if (on && !was) {
            m_x0 = x;
            m_y0 = y;
            m_at0 = m_clock;
            m_left = m_sides && x <= kZone;
            m_right = m_sides && x >= kWide - kZone;
            m_low = m_bottom && y >= kTall - kZone;
            m_state = !second && (m_left || m_right || m_low) ? State::Waiting : State::Passing;
        }
        switch (m_state) {
        case State::Idle:
            on = false; // one that was dropped: nothing until it leaves
            return;
        case State::Passing:
            if (!on) m_state = State::Idle;
            return;
        case State::Waiting: {
            if (!m_on) { // a tap
                on = true;
                x = m_x0;
                y = m_y0;
                m_state = State::Idle;
                m_gap = true;
                return;
            }
            const float dx = x - m_x0, dy = y - m_y0;
            const Side to = m_low && -dy > kTake && -dy > std::abs(dx) ? Side::Bottom
                          : m_left && dx > kTake && dx > std::abs(dy) ? Side::Left
                          : m_right && -dx > kTake && -dx > std::abs(dy) ? Side::Right : Side::None;
            if (to != Side::None && !second) {
                m_side = to;
                m_state = State::Swiping;
                m_n = 0;
                follow(x, y);
                on = false;
                return;
            }
            if (second || std::max(std::abs(dx), std::abs(dy)) > kTake || m_clock - m_at0 > kWait) {
                m_state = State::Passing; // from its beginning: this frame it touches there
                x = m_x0;
                y = m_y0;
                return;
            }
            on = false;
            return;
        }
        case State::Swiping:
            if (m_on) {
                follow(x, y);
                on = false;
                return;
            }
            m_state = State::Idle;
            if (ready()) (m_side == Side::Bottom ? m_home : m_back) = true;
            m_side = Side::None;
            return;
        }
    }
    void cancel() {
        if (m_state == State::Swiping || m_state == State::Waiting) m_state = State::Idle;
        m_side = Side::None;
    }

    bool active() const { return m_state == State::Swiping; }
    /// A finger that nobody else sees.
    bool holding() const { return m_state == State::Swiping || m_state == State::Waiting; }
    Side side() const { return m_side; }
    float travel() const { return m_travel; } ///< how far in, in pixels
    float along() const { return m_along; }   ///< where along that edge
    float start() const { return m_side == Side::Bottom ? m_x0 : m_y0; }
    /// Let go now, it would do it.
    bool ready() const {
        const bool home = m_side == Side::Bottom;
        const float v = speed();
        return m_travel > (home ? kHome : kBack) ? v > -250.f : m_travel > 36.f && v > kFlick;
    }
    bool back() const { return m_back; } ///< done, this frame
    bool home() const { return m_home; }

private:
    enum class State { Idle, Waiting, Swiping, Passing };
    static constexpr int kNotes = 12;
    void follow(float x, float y) {
        m_travel = std::max(0.f, m_side == Side::Bottom ? m_y0 - y : m_side == Side::Left ? x - m_x0 : m_x0 - x);
        m_along = m_side == Side::Bottom ? x : y;
        m_notes[m_n % kNotes] = m_travel;
        m_times[m_n % kNotes] = m_clock;
        ++m_n;
    }
    /// Inwards, over its last tenth of a second.
    float speed() const {
        if (m_n < 2) return 0.f;
        const int last = (m_n - 1) % kNotes;
        int from = last;
        for (int i = 1; i < std::min(m_n, kNotes); ++i) {
            const int k = (m_n - 1 - i) % kNotes;
            if (m_clock - m_times[k] > 0.10f) break;
            from = k;
        }
        const float t = m_times[last] - m_times[from];
        return t > 0.008f ? (m_notes[last] - m_notes[from]) / t : 0.f;
    }
    State m_state = State::Idle;
    Side m_side = Side::None;
    bool m_sides = false, m_bottom = false, m_on = false, m_gap = false, m_back = false, m_home = false;
    bool m_left = false, m_right = false, m_low = false;
    float m_x0 = 0.f, m_y0 = 0.f, m_at0 = 0.f, m_clock = 0.f, m_travel = 0.f, m_along = 0.f;
    float m_notes[kNotes]{}, m_times[kNotes]{};
    int m_n = 0;
};

} // namespace nxui
