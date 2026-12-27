// The real "what's new" screen (CardsWhatsNew.cpp) with the notes of this version (test.sh).
#include "cards/CardsHomeActivity.hpp"
#undef CardsHomeActivity
#define CardsChrome PadsChrome
#include "../pads_test/draw.hpp"
#undef CardsChrome
void cards::CardsChrome::drawCover(nxui::Renderer&, const nxui::Texture*, const nxui::Rect&, float, const nxui::Color&) {}
using namespace cards; using B = nxui::Button; static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
int main(int, char** v) { const std::string out = v[1]; NewsActivity h;
    const auto draw = [&](const std::string& name) { auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); r.drawGradientRect({0, 0, 1280, 720}, {.13f, .27f, .50f, 1}, {.05f, .09f, .20f, 1}); h.drawWhatsNew(r); if (!name.empty()) cairo_surface_write_to_png(s, (out + "/" + name + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); };
    const auto run = [&](int n, nxui::Input in = {}) { for (int i = 0; i < n; ++i) { h.m_time += 1 / 60.f; h.pumpWhatsNew(); if (h.m_whatsNew.open) h.handleWhatsNewInput(in); draw(""); } };
    h.locked = true; run(30); CHECK(!h.m_whatsNew.open); h.locked = false; run(1); CHECK(h.m_whatsNew.open && h.buzz == 1 && h.sfx == 0 && h.saved == 1 && h.m_core.c.cards.whatsNewSeen == h.m_whatsNew.id);
    run(14); draw("new0-in"); { nxui::Input a; a.down = std::uint64_t(B::A); h.handleWhatsNewInput(a); CHECK(h.m_whatsNew.open); } run(60); draw("new1"); const bool longer = h.m_whatsNew.most > 150; // a round with few news fits whole
    { nxui::Input d; d.down = std::uint64_t(B::DDown); for (int i = 0; i < 30; ++i) h.handleWhatsNewInput(d); run(60); draw("new2-end"); CHECK(std::abs(h.m_whatsNew.scroll - h.m_whatsNew.most) < 1); }
    { nxui::Input t; t.x = 800; t.y = 300; t.pressed = t.touching = true; h.handleWhatsNewInput(t); t.pressed = false; for (int i = 0; i < 12; ++i) { t.y += 25; run(1, t); } t.touching = false; t.up = true; run(1, t); run(60); CHECK(h.m_whatsNew.open && (!longer || h.m_whatsNew.scroll < h.m_whatsNew.most - 100)); }
    { nxui::Input t; t.x = 980; t.y = 618; t.pressed = t.touching = true; h.handleWhatsNewInput(t); t.pressed = false; run(2, t); t.touching = false; t.up = true; run(1, t); CHECK(!h.m_whatsNew.open); } run(40); CHECK(h.m_whatsNew.in == 0);
    { NewsActivity n; n.m_core.c.cards.whatsNewSeen = h.m_whatsNew.id; n.m_time = 5; n.pumpWhatsNew(); CHECK(!n.m_whatsNew.open); NewsActivity f; f.m_core.c.cards.tutorialDone = false; f.m_time = 5; f.pumpWhatsNew(); CHECK(!f.m_whatsNew.open && f.m_core.c.cards.whatsNewSeen > 0); NewsActivity q; q.sound = false; q.m_time = 5; q.pumpWhatsNew(); CHECK(q.m_whatsNew.open && q.sfx == 1); }
    std::printf(bad ? "FAILED\n" : "all good\n"); return bad; }
