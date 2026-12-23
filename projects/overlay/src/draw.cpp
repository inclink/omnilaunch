// Prisma overlay (Ronda 80): the software renderer. See draw.hpp.
#include "draw.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "third_party/stb_truetype.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include <stb/stb_image.h>
#pragma GCC diagnostic pop

namespace ovl {

namespace {
float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

// Signed distance to a rounded box centered at the origin, half size (hx, hy).
float roundBoxDist(float px, float py, float hx, float hy, float r) {
    const float qx = std::fabs(px) - hx + r, qy = std::fabs(py) - hy + r;
    const float ox = std::max(qx, 0.f), oy = std::max(qy, 0.f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.f) - r;
}

bool readFile(const std::string& path, std::vector<std::uint8_t>& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 0 || size > 4 * 1024 * 1024) {
        std::fclose(f);
        return false;
    }
    out.resize(static_cast<std::size_t>(size));
    const bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    if (!ok)
        out.clear();
    return ok;
}
} // namespace

// ── Images ─────────────────────────────────────────────────────────────────
bool loadPng(const std::string& path, Image& out) {
    std::vector<std::uint8_t> file;
    if (!readFile(path, file))
        return false;
    int w = 0, h = 0, n = 0;
    stbi_uc* data = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &n, 4);
    if (!data)
        return false;
    out.w = w;
    out.h = h;
    out.px.assign(data, data + static_cast<std::size_t>(w) * h * 4);
    stbi_image_free(data);
    return true;
}

Image Image::scaled(int size) const {
    Image o;
    if (!valid() || size <= 0)
        return o;
    // Fits the longer side; each output pixel is the average of the source
    // area it covers (weighted by alpha, so edges do not go dark).
    const float s = static_cast<float>(std::max(w, h)) / static_cast<float>(size);
    o.w = std::max(1, static_cast<int>(std::lround(w / s)));
    o.h = std::max(1, static_cast<int>(std::lround(h / s)));
    o.px.assign(static_cast<std::size_t>(o.w) * o.h * 4, 0);
    for (int y = 0; y < o.h; ++y) {
        for (int x = 0; x < o.w; ++x) {
            const float sx0 = x * s, sx1 = (x + 1) * s, sy0 = y * s, sy1 = (y + 1) * s;
            double r = 0, g = 0, b = 0, a = 0, area = 0;
            for (int yy = static_cast<int>(sy0); yy < std::min(h, static_cast<int>(std::ceil(sy1))); ++yy) {
                const float wy = std::min<float>(yy + 1, sy1) - std::max<float>(yy, sy0);
                for (int xx = static_cast<int>(sx0); xx < std::min(w, static_cast<int>(std::ceil(sx1))); ++xx) {
                    const float wx = std::min<float>(xx + 1, sx1) - std::max<float>(xx, sx0);
                    const float k = wx * wy;
                    if (k <= 0.f)
                        continue;
                    const std::uint8_t* p = &px[(static_cast<std::size_t>(yy) * w + xx) * 4];
                    const double pa = p[3] / 255.0 * k;
                    r += p[0] * pa;
                    g += p[1] * pa;
                    b += p[2] * pa;
                    a += pa;
                    area += k;
                }
            }
            std::uint8_t* q = &o.px[(static_cast<std::size_t>(y) * o.w + x) * 4];
            if (a > 0.0) {
                q[0] = static_cast<std::uint8_t>(std::min(255.0, r / a));
                q[1] = static_cast<std::uint8_t>(std::min(255.0, g / a));
                q[2] = static_cast<std::uint8_t>(std::min(255.0, b / a));
            }
            q[3] = static_cast<std::uint8_t>(std::min(255.0, area > 0 ? a / area * 255.0 : 0.0));
        }
    }
    return o;
}

// ── Fonts ──────────────────────────────────────────────────────────────────
bool Font::load(const std::string& path) {
    std::vector<std::uint8_t> data;
    if (!readFile(path, data))
        return false;
    std::vector<std::uint8_t> info(sizeof(stbtt_fontinfo));
    auto* fi = reinterpret_cast<stbtt_fontinfo*>(info.data());
    if (!stbtt_InitFont(fi, data.data(), stbtt_GetFontOffsetForIndex(data.data(), 0)))
        return false;
    m_data = std::move(data);
    m_info = std::move(info);
    // The info points into the data: moving a vector keeps its buffer.
    return true;
}

std::uint32_t nextCodepoint(const std::string& s, std::size_t& i) {
    const auto c = static_cast<unsigned char>(s[i++]);
    if (c < 0x80)
        return c;
    int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    std::uint32_t cp = c & (0x3F >> extra);
    while (extra-- > 0 && i < s.size())
        cp = (cp << 6) | (static_cast<unsigned char>(s[i++]) & 0x3F);
    return cp;
}

float Font::measure(const std::string& text, float px) const {
    if (!valid())
        return 0.f;
    const auto* fi = reinterpret_cast<const stbtt_fontinfo*>(m_info.data());
    const float scale = stbtt_ScaleForMappingEmToPixels(fi, px);
    float w = 0.f;
    std::uint32_t prev = 0;
    for (std::size_t i = 0; i < text.size();) {
        const std::uint32_t cp = nextCodepoint(text, i);
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(fi, static_cast<int>(cp), &adv, &lsb);
        if (prev)
            w += scale * stbtt_GetCodepointKernAdvance(fi, static_cast<int>(prev), static_cast<int>(cp));
        w += scale * adv;
        prev = cp;
    }
    return w;
}

float Font::ascent(float px) const {
    if (!valid())
        return 0.f;
    const auto* fi = reinterpret_cast<const stbtt_fontinfo*>(m_info.data());
    int a = 0, d = 0, g = 0;
    stbtt_GetFontVMetrics(fi, &a, &d, &g);
    return a * stbtt_ScaleForMappingEmToPixels(fi, px);
}

float Font::descent(float px) const {
    if (!valid())
        return 0.f;
    const auto* fi = reinterpret_cast<const stbtt_fontinfo*>(m_info.data());
    int a = 0, d = 0, g = 0;
    stbtt_GetFontVMetrics(fi, &a, &d, &g);
    return -d * stbtt_ScaleForMappingEmToPixels(fi, px);
}

struct Glyph {
    int w = 0, h = 0, xoff = 0, yoff = 0;
    std::vector<std::uint8_t> alpha;
};

struct GlyphCache {
    // Key: font, size in quarter pixels, code point, horizontal quarter pixel.
    std::map<std::uint64_t, Glyph> glyphs;
};

// ── Canvas ─────────────────────────────────────────────────────────────────
Canvas::Canvas(int capacity) : m_capacity(capacity), m_glyphs(new GlyphCache) {
    m_px.assign(static_cast<std::size_t>(capacity) * 4, 0);
}

Canvas::~Canvas() { delete m_glyphs; }

bool Canvas::begin(int x, int y, int w, int h, Color bg) {
    if (w <= 0 || h <= 0 || w * h > m_capacity)
        return false;
    m_x = x;
    m_y = y;
    m_w = w;
    m_h = h;
    const std::uint8_t px[4] = {
        static_cast<std::uint8_t>(std::lround(clamp01(bg.r) * clamp01(bg.a) * 255.f)),
        static_cast<std::uint8_t>(std::lround(clamp01(bg.g) * clamp01(bg.a) * 255.f)),
        static_cast<std::uint8_t>(std::lround(clamp01(bg.b) * clamp01(bg.a) * 255.f)),
        static_cast<std::uint8_t>(std::lround(clamp01(bg.a) * 255.f))};
    for (int i = 0; i < w * h; ++i)
        std::memcpy(&m_px[static_cast<std::size_t>(i) * 4], px, 4);
    return true;
}

void Canvas::blend(int x, int y, Color c, float cover) {
    if (m_clipped && (x < m_clip.x || y < m_clip.y || x >= m_clip.right() || y >= m_clip.bottom()))
        return;
    x -= m_x;
    y -= m_y;
    if (x < 0 || y < 0 || x >= m_w || y >= m_h)
        return;
    // In whole numbers (Ronda 81, parte 3): the float version was most of a frame.
    const int a = static_cast<int>(clamp01(c.a * cover) * 255.f + 0.5f);
    if (a <= 0)
        return;
    std::uint8_t* p = &m_px[(static_cast<std::size_t>(y) * m_w + x) * 4];
    const int k = 255 - a;
    const int r = static_cast<int>(clamp01(c.r) * 255.f + 0.5f), g = static_cast<int>(clamp01(c.g) * 255.f + 0.5f),
              b = static_cast<int>(clamp01(c.b) * 255.f + 0.5f);
    p[0] = static_cast<std::uint8_t>((r * a + p[0] * k + 127) / 255);
    p[1] = static_cast<std::uint8_t>((g * a + p[1] * k + 127) / 255);
    p[2] = static_cast<std::uint8_t>((b * a + p[2] * k + 127) / 255);
    p[3] = static_cast<std::uint8_t>((255 * a + p[3] * k + 127) / 255);
}

// The same color over a row from x0 to x1 (screen pixels), worked out once.
void Canvas::blendSpan(int x0, int x1, int y, Color c) {
    if (m_clipped) {
        if (y < m_clip.y || y >= m_clip.bottom())
            return;
        x0 = std::max(x0, static_cast<int>(std::ceil(m_clip.x)));
        x1 = std::min(x1, static_cast<int>(std::ceil(m_clip.right())));
    }
    y -= m_y;
    x0 = std::max(0, x0 - m_x);
    x1 = std::min(m_w, x1 - m_x);
    if (y < 0 || y >= m_h || x0 >= x1)
        return;
    const int a = static_cast<int>(clamp01(c.a) * 255.f + 0.5f);
    if (a <= 0)
        return;
    const int k = 255 - a;
    const int r = static_cast<int>(clamp01(c.r) * 255.f + 0.5f) * a + 127,
              g = static_cast<int>(clamp01(c.g) * 255.f + 0.5f) * a + 127,
              b = static_cast<int>(clamp01(c.b) * 255.f + 0.5f) * a + 127, al = 255 * a + 127;
    std::uint8_t* p = &m_px[(static_cast<std::size_t>(y) * m_w + x0) * 4];
    for (int x = x0; x < x1; ++x, p += 4) {
        p[0] = static_cast<std::uint8_t>((r + p[0] * k) / 255);
        p[1] = static_cast<std::uint8_t>((g + p[1] * k) / 255);
        p[2] = static_cast<std::uint8_t>((b + p[2] * k) / 255);
        p[3] = static_cast<std::uint8_t>((al + p[3] * k) / 255);
    }
}

template <typename F> void Canvas::shape(Rect b, Color c, F coverage) {
    if (m_clipped) {
        const float x0 = std::max(b.x, m_clip.x), y0 = std::max(b.y, m_clip.y);
        b = {x0, y0, std::min(b.right(), m_clip.right()) - x0, std::min(b.bottom(), m_clip.bottom()) - y0};
        if (b.w <= 0.f || b.h <= 0.f)
            return;
    }
    const int x0 = std::max(m_x, static_cast<int>(std::floor(b.x)));
    const int y0 = std::max(m_y, static_cast<int>(std::floor(b.y)));
    const int x1 = std::min(m_x + m_w, static_cast<int>(std::ceil(b.right())));
    const int y1 = std::min(m_y + m_h, static_cast<int>(std::ceil(b.bottom())));
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const float cov = coverage(x + 0.5f, y + 0.5f);
            if (cov > 0.f)
                blend(x, y, c, cov);
        }
}

// Ronda 81, parte 3: a rounded box row by row. Away from the corners a row is
// edge, inside, edge: the inside is filled (fill) or skipped (stroke) without
// working out the distance of every pixel, which made the cards slow.
template <typename Edge> void Canvas::roundRows(Rect r, float radius, float pad, bool fillInside, Color c, Edge edge) {
    Rect b{r.x - pad, r.y - pad, r.w + pad * 2.f, r.h + pad * 2.f};
    if (m_clipped) {
        const float x0 = std::max(b.x, m_clip.x), y0 = std::max(b.y, m_clip.y);
        b = {x0, y0, std::min(b.right(), m_clip.right()) - x0, std::min(b.bottom(), m_clip.bottom()) - y0};
        if (b.w <= 0.f || b.h <= 0.f)
            return;
    }
    const int x0 = std::max(m_x, static_cast<int>(std::floor(b.x)));
    const int y0 = std::max(m_y, static_cast<int>(std::floor(b.y)));
    const int x1 = std::min(m_x + m_w, static_cast<int>(std::ceil(b.right())));
    const int y1 = std::min(m_y + m_h, static_cast<int>(std::ceil(b.bottom())));
    // The straight part: rows past the corners, columns past the edge band.
    const float straightTop = r.y + radius, straightBottom = r.bottom() - radius;
    const int inL = static_cast<int>(std::ceil(r.x + pad + 1.f)), inR = static_cast<int>(std::floor(r.right() - pad - 1.f));
    for (int y = y0; y < y1; ++y) {
        const float py = y + 0.5f;
        const bool straight = py > straightTop && py < straightBottom && py > r.y + pad + 1.f && py < r.bottom() - pad - 1.f;
        for (int x = x0; x < x1; ++x) {
            if (straight && x >= inL && x < inR) {
                if (fillInside) {
                    const int to = std::min(inR, x1);
                    blendSpan(x, to, y, c);
                    x = to - 1;
                    continue;
                }
                x = std::min(inR, x1) - 1;
                continue;
            }
            const float cov = edge(x + 0.5f, py);
            if (cov > 0.f)
                blend(x, y, c, cov);
        }
    }
}

void Canvas::clear(Rect r) {
    const int x0 = std::max(m_x, static_cast<int>(std::floor(r.x))) - m_x;
    const int y0 = std::max(m_y, static_cast<int>(std::floor(r.y))) - m_y;
    const int x1 = std::min(m_x + m_w, static_cast<int>(std::ceil(r.right()))) - m_x;
    const int y1 = std::min(m_y + m_h, static_cast<int>(std::ceil(r.bottom()))) - m_y;
    for (int y = y0; y < y1; ++y)
        if (x1 > x0)
            std::memset(&m_px[(static_cast<std::size_t>(y) * m_w + x0) * 4], 0, static_cast<std::size_t>(x1 - x0) * 4);
}

void Canvas::fillRect(Rect r, Color c) {
    shape(r, c, [&](float px, float py) {
        const float cx = clamp01(std::min(px + 0.5f - r.x, r.right() - (px - 0.5f)));
        const float cy = clamp01(std::min(py + 0.5f - r.y, r.bottom() - (py - 0.5f)));
        return cx * cy;
    });
}

void Canvas::fillRoundRect(Rect r, float radius, Color c) {
    radius = std::min(radius, std::min(r.w, r.h) * 0.5f);
    const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    roundRows(r, radius, 1.f, true, c, [&](float px, float py) {
        return clamp01(0.5f - roundBoxDist(px - cx, py - cy, r.w * 0.5f, r.h * 0.5f, radius));
    });
}

void Canvas::strokeRoundRect(Rect r, float radius, float width, Color c) {
    radius = std::min(radius, std::min(r.w, r.h) * 0.5f);
    const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    roundRows(r, radius, width, false, c, [&](float px, float py) {
        const float d = roundBoxDist(px - cx, py - cy, r.w * 0.5f, r.h * 0.5f, radius);
        return clamp01(width * 0.5f + 0.5f - std::fabs(d));
    });
}

void Canvas::fillCircle(float cx, float cy, float radius, Color c) {
    shape({cx - radius - 1.f, cy - radius - 1.f, radius * 2.f + 2.f, radius * 2.f + 2.f}, c, [&](float px, float py) {
        const float d = std::sqrt((px - cx) * (px - cx) + (py - cy) * (py - cy)) - radius;
        return clamp01(0.5f - d);
    });
}

void Canvas::gradientRect(Rect r, float radius, Color top, Color bottom) {
    radius = std::min(radius, std::min(r.w, r.h) * 0.5f);
    const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    const int x0 = std::max(m_x, static_cast<int>(std::floor(r.x)));
    const int y0 = std::max(m_y, static_cast<int>(std::floor(r.y)));
    const int x1 = std::min(m_x + m_w, static_cast<int>(std::ceil(r.right())));
    const int y1 = std::min(m_y + m_h, static_cast<int>(std::ceil(r.bottom())));
    for (int y = y0; y < y1; ++y) {
        const float t = clamp01((y + 0.5f - r.y) / std::max(1.f, r.h));
        const Color c{top.r + (bottom.r - top.r) * t, top.g + (bottom.g - top.g) * t, top.b + (bottom.b - top.b) * t,
                      top.a + (bottom.a - top.a) * t};
        for (int x = x0; x < x1; ++x) {
            const float cov = clamp01(0.5f - roundBoxDist(x + 0.5f - cx, y + 0.5f - cy, r.w * 0.5f, r.h * 0.5f, radius));
            if (cov > 0.f)
                blend(x, y, c, cov);
        }
    }
}

void Canvas::image(const Image& img, float cx, float cy, float size, Color tint) {
    if (!img.valid())
        return;
    // Drawn at its own size when it already is that size (see Image::scaled),
    // otherwise sampled bilinearly.
    const float s = size / static_cast<float>(std::max(img.w, img.h));
    const float w = img.w * s, h = img.h * s;
    const float x0 = cx - w * 0.5f, y0 = cy - h * 0.5f;
    const int ix0 = std::max(m_x, static_cast<int>(std::floor(x0)));
    const int iy0 = std::max(m_y, static_cast<int>(std::floor(y0)));
    const int ix1 = std::min(m_x + m_w, static_cast<int>(std::ceil(x0 + w)));
    const int iy1 = std::min(m_y + m_h, static_cast<int>(std::ceil(y0 + h)));
    for (int y = iy0; y < iy1; ++y) {
        for (int x = ix0; x < ix1; ++x) {
            const float u = (x + 0.5f - x0) / s - 0.5f, v = (y + 0.5f - y0) / s - 0.5f;
            const int u0 = static_cast<int>(std::floor(u)), v0 = static_cast<int>(std::floor(v));
            const float fu = u - u0, fv = v - v0;
            float acc[4] = {0, 0, 0, 0};
            for (int k = 0; k < 4; ++k) {
                const int uu = u0 + (k & 1), vv = v0 + (k >> 1);
                if (uu < 0 || vv < 0 || uu >= img.w || vv >= img.h)
                    continue;
                const float wgt = ((k & 1) ? fu : 1.f - fu) * ((k >> 1) ? fv : 1.f - fv);
                const std::uint8_t* p = &img.px[(static_cast<std::size_t>(vv) * img.w + uu) * 4];
                const float pa = p[3] / 255.f * wgt;
                acc[0] += p[0] / 255.f * pa;
                acc[1] += p[1] / 255.f * pa;
                acc[2] += p[2] / 255.f * pa;
                acc[3] += pa;
            }
            if (acc[3] <= 0.f)
                continue;
            const Color c{acc[0] / acc[3] * tint.r, acc[1] / acc[3] * tint.g, acc[2] / acc[3] * tint.b, tint.a};
            blend(x, y, c, acc[3]);
        }
    }
}

void Canvas::text(const Font& f, const std::string& s, float px, float x, float midY, Color c) {
    if (!f.valid() || s.empty())
        return;
    const auto* fi = reinterpret_cast<const stbtt_fontinfo*>(f.m_info.data());
    const float scale = stbtt_ScaleForMappingEmToPixels(fi, px);
    // The line's middle is the middle of the capital letters.
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetCodepointBox(fi, 'H', &x0, &y0, &x1, &y1);
    const float baseline = std::round(midY + (y1 * scale) * 0.5f);
    float pen = x;
    std::uint32_t prev = 0;
    const auto fontKey = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&f) & 0xFFFF);
    for (std::size_t i = 0; i < s.size();) {
        const std::uint32_t cp = nextCodepoint(s, i);
        if (prev)
            pen += scale * stbtt_GetCodepointKernAdvance(fi, static_cast<int>(prev), static_cast<int>(cp));
        const float fx = pen - std::floor(pen);
        const int sub = static_cast<int>(fx * 4.f) & 3;
        const std::uint64_t key = (fontKey << 48) | (static_cast<std::uint64_t>(px * 4.f) << 32) |
                                  (static_cast<std::uint64_t>(cp & 0x1FFFFF) << 2) | static_cast<std::uint64_t>(sub);
        auto it = m_glyphs->glyphs.find(key);
        if (it == m_glyphs->glyphs.end()) {
            if (m_glyphs->glyphs.size() > 600)
                m_glyphs->glyphs.clear();
            Glyph g;
            unsigned char* bmp = stbtt_GetCodepointBitmapSubpixel(fi, scale, scale, sub * 0.25f, 0.f,
                                                                  static_cast<int>(cp), &g.w, &g.h, &g.xoff, &g.yoff);
            if (bmp) {
                g.alpha.assign(bmp, bmp + static_cast<std::size_t>(g.w) * g.h);
                stbtt_FreeBitmap(bmp, nullptr);
            }
            it = m_glyphs->glyphs.emplace(key, std::move(g)).first;
        }
        const Glyph& g = it->second;
        const int gx = static_cast<int>(std::floor(pen)) + g.xoff;
        const int gy = static_cast<int>(baseline) + g.yoff;
        for (int yy = 0; yy < g.h; ++yy)
            for (int xx = 0; xx < g.w; ++xx) {
                const std::uint8_t a = g.alpha[static_cast<std::size_t>(yy) * g.w + xx];
                if (a)
                    blend(gx + xx, gy + yy, c, a / 255.f);
            }
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(fi, static_cast<int>(cp), &adv, &lsb);
        pen += scale * adv;
        prev = cp;
    }
}

// ── To the layer ───────────────────────────────────────────────────────────
namespace {
const std::uint8_t kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
// Each 8-bit value to 4 bits for each of the 16 places of the pattern, worked
// out once (it was a division per channel per pixel: a third of a frame).
struct DitherTable {
    std::uint8_t q[16][256];
    DitherTable() {
        for (int t = 0; t < 16; ++t)
            for (int v = 0; v < 256; ++v)
                q[t][v] = static_cast<std::uint8_t>(std::min(15, (v * 15 * 16 / 255 + t) / 16));
    }
};
const DitherTable kDither;
// One premultiplied RGBA8 pixel to 4 bits, dithered by where it is.
inline std::uint16_t dither4444(const std::uint8_t* p, int sx, int sy) {
    const std::uint8_t* q = kDither.q[kBayer[sy & 3][sx & 3]];
    const int a = q[p[3]];
    // Premultiplied: no color brighter than its alpha.
    const int r = std::min<int>(q[p[0]], a), g = std::min<int>(q[p[1]], a), b = std::min<int>(q[p[2]], a);
    return static_cast<std::uint16_t>(r | (g << 4) | (b << 8) | (a << 12));
}
} // namespace

void fill4444(std::uint16_t* fb, int stride, int fbWidth, int fbHeight, Color c) {
    fill4444(fb, stride, fbWidth, fbHeight, 0, 0, fbWidth, fbHeight, c);
}

void fill4444(std::uint16_t* fb, int stride, int fbWidth, int fbHeight, int x, int y, int w, int h, Color c) {
    const std::uint8_t p[4] = {
        static_cast<std::uint8_t>(std::lround(clamp01(c.r) * clamp01(c.a) * 255.f)),
        static_cast<std::uint8_t>(std::lround(clamp01(c.g) * clamp01(c.a) * 255.f)),
        static_cast<std::uint8_t>(std::lround(clamp01(c.b) * clamp01(c.a) * 255.f)),
        static_cast<std::uint8_t>(std::lround(clamp01(c.a) * 255.f))};
    std::uint16_t pattern[4][4];
    for (int py = 0; py < 4; ++py)
        for (int px = 0; px < 4; ++px)
            pattern[py][px] = dither4444(p, px, py);
    const int x0 = std::max(0, x), y0 = std::max(0, y);
    const int x1 = std::min(fbWidth, x + w), y1 = std::min(fbHeight, y + h);
    // One of the layer's own steps (the darkening): no pattern, plain rows.
    bool flat = true;
    for (int i = 1; i < 16; ++i)
        flat = flat && pattern[i / 4][i % 4] == pattern[0][0];
    if (flat && x1 > x0) {
        for (int py = y0; py < y1; ++py)
            std::fill_n(fb + static_cast<std::size_t>(py) * stride + x0, x1 - x0, pattern[0][0]);
        return;
    }
    for (int py = y0; py < y1; ++py) {
        std::uint16_t* row = fb + static_cast<std::size_t>(py) * stride;
        for (int px = x0; px < x1; ++px)
            row[px] = pattern[py & 3][px & 3];
    }
}

void copyTo4444(const Canvas& c, std::uint16_t* fb, int stride, int fbWidth, int fbHeight) {
    const std::uint8_t* src = c.pixels();
    for (int y = 0; y < c.height(); ++y) {
        const int sy = c.y0() + y;
        if (sy < 0 || sy >= fbHeight)
            continue;
        for (int x = 0; x < c.width(); ++x) {
            const int sx = c.x0() + x;
            if (sx < 0 || sx >= fbWidth)
                continue;
            const std::uint8_t* p = &src[(static_cast<std::size_t>(y) * c.width() + x) * 4];
            fb[static_cast<std::size_t>(sy) * stride + sx] = dither4444(p, sx, sy);
        }
    }
}

void copyTo4444Shifted(const Canvas& c, std::uint16_t* fb, int stride, int fbWidth, int fbHeight, int dx,
                       int sx, int sy, int sw, int sh) {
    const int x0 = std::max(sx, c.x0()), y0 = std::max(sy, c.y0());
    const int x1 = std::min(sx + sw, c.x0() + c.width()), y1 = std::min(sy + sh, c.y0() + c.height());
    const std::uint8_t* src = c.pixels();
    for (int y = std::max(0, y0); y < std::min(fbHeight, y1); ++y) {
        std::uint16_t* row = fb + static_cast<std::size_t>(y) * stride;
        const std::uint8_t* line = src + static_cast<std::size_t>(y - c.y0()) * c.width() * 4;
        for (int x = x0; x < x1; ++x) {
            const int tx = x + dx;
            if (tx < 0)
                continue;
            if (tx >= fbWidth)
                break;
            row[tx] = dither4444(line + static_cast<std::size_t>(x - c.x0()) * 4, tx, y);
        }
    }
}

void toBlockLinear(const std::uint16_t* linear, int linearStride, std::uint8_t* out, int width, int height,
                   int x, int y, int w, int h) {
    // A GOB is 64 bytes by 8 rows (32 pixels of 16 bits); a block is 16 GOBs
    // stacked (128 rows); blocks go left to right, then down.
    const int widthBlocks = (width * 2 + 63) / 64;
    const int gx0 = std::max(0, x) / 32, gx1 = (std::min(width, x + w) + 31) / 32;
    const int gy0 = std::max(0, y) / 8, gy1 = (std::min(height, y + h) + 7) / 8;
    const auto* in = reinterpret_cast<const std::uint8_t*>(linear);
    const int strideBytes = linearStride * 2;
    for (int gy = gy0; gy < gy1; ++gy) {
        const int blockY = gy / 16, gobInBlock = gy % 16;
        for (int gx = gx0; gx < gx1; ++gx) {
            std::uint8_t* gob = out + (static_cast<std::size_t>(blockY * widthBlocks + gx) * 16 + gobInBlock) * 512;
            const std::uint8_t* src = in + static_cast<std::size_t>(gy * 8) * strideBytes + gx * 64;
            // libnx's _convertGobTo16Bx2: 32 pieces of 16 bytes in sector order.
            for (int i = 0; i < 32; ++i) {
                const int py = ((i >> 1) & 0x06) | (i & 0x01);
                const int px = ((i << 3) & 0x10) | ((i << 1) & 0x20);
                std::memcpy(gob + i * 16, src + py * strideBytes + px, 16);
            }
        }
    }
}

} // namespace ovl
