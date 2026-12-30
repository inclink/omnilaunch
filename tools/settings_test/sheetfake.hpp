#pragma once
// PC stand-ins for what CardsSheet.cpp uses (Ronda 72): a Renderer that
// draws with cairo, the Spanish texts and a pad that presses one button.
// Ronda 73: a texture that never loads and the button bar written down.
#include <cairo.h>
#include <nxui/core/Types.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace nxui {
struct I18n {
    nlohmann::json j = nlohmann::json::parse(std::ifstream("romfs/i18n/es-ES.json"));
    static I18n& instance() { static I18n i; return i; }
    std::string tr(std::string_view key, std::string_view fb = "") const {
        const nlohmann::json* n = &j; std::string k(key);
        for (std::size_t p = 0; p != std::string::npos;) { const auto d = k.find('.', p); const auto part = k.substr(p, d == std::string::npos ? d : d - p);
            if (!n->is_object() || !n->contains(part)) { std::printf("!! missing text %s\n", k.c_str()); return std::string(fb); }
            n = &(*n)[part]; p = d == std::string::npos ? d : d + 1; }
        return n->get<std::string>();
    }
};
struct Font { float size; Vec2 measure(const std::string& s); };
struct Texture { bool valid() const { return false; } };
struct Renderer {
    cairo_t* c = nullptr; void wave(const char* f, float a) { cairo_surface_t* s = f ? cairo_image_surface_create_from_png(f) : nullptr; if (s) cairo_set_source_surface(c, s, 0, 0); else cairo_set_source_rgb(c, .2, .4, .8); cairo_paint_with_alpha(c, a); if (s) cairo_surface_destroy(s); }
    void rr(const Rect& r, float rad) { rad = std::min({rad, r.width / 2, r.height / 2}); cairo_new_sub_path(c);
        cairo_arc(c, r.right() - rad, r.y + rad, rad, -M_PI / 2, 0); cairo_arc(c, r.right() - rad, r.bottom() - rad, rad, 0, M_PI / 2);
        cairo_arc(c, r.x + rad, r.bottom() - rad, rad, M_PI / 2, M_PI); cairo_arc(c, r.x + rad, r.y + rad, rad, M_PI, 1.5 * M_PI); cairo_close_path(c); }
    void pushClipRect(const Rect& r) { cairo_save(c); cairo_rectangle(c, r.x, r.y, r.width, r.height); cairo_clip(c); }
    void popClipRect() { cairo_restore(c); }
    void ink(const Color& k) { cairo_set_source_rgba(c, k.r, k.g, k.b, k.a); }
    void drawRect(const Rect& r, const Color& k) { cairo_rectangle(c, r.x, r.y, r.width, r.height); ink(k); cairo_fill(c); }
    void drawRoundedRect(const Rect& r, const Color& k, float rad) { rr(r, rad); ink(k); cairo_fill(c); }
    void drawRoundedRectOutline(const Rect& r, const Color& k, float rad, float t = 1.f) { rr(r, rad); ink(k); cairo_set_line_width(c, t); cairo_stroke(c); }
    void drawCircle(const Vec2& p, float rad, const Color& k, int = 32) { cairo_new_path(c); cairo_arc(c, p.x, p.y, rad, 0, 2 * M_PI); ink(k); cairo_fill(c); }
    void drawLine(const Vec2& a, const Vec2& b, const Color& k, float t = 1.f) { cairo_new_path(c); cairo_move_to(c, a.x, a.y); cairo_line_to(c, b.x, b.y); ink(k); cairo_set_line_width(c, t); cairo_stroke(c); }
    void drawGradientRect(const Rect& r, const Color& a, const Color& b) { auto* p = cairo_pattern_create_linear(0, r.y, 0, r.bottom()); cairo_pattern_add_color_stop_rgba(p, 0, a.r, a.g, a.b, a.a); cairo_pattern_add_color_stop_rgba(p, 1, b.r, b.g, b.b, b.a); cairo_rectangle(c, r.x, r.y, r.width, r.height); cairo_set_source(c, p); cairo_fill(c); cairo_pattern_destroy(p); }
    void drawTextureRounded(const Texture*, const Rect&, float, const Color&) {}
    void drawMesh(const Vec2* p, const Color* k, int n); // tools/bluetooth_test
    void drawTriangle(const Vec2& a, const Vec2& b, const Vec2& d, const Color& k) { cairo_move_to(c, a.x, a.y); cairo_line_to(c, b.x, b.y); cairo_line_to(c, d.x, d.y); cairo_close_path(c); ink(k); cairo_fill(c); }
};
enum class Button { A, B, X, Y, L, R, ZL, ZR, DLeft, DRight, DUp, DDown, LStickL, LStickR, LStickU, LStickD, Plus };
struct Input {
    int down = -1; // one button pressed this frame (and held)
    bool isDown(Button b) const { return down == static_cast<int>(b); }
    bool isStep(Button b) const { return isDown(b); }
    bool isHeld(Button b) const { return isDown(b); }
    float x = 0, y = 0; bool td = false, tt = false, tu = false;
    bool isTouching() const { return tt; } bool touchDown() const { return td; } bool touchUp() const { return tu; }
    float touchX() const { return x; } float touchY() const { return y; }
};
}
namespace ui::glyph { struct ActionHint { std::string b, t; };
inline std::string button(nxui::Button b) { static const char* n[] = {"A", "B", "X", "Y", "L", "R", "ZL", "ZR"}; return static_cast<int>(b) < 8 ? n[static_cast<int>(b)] : "?"; }
inline std::string dpad() { return "+"; }
inline std::string lastHints; // the last button bar, as "A Cambiar | L R Sección | B Atrás"
inline void drawHintBar(nxui::Renderer&, nxui::Font&, nxui::Font&, const std::vector<ActionHint>& h, float, float, float) {
    lastHints.clear(); for (const auto& x : h) lastHints += (lastHints.empty() ? "" : " | ") + x.b + " " + x.t; } }

namespace cards {
struct CardsChrome { void setNewPerFrame(int) {} int newLeft() const { return 5; }
    static inline const nxui::Color kWhite{1, 1, 1, 1};
    static inline const nxui::Color kGreen{0.3f, 0.85f, 0.4f, 1};
    nxui::Font t{30}, l{22}, s{18}, i{20};
    nxui::Font& titleFont() { return t; } nxui::Font& labelFont() { return l; } nxui::Font& smallFont() { return s; } nxui::Font& iconFont() { return i; }
    static nxui::Color accent(float a = 1) { return {0.35f, 0.62f, 1, a}; }
    // Ronda 75: a cover, drawn as a coloured square (where it lands and how big).
    static void drawCover(nxui::Renderer& r, const nxui::Texture*, const nxui::Rect& d, float rad, const nxui::Color& k) {
        r.drawRoundedRect(d, {0.85f, 0.25f, 0.45f, k.a}, rad); }
    std::string fit(nxui::Font& f, const std::string& s2, float w) { if (f.measure(s2).x > w) std::printf("!! cut: %s\n", s2.c_str()); return s2; }
    static int currentGlass() { return 1; }
    static nxui::Color glassTint(float a) { return {0, 0, 0, a}; }
    void textMid(nxui::Renderer&, nxui::Font&, const std::string&, float, float, const nxui::Color&);
    void textMarquee(nxui::Renderer& r, nxui::Font& f, const std::string& s2, float x, float y, float w, const nxui::Color& c) {
        if (f.measure(s2).x > w) std::printf("!! too long (scrolls): %s\n", s2.c_str()); textMid(r, f, s2, x, y, c); }
    std::vector<std::string> wrap(nxui::Font& f, const std::string&, float, int);
    void icon(nxui::Renderer&, const char*, float, float, float, const nxui::Color&);
};
}
