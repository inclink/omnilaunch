// How the stand-in of CardsChrome draws, for every test of the real sheet.
#pragma once
static cairo_t* scratch() { static cairo_t* c = cairo_create(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 8, 8)); return c; }
static void font(cairo_t* c, float s) { cairo_select_font_face(c, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL) /* the menu font */; cairo_set_font_size(c, s); }
nxui::Vec2 nxui::Font::measure(const std::string& s) { font(scratch(), size); cairo_text_extents_t e; cairo_text_extents(scratch(), s.c_str(), &e); return {static_cast<float>(e.x_advance), size * 1.2f}; }
void cards::CardsChrome::textMid(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float y, const nxui::Color& k) { font(r.c, f.size); r.ink(k); cairo_move_to(r.c, x, y + f.size * 0.36f); cairo_show_text(r.c, s.c_str()); cairo_new_path(r.c); }
std::vector<std::string> cards::CardsChrome::wrap(nxui::Font& f, const std::string& s, float w, int) { std::vector<std::string> o{""}; std::string word; for (char ch : s + " ") { if (ch != ' ') { word += ch; continue; } const std::string t = o.back().empty() ? word : o.back() + " " + word; if (f.measure(t).x > w) o.push_back(word); else o.back() = t; word.clear(); } return o; }
void cards::CardsChrome::icon(nxui::Renderer& r, const char* n, float cx, float cy, float s, const nxui::Color& k) {
    cairo_surface_t* p = cairo_image_surface_create_from_png(("romfs/icons/cards/" + std::string(n) + ".png").c_str());
    if (cairo_surface_status(p)) { std::printf("!! no icon %s\n", n); return; }
    const int w = cairo_image_surface_get_width(p); cairo_save(r.c); const double z = s / w; cairo_translate(r.c, cx - s / 2, cy - s / 2); cairo_scale(r.c, z, z);
    r.ink(k); cairo_mask_surface(r.c, p, 0, 0); cairo_restore(r.c); cairo_surface_destroy(p); }

