#pragma once
// The menu's fonts and icons, drawn with cairo. Shared with tools/wifi_test.
#include "fake.hpp"
#include <cmath>

static cairo_t* scratch() { static cairo_t* c = cairo_create(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 8, 8)); return c; }
#ifndef PADS_FONT // the menu's own is DejaVu Sans, wider
#define PADS_FONT "Rounded Mplus 1c", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD
#endif
static void font(cairo_t* c, float s) { cairo_select_font_face(c, PADS_FONT); cairo_set_font_size(c, s); }
nxui::Vec2 nxui::Font::measure(const std::string& s) { font(scratch(), size); cairo_text_extents_t e; cairo_text_extents(scratch(), s.c_str(), &e); return {static_cast<float>(e.x_advance), size * 1.2f}; }
static std::string g_top; // the line under the title, as drawn
void cards::CardsChrome::textMid(nxui::Renderer& r, nxui::Font& f, const std::string& s2, float x, float y, const nxui::Color& k) { if (((std::abs(y - 110.f) < 1.f && x < 380.f) || (std::abs(y - 146.f) < 1.f && std::abs(x - 320.f) < 1.f)) && k.a > 0.5f) g_top = s2; /* Wi-Fi: y 146, x 320 (Ronda 76) */ font(r.c, f.size); r.ink(k); cairo_move_to(r.c, x, y + f.size * 0.36f); cairo_show_text(r.c, s2.c_str()); cairo_new_path(r.c); }
std::vector<std::string> cards::CardsChrome::wrap(nxui::Font& f, const std::string& s2, float w, int) { std::vector<std::string> o{""}; std::string word; for (char ch : s2 + " ") { if (ch != ' ') { word += ch; continue; } const std::string t2 = o.back().empty() ? word : o.back() + " " + word; if (f.measure(t2).x > w) o.push_back(word); else o.back() = t2; word.clear(); } return o; }
void cards::CardsChrome::iconWide(nxui::Renderer& r, const char* n, float cx, float cy, float h, const nxui::Color& k) {
    static std::map<std::string, cairo_surface_t*> all; auto& s2 = all[n]; if (!s2) { s2 = cairo_image_surface_create_from_png(("romfs/icons/cards/" + std::string(n) + ".png").c_str());
        if (cairo_surface_status(s2)) { std::printf("!! no picture %s\n", n); std::exit(1); } }
    const int w = cairo_image_surface_get_width(s2), hh = cairo_image_surface_get_height(s2);
    cairo_surface_t* tinted = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, hh); cairo_t* c = cairo_create(tinted);
    cairo_set_source_surface(c, s2, 0, 0); cairo_paint(c); cairo_set_operator(c, CAIRO_OPERATOR_MULTIPLY); cairo_set_source_rgb(c, k.r, k.g, k.b); cairo_mask_surface(c, s2, 0, 0); cairo_destroy(c);
    cairo_save(r.c); const double z = h / hh; cairo_translate(r.c, cx - w * z / 2, cy - h / 2); cairo_scale(r.c, z, z); cairo_set_source_surface(r.c, tinted, 0, 0); cairo_paint_with_alpha(r.c, k.a * r.op); cairo_restore(r.c); cairo_surface_destroy(tinted); }
