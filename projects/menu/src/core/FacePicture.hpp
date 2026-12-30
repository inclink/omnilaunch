#pragma once
// The picture of the person (4.9): square, 256 on a side, RGBA. It is made here
// from a picture of the Gallery or from one of those the console brings, and kept
// on the owner's own SD card; those of the console are read from it each time and
// are never part of Prisma HOME. No libnx and no GPU here.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace face {

constexpr int kSide = 256, kSmall = 128; // the big one, and the one of the top bar
constexpr std::size_t kBytes = static_cast<std::size_t>(kSide) * kSide * 4;
constexpr std::size_t kSmallBytes = static_cast<std::size_t>(kSmall) * kSmall * 4;
constexpr const char* kFile = "sdmc:/config/OmniLaunch/user_picture.bin";
using Pixels = std::vector<std::uint8_t>;
struct Colour { std::uint8_t r, g, b; };

/// The middle of a picture as a square of `side`; empty if it cannot be.
inline Pixels square(const std::uint8_t* rgba, int w, int h, int side) {
    if (!rgba || w <= 0 || h <= 0 || side <= 0) return {};
    const int from = std::min(w, h);
    const double left = (w - from) / 2.0, top = (h - from) / 2.0, step = static_cast<double>(from) / side;
    Pixels out(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * 4);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            // The mean of what falls on this point (one point, if it is made bigger).
            const int x0 = static_cast<int>(left + x * step), y0 = static_cast<int>(top + y * step);
            const int x1 = std::clamp(static_cast<int>(left + (x + 1) * step), x0 + 1, std::max(x0 + 1, w));
            const int y1 = std::clamp(static_cast<int>(top + (y + 1) * step), y0 + 1, std::max(y0 + 1, h));
            std::uint64_t sum[3] = {}, alpha = 0, n = 0;
            for (int py = y0; py < std::min(y1, h); ++py)
                for (int px = x0; px < std::min(x1, w); ++px) {
                    const std::uint8_t* p = rgba + (static_cast<std::size_t>(py) * static_cast<std::size_t>(w) + static_cast<std::size_t>(px)) * 4;
                    for (int c = 0; c < 3; ++c) sum[c] += static_cast<std::uint64_t>(p[c]) * p[3];
                    alpha += p[3];
                    ++n;
                }
            std::uint8_t* q = out.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(side) + static_cast<std::size_t>(x)) * 4;
            for (int c = 0; c < 3; ++c) q[c] = alpha ? static_cast<std::uint8_t>((sum[c] + alpha / 2) / alpha) : 0;
            q[3] = n ? static_cast<std::uint8_t>((alpha + n / 2) / n) : 0;
        }
    return out;
}

/// Over one colour: nothing of it is see-through any more.
inline void over(Pixels& rgba, Colour k) {
    const std::uint8_t ground[3] = {k.r, k.g, k.b};
    for (std::size_t i = 0; i + 3 < rgba.size(); i += 4) {
        const int a = rgba[i + 3];
        for (std::size_t c = 0; c < 3; ++c)
            rgba[i + c] = static_cast<std::uint8_t>((rgba[i + c] * a + ground[c] * (255 - a) + 127) / 255);
        rgba[i + 3] = 255;
    }
}

/// The small one goes first in the file: starting up only reads that.
inline bool save(const Pixels& rgba, const char* path = kFile) {
    if (rgba.size() != kBytes) return false;
    const Pixels small = square(rgba.data(), kSide, kSide, kSmall);
    const std::string part = std::string(path) + ".part"; // whole or not at all
    std::FILE* f = std::fopen(part.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(small.data(), 1, small.size(), f) == small.size() && std::fwrite(rgba.data(), 1, rgba.size(), f) == rgba.size();
    ok = std::fclose(f) == 0 && ok;
    if (ok) {
        std::remove(path); // the SD card does not rename over another
        ok = std::rename(part.c_str(), path) == 0;
    }
    if (!ok) std::remove(part.c_str());
    return ok;
}

inline Pixels load(bool small, const char* path = kFile) {
    Pixels out(small ? kSmallBytes : kBytes);
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return {};
    const bool ok = std::fseek(f, small ? 0L : static_cast<long>(kSmallBytes), SEEK_SET) == 0 && std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok ? out : Pixels{};
}

} // namespace face
