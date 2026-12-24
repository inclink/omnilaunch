// Prisma overlay (Ronda 80): a tiny software renderer.
//
// The overlay applet sits above every game, with far less memory than the
// menu and no GPU library of its own. It draws into a small RGBA8 canvas
// (premultiplied), one region of the screen at a time, and that canvas is
// copied into the layer's 16-bit framebuffer. Nothing here touches libnx, so
// the same code is drawn on the PC by tools/overlay_test.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace ovl {

struct Color {
    float r = 0.f, g = 0.f, b = 0.f, a = 1.f;
    Color withAlpha(float m) const { return {r, g, b, a * m}; }
};

struct Rect {
    float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
    float right() const { return x + w; }
    float bottom() const { return y + h; }
};

// A picture held as RGBA8 (straight alpha), loaded from the card.
struct Image {
    int w = 0, h = 0;
    std::vector<std::uint8_t> px;
    bool valid() const { return w > 0 && h > 0; }
    // The same picture at `size` pixels, averaged (not one pixel of every N:
    // that is what made the menu's small covers look jagged).
    Image scaled(int size) const;
};

class Font {
public:
    bool load(const std::string& path);
    bool valid() const { return !m_data.empty(); }
    float measure(const std::string& text, float px) const;
    // Ascent of the font at this size, for centering a line.
    float ascent(float px) const;
    float descent(float px) const;

private:
    friend class Canvas;
    std::vector<std::uint8_t> m_data;
    std::vector<std::uint8_t> m_info; // stbtt_fontinfo, kept opaque here
};

// Glyph bitmaps, kept between frames (a handful of sizes and letters).
struct GlyphCache;

class Canvas {
public:
    // Holds up to `capacity` pixels; each pass covers a region of the screen.
    explicit Canvas(int capacity);
    ~Canvas();
    bool valid() const { return !m_px.empty(); }
    int capacity() const { return m_capacity; }

    // Starts a pass over `region` (screen pixels, whole numbers) filled with
    // `background` (the color already in the framebuffer there).
    bool begin(int x, int y, int w, int h, Color background);
    int x0() const { return m_x; }
    int y0() const { return m_y; }
    int width() const { return m_w; }
    int height() const { return m_h; }
    // Premultiplied RGBA8, row by row, width() * height().
    const std::uint8_t* pixels() const { return m_px.data(); }

    // Shapes drawn after this only touch `r` (until unclip). Ronda 81, parte 3:
    // the shadow under a card is only drawn where it shows.
    // Ronda 81, parte 3: every pixel outside it is left as it was, also for
    // letters and pictures (a part of a cached picture is drawn again).
    void clip(Rect r) { m_clip = r; m_clipped = true; }
    void unclip() { m_clipped = false; }

    // The pixels of `r` (screen) back to transparent.
    void clear(Rect r);

    void fillRect(Rect r, Color c);
    void fillRoundRect(Rect r, float radius, Color c);
    void strokeRoundRect(Rect r, float radius, float width, Color c);
    void fillCircle(float cx, float cy, float radius, Color c);
    // Top to bottom, from `top` to `bottom`.
    void gradientRect(Rect r, float radius, Color top, Color bottom);
    // A shape stuck to the right edge of the screen (the left one if `left`):
    // `color` says what is at a distance `d` inwards and `y` from `midY`.
    // From `same0` to `same1` it is the same all along: worked out once a row.
    template <typename F> void field(float reach, float tall, float midY, bool left, float same0, float same1, F color) {
        const int y0 = std::max(m_y, static_cast<int>(midY - tall)), y1 = std::min(m_y + m_h, static_cast<int>(midY + tall) + 1);
        const int w = static_cast<int>(reach) + 1;
        const int x0 = std::max(m_x, left ? 0 : 1280 - w), x1 = std::min(m_x + m_w, left ? w : 1280);
        const int s0 = static_cast<int>(same0) + 1, s1 = static_cast<int>(same1);
        const int r0 = std::clamp(left ? s0 : 1280 - s1, x0, x1), r1 = std::clamp(left ? s1 : 1280 - s0, x0, x1);
        for (int y = y0; y < y1; ++y) {
            if (r1 > r0) {
                const Color c = color((same0 + same1) * 0.5f, static_cast<float>(y) + 0.5f - midY);
                if (c.a > 0.f)
                    blendSpan(r0, r1, y, c);
            }
            for (int x = x0; x < x1; ++x) {
                if (x == r0 && r1 > r0) {
                    x = r1 - 1;
                    continue;
                }
                const float at = static_cast<float>(x) + 0.5f;
                const Color c = color(left ? at : 1280.f - at, static_cast<float>(y) + 0.5f - midY);
                if (c.a > 0.f)
                    blend(x, y, c, 1.f);
            }
        }
    }
    // White pictures take the tint's color.
    void image(const Image& img, float cx, float cy, float size, Color tint);
    void text(const Font& f, const std::string& s, float px, float x, float midY, Color c);

private:
    void blend(int x, int y, Color c, float cover);
    void blendSpan(int x0, int x1, int y, Color c);
    template <typename F> void shape(Rect bounds, Color c, F coverage);
    template <typename Edge> void roundRows(Rect r, float radius, float pad, bool fillInside, Color c, Edge edge);

    std::vector<std::uint8_t> m_px;
    int m_capacity = 0;
    int m_x = 0, m_y = 0, m_w = 0, m_h = 0;
    Rect m_clip;
    bool m_clipped = false;
    GlyphCache* m_glyphs = nullptr;
};

// Decodes the next code point of `s` at `i` (UTF-8), advancing `i`.
std::uint32_t nextCodepoint(const std::string& s, std::size_t& i);

bool loadPng(const std::string& path, Image& out);

// The layer's pixels: 16 bits, red in the lowest 4 (as libnx's RGBA_4444).
// Copies the canvas's last pass into a framebuffer of `stride` pixels per
// row, with an ordered dither so dark gradients do not band in 4 bits.
void copyTo4444(const Canvas& c, std::uint16_t* fb, int stride, int fbWidth, int fbHeight);
// Ronda 81, parte 3: the part `src` (screen pixels) of the canvas, moved `dx`
// pixels to the right, into the framebuffer; what falls outside is dropped.
// The canvas must be opaque there (nothing below shows through).
void copyTo4444Shifted(const Canvas& c, std::uint16_t* fb, int stride, int fbWidth, int fbHeight, int dx,
                       int sx, int sy, int sw, int sh);

// The layer's 1280x720 RGBA4444 picture in the GPU's block order (libnx's
// framebuffer: 16 GOBs a block), only the rectangle x, y, w, h (widened to
// whole GOBs of 32x8 pixels). Same result as libnx's framebufferEnd with a
// linear copy, which converted the whole picture every frame.
void toBlockLinear(const std::uint16_t* linear, int linearStride, std::uint8_t* out, int width, int height,
                   int x, int y, int w, int h);

// The whole framebuffer in one color, dithered the same way (so a region the
// canvas drew over it does not show its edges).
void fill4444(std::uint16_t* fb, int stride, int fbWidth, int fbHeight, Color c);
// Only the rectangle x, y, w, h of it (clipped to the framebuffer).
void fill4444(std::uint16_t* fb, int stride, int fbWidth, int fbHeight, int x, int y, int w, int h, Color c);

} // namespace ovl
