#pragma once
// What the animated backgrounds of the music player are drawn with: triangles
// with a colour in each corner, no pictures. Only for them (CardsSynthwave,
// CardsNeonWaves, CardsRecord) and the HOME's waves (CardsSilkWaves).
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace cards::scene {

using nxui::Color;
using nxui::Vec2;

inline constexpr float kW = 1280.f, kH = 720.f, kPi = 3.14159265f;

/// The same numbers every time, 0..1.
class Dice {
public:
    explicit Dice(unsigned seed) : m_s(seed * 2654435761u + 12345u) { (*this)(); }
    float operator()() {
        m_s = m_s * 1103515245u + 12345u;
        return static_cast<float>((m_s >> 16) & 0x7FFFu) / 32767.f;
    }
private:
    unsigned m_s;
};

inline Color mix(const Color& a, const Color& b, float t) {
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
    // A small light: a soft diamond.
    void dot(Vec2 c, float r, const Color& in) {
        const Color o = in.withAlpha(0.f);
        tri({c.x, c.y - r}, {c.x + r, c.y}, c, o, o, in);
        tri({c.x + r, c.y}, {c.x, c.y + r}, c, o, o, in);
        tri({c.x, c.y + r}, {c.x - r, c.y}, c, o, o, in);
        tri({c.x - r, c.y}, {c.x, c.y - r}, c, o, o, in);
    }
    void rect(float x0, float y0, float x1, float y1, const Color& top, const Color& bottom) {
        quad({x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, top, top, bottom, bottom);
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

/// Shooting stars: one every `every` seconds on average, each on its own way.
/// They come down from anywhere above `low`, to either side.
inline void shootingStars(Mesh& m, float t, float every, float low, const Color& tint) {
    // Three that take turns, so that now and then two fall together.
    for (int who = 0; who < 3; ++who) {
        const float cycle = every * 3.f, own = t + cycle * static_cast<float>(who) / 3.f;
        const float turn = std::floor(own / cycle);
        Dice d(static_cast<unsigned>(turn) * 7u + static_cast<unsigned>(who) * 101u + 3u);
        const float life = 0.7f + 0.6f * d(), begin = d() * (cycle - life);
        const float k = (own - turn * cycle - begin) / life;
        const float side = d() < 0.65f ? 1.f : -1.f, x0 = side > 0.f ? d() * 900.f : 380.f + d() * 900.f, y0 = 10.f + d() * low * 0.45f;
        const float slope = 0.28f + 0.30f * d(), way = 260.f + 240.f * d(), tail = 90.f + 90.f * d(), size = 1.3f + 1.0f * d();
        if (k <= 0.f || k >= 1.f) continue;
        const float len = std::sqrt(1.f + slope * slope), dx = side / len, dy = slope / len;
        const Vec2 head{x0 + dx * way * k, y0 + dy * way * k};
        const float seen = std::sin(k * kPi), back = tail * std::min(1.f, k * 2.5f);
        const Color c = tint.withAlpha(0.95f * seen);
        m.line({head.x - dx * back, head.y - dy * back}, head, 0.4f, size * 2.6f, c.withAlpha(0.f), c.withAlpha(0.22f * seen));
        m.line({head.x - dx * back, head.y - dy * back}, head, 0.3f, size, c.withAlpha(0.f), c);
        m.dot(head, size * 3.2f, c.withAlpha(0.5f * seen));
    }
}

} // namespace cards::scene
