#include "cards/CardsScenes.hpp"
#include "cards/CardsSceneMesh.hpp"

// "Ondas" (3.1): under the cosmos (3.2; it was black), a dark sea made of lines that run away from the viewer. Its
// hills travel slowly and light up pink where they are high; what is very near
// or very far is out of focus, as through a camera.

namespace cards::scene {
namespace {

constexpr int kLines = 90, kSteps = 21;
constexpr float kEye = 1.50f, kFocal = 600.f, kLevel = 330.f; // the camera: how high, how wide, where the horizon is
constexpr float kNear = 1.05f, kFar = 9.6f;

// Deep space: a band of dust and stars across it, nebulae that breathe, a
// planet lit from one side. It turns so slowly that it is only noticed later.
void sky(Mesh& m, const Look& l) {
    const float t = l.time;
    m.band(0.f, 210.f, {0.010f, 0.010f, 0.040f, 1.f}, {0.030f, 0.018f, 0.100f, 1.f});
    m.band(210.f, 380.f, {0.030f, 0.018f, 0.100f, 1.f}, {0.110f, 0.026f, 0.210f, 1.f});
    m.band(380.f, 520.f, {0.110f, 0.026f, 0.210f, 1.f}, {0.040f, 0.016f, 0.110f, 1.f});
    m.band(520.f, kH, {0.040f, 0.016f, 0.110f, 1.f}, {0.010f, 0.012f, 0.050f, 1.f});
    // The nebulae: soft lights one over another, along a line that climbs to the right.
    struct Cloud { float x, y, rx, ry; Color c; };
    static const Cloud clouds[] = {
        {120.f, 330.f, 430.f, 210.f, {0.10f, 0.34f, 0.86f, 0.30f}}, {330.f, 250.f, 330.f, 150.f, {0.52f, 0.14f, 0.80f, 0.30f}},
        {520.f, 214.f, 260.f, 120.f, {0.90f, 0.22f, 0.62f, 0.24f}}, {760.f, 158.f, 340.f, 140.f, {0.42f, 0.16f, 0.88f, 0.30f}},
        {930.f, 110.f, 240.f, 110.f, {0.98f, 0.34f, 0.56f, 0.22f}}, {1120.f, 66.f, 380.f, 170.f, {0.10f, 0.52f, 0.86f, 0.28f}},
        {1230.f, 300.f, 330.f, 170.f, {0.36f, 0.12f, 0.72f, 0.24f}}, {600.f, 196.f, 120.f, 54.f, {1.f, 0.74f, 0.70f, 0.20f}},
    };
    int n = 0;
    for (const auto& c : clouds) {
        const float own = static_cast<float>(n++) * 1.7f;
        const float up = 0.86f + 0.14f * std::sin(t * 0.17f + own) + 0.30f * l.bass + 0.16f * l.beat;
        m.glow({c.x + 26.f * std::sin(t * 0.05f + own), c.y + 14.f * std::cos(t * 0.06f + own)}, c.rx, c.ry, c.c.withAlpha(c.c.a * up));
    }
    // The stars: most of them along that same line.
    Dice next(53u);
    for (int i = 0; i < 120; ++i) {
        const float x = next() * kW, near = (next() + next() + next()) / 3.f - 0.5f;
        const float y = i % 3 == 0 ? next() * 360.f : 330.f - x * 0.24f + near * 360.f;
        const float size = 0.9f + 1.5f * next() * next(), slow = 0.3f + 1.1f * next(), own = next() * 6.28f, tone = next();
        if (y < 0.f || y > 372.f) continue;
        const float k = (0.50f + 0.34f * std::sin(t * slow + own) + 0.35f * l.treble) * (1.f - 0.5f * y / 372.f);
        const Color c = tone < 0.3f ? Color{0.70f, 0.84f, 1.f, k} : tone < 0.5f ? Color{1.f, 0.82f, 0.90f, k} : Color{1.f, 1.f, 1.f, k};
        m.dot({x, y}, size * 1.7f, c);
        if (i % 19 == 0) { // a few big ones, with their cross of light
            const float r = 8.f + 4.f * l.beat;
            m.dot({x, y}, r, c.withAlpha(k * 0.30f));
            m.line({x - r, y}, {x + r, y}, 0.6f, 0.6f, c.withAlpha(k * 0.4f), c.withAlpha(k * 0.4f));
        }
    }
    // The planet: a dark ball, its edge lit from above on the right.
    const Vec2 mid{640.f, 112.f};
    const float r = 46.f;
    m.glow(mid, r * 2.4f, r * 2.4f, {0.46f, 0.50f, 1.f, 0.20f + 0.08f * l.bass});
    constexpr int kSides = 48;
    for (int i = 0; i < kSides; ++i) {
        const float a0 = 2.f * kPi * static_cast<float>(i) / kSides, a1 = 2.f * kPi * static_cast<float>(i + 1) / kSides;
        const auto lit = [](float ang) { const float k = std::max(0.f, std::cos(ang + 0.75f)); return k * k; };
        const auto tone = [&](float ang) { return mix({0.050f, 0.030f, 0.130f, 1.f}, {0.72f, 0.66f, 1.f, 1.f}, 0.9f * lit(ang)); };
        const Vec2 p{mid.x + std::cos(a0) * r, mid.y + std::sin(a0) * r}, q{mid.x + std::cos(a1) * r, mid.y + std::sin(a1) * r};
        const Vec2 heart{mid.x - 5.f, mid.y + 5.f};
        m.tri(heart, p, q, {0.085f, 0.045f, 0.190f, 1.f}, tone(a0), tone(a1));
        const Vec2 po{mid.x + std::cos(a0) * (r + 5.f), mid.y + std::sin(a0) * (r + 5.f)}, qo{mid.x + std::cos(a1) * (r + 5.f), mid.y + std::sin(a1) * (r + 5.f)};
        m.quad(p, q, qo, po, tone(a0).withAlpha(0.15f + 0.6f * lit(a0)), tone(a1).withAlpha(0.15f + 0.6f * lit(a1)), tone(a1).withAlpha(0.f), tone(a0).withAlpha(0.f));
    }
    shootingStars(m, t, 5.5f, 230.f, {0.88f, 0.84f, 1.f, 1.f});
    m.glow({640.f, 384.f}, 760.f, 96.f + 22.f * l.bass + 14.f * l.beat, {0.52f, 0.20f, 1.f, 0.26f + 0.16f * l.bass + 0.10f * l.beat});
}

struct Drop { Vec2 p; float half; Color c; };

} // namespace

void drawWaves(nxui::Renderer& ren, const Look& l, float a) {
    if (a <= 0.f) return;
    Mesh m(ren, a);
    sky(m, l);
    // How high the sea is at a place. Three swells that cross; the travel moves them all.
    const float go = l.travel * 1.5f + l.time * 0.10f, high = 0.46f + 0.13f * l.bass + 0.06f * l.beat;
    const auto height = [&](float x, float z) {
        return high * (std::sin(x * 0.92f + 0.55f * std::sin(z * 0.62f + go * 0.7f) + go * 0.42f) * std::sin(z * 0.86f - go) +
                       0.48f * std::sin(x * 1.75f - z * 0.70f + go * 1.25f) + 0.24f * std::sin(x * 0.60f + z * 1.25f + go * 0.8f));
    };
    std::array<float, kSteps> depth;
    for (int k = 0; k < kSteps; ++k) { // closer together near the viewer
        const float t = static_cast<float>(k) / (kSteps - 1);
        depth[static_cast<std::size_t>(k)] = kNear + (kFar - kNear) * std::pow(t, 1.75f);
    }
    const Color deep{0.26f, 0.06f, 0.98f, 1.f}, mid{0.56f, 0.12f, 1.f, 1.f}, crest{1.f, 0.22f, 0.74f, 1.f}, tip{1.f, 0.66f, 0.90f, 1.f};
    std::array<Drop, kSteps> way;
    for (int i = 0; i < kLines; ++i) {
        // The lines bend a little towards the middle as they go: the far ones spread wider.
        const float lane = (static_cast<float>(i) - (kLines - 1) * 0.5f) * 0.1035f;
        for (int k = 0; k < kSteps; ++k) {
            const float z = depth[static_cast<std::size_t>(k)], x = lane * (0.16f + 0.262f * z), y = height(x, z);
            Drop& d = way[static_cast<std::size_t>(k)];
            const float s = kFocal / z;
            d.p = {640.f + x * s, kLevel + (kEye - y) * s};
            const float up = std::clamp(0.5f + y / (high * 2.3f), 0.f, 1.f);
            const float far = std::clamp((z - 4.6f) / 5.f, 0.f, 1.f), close = std::clamp((2.1f - z) / 1.05f, 0.f, 1.f);
            Color c = up < 0.55f ? mix(deep, mid, up / 0.55f) : up < 0.86f ? mix(mid, crest, (up - 0.55f) / 0.31f) : mix(crest, tip, (up - 0.86f) / 0.14f);
            float light = (0.52f + 0.62f * up * up) * (1.f - 0.35f * far) * (1.f - 0.72f * close);
            light *= 1.f + (0.20f * l.bass + 0.28f * l.beat) * up; // the crests light up with the beat
            light *= std::clamp((kFar - z) / 1.6f, 0.f, 1.f); // they are born in the haze
            d.c = c.withAlpha(std::min(1.f, light));
            d.half = 1.5f + 1.1f * std::clamp(1.8f / z, 0.f, 1.f) + 2.4f * far + 6.f * close; // out of focus: wider
        }
        for (int k = 0; k + 1 < kSteps; ++k) {
            const Drop &p = way[static_cast<std::size_t>(k)], &q = way[static_cast<std::size_t>(k + 1)];
            if ((p.p.x < -20.f && q.p.x < -20.f) || (p.p.x > kW + 20.f && q.p.x > kW + 20.f) || (p.p.y > kH + 20.f && q.p.y > kH + 20.f)) continue;
            m.line(p.p, q.p, p.half, q.half, p.c, q.c);
        }
    }
    // Darker at the foot of the screen, as in the depth of the sea.
    m.band(560.f, kH, {0.f, 0.f, 0.02f, 0.f}, {0.f, 0.f, 0.02f, 0.72f});
}

} // namespace cards::scene
