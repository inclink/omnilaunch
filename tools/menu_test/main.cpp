// The real + menu of a card (CardsCardMenuView.cpp) on the PC: moves, tabs, touch and pictures (test.sh).
#include "cards/CardsHomeActivity.hpp"
#define PADS_FONT "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL
#define CardsChrome PadsChrome
#include "../pads_test/draw.hpp"
#undef CardsChrome
using namespace cards; using B = nxui::Button;
void cards::CardsChrome::drawCover(nxui::Renderer& r, const nxui::Texture* t, const nxui::Rect& d, float rad, const nxui::Color& k) {
    const double w = cairo_image_surface_get_width(t->s), h = cairo_image_surface_get_height(t->s), z = std::max(d.width / w, d.height / h);
    cairo_save(r.c); r.rr(d, rad); cairo_clip(r.c); cairo_translate(r.c, d.x + (d.width - w * z) / 2, d.y + (d.height - h * z) / 2); cairo_scale(r.c, z, z); cairo_set_source_surface(r.c, t->s, 0, 0); cairo_paint_with_alpha(r.c, k.a); cairo_restore(r.c); }
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
static std::string out;
static cairo_surface_t* art(int w, int h) { auto* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h); nxui::Renderer r; r.c = cairo_create(s); const float W = float(w), H = float(h);
    r.drawGradientRect({0, 0, W, H}, {.98f, .62f, .25f, 1}, {.72f, .16f, .36f, 1}); r.drawCircle({W * .7f, H * .3f}, W * .12f, {1, 1, .85f, 1}); r.drawTriangle({0, H}, {W * .7f, H}, {W * .35f, H * .5f}, {.22f, .09f, .33f, 1}); r.drawTriangle({W * .4f, H}, {W, H}, {W * .78f, H * .6f}, {.35f, .13f, .4f, 1}); cairo_destroy(r.c); return s; }
static cairo_surface_t* logo() { auto* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 420, 160); nxui::Renderer r; r.c = cairo_create(s); r.drawRoundedRect({10, 30, 400, 100}, {1, .85f, .3f, 1}, 50); r.drawRoundedRect({40, 55, 340, 50}, {.4f, .1f, .3f, 1}, 25); cairo_destroy(r.c); return s; }
int main(int, char** v) {
    out = v[1]; CardsHomeActivity h; h.m_catalog.e.emplace_back(); h.m_catalog.e[0].app.titleId = 1; h.m_catalog.e[0].icon = std::make_unique<nxui::Texture>(nxui::Texture{art(256, 256)});
    h.m_art.c.s = art(300, 420); h.m_art.b.s = art(640, 360); h.m_art.l.s = logo(); h.m_cardOptTitleId = 1; h.m_cardOptIndex = 0; h.m_cardOptTitle = "Aventura en la Montaña";
    using Item = CardsHomeActivity::CardOptionItem; bool running = true, keep = false;
    const auto add = [&](CardsHomeActivity& a, const char* label, const char* icon, int group, bool danger = false, bool primary = false) -> Item& { Item i; i.label = label; i.icon = icon; i.group = group; i.danger = danger; i.primary = primary; i.run = [&a, l = std::string(label)] { a.ran.push_back(l); }; a.m_cardOptItems.push_back(i); return a.m_cardOptItems.back(); };
    h.fill = [&](CardsHomeActivity& a) {
        add(a, running ? "Continuar" : "Jugar", "play", 0, false, true).half = running; if (running) add(a, "Cerrar programa", "power", 0, true).half = true;
        add(a, "Enviar", "send", 0).half = true; add(a, "Enviar varios", "copy", 0).half = true; add(a, "Mover a almacenamiento externo", "usb", 0);
        { auto& i = add(a, keep ? "Segundo plano: Sí" : "Segundo plano: No", "home", 3); i.stays = true; i.run = [&] { keep = !keep; }; }
        add(a, "Mover", "arrows", 1).about = "Cambia su lugar en la fila"; { auto& i = add(a, "Mover a pestaña", "dots", 1); i.opens = true; i.about = "Pásalo a otra pestaña del HOME"; } add(a, "Renombrar", "tag", 1).about = "Cambia el nombre que se muestra";
        int k = 0; for (const char* n : {"Ícono", "Portada", "Fondo", "Logo"}) add(a, n, "copy", 2).picture = ++k;
        add(a, "Actualizar imágenes", "restart", 2); add(a, "Ajustar fondo", "arrows", 2); add(a, "Qué se muestra", "grid", 2).opens = true;
        add(a, "Borrar", "trash", 9, true); };
    const auto shot = [&](const std::string& name) { auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); r.drawGradientRect({0, 0, 1280, 720}, {.13f, .27f, .50f, 1}, {.05f, .09f, .20f, 1}); h.drawCardOptions(r); if (!name.empty()) cairo_surface_write_to_png(s, (out + "/" + name + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); };
    const auto run = [&](int n) { for (int i = 0; i < n; ++i) { h.m_time += 1 / 60.f; shot(""); } };
    const auto press = [&](B b) { nxui::Input in; in.down = static_cast<std::uint64_t>(b); h.handleCardOptionsInput(in); };
    const auto on = [&] { return h.m_cardOptSel < 0 ? std::string("-") : h.m_cardOptItems[std::size_t(h.m_cardOptSel)].label; };
    const auto tap = [&](float x, float y) { nxui::Input in; in.x = x; in.y = y; in.pressed = in.touching = true; h.handleCardOptionsInput(in); in.pressed = in.touching = false; in.up = true; h.handleCardOptionsInput(in); };
    h.openCardOptions(); run(30); shot("menu0-actions"); CHECK(on() == "Continuar");
    press(B::DRight); CHECK(on() == "Cerrar programa"); press(B::DDown); CHECK(on() == "Enviar varios"); press(B::DLeft); CHECK(on() == "Enviar"); press(B::DUp); CHECK(on() == "Continuar");
    press(B::DUp); CHECK(on() == "Borrar"); run(20); shot("menu1-delete"); press(B::DUp); CHECK(on().rfind("Segundo plano", 0) == 0); press(B::A); CHECK(keep && h.m_cardOptOpen && on() == "Segundo plano: Sí");
    press(B::R); CHECK(h.m_cardOptTab == 1 && on() == "Mover"); run(4); shot("menu2-moving"); run(30); shot("menu3-organise"); press(B::DRight); CHECK(on() == "Mover a pestaña"); press(B::DRight); CHECK(h.m_cardOptTab == 2 && on() == "Ícono");
    press(B::DRight); press(B::DRight); CHECK(on() == "Fondo"); run(30); shot("menu4-pictures"); press(B::DDown); CHECK(on() == "Actualizar imágenes" || on() == "Ajustar fondo"); press(B::DUp); CHECK(on() == "Portada" || on() == "Fondo");
    press(B::R); CHECK(h.m_cardOptTab == 3 && on() == "-"); run(30); shot("menu5-info"); press(B::A); CHECK(h.m_cardOptOpen); press(B::DLeft); CHECK(h.m_cardOptTab == 2); press(B::L); press(B::L); CHECK(h.m_cardOptTab == 0); press(B::L); CHECK(h.m_cardOptTab == 0);
    press(B::DDown); press(B::A); CHECK(h.ran.back() == "Enviar" && !h.m_cardOptOpen && h.m_cardOptReturn.valid && h.m_cardOptReturn.sel == 2);
    h.openCardOptions(); run(20); shot(""); const auto t = h.m_cardOptTabRects[2]; tap(t.x + 20, t.y + 20); CHECK(h.m_cardOptTab == 2); run(20); tap(540, 240); CHECK(h.ran.back() == "Ícono"); h.openCardOptions(); tap(20, 20); CHECK(!h.m_cardOptOpen);
    { // 4.8: more options than fit: with the finger, and on after it; let go, nothing was pressed
        const auto before = h.fill; h.fill = [&](CardsHomeActivity& a) { before(a); for (int i = 0; i < 12; ++i) add(a, "Otra opción", "copy", 0); }; h.openCardOptions(); run(30); const auto ran = h.ran.size();
        nxui::Input in; in.x = 700; for (int i = 0; i <= 8; ++i) { in.y = 520 - 22.f * i; in.touching = true; in.pressed = i == 0; h.m_time += 1 / 60.f; h.handleCardOptionsInput(in); } CHECK(h.m_cardOptScroll > 120); in.pressed = in.touching = false; in.up = in.slid = true; h.handleCardOptionsInput(in); const float left = h.m_cardOptScroll;
        for (int i = 0; i < 90; ++i) { h.m_time += 1 / 60.f; nxui::Input none; h.handleCardOptionsInput(none); if (i == 5) shot("menu8-finger"); shot(""); } CHECK(h.m_cardOptScroll > left + 30 && h.ran.size() == ran && h.m_cardOptOpen); press(B::B); h.fill = before; }
    running = false; h.m_art.c.s = nullptr; h.m_cardOptTitle = "The Legend of the Long Mountain: Definitive Edition"; h.openCardOptions(); run(30); shot("menu6-square"); press(B::B); CHECK(!h.m_cardOptOpen);
    h.m_cardOptSystem = true; h.fill = [&](CardsHomeActivity& a) { add(a, "Abrir", "play", 0, false, true); add(a, "Recibir: Activado", "download", 3); add(a, "Mover", "arrows", 1).about = "Cambia su lugar en la fila"; add(a, "Ícono", "copy", 2).picture = 1; add(a, "Fondo", "sun", 2).picture = 3; }; h.openCardOptions(); CHECK(h.m_cardOptTabs.size() == 3); run(30); shot("menu7-tile");
    std::printf(bad ? "%d wrong\n" : "all good\n", bad); return bad ? 1 : 0; }
