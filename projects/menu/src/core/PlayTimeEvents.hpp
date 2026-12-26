#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace switchu::menu::playtime {
using Profile = std::array<std::uint64_t, 2>;
struct PlayEvent {
    enum class Kind { Launch, Account, InFocus, OutOfFocus, Exit, Reset };
    Kind kind;
    std::uint64_t title = 0;
    Profile user{};
    std::uint64_t steady = 0;
    std::uint64_t clock = 0; // the same moment as POSIX seconds, for the day it belongs to
};
struct PlayTotal {
    std::uint64_t seconds = 0;
    std::uint32_t launches = 0;
    bool complete = true;
};

// A stretch of play, by when it ended.
struct PlayStretch { std::uint64_t end = 0, seconds = 0; };

// A streaming interpretation of PDM's raw play events (HomeNX #32 concept).
// Only closed, profile-owned sessions contribute; another applet cannot close
// the application's session. No event list or open-session estimate is kept.
class EventTotals {
public:
    explicit EventTotals(Profile user, std::uint64_t since = ~std::uint64_t{0}) : m_user(user), m_since(since) {}
    void push(const PlayEvent& event) {
        if (event.kind == PlayEvent::Kind::Reset) { m_open = false; return; }
        if (event.kind == PlayEvent::Kind::Launch) {
            close();
            m_open = event.title != 0;
            m_title = event.title;
            m_mine = m_focused = m_sawInterval = false;
            m_played = 0;
            m_recent.clear();
            return;
        }
        if (!m_open) return;
        if (event.kind == PlayEvent::Kind::Account) {
            if (event.user == m_user) m_mine = true;
            return;
        }
        if (event.title != m_title) return;
        if (event.kind == PlayEvent::Kind::InFocus && !m_focused) {
            m_focused = true;
            m_focusAt = event.steady;
        } else if (event.kind == PlayEvent::Kind::OutOfFocus && m_focused) {
            if (event.steady > m_focusAt) {
                m_played += event.steady - m_focusAt;
                m_sawInterval = true;
                if (event.clock >= m_since) m_recent.push_back({event.clock, event.steady - m_focusAt});
            }
            m_focused = false;
        } else if (event.kind == PlayEvent::Kind::Exit) {
            // An unmatched focus interval is not a measured duration.
            close();
        }
    }
    const std::map<std::uint64_t, PlayTotal>& values() const { return m_values; }
    // What was played since the moment given, with the game still open too.
    std::vector<PlayStretch> stretches() const {
        auto all = m_stretches;
        if (m_open && m_mine) all.insert(all.end(), m_recent.begin(), m_recent.end());
        return all;
    }
private:
    void close() {
        if (m_open && m_mine) {
            auto& total = m_values[m_title];
            total.complete = total.complete && m_sawInterval && !m_focused;
            total.seconds += m_played;
            ++total.launches;
            m_stretches.insert(m_stretches.end(), m_recent.begin(), m_recent.end());
        }
        m_open = false;
    }
    Profile m_user;
    std::uint64_t m_since;
    std::vector<PlayStretch> m_recent, m_stretches;
    std::map<std::uint64_t, PlayTotal> m_values;
    std::uint64_t m_title = 0, m_focusAt = 0, m_played = 0;
    bool m_open = false, m_mine = false, m_focused = false, m_sawInterval = false;
};

// The stretches by day (year month day as one number), split at midnight.
// dayOf: the day of a moment and the seconds of it already gone.
template <class DayOf>
std::map<int, std::uint64_t> playedByDay(const std::vector<PlayStretch>& all, DayOf dayOf) {
    std::map<int, std::uint64_t> days;
    for (PlayStretch s : all)
        for (int guard = 0; s.seconds > 0 && s.end > 0 && guard < 32; ++guard) {
            const auto [day, gone] = dayOf(s.end - 1); // its last second
            const std::uint64_t here = gone + 1 >= s.seconds ? s.seconds : gone + 1;
            days[day] += here;
            s.seconds -= here;
            s.end -= here < s.end ? here : s.end;
        }
    return days;
}
} // namespace switchu::menu::playtime
