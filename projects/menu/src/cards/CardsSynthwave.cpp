#include "cards/CardsScenes.hpp"
#include "cards/CardsSceneMesh.hpp"

// "Atardecer" (3.0): the sun behind the horizon, mountains with lit edges and
// a grid that comes towards the viewer.

namespace cards::scene {
namespace {

constexpr float kHorizon = 432.f;
const Vec2 kSun{622.f, 296.f};
constexpr float kSunR = 188.f;

void sky(Mesh& m) {
    const Color top{0.030f, 0.018f, 0.085f, 1.f}, high{0.095f, 0.030f, 0.190f, 1.f}, low{0.330f, 0.055f, 0.360f, 1.f},
        edge{0.720f, 0.120f, 0.430f, 1.f};
    m.band(0.f, 170.f, top, high);
    m.band(170.f, 340.f, high, low);
    m.band(340.f, kHorizon, low, edge);
}

void stars(Mesh& m, float t) {
    // The same sky every time; a few are bigger and have a glow.
    Dice next(71u);
    for (int i = 0; i < 95; ++i) {
        const float x = next() * kW, y = next() * next() * 350.f, size = 0.7f + next() * 1.1f, phase = next() * 6.28f, speed = 0.4f + next() * 0.8f;
        const float k = (0.55f + 0.35f * std::sin(t * speed + phase)) * (1.f - y / 430.f);
        const Color c = i % 5 == 0 ? Color{0.80f, 0.85f, 1.f, k} : Color{1.f, 0.93f, 1.f, k};
        m.dot({x, y}, size * 2.f, c);
        if (i % 13 == 0) {
            m.dot({x, y}, 11.f, c.withAlpha(k * 0.22f));
            m.line({x - 8.f, y}, {x + 8.f, y}, 0.6f, 0.6f, c.withAlpha(k * 0.35f), c.withAlpha(k * 0.35f));
        }
    }
    shootingStars(m, t, 3.6f, 300.f, {1.f, 0.92f, 1.f, 1.f});
}

// A smooth, whole sun (3.1: the bars that travelled down it are gone, they took
// the eyes off the player). Only its light breathes, with the low notes.
void sun(Mesh& m, const Look& l) {
    const Color yellow{1.f, 0.90f, 0.42f, 1.f}, orange{1.f, 0.52f, 0.28f, 1.f}, pink{0.98f, 0.16f, 0.52f, 1.f}, wine{0.62f, 0.07f, 0.44f, 1.f};
    const float breathe = 0.5f + 0.5f * std::sin(l.time * 0.5f);
    m.glow(kSun, kSunR * (2.35f + 0.10f * l.bass), kSunR * (1.95f + 0.10f * l.bass), {1.f, 0.20f, 0.55f, 0.26f + 0.03f * breathe + 0.14f * l.bass + 0.10f * l.beat});
    m.glow(kSun, kSunR * 1.42f, kSunR * 1.40f, {1.f, 0.46f, 0.40f, 0.42f + 0.15f * l.bass + 0.12f * l.beat});
    const float r = kSunR * (1.f + 0.012f * l.bass + 0.012f * l.beat), top = kSun.y - r;
    const auto colour = [&](float y) {
        const float k = std::clamp((y - top) / (kHorizon - top), 0.f, 1.f);
        return k < 0.42f ? mix(yellow, orange, k / 0.42f) : k < 0.78f ? mix(orange, pink, (k - 0.42f) / 0.36f) : mix(pink, wine, (k - 0.78f) / 0.22f);
    };
    const auto half = [&](float at) { const float d = at - kSun.y; return std::sqrt(std::max(0.f, r * r - d * d)); };
    for (float y = top; y < kHorizon - 0.05f;) {
        const float e = std::min(kHorizon, y + std::clamp((y - top) * 0.35f, 0.4f, 7.f)); // finer where it curves most
        const float h0 = half(y), h1 = half(e);
        const Color c0 = colour(y), c1 = colour(e), o0 = c0.withAlpha(0.f), o1 = c1.withAlpha(0.f);
        m.quad({kSun.x - h0, y}, {kSun.x + h0, y}, {kSun.x + h1, e}, {kSun.x - h1, e}, c0, c0, c1, c1);
        for (const float s : {-1.f, 1.f})
            m.quad({kSun.x + s * h0, y}, {kSun.x + s * (h0 + 1.8f), y}, {kSun.x + s * (h1 + 1.8f), e}, {kSun.x + s * h1, e}, c0, o0, o1, c1);
        y = e;
    }
}

// Long thin clouds that cross very slowly, behind the sun: nothing goes over it.
void clouds(Mesh& m, float t) {
    Dice next(29u);
    for (int i = 0; i < 9; ++i) {
        const float y = 214.f + 22.f * static_cast<float>(i) + 8.f * next(), len = 260.f + 300.f * next(), tall = 9.f + 12.f * next();
        const float speed = 2.2f + 3.f * next(), from = next() * (kW + 2.f * len);
        const float x = std::fmod(from + t * speed, kW + 2.f * len) - len;
        const float low = static_cast<float>(i) / 8.f;
        const Color c = mix({0.62f, 0.16f, 0.60f, 0.34f}, {0.95f, 0.26f, 0.52f, 0.34f}, low), o = c.withAlpha(0.f);
        for (const float s : {-1.f, 1.f}) { // thick in the middle, nothing at both ends
            m.tri({x - len * 0.5f, y}, {x + len * 0.08f, y}, {x + len * 0.08f, y + s * tall}, o, c, o);
            m.tri({x + len * 0.5f, y}, {x + len * 0.08f, y}, {x + len * 0.08f, y + s * tall}, o, c, o);
        }
    }
}

struct Peak { float x, y; };

// A range of mountains: each peak has a lit side, a dark one and bright edges.
void range(Mesh& m, const Peak* p, int n, const Color& lit, const Color& dark, const Color& edge) {
    for (int i = 0; i + 1 < n; ++i) {
        const Vec2 a{p[i].x, p[i].y}, b{p[i + 1].x, p[i + 1].y};
        const bool rising = b.y < a.y;
        const Color& c = rising ? dark : lit;
        const Color foot = mix(c, {0.32f, 0.05f, 0.34f, 1.f}, 0.35f);
        m.quad(a, b, {b.x, kHorizon}, {a.x, kHorizon}, c, c, foot, foot);
        if (!rising && b.y > a.y + 24.f) { // a crease down the lit side
            const Vec2 low{a.x + (b.x - a.x) * 0.22f, std::min(kHorizon, a.y + (kHorizon - a.y) * 0.92f)};
            m.tri(a, {a.x + (b.x - a.x) * 0.5f, a.y + (b.y - a.y) * 0.5f}, low, mix(c, edge, 0.30f), c, c);
            m.line(a, low, 1.2f, 1.2f, edge.withAlpha(edge.a * 0.55f), edge.withAlpha(0.f));
        }
        m.line(a, b, 7.f, 7.f, edge.withAlpha(edge.a * 0.16f), edge.withAlpha(edge.a * 0.16f));
        m.line(a, b, 1.6f, 1.6f, edge, edge);
    }
}

void mountains(Mesh& m) {
    static constexpr Peak farL[] = {{-20, 352}, {46, 300}, {104, 356}, {168, 318}, {236, 380}, {300, 346}, {372, 402}, {420, 388}, {476, 432}};
    static constexpr Peak farR[] = {{800, 432}, {862, 386}, {914, 404}, {990, 336}, {1052, 384}, {1122, 306}, {1180, 352}, {1238, 292}, {1300, 344}};
    static constexpr Peak nearL[] = {{-20, 388}, {34, 366}, {92, 412}, {150, 378}, {222, 424}, {276, 404}, {340, 432}};
    static constexpr Peak nearR[] = {{936, 432}, {1004, 400}, {1058, 422}, {1130, 374}, {1192, 414}, {1250, 368}, {1300, 396}};
    const Color lit{0.150f, 0.085f, 0.330f, 1.f}, dark{0.075f, 0.040f, 0.190f, 1.f}, violet{0.66f, 0.32f, 0.98f, 0.75f};
    range(m, farL, 9, lit, dark, violet);
    range(m, farR, 9, lit, dark, violet);
    const Color lit2{0.050f, 0.150f, 0.270f, 1.f}, dark2{0.030f, 0.060f, 0.150f, 1.f}, cyan{0.20f, 0.90f, 0.98f, 0.85f};
    range(m, nearL, 7, lit2, dark2, cyan);
    range(m, nearR, 7, lit2, dark2, cyan);
}

void ground(Mesh& m, const Look& l) {
    m.band(kHorizon, 520.f, {0.250f, 0.040f, 0.300f, 1.f}, {0.080f, 0.020f, 0.165f, 1.f});
    m.band(520.f, kH, {0.080f, 0.020f, 0.165f, 1.f}, {0.022f, 0.008f, 0.060f, 1.f});
    // The sun on the ground.
    const Color shine{1.f, 0.20f, 0.60f, 0.46f + 0.18f * l.bass}, none = shine.withAlpha(0.f);
    for (const float s : {-1.f, 1.f})
        m.quad({kSun.x, kHorizon}, {kSun.x + s * 190.f, kHorizon}, {kSun.x + s * 330.f, kH}, {kSun.x, kH}, shine, none, none,
               shine.withAlpha(shine.a * 0.25f));
    for (int i = 0; i < 9; ++i) { // and its glints, that come and go
        const float k = (static_cast<float>(i) + 0.5f) / 9.f, y = kHorizon + 8.f + 210.f * k * k;
        const float on = 0.5f + 0.5f * std::sin(l.time * (0.7f + 0.13f * static_cast<float>(i % 4)) + static_cast<float>(i) * 1.9f);
        const float w = (70.f + 120.f * k) * (0.55f + 0.45f * on);
        const Color c{1.f, 0.66f, 0.70f, (0.42f - 0.30f * k) * on};
        for (const float s : {-1.f, 1.f})
            m.line({kSun.x, y}, {kSun.x + s * w, y}, 1.2f + 2.4f * k, 0.4f, c, c.withAlpha(0.f));
    }
    const Color violet{0.60f, 0.36f, 1.f, 1.f}, pink{1.f, 0.36f, 0.82f, 1.f};
    constexpr float depth = kH - kHorizon;
    // Lines that run away from the viewer.
    for (int i = -26; i <= 26; ++i) {
        const float far = static_cast<float>(i) * 11.f, near = static_cast<float>(i) * 112.f;
        const float c = std::clamp(1.f - std::abs(static_cast<float>(i)) / 9.f, 0.f, 1.f);
        const Color k = mix(violet, pink, c);
        const Vec2 p{kSun.x + far, kHorizon}, q{kSun.x + near, kH};
        m.line(p, q, 1.f, 8.f, k.withAlpha(0.02f), k.withAlpha(0.17f));
        m.line(p, q, 0.9f, 2.0f, k.withAlpha(0.16f), k.withAlpha(0.90f));
    }
    // Lines across, coming closer.
    const float go = l.travel - std::floor(l.travel);
    for (int i = 0; i < 22; ++i) {
        const float z = 1.f + (static_cast<float>(i) - go) * 0.34f;
        if (z < 0.62f) continue;
        const float y = kHorizon + depth / (z * z) * 0.98f;
        if (y > kH + 10.f) continue;
        const float near = (y - kHorizon) / depth;
        const float al = std::clamp(0.10f + near * 1.5f + 0.12f * l.beat, 0.f, 0.96f) * std::clamp((22.f - (static_cast<float>(i) - go)) / 4.f, 0.f, 1.f);
        const Color side = violet.withAlpha(al), mid = pink.withAlpha(al);
        for (const float s : {-1.f, 1.f}) {
            const Vec2 a{kSun.x, y}, b{s < 0.f ? 0.f : kW, y};
            m.line(a, b, 2.f + 7.f * near, 2.f + 7.f * near, mid.withAlpha(al * 0.18f), side.withAlpha(al * 0.18f));
            m.line(a, b, 0.8f + 1.3f * near, 0.8f + 1.3f * near, mid, side);
        }
    }
    // The horizon, alight.
    const Color hot{1.f, 0.55f, 0.90f, 0.85f}, cool{0.55f, 0.45f, 1.f, 0.55f};
    for (const float s : {-1.f, 1.f}) {
        m.line({kSun.x, kHorizon}, {s < 0.f ? 0.f : kW, kHorizon}, 12.f + 8.f * l.bass + 8.f * l.beat, 6.f, hot.withAlpha(0.40f), cool.withAlpha(0.12f));
        m.line({kSun.x, kHorizon}, {s < 0.f ? 0.f : kW, kHorizon}, 2.2f, 1.4f, hot, cool);
    }
    m.glow({kSun.x, kHorizon}, 210.f + 60.f * l.bass, 26.f + 10.f * l.bass, {1.f, 0.70f, 0.95f, 0.42f + 0.20f * l.bass + 0.16f * l.beat});
}

} // namespace

void drawSunset(nxui::Renderer& ren, const Look& look, float a) {
    if (a <= 0.f) return;
    Mesh m(ren, a);
    sky(m);
    stars(m, look.time);
    clouds(m, look.time);
    sun(m, look);
    mountains(m);
    ground(m, look);
}

} // namespace cards::scene
