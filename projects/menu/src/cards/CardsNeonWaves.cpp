#include "cards/CardsScenes.hpp"
#include "cards/CardsSceneMesh.hpp"

// "Ondas" (3.1): a dark sea made of lines that run away from the viewer. Its
// hills travel slowly and light up pink where they are high; what is very near
// or very far is out of focus, as through a camera.

namespace cards::scene {
namespace {

constexpr int kLines = 96, kSteps = 23;
constexpr float kEye = 1.50f, kFocal = 600.f, kLevel = 330.f; // the camera: how high, how wide, where the horizon is
constexpr float kNear = 1.05f, kFar = 9.6f;

struct Drop { Vec2 p; float half; Color c; };

} // namespace

void drawWaves(nxui::Renderer& ren, const Look& l, float a) {
    if (a <= 0.f) return;
    Mesh m(ren, a);
    m.band(0.f, 230.f, {0.004f, 0.004f, 0.012f, 1.f}, {0.012f, 0.006f, 0.034f, 1.f});
    m.band(230.f, 380.f, {0.012f, 0.006f, 0.034f, 1.f}, {0.060f, 0.012f, 0.140f, 1.f});
    m.band(380.f, kH, {0.050f, 0.010f, 0.120f, 1.f}, {0.006f, 0.003f, 0.020f, 1.f});
    Dice next(53u);
    for (int i = 0; i < 46; ++i) { // a few stars, very soft
        const float x = next() * kW, y = next() * 270.f, r = 1.2f + 1.6f * next(), k = 0.5f + 0.5f * std::sin(l.time * (0.3f + next()) + next() * 6.f);
        m.dot({x, y}, r, {0.78f, 0.70f, 1.f, (0.10f + 0.34f * k) * (1.f - y / 330.f)});
    }
    shootingStars(m, l.time, 5.5f, 230.f, {0.88f, 0.76f, 1.f, 1.f});
    m.glow({640.f, 384.f}, 760.f, 104.f + 26.f * l.bass, {0.46f, 0.10f, 0.95f, 0.26f + 0.20f * l.bass});

    // How high the sea is at a place. Three swells that cross; the travel moves them all.
    const float go = l.travel * 1.5f + l.time * 0.10f, high = 0.46f + 0.15f * l.bass;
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
        const float lane = (static_cast<float>(i) - (kLines - 1) * 0.5f) * 0.097f;
        for (int k = 0; k < kSteps; ++k) {
            const float z = depth[static_cast<std::size_t>(k)], x = lane * (0.16f + 0.262f * z), y = height(x, z);
            Drop& d = way[static_cast<std::size_t>(k)];
            const float s = kFocal / z;
            d.p = {640.f + x * s, kLevel + (kEye - y) * s};
            const float up = std::clamp(0.5f + y / (high * 2.3f), 0.f, 1.f);
            const float far = std::clamp((z - 4.6f) / 5.f, 0.f, 1.f), close = std::clamp((2.1f - z) / 1.05f, 0.f, 1.f);
            Color c = up < 0.55f ? mix(deep, mid, up / 0.55f) : up < 0.86f ? mix(mid, crest, (up - 0.55f) / 0.31f) : mix(crest, tip, (up - 0.86f) / 0.14f);
            float light = (0.52f + 0.62f * up * up) * (1.f - 0.35f * far) * (1.f - 0.72f * close);
            light *= 1.f + 0.25f * l.bass * up;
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
