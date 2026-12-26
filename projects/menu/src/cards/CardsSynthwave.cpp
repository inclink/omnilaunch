#include "cards/CardsSynthwave.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace cards::synthwave {
namespace {

using nxui::Color;
using nxui::Vec2;

constexpr float kW = 1280.f, kH = 720.f;
constexpr float kHorizon = 432.f;
const Vec2 kSun{622.f, 296.f};
constexpr float kSunR = 188.f;
constexpr float kPi = 3.14159265f;

Color mix(const Color& a, const Color& b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

// Triangles are gathered and handed over in groups: one draw call for all.
class Mesh {
public:
    Mesh(nxui::Renderer& ren, float a) : m_ren(ren), m_a(a) {}
    ~Mesh() { flush(); }
    void tri(Vec2 p, Vec2 q, Vec2 r, const Color& a, const Color& b, const Color& c) {
        if (m_n + 3 > kMax) flush();
        add(p, a); add(q, b); add(r, c);
    }
    // Corners in order around the shape.
    void quad(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, const Color& c0, const Color& c1, const Color& c2, const Color& c3) {
        tri(p0, p1, p2, c0, c1, c2);
        tri(p0, p2, p3, c0, c2, c3);
    }
    void band(float y0, float y1, const Color& top, const Color& bottom) {
        quad({0.f, y0}, {kW, y0}, {kW, y1}, {0.f, y1}, top, top, bottom, bottom);
    }
    // A line that fades out to both sides: smooth without anti-aliasing, and
    // a glow when it is wide.
    void line(Vec2 p, Vec2 q, float halfP, float halfQ, const Color& cp, const Color& cq) {
        const float dx = q.x - p.x, dy = q.y - p.y, len = std::sqrt(dx * dx + dy * dy);
        if (len < 0.01f) return;
        const float nx = -dy / len, ny = dx / len;
        const Color op = cp.withAlpha(0.f), oq = cq.withAlpha(0.f);
        for (const float s : {-1.f, 1.f})
            quad(p, q, {q.x + nx * halfQ * s, q.y + ny * halfQ * s}, {p.x + nx * halfP * s, p.y + ny * halfP * s}, cp, cq, oq, op);
    }
    // A round light, strongest in the middle.
    void glow(Vec2 c, float rx, float ry, const Color& in) {
        constexpr int n = 40;
        const Color out = in.withAlpha(0.f);
        for (int i = 0; i < n; ++i) {
            const float a0 = 2.f * kPi * i / n, a1 = 2.f * kPi * (i + 1) / n;
            tri(c, {c.x + std::cos(a0) * rx, c.y + std::sin(a0) * ry}, {c.x + std::cos(a1) * rx, c.y + std::sin(a1) * ry}, in, out, out);
        }
    }

private:
    static constexpr int kMax = 1536;
    void add(Vec2 p, const Color& c) {
        m_p[static_cast<std::size_t>(m_n)] = p;
        m_c[static_cast<std::size_t>(m_n)] = c.withAlpha(c.a * m_a);
        ++m_n;
    }
    void flush() {
        if (m_n > 0) m_ren.drawMesh(m_p.data(), m_c.data(), m_n);
        m_n = 0;
    }
    nxui::Renderer& m_ren;
    float m_a;
    int m_n = 0;
    std::array<Vec2, kMax> m_p;
    std::array<Color, kMax> m_c;
};

void sky(Mesh& m) {
    const Color top{0.030f, 0.018f, 0.085f, 1.f}, high{0.095f, 0.030f, 0.190f, 1.f}, low{0.330f, 0.055f, 0.360f, 1.f},
        edge{0.720f, 0.120f, 0.430f, 1.f};
    m.band(0.f, 170.f, top, high);
    m.band(170.f, 340.f, high, low);
    m.band(340.f, kHorizon, low, edge);
}

void stars(Mesh& m, float t) {
    // The same sky every time: places from a fixed sequence.
    unsigned seed = 71u;
    const auto next = [&seed]() { seed = seed * 1103515245u + 12345u; return static_cast<float>((seed >> 16) & 0x7FFFu) / 32767.f; };
    for (int i = 0; i < 70; ++i) {
        const float x = next() * kW, y = next() * next() * 330.f, size = 0.7f + next() * 1.1f, phase = next() * 6.28f, speed = 0.5f + next();
        const float k = (0.45f + 0.45f * std::sin(t * speed + phase)) * (1.f - y / 420.f);
        const Color c{1.f, 0.93f, 1.f, k}, o = c.withAlpha(0.f);
        const float r = size * 2.f;
        m.tri({x, y - r}, {x + r, y}, {x, y}, o, o, c);
        m.tri({x + r, y}, {x, y + r}, {x, y}, o, o, c);
        m.tri({x, y + r}, {x - r, y}, {x, y}, o, o, c);
        m.tri({x - r, y}, {x, y - r}, {x, y}, o, o, c);
    }
    // Now and then one falls.
    const float cycle = std::fmod(t, 14.f) / 0.9f;
    if (cycle < 1.f) {
        const int n = static_cast<int>(t / 14.f);
        const float x0 = 180.f + static_cast<float>((n * 397) % 820), y0 = 40.f + static_cast<float>((n * 211) % 90);
        const float x = x0 + 190.f * cycle, y = y0 + 74.f * cycle;
        const Color c{1.f, 0.9f, 1.f, 0.8f * std::sin(cycle * kPi)};
        m.line({x - 70.f, y - 27.f}, {x, y}, 0.6f, 1.8f, c.withAlpha(0.f), c);
    }
}

void sun(Mesh& m, const Look& l) {
    const Color yellow{1.f, 0.86f, 0.30f, 1.f}, orange{1.f, 0.48f, 0.26f, 1.f}, pink{0.98f, 0.13f, 0.53f, 1.f};
    m.glow(kSun, kSunR * (1.85f + 0.10f * l.bass), kSunR * (1.75f + 0.10f * l.bass), {1.f, 0.22f, 0.55f, 0.34f + 0.20f * l.bass});
    const float r = kSunR * (1.f + 0.018f * l.bass), top = kSun.y - r;
    const auto colour = [&](float y) {
        const float k = (y - top) / (kHorizon - top);
        return k < 0.5f ? mix(yellow, orange, k * 2.f) : mix(orange, pink, k * 2.f - 1.f);
    };
    // A slice between two heights, its ends softened by a pixel and a half.
    const auto slice = [&](float y0, float y1) {
        y1 = std::min(y1, kHorizon);
        for (float y = y0; y < y1 - 0.05f;) {
            const float e = std::min(y1, y + std::clamp((y - top) * 0.35f, 0.4f, 6.f)); // finer where it curves most
            const auto half = [&](float at) { const float d = at - kSun.y; return std::sqrt(std::max(0.f, r * r - d * d)); };
            const float h0 = half(y), h1 = half(e);
            const Color c0 = colour(y), c1 = colour(e), o0 = c0.withAlpha(0.f), o1 = c1.withAlpha(0.f);
            m.quad({kSun.x - h0, y}, {kSun.x + h0, y}, {kSun.x + h1, e}, {kSun.x - h1, e}, c0, c0, c1, c1);
            for (const float s : {-1.f, 1.f})
                m.quad({kSun.x + s * h0, y}, {kSun.x + s * (h0 + 1.6f), y}, {kSun.x + s * (h1 + 1.6f), e}, {kSun.x + s * h1, e}, c0, o0, o1, c1);
            y = e;
        }
    };
    // Whole at the top; below, gaps that travel down and widen on their way.
    constexpr int kGaps = 8;
    const float first = kSun.y - 28.f, span = kHorizon - first;
    float from = top;
    for (int i = 0; i < kGaps; ++i) {
        const float k = (static_cast<float>(i) + std::fmod(l.time * 0.10f, 1.f)) / kGaps;
        const float at = first + span * k, thick = 1.f + 13.f * k;
        const float open = thick * std::clamp(k * 5.f, 0.f, 1.f);
        if (at > from) slice(from, at);
        from = std::max(from, at + open);
    }
    if (from < kHorizon) slice(from, kHorizon);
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
        const float al = std::clamp(0.10f + near * 1.5f, 0.f, 0.90f) * std::clamp((22.f - (static_cast<float>(i) - go)) / 4.f, 0.f, 1.f);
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
        m.line({kSun.x, kHorizon}, {s < 0.f ? 0.f : kW, kHorizon}, 12.f + 8.f * l.bass, 6.f, hot.withAlpha(0.40f), cool.withAlpha(0.12f));
        m.line({kSun.x, kHorizon}, {s < 0.f ? 0.f : kW, kHorizon}, 2.2f, 1.4f, hot, cool);
    }
    m.glow({kSun.x, kHorizon}, 210.f + 60.f * l.bass, 26.f + 10.f * l.bass, {1.f, 0.70f, 0.95f, 0.42f + 0.25f * l.bass});
}

} // namespace

void draw(nxui::Renderer& ren, const Look& look, float a) {
    if (a <= 0.f) return;
    Mesh m(ren, a);
    sky(m);
    stars(m, look.time);
    sun(m, look);
    mountains(m);
    ground(m, look);
}

} // namespace cards::synthwave
