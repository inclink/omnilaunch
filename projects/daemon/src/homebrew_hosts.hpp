#pragma once
// Which installed game carries hbl (version 2.4.2). Some do not work: on one
// console 7 of 8 starts inside 01000F600B01E000 ended in half a second, with
// hbl past the end of a 32 KB stack (it asks for 1 MB; why it gets that there
// is not known). The daemon remembers the ones where nothing opened
// and the last one that worked. Only std here: tools/hosts_test runs it.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace switchu::daemon::hosts {

struct Memory {
    std::uint64_t good = 0;
    std::vector<std::uint64_t> bad; // the oldest first
};

inline constexpr std::size_t kMostBad = 32;
/// Other games tried by itself after one that did not open.
inline constexpr int kRetries = 3;

inline Memory parse(const std::string& text) {
    Memory m;
    for (std::size_t at = 0; at < text.size();) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const bool good = line.rfind("good ", 0) == 0;
        if (!good && line.rfind("bad ", 0) != 0) continue;
        const std::uint64_t id = std::strtoull(line.c_str() + (good ? 5 : 4), nullptr, 16);
        if (id == 0) continue;
        if (good) m.good = id;
        else if (m.bad.size() < kMostBad) m.bad.push_back(id);
    }
    return m;
}

inline std::string text(const Memory& m) {
    char line[40];
    std::string out;
    if (m.good) {
        std::snprintf(line, sizeof(line), "good %016llX\n", static_cast<unsigned long long>(m.good));
        out += line;
    }
    for (const std::uint64_t id : m.bad) {
        std::snprintf(line, sizeof(line), "bad %016llX\n", static_cast<unsigned long long>(id));
        out += line;
    }
    return out;
}

inline bool isBad(const Memory& m, std::uint64_t id) {
    return std::find(m.bad.begin(), m.bad.end(), id) != m.bad.end();
}

/// What a start showed. True: the memory changed. A bad one stays bad even if
/// it opens once: there it opened one time in eight.
inline bool learn(Memory& m, std::uint64_t id, bool opened) {
    if (id == 0) return false;
    if (opened) {
        if (isBad(m, id) || m.good == id) return false;
        m.good = id;
        return true;
    }
    if (m.good == id) m.good = 0;
    if (isBad(m, id)) return false;
    if (m.bad.size() >= kMostBad) m.bad.erase(m.bad.begin());
    m.bad.push_back(id);
    return true;
}

/// The one that worked first, the bad ones last (they are still better than
/// nothing), the rest as they were.
inline void order(const Memory& m, std::vector<std::uint64_t>& ids) {
    std::stable_sort(ids.begin(), ids.end(), [&m](std::uint64_t a, std::uint64_t b) {
        const auto rank = [&m](std::uint64_t id) { return id == m.good ? 0 : isBad(m, id) ? 2 : 1; };
        return rank(a) < rank(b);
    });
}

} // namespace switchu::daemon::hosts
