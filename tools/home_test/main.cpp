#include "cards/CardsHomeActivity.hpp"
#define PADS_FONT "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL
#define CardsChrome PadsChrome
#include "../pads_test/draw.hpp"
#undef CardsChrome
using namespace cards; using B = nxui::Button;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
static std::unique_ptr<nxui::Texture> icon(int i) { auto* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 128, 128); nxui::Renderer r; r.c = cairo_create(s); const auto k = nxui::Color(.5f + .5f * std::sin(i * 1.3f), .5f + .5f * std::sin(i * 2.1f + 2), .5f + .5f * std::sin(i * .7f + 4), 1);
    r.drawRect({0, 0, 128, 128}, k); font(r.c, 60); cairo_set_source_rgb(r.c, 1, 1, 1); cairo_move_to(r.c, 26, 84); cairo_show_text(r.c, std::to_string(i).c_str()); cairo_destroy(r.c); return std::make_unique<nxui::Texture>(nxui::Texture{s}); }
int main(int, char** v) {
    const std::string out = v[1]; CardsHomeActivity h; int games = 30;
    h.m_catalog.fill = [&](int p) { h.m_catalog.e.clear(); const int n = h.m_catalog.lib ? games : 8; for (int i = 1; i <= n; ++i) { CardEntry e; e.app.titleId = std::uint64_t(i + p * 100); e.app.title = "Juego de prueba"; e.icon = icon(i + p * 10); h.m_catalog.e.push_back(std::move(e)); }
        if (!h.m_catalog.lib) { CardEntry e; e.app.titleId = pages::libraryId(); e.app.title = "Biblioteca"; e.icon = icon(0); h.m_catalog.e.push_back(std::move(e)); } };
    h.m_catalog.parked = icon(77);h.m_catalog.fill(0); h.m_calm = 5;
    const auto draw = [&](nxui::Renderer& r) { // as CardsHomeActivity::onRender
        r.drawGradientRect({0, 0, 1280, 720}, {.13f, .27f, .50f, 1}, {.05f, .09f, .20f, 1}); r.setBaseShift(0, 46.f * h.m_tabMove.k); const float a = h.homeShown();
        h.drawRowGhosts(r); if (!h.m_libraryOpen) { r.setOpacity(a * std::clamp(h.m_pageIn / .55f, 0.f, 1.f)); for (int k = h.m_catalog.count(); k-- > 0;) { const int i = k; nxui::Rect b; float c = 0; if (!layout::cardRect(i, h.m_scroll, b, c)) continue; b.x += h.pageSlideX(); h.libraryReturnRect(b); if (h.m_catalog.at(i).app.titleId == pages::libraryId()) h.drawLibraryTile(r, b, "Biblioteca"); else {
                float wake = 1; const float here = h.cardPresence(h.m_catalog.at(i).app, &wake); float fall = 1; if (!h.buildCard(i, b, fall)) continue; const float was = r.op; r.op = was * fall * (.4f + .6f * here); h.drawCard(r, i, b, c * h.buildK(CardsHomeActivity::BuildPart::Focus)); r.op = was; float up = 0, ink = 0; if (h.cardFlight(h.m_catalog.at(i).app, &up, &ink)) { r.op = was * ink; b.y -= b.height * up; h.drawCard(r, i, b, 1); r.op = was; } } } }
        else h.drawLibrary(r);
        r.setOpacity(1); if (a > 0) { r.setOpacity(a); h.drawHintChips(r, ""); if (!h.m_libraryOpen) { const float k = h.buildK(CardsHomeActivity::BuildPart::Info); r.setOpacity(a * k); r.setShift(0, 44 * (1 - k)); h.drawPanel(r); r.setShift(0, 0); } r.setOpacity(1); h.drawBuildShine(r); } r.setBaseShift(0, 0); h.drawEject(r); CHECK(r.op == 1.f); };
    const auto tick = [&] { h.m_time += 1 / 60.f; h.m_calm += 1 / 60.f; if (h.m_pageIn < 1) h.m_pageIn = std::min(1.f, h.m_pageIn + 1 / 30.f); h.updateLibraryOut(); h.updateTabMove(1 / 60.f); };
    // `n` pictures, one every `every` frames, in one sheet.
    const auto strip = [&](const std::string& name, int n, int every) { const int W = 640, H = 360, across = 3; auto* big = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W * across, H * ((n + across - 1) / across)); auto* bc = cairo_create(big);
        for (int i = 0; i < n * every; ++i) { auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); draw(r); cairo_destroy(r.c); if (i % every == 0) { const int k = i / every; cairo_save(bc); cairo_translate(bc, k % across * W, k / across * H); cairo_scale(bc, .5, .5); cairo_set_source_surface(bc, s, 0, 0); cairo_paint(bc); cairo_restore(bc); } cairo_surface_destroy(s); tick(); }
        cairo_surface_write_to_png(big, (out + "/" + name + ".png").c_str()); cairo_destroy(bc); cairo_surface_destroy(big); };
    const auto press = [&](B b) { h.in.down = static_cast<std::uint64_t>(b); h.handleLibraryInput(); h.in.down = 0; };
    // A program left open: the red Close, which goes softly.
    strip("0-home", 1, 30); CHECK(h.m_closeK == 0.f && h.m_closeHit.width == 0.f);
    h.m_selected = 0; h.m_scroll = 0; h.m_tour.buildAt = h.m_time; strip("0-build", 12, 20); h.m_tour.buildAt = -1; // the end of the welcome
    h.m_selected = 2; h.m_scroll = 2; h.running = 3; h.m_panelZone = true; h.m_panelIndex = 4; strip("1-open", 3, 12); CHECK(h.m_closeK > .9f && h.m_closeHit.width > 80.f && h.canCloseChosen()); h.m_panelZone = false; h.running = 0; strip("2-closing", 3, 6); CHECK(!h.canCloseChosen() && h.m_closeHit.width == 0.f); for (int i = 0; i < 40; ++i) strip("x", 1, 1); CHECK(h.m_closeK == 0.f);
    layout::g_view = layout::View::List; h.running = 3; strip("3-open-list", 1, 40); CHECK(h.m_closeHit.right() < layout::kListX - 20.f); layout::g_view = layout::View::Icons; h.running = 0; strip("x", 1, 40);
    // Tabs.
    h.leaveRow(1); h.m_page = 1; h.m_catalog.setPage(1, h.m_core.c); h.m_selected = 0; h.m_scroll = 0; h.m_pageIn = 0; h.m_pageDir = 1; h.m_detailChangedAt = h.m_time; strip("4-tab", 9, 4); CHECK(h.m_rowGhosts.empty() && h.pageSlideX() == 0.f);
    h.m_page = 0; h.m_catalog.setPage(0, h.m_core.c); strip("x", 1, 60);
    // 4.5: ZL + ZR lift the tab, ZL / ZR carry it, both again put it down.
    {
        const auto tabs = [&](std::uint64_t down, std::uint64_t held, int frames) { h.in.down = down; h.in.holding = held; h.handleTabButtons(); h.in.down = 0; for (int i = 0; i < frames; ++i) { h.m_time += 1 / 60.f; h.updateTabMove(1 / 60.f); h.handleTabButtons(); } h.in.holding = 0; };
        const auto L = static_cast<std::uint64_t>(B::ZL), R = static_cast<std::uint64_t>(B::ZR); auto& order = h.m_core.c.cards.order; using V = std::vector<int>;
        h.m_time += 1; tabs(R, R, 3); CHECK(h.m_page == 0); tabs(0, 0, 3); CHECK(h.m_page == 1); // alone, a moment later
        tabs(R, R, 0); tabs(R, R, 8); CHECK(h.m_page == 2); tabs(L, 0, 8); CHECK(h.m_page == 4); // two quick ones: none is lost
        h.m_page = 0; tabs(L | R, L | R, 5); CHECK(!h.m_tabMove.on && !h.toast.empty()); strip("4a-no", 6, 3); CHECK(std::abs(h.tabShake()) < 7.f); // Games stays first
        h.m_page = 4; h.m_time += 1; tabs(L, L, 2); tabs(R, L | R, 0); CHECK(h.m_tabMove.on && h.m_page == 4); strip("4b-lift", 12, 3); // two frames apart
        tabs(R, 0, 6); CHECK((order == V{0, 1, 2, 4, 3})); strip("4c-carry", 9, 3); tabs(R, 0, 6); tabs(R, 0, 6); CHECK((order == V{0, 1, 2, 3, 4})); // the end: it stays
        const auto step = [&](B b) { h.in.down = static_cast<std::uint64_t>(b); h.handleTabButtons(); h.in.down = 0; for (int i = 0; i < 6; ++i) { h.m_time += 1 / 60.f; h.updateTabMove(1 / 60.f); } };
        step(B::DLeft); CHECK((order == V{0, 1, 2, 4, 3})); step(B::LStickR); CHECK((order == V{0, 1, 2, 3, 4})); // the D-pad and the stick too
        h.m_time += 1; tabs(L, L, 7); tabs(R, L | R, 0); CHECK(!h.m_tabMove.on && (order == V{0, 1, 2, 3, 4})); strip("4d-drop", 12, 3); // late: the step is undone
        h.m_page = 1; h.m_time += 1; tabs(R, R, 7); CHECK(h.m_page == 2); tabs(L, L | R, 0); CHECK(h.m_tabMove.on && h.m_page == 1); h.in.down = static_cast<std::uint64_t>(B::B); h.handleTabButtons(); h.in.down = 0; CHECK(!h.m_tabMove.on);
        strip("x", 1, 90); CHECK(h.m_tabMove.k == 0.f && h.m_tabMove.seats.empty() && h.m_tabMove.up == 0.f && h.tabRoom(80.f, true) == 80.f); order = {0, 1, 4, 2, 3}; h.m_page = 0; h.m_waitRelease = false;
    }
    // Into the library, its orders, and back.
    h.m_selected = 5; h.m_scroll = 5; h.openLibrary(false); strip("5-library-in", 9, 6); strip("x", 1, 30);
    nxui::Rect r; CHECK(h.libraryCellRect(0, r) && std::abs(h.m_libShown.front().second.width - layout::kLibTile) < .01f);
    press(B::Y); CHECK(h.m_core.c.cardsSort == 1 && !h.m_sortLeaving.empty()); { const auto id = h.m_libShown.front().first; const auto was = h.m_sortFrom.at(id); draw(*[&] { static nxui::Renderer q; q.c = cairo_create(cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720)); return &q; }()); for (const auto& [i2, b] : h.m_libShown) if (i2 == id) CHECK(std::abs(b.x - was.x) < 2.f && std::abs(b.y - was.y) < 2.f); }
    strip("6-sort", 9, 5); press(B::Y); strip("x", 1, 12); press(B::Y); strip("x", 1, 60); CHECK(h.m_core.c.cardsSort == 0); for (int i = 0; i < 6; ++i) { CHECK(h.libraryCellRect(i, r)); CHECK(std::abs(h.m_libShown[std::size_t(i)].second.x - r.x) < .01f); }
    press(B::B); CHECK(h.m_libraryOpen); strip("7-library-out", 12, 5); CHECK(!h.m_libraryOpen && h.homeShown() == 1.f);
    // A game card pulled out: it springs out of its tile, which stays see-through;
    // the same with one that is installed too, and with its tile out of sight.
    h.m_selected = 0; h.m_scroll = 0; auto& card = h.m_catalog.at(0).app; card.cart = true; strip("x", 1, 2); card.in = card.opens = false; h.startEject(card.titleId); float low = 1, high = 0; strip("8-eject", 12, 8); CHECK(h.m_eject.id == 0); float w = 1; CHECK(h.cardPresence(card, &w) == 0.f); float u, k; CHECK(!h.cardFlight(card, &u, &k));
    card.cart = false; h.startEject(card.titleId); strip("8b-eject-installed", 6, 12); h.startEject(4242); strip("8c-eject-hidden", 6, 12); card.cart = true; card.in = card.opens = true; strip("9-insert", 12, 6); CHECK(h.cardPresence(card, &w) == 1.f);
    // Jelly: a hair past its size, no more, and at rest at the end.
    for (float t = 0; t < 1; t += .01f) { nxui::Rect j{0, 0, 100, 100}; motion::jelly(j, t, .2f); low = std::min({low, j.width / 100, j.height / 100}); high = std::max({high, j.width / 100, j.height / 100}); } std::printf("jelly %.3f to %.3f\n", low, high); CHECK(high > 1.01f && high < 1.06f && low > .75f);
    std::printf(bad ? "%d wrong\n" : "all good\n", bad); return bad ? 1 : 0; }
