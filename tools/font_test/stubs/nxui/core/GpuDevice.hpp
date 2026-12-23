#pragma once
// The menu's image memory: a budget, and blocks that are free only some frames
// after they are let go, as the console's.
#include <cstddef>
#include <cstdint>
#include <vector>
#include <utility>
namespace nxui {
struct GpuDevice {
    static inline std::size_t used = 0, budget = 112u << 20; static inline int frame = 0, refused = 0; static inline float scale = 1.f; static inline bool pressure = false;
    static inline std::vector<std::pair<int, std::size_t>> leaving;
    static float renderScale() { return scale; }
    static bool takePressure() { const bool p = pressure; pressure = false; return p; }
    static bool take(std::size_t n) { if (used + n > budget) { ++refused; pressure = true; return false; } used += n; return true; }
    static void leave(std::size_t n) { if (n) leaving.push_back({frame + 5, n}); }
    static void next() { ++frame; int most = leaving.size() > 24 ? 24 : 8; for (std::size_t i = 0; i < leaving.size() && most;) if (leaving[i].first <= frame) { used -= leaving[i].second; leaving.erase(leaving.begin() + long(i)); --most; } else ++i; }
};
}
