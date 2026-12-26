#pragma once
// Charge limit (2.8). The menu writes it in a small file; the daemon looks at
// the charge now and then and stops or resumes it (psm). Only while the console
// is on: before sleep the charge is given back, so asleep it fills up.
#include <cstdio>
#include <cstdlib>

namespace switchu::battery {

inline constexpr const char* kLimitFile = "sdmc:/config/OmniLaunch/battery_limit.txt";
inline constexpr int kResumeBelow = 5; // points under the limit, so it is not on and off all the time

/// 80, 85, 90 or 95; 0 without a limit (also for anything else in the file).
inline int cleanLimit(int v) { return v == 80 || v == 85 || v == 90 || v == 95 ? v : 0; }

inline int readLimit(const char* path = kLimitFile) {
    std::FILE* f = std::fopen(path, "r");
    if (!f) return 0;
    char text[16] = {};
    const std::size_t n = std::fread(text, 1, sizeof(text) - 1, f);
    std::fclose(f);
    return n > 0 ? cleanLimit(std::atoi(text)) : 0;
}

enum class Act { None, Stop, Resume };

/// `held`: this limit has the charge stopped. The console turns the charge on
/// again by itself at times: between the two marks it is stopped again.
struct Limiter {
    bool held = false;
    Act decide(int percent, int limit, bool plugged, bool charging) {
        if (limit <= 0 || !plugged || percent <= limit - kResumeBelow) {
            held = false;
            return charging ? Act::None : Act::Resume;
        }
        if (percent >= limit) held = true;
        return held && charging ? Act::Stop : Act::None;
    }
};

} // namespace switchu::battery
