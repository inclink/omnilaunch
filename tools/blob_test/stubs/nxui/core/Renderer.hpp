#pragma once
// drawQuad3D and drawMesh by software, 1280x720 (premultiplied floats).
#include <nxui/core/Types.hpp>
#include <nxui/core/Texture.hpp>
#include <algorithm>
#include <cmath>
#include <vector>
namespace nxui {
struct Renderer {
    static constexpr float kFocal = 900.f, kNearZ = 0.05f;
    std::vector<float> px = std::vector<float>(1280 * 720 * 3, 0.f);
    struct V { float x, y, z, u, v; Color c; };
    void put(int x, int y, float r, float g, float b, float a) { float* p = &px[(y * 1280 + x) * 3]; p[0] = r + p[0] * (1 - a); p[1] = g + p[1] * (1 - a); p[2] = b + p[2] * (1 - a); }
    void tri(const V& a, const V& b, const V& c, const Texture* t) {
        const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::fabs(area) < 1e-6f) return;
        const int x0 = std::max(0, (int)std::floor(std::min({a.x, b.x, c.x}))), x1 = std::min(1279, (int)std::ceil(std::max({a.x, b.x, c.x})));
        const int y0 = std::max(0, (int)std::floor(std::min({a.y, b.y, c.y}))), y1 = std::min(719, (int)std::ceil(std::max({a.y, b.y, c.y})));
        for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
            const float X = x + .5f, Y = y + .5f;
            float wa = ((b.x - X) * (c.y - Y) - (b.y - Y) * (c.x - X)) / area, wb = ((c.x - X) * (a.y - Y) - (c.y - Y) * (a.x - X)) / area, wc = 1 - wa - wb;
            if (wa < 0 || wb < 0 || wc < 0) continue;
            float al = a.c.a * wa + b.c.a * wb + c.c.a * wc, r = a.c.r * wa + b.c.r * wb + c.c.r * wc, g = a.c.g * wa + b.c.g * wb + c.c.g * wc, bl = a.c.b * wa + b.c.b * wb + c.c.b * wc;
            r *= al; g *= al; bl *= al;
            if (t) {
                const float iz = wa / a.z + wb / b.z + wc / c.z, u = (a.u * wa / a.z + b.u * wb / b.z + c.u * wc / c.z) / iz, v = (a.v * wa / a.z + b.v * wb / b.z + c.v * wc / c.z) / iz;
                const int W = t->width(), H = t->height(), st = cairo_image_surface_get_stride(t->s); const unsigned char* d = cairo_image_surface_get_data(t->s);
                const float fx = std::clamp(u * W - .5f, 0.f, W - 1.001f), fy = std::clamp(v * H - .5f, 0.f, H - 1.001f); const int ix = (int)fx, iy = (int)fy; float s[4] = {};
                for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) { const float k = (i ? fx - ix : 1 - fx + ix) * (j ? fy - iy : 1 - fy + iy); for (int n = 0; n < 4; ++n) s[n] += k * d[(iy + j) * st + (ix + i) * 4 + n] / 255.f; }
                r *= s[2]; g *= s[1]; bl *= s[0]; al *= s[3];
            }
            put(x, y, r, g, bl, al);
        }
    }
    void drawQuad3D(const Texture* t, const Vec3 q[4], const Color& c, float top = 1, float low = 1, bool = false, int = 1, const float* uv = nullptr) {
        const float w[4] = {0, 0, 1, 1}, *o = uv ? uv : w; V v[4]; const float us[4] = {o[0], o[2], o[2], o[0]}, vs[4] = {o[1], o[1], o[3], o[3]};
        for (int i = 0; i < 4; ++i) v[i] = {640 + q[i].x * kFocal / q[i].z, 360 - q[i].y * kFocal / q[i].z, q[i].z, us[i], vs[i], c.withAlpha(i < 2 ? top : low)};
        tri(v[0], v[1], v[2], t); tri(v[0], v[2], v[3], t);
    }
    void drawMesh(const Vec2* p, const Color* c, int n) { for (int i = 0; i + 2 < n; i += 3) tri({p[i].x, p[i].y, 1, 0, 0, c[i]}, {p[i + 1].x, p[i + 1].y, 1, 0, 0, c[i + 1]}, {p[i + 2].x, p[i + 2].y, 1, 0, 0, c[i + 2]}, nullptr); }
};
}
