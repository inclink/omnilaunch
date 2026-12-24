// Prisma HOME 2.1: the notice that comes out of the edge of the screen, beside
// the HOME button (right) or the capture button (left).
//
// It is a drop: a round one, as big as the button, swells out of the edge,
// opens to hold its text and goes back the same way. It never comes loose: the
// edge and the drop are one shape, joined as a liquid would be. The menu draws
// it with triangles (CardsNoticeBlob.cpp) and the overlay by software (ui.cpp),
// both from here, so they are the same one. Plain maths: no libnx.
#pragma once
#include <algorithm>
#include <cmath>

namespace switchu::blob {

// Where the buttons are, beside a screen 720 tall, measured on a front picture
// of the console (HOME and capture are level). The OLED model's screen is
// bigger, so on it they fall higher. 6 = SetSysProductModel_Aula.
constexpr int kDefaultSize = 60, kSizeMin = 36, kSizeMax = 100;
constexpr int kHeightMin = 90, kHeightMax = 640;
constexpr int defaultHeight(int productModel) { return productModel == 6 ? 540 : 562; }

struct Place {
    int height = defaultHeight(0); // the middle of the drop, 0 to 720
    int size = kDefaultSize;       // its width when it is round
};
// What is saved is 0 for "Prisma's own".
constexpr Place placeOf(int height, int size, int productModel) {
    return {height > 0 ? std::clamp(height, kHeightMin, kHeightMax) : defaultHeight(productModel),
            size > 0 ? std::clamp(size, kSizeMin, kSizeMax) : kDefaultSize};
}

constexpr float kIn = 0.62f, kOut = 0.56f;
// From the edge to the drop at rest: the neck between them. Under half of the
// join, always: past that it would come loose.
constexpr float gapOf(float size) { return size * 0.20f; }

inline float smooth(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }
inline float outCubic(float t) { t = 1.f - std::clamp(t, 0.f, 1.f); return 1.f - t * t * t; }

// How far it is: `out` 0 to 1 from inside the edge to its place, `open` 0 to 1
// from round to its full width. `t` since it began, `hold` seconds at rest.
struct Motion { float out = 0.f, open = 0.f; };
inline Motion motion(float t, float hold) {
    if (t < kIn + hold) {
        const float k = std::clamp(t / kIn, 0.f, 1.f);
        return {outCubic(k / 0.52f), smooth((k - 0.40f) / 0.60f)}; // round first, then wide
    }
    const float k = std::clamp((t - kIn - hold) / kOut, 0.f, 1.f);
    return {1.f - smooth((k - 0.46f) / 0.54f), 1.f - smooth(k / 0.58f)};
}

// Distances from the edge inwards (`d`) and up or down from its middle (`y`).
struct Shape {
    float d0 = 0.f, d1 = 0.f; // the drop, from its back to its front
    float half = 0.f;         // half its height
    float radius = 0.f;
    float join = 0.f;         // how thick the liquid between edge and drop is
    float edge = 0.f;         // the edge itself, that far outside
    // Negative inside. Nothing of it is on screen before it begins.
    float at(float d, float y) const {
        const float qx = std::fabs(d - (d0 + d1) * 0.5f) - (d1 - d0) * 0.5f + radius;
        const float qy = std::fabs(y) - half + radius;
        const float ox = std::max(qx, 0.f), oy = std::max(qy, 0.f);
        const float drop = (ox > 0.f && oy > 0.f ? std::sqrt(ox * ox + oy * oy) : ox + oy) + std::min(std::max(qx, qy), 0.f) - radius;
        const float wall = d + edge;
        const float h = std::max(join - std::fabs(drop - wall), 0.f) / join;
        return std::min(drop, wall) - h * h * join * 0.25f;
    }
    // The same in pixels, near its outline: where the edge and the drop join,
    // `at` grows slower than the distance does.
    float distance(float d, float y) const {
        const float v = at(d, y), gx = at(d + 0.5f, y) - at(d - 0.5f, y), gy = at(d, y + 0.5f) - at(d, y - 0.5f);
        return v / std::max(0.35f, std::sqrt(gx * gx + gy * gy));
    }
    // How far from the edge it reaches, and half its height there.
    float reach() const {
        float lo = 0.f, hi = std::max(0.f, d1) + join;
        if (at(0.f, 0.f) >= 0.f) return 0.f;
        for (int i = 0; i < 18; ++i) {
            const float m = (lo + hi) * 0.5f;
            (at(m, 0.f) < 0.f ? lo : hi) = m;
        }
        return lo;
    }
    float halfAt(float d) const {
        if (at(d, 0.f) >= 0.f) return 0.f;
        float lo = 0.f, hi = half + join;
        for (int i = 0; i < 16; ++i) {
            const float m = (lo + hi) * 0.5f;
            (at(d, m) < 0.f ? lo : hi) = m;
        }
        return lo;
    }
    // How much light its outline takes at a height `y`: none at the end of what
    // climbs along the bare edge of the screen (`high` = halfAt(0)).
    float light(float y, float high) const {
        return high <= half + 1.f ? 1.f : std::clamp((high - std::fabs(y)) / (high - half) * 1.25f, 0.f, 1.f);
    }
    // Above or below this there is nothing of it.
    float tall() const { return half + join; }
};

// `size`: round. `width`, `height`: open, with its text.
inline Shape shape(const Motion& m, float size, float width, float height) {
    Shape s;
    const float w = size + (std::max(width, size) - size) * m.open;
    const float h = size + (std::max(height, size) - size) * m.open;
    s.join = size * 0.74f;
    // Hidden: far enough for the join not to reach the screen.
    const float hidden = -(w + s.join * 0.27f);
    s.d0 = hidden + (gapOf(size) - hidden) * m.out;
    s.d1 = s.d0 + w;
    s.half = h * 0.5f;
    s.radius = std::min(s.half, std::max(size * 0.5f, 30.f));
    s.edge = s.join * 0.25f * (1.f - m.out) + 1.f;
    return s;
}

// The light of the HOME button in a notice, `t` seconds after it began and out
// from `out` on: the levels and times of the menu's patterns (HomeLed.cpp:
// NoticeIn, NoticeHold, NoticeOut), 0 to 1.
inline float homeLight(float t, float out) {
    struct Step { float at, level; };
    constexpr Step in[] = {{0.f, 0.f}, {0.075f, 7.f}, {0.175f, 15.f}, {0.275f, 10.f}, {0.40f, 12.f}};
    constexpr Step gone[] = {{0.f, 12.f}, {0.125f, 9.f}, {0.25f, 6.f}, {0.375f, 3.f}, {0.50f, 1.f}, {0.625f, 0.f}};
    const auto along = [](const Step* s, int n, float x) {
        for (int i = 1; i < n; ++i)
            if (x < s[i].at)
                return (s[i - 1].level + (s[i].level - s[i - 1].level) * (x - s[i - 1].at) / (s[i].at - s[i - 1].at)) / 15.f;
        return s[n - 1].level / 15.f;
    };
    return t < out ? along(in, 5, std::max(0.f, t)) : along(gone, 6, t - out);
}
// Its colour: the blue of the button's light, near white at the top of a flash.
struct Tint { float r, g, b; };
inline Tint lightTint(float level) {
    const float w = smooth((level - 0.72f) / 0.28f) * 0.65f;
    return {0.16f + (1.f - 0.16f) * w, 0.55f + (1.f - 0.55f) * w, 1.f};
}

} // namespace switchu::blob
