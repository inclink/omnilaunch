#include "cards/CardsScenes.hpp"
#include "cards/CardsSceneMesh.hpp"

// "Disco de luz" (3.2, where the city was): a record that turns between the
// cover and the song's name, with the song's own spectrum around it. A ring of
// light leaves it on each beat; behind, slow colours; below, the same sound as
// a low swell.

namespace cards::scene {
namespace {

const Vec2 kMid{621.f, 326.f};
constexpr float kRad = 118.f; // the record

// The colour at a turn (0..1) around the record: cyan, violet, pink and back.
Color around(float k) {
    const Color cyan{0.24f, 0.86f, 1.f, 1.f}, violet{0.52f, 0.36f, 1.f, 1.f}, pink{1.f, 0.38f, 0.72f, 1.f};
    k = (k - std::floor(k)) * 3.f;
    return k < 1.f ? mix(cyan, violet, k) : k < 2.f ? mix(violet, pink, k - 1.f) : mix(pink, cyan, k - 2.f);
}

Vec2 at(float r, float ang) { return {kMid.x + std::sin(ang) * r, kMid.y - std::cos(ang) * r}; }

// A ring from r0 to r1; `ink(k)` its colour at a turn, at both edges.
template <typename In, typename Out>
void ring(Mesh& m, float r0, float r1, int n, const In& in, const Out& out) {
    for (int i = 0; i < n; ++i) {
        const float k0 = static_cast<float>(i) / static_cast<float>(n), k1 = static_cast<float>(i + 1) / static_cast<float>(n);
        const float a0 = k0 * 2.f * kPi, a1 = k1 * 2.f * kPi;
        m.quad(at(r0, a0), at(r1, a0), at(r1, a1), at(r0, a1), in(k0), out(k0), out(k1), in(k1));
    }
}

// How loud it is at a place of the spectrum, 0 (low) to 1 (high), between bands.
float loud(const Look& l, float k) {
    if (!l.bands) return 0.f;
    const float p = std::clamp(k, 0.f, 1.f) * static_cast<float>(kBands - 1);
    const int i = std::min(kBands - 2, static_cast<int>(p));
    const float t = p - static_cast<float>(i);
    return std::clamp(l.bands[i] + (l.bands[i + 1] - l.bands[i]) * t, 0.f, 1.f);
}

// The same, with its neighbours: round hills instead of peaks.
float hill(const Look& l, float k) {
    static constexpr float w[] = {0.06f, 0.12f, 0.20f, 0.24f, 0.20f, 0.12f, 0.06f};
    float sum = 0.f;
    for (int i = 0; i < 7; ++i) sum += w[i] * loud(l, std::abs(k + (static_cast<float>(i) - 3.f) * 0.036f));
    return sum;
}

// The sound along the foot of the screen: low notes in the middle.
void swell(Mesh& m, const Look& l, float tall, float lag, const Color& ink) {
    constexpr int n = 64;
    Vec2 before{};
    for (int i = 0; i <= n; ++i) {
        const float x = kW * static_cast<float>(i) / n, off = std::abs(x / kW - 0.5f) * 2.f;
        const float own = 0.5f + 0.5f * std::sin(x * 0.0062f + l.time * (0.32f + lag)) * std::sin(x * 0.0021f - l.time * 0.21f + lag * 9.f);
        const float h = (0.24f + 0.26f * own + 0.85f * hill(l, off * 0.72f + lag * 0.2f) * (1.f - 0.45f * off)) * tall;
        const Vec2 p{x, kH - h};
        if (i > 0) {
            const Color foot = ink.withAlpha(0.f);
            m.quad(before, p, {p.x, kH}, {before.x, kH}, ink, ink, foot, foot);
            m.line(before, p, 1.5f, 1.5f, ink.withAlpha(std::min(1.f, ink.a * 1.9f)), ink.withAlpha(std::min(1.f, ink.a * 1.9f)));
        }
        before = p;
    }
}

} // namespace

void drawRecord(nxui::Renderer& ren, const Look& l, float a) {
    if (a <= 0.f) return;
    Mesh m(ren, a);
    m.band(0.f, 330.f, {0.016f, 0.014f, 0.050f, 1.f}, {0.050f, 0.024f, 0.120f, 1.f});
    m.band(330.f, kH, {0.050f, 0.024f, 0.120f, 1.f}, {0.012f, 0.036f, 0.080f, 1.f});
    // Slow colours behind everything.
    const float t = l.time;
    m.glow({200.f + 70.f * std::sin(t * 0.11f), 600.f + 40.f * std::cos(t * 0.09f)}, 620.f, 380.f, {0.10f, 0.42f, 0.88f, 0.20f + 0.05f * l.bass});
    m.glow({1100.f + 60.f * std::cos(t * 0.10f), 130.f + 40.f * std::sin(t * 0.13f)}, 600.f, 360.f, {0.80f, 0.18f, 0.62f, 0.18f + 0.05f * l.bass});
    m.glow(kMid, 430.f + 24.f * l.beat, 350.f + 20.f * l.beat, {0.40f, 0.26f, 1.f, 0.26f + 0.12f * l.bass + 0.08f * l.beat});
    // Motes that drift away from it; the high notes light them.
    Dice next(91u);
    for (int i = 0; i < 54; ++i) {
        const float ang = next() * 2.f * kPi + t * 0.02f * (next() - 0.5f), pace = 0.018f + 0.030f * next(), size = 1.6f + 2.2f * next();
        const float k = std::fmod(next() + (l.travel * 0.7f + t * 0.3f) * pace * 2.2f, 1.f), r = 190.f + 620.f * k;
        const Vec2 p{kMid.x + std::sin(ang) * r, kMid.y - std::cos(ang) * r * 0.72f};
        m.dot(p, size, around(next()).withAlpha(std::sin(k * kPi) * (0.22f + 0.60f * l.treble + 0.12f * l.beat)));
    }
    swell(m, l, 150.f, 0.12f, {0.30f, 0.30f, 1.f, 0.16f});
    swell(m, l, 112.f, 0.f, {0.20f, 0.72f, 1.f, 0.20f});

    // On each beat a ring leaves the record: as the beat goes, it is further and fainter.
    if (l.beat > 0.02f) {
        const float r = kRad + 26.f + 96.f * (1.f - l.beat), k = l.beat * l.beat * 0.30f;
        ring(m, r - 9.f, r, 72, [](float u) { return around(u).withAlpha(0.f); }, [k](float u) { return around(u).withAlpha(k); });
        ring(m, r, r + 5.f, 72, [k](float u) { return around(u).withAlpha(k); }, [](float u) { return around(u).withAlpha(0.f); });
    }
    // The spectrum, the same to both sides: the low notes above, the high ones below.
    constexpr int kBars = 48;
    const float hue = t * 0.02f;
    for (int i = 0; i < kBars; ++i) {
        const float k = (static_cast<float>(i) + 0.5f) / kBars, v = loud(l, k * 0.92f), ang = k * kPi;
        const float r0 = kRad + 15.f, r1 = r0 + 3.f + 56.f * v * (0.92f + 0.08f * l.beat);
        const Color c = around(k * 0.62f + hue).withAlpha(0.62f + 0.38f * v);
        for (const float s : {-1.f, 1.f}) {
            m.line(at(r0, ang * s), at(r1, ang * s), 5.5f, 5.5f, c.withAlpha(0.14f), c.withAlpha(0.20f * v));
            m.line(at(r0, ang * s), at(r1, ang * s), 2.5f, 2.5f, c, mix(c, {1.f, 1.f, 1.f, c.a}, 0.35f * v));
        }
    }
    // The record: dark, with the light turning on its grooves.
    const float spin = l.travel * 1.1f + t * 0.10f;
    const auto sheen = [spin](float u, float turn) { return std::pow(std::abs(std::cos(u * 2.f * kPi - turn - 0.25f * std::sin(spin))), 14.f); };
    const auto face = [&](float u) {
        const float s = 0.30f * sheen(u, 0.75f) + 0.15f * sheen(u, 2.35f);
        return mix({0.022f, 0.022f, 0.042f, 1.f}, around(u + hue), s);
    };
    ring(m, 0.f, kRad, 96, face, face);
    ring(m, kRad, kRad + 1.6f, 96, face, [&](float u) { return face(u).withAlpha(0.f); });
    for (int g = 0; g < 9; ++g) {
        const float r = 51.f + 7.1f * static_cast<float>(g);
        const float lit = 0.05f + 0.16f * loud(l, static_cast<float>(g) / 11.f);
        const auto ink = [&](float u) { return Color{1.f, 1.f, 1.f, lit + 0.16f * sheen(u, 0.75f)}; };
        ring(m, r - 0.9f, r, 60, [&](float u) { return ink(u).withAlpha(0.f); }, ink);
        ring(m, r, r + 0.9f, 60, ink, [&](float u) { return ink(u).withAlpha(0.f); });
    }
    // Its edge, alight.
    const float edge = 0.55f + 0.30f * l.bass + 0.15f * l.beat;
    ring(m, kRad - 1.5f, kRad + 1.5f, 96, [&](float u) { return around(u + hue).withAlpha(edge); }, [&](float u) { return around(u + hue).withAlpha(edge); });
    ring(m, kRad + 1.5f, kRad + 11.f + 5.f * l.beat, 96, [&](float u) { return around(u + hue).withAlpha(edge * 0.42f); },
         [&](float u) { return around(u + hue).withAlpha(0.f); });
    // The label, that turns.
    const float lr = 41.f + 1.2f * l.beat, turn = spin / (2.f * kPi);
    const auto label = [&](float u) { return around(u - turn); };
    ring(m, 0.f, lr, 60, [&](float u) { return mix(label(u), {1.f, 1.f, 1.f, 1.f}, 0.35f); }, label);
    ring(m, lr, lr + 1.4f, 60, label, [&](float u) { return label(u).withAlpha(0.f); });
    ring(m, 24.f, 25.6f, 48, [](float) { return Color{1.f, 1.f, 1.f, 0.42f}; }, [](float) { return Color{1.f, 1.f, 1.f, 0.42f}; });
    ring(m, 0.f, 6.f, 24, [](float) { return Color{0.02f, 0.02f, 0.04f, 1.f}; }, [](float) { return Color{0.02f, 0.02f, 0.04f, 1.f}; });
}

} // namespace cards::scene
