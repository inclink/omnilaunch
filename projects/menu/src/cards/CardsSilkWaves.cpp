#include "cards/CardsSilkWaves.hpp"
#include "cards/CardsSceneMesh.hpp"

// "Olas" (3.2), a background for the HOME: two sheets of light silk that wave
// across a deep blue, slowly, with specks that drift over them. Drawn with
// triangles as the scenes of the Music app: no picture, nothing to load.

namespace cards::scene {
namespace {

constexpr int kAlong = 46, kAcross = 7;

struct Sheet {
    float y, sway, wide;   // where it goes, how much it waves, how wide it is
    float pace, seed;      // its own time
    Color ink;
};

// A place on the sheet: `u` along the screen, `v` from one border to the other.
Vec2 place(const Sheet& s, float t, float u, float v) {
    const float x = u * 6.2f, w = t * s.pace + s.seed;
    const float mid = s.y + s.sway * (0.62f * std::sin(x * 0.72f - w) + 0.30f * std::sin(x * 1.45f + w * 0.63f + 1.1f) +
                                      0.14f * std::sin(x * 2.60f - w * 1.31f + 2.3f));
    // It turns on itself: where the two borders cross, it is seen from the side.
    const float open = 0.30f + 0.70f * std::sin(x * 0.55f + w * 0.47f + s.seed) * std::cos(x * 0.21f - w * 0.23f);
    const float fold = 0.22f * std::sin(x * 1.9f + v * 2.6f - w * 0.9f);
    return {-20.f + u * (kW + 40.f), mid + (v - 0.5f + fold * (v - 0.5f)) * s.wide * open};
}

void silk(Mesh& m, const Sheet& s, float t) {
    std::array<std::array<Vec2, kAcross + 1>, 2> p;
    std::array<std::array<Color, kAcross + 1>, 2> c;
    for (int i = 0; i <= kAlong; ++i) {
        const auto now = static_cast<std::size_t>(i & 1), was = now ^ 1u;
        const float u = static_cast<float>(i) / kAlong;
        const float ends = 0.55f + 0.45f * std::sin(u * kPi); // a little fainter at both sides of the screen
        for (int j = 0; j <= kAcross; ++j) {
            const auto k = static_cast<std::size_t>(j);
            const float v = static_cast<float>(j) / kAcross;
            p[now][k] = place(s, t, u, v);
            // The light comes from above: brighter where it climbs, and where it is on its side.
            const Vec2 q = place(s, t, u + 0.012f, v);
            const float slope = (p[now][k].y - q.y) / 16.f;
            const float thin = 1.f - std::min(1.f, std::abs(place(s, t, u, 1.f).y - place(s, t, u, 0.f).y) / (s.wide * 0.85f));
            const float light = std::clamp(0.34f + 0.55f * slope + 0.52f * thin * thin, 0.05f, 1.f);
            const float border = std::sin(v * kPi); // soft borders; the line on them is drawn apart
            c[now][k] = s.ink.withAlpha(s.ink.a * light * ends * (0.25f + 0.75f * border));
        }
        if (i == 0) continue;
        for (std::size_t k = 0; k < kAcross; ++k)
            m.quad(p[was][k], p[now][k], p[now][k + 1], p[was][k + 1], c[was][k], c[now][k], c[now][k + 1], c[was][k + 1]);
        for (const std::size_t k : {std::size_t{0}, std::size_t{kAcross}}) {
            const Color line = mix(s.ink, {1.f, 1.f, 1.f, 1.f}, 0.55f).withAlpha(std::min(0.62f, s.ink.a * 1.9f) * ends);
            m.line(p[was][k], p[now][k], 1.7f, 1.7f, line, line);
        }
    }
}

} // namespace

void drawSilkWaves(nxui::Renderer& ren, float t, float a) {
    if (a <= 0.f) return;
    Mesh m(ren, a);
    m.band(0.f, 400.f, {0.010f, 0.050f, 0.150f, 1.f}, {0.030f, 0.170f, 0.380f, 1.f});
    m.band(400.f, kH, {0.030f, 0.170f, 0.380f, 1.f}, {0.008f, 0.040f, 0.125f, 1.f});
    m.glow({900.f + 90.f * std::sin(t * 0.05f), 330.f + 30.f * std::cos(t * 0.04f)}, 820.f, 360.f, {0.16f, 0.52f, 0.92f, 0.26f});
    m.glow({220.f + 60.f * std::cos(t * 0.045f), 470.f}, 560.f, 300.f, {0.22f, 0.30f, 0.88f, 0.18f});
    silk(m, {430.f, 120.f, 250.f, 0.20f, 4.1f, {0.36f, 0.66f, 1.f, 0.30f}}, t);
    silk(m, {400.f, 96.f, 190.f, 0.27f, 0.6f, {0.74f, 0.90f, 1.f, 0.38f}}, t);
    // Specks of light that go with them.
    Dice next(17u);
    for (int i = 0; i < 46; ++i) {
        const float pace = 5.f + 13.f * next(), from = next() * (kW + 60.f), size = 1.4f + 2.0f * next() * next(), own = next() * 6.28f;
        const float x = std::fmod(from + t * pace, kW + 60.f) - 30.f;
        const float y = 400.f + (next() - 0.5f) * 330.f + 34.f * std::sin(x * 0.006f - t * 0.22f + own);
        const float on = 0.5f + 0.5f * std::sin(t * (0.5f + 0.9f * next()) + own);
        m.dot({x, y}, size * 1.8f, {0.86f, 0.95f, 1.f, 0.10f + 0.55f * on * on});
    }
}

} // namespace cards::scene
