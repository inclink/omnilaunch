// Prisma overlay (Ronda 80): a tiny software renderer.
//
// The overlay applet sits above every game, with far less memory than the
// menu and no GPU library of its own. It draws into a small RGBA8 canvas
// (premultiplied), one region of the screen at a time, and that canvas is
// copied into the layer's 16-bit framebuffer. Nothing here touches libnx, so
// the same code is drawn on the PC by tools/overlay_test.
#pragma once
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
    void clip(Rect r) { m_clip = r; m_clipped = true; }
    void unclip() { m_clipped = false; }

    void fillRect(Rect r, Color c);
    void fillRoundRect(Rect r, float radius, Color c);
    void strokeRoundRect(Rect r, float radius, float width, Color c);
    void fillCircle(float cx, float cy, float radius, Color c);
    // Top to bottom, from `top` to `bottom`.
    void gradientRect(Rect r, float radius, Color top, Color bottom);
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
// The whole framebuffer in one color, dithered the same way (so a region the
// canvas drew over it does not show its edges).
void fill4444(std::uint16_t* fb, int stride, int fbWidth, int fbHeight, Color c);
// Only the rectangle x, y, w, h of it (clipped to the framebuffer).
void fill4444(std::uint16_t* fb, int stride, int fbWidth, int fbHeight, int x, int y, int w, int h, Color c);

} // namespace ovl
