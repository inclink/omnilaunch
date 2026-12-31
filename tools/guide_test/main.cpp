// The real Guide (CardsGuide.cpp, with romfs/notes/guia.json) and the real cards
// of the first time (CardsFirstTime.cpp), with their pictures.
#include "cards/CardsHomeActivity.hpp"
#undef CardsHomeActivity
#undef CardsChrome
#define CardsChrome PadsChrome
#define PADS_FONT "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL // the menu's own
#include "../pads_test/draw.hpp"
#undef CardsChrome
void cards::CardsChrome::drawCover(nxui::Renderer& r, const nxui::Texture* t, const nxui::Rect& d, float rad, const nxui::Color& k) { r.drawTextureRounded(t, d, rad, k); }
#define CardsChrome GuideChrome
using namespace cards; using B = nxui::Button; using A = GuideActivity; static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
int main(int, char** v) { const std::string out = v[1];
    static auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720);
    const auto draw = [&](A& h, const std::string& name) { nxui::Renderer r; r.c = cairo_create(s); r.drawRect({0, 0, 1280, 720}, {.10f, .16f, .30f, 1}); h.drawTip(r); h.drawGuide(r); if (!name.empty()) cairo_surface_write_to_png(s, (out + "/" + name + ".png").c_str()); cairo_destroy(r.c); };
    const auto run = [&](A& h, int n) { for (int i = 0; i < n; ++i) { h.m_time += 1 / 60.f; h.pumpTips(); if (h.m_guide.open) h.handleGuideInput(h.m_app.in); else if (h.m_tip.open) h.handleTipInput(h.m_app.in); if (i % 5 == 0 || i > n - 20) draw(h, ""); } };
    const auto press = [&](A& h, B b, int after = 40) { h.m_app.in.down = std::uint64_t(b); if (h.m_guide.open) h.handleGuideInput(h.m_app.in); else if (h.m_tip.open) h.handleTipInput(h.m_app.in); h.m_app.in.down = 0; run(h, after); };
    const auto tap = [&](A& h, float x, float y, float from = -1) { auto& in = h.m_app.in; in.up = true; in.x = x; in.startX = from < 0 ? x : from; in.y = y; if (h.m_guide.open) h.handleGuideInput(in); else h.handleTipInput(in); in.up = false; run(h, 40); };
    // A finger that goes from one place to another in `n` frames, and is let go there.
    const auto slide = [&](A& h, float from, float to, int n, const std::string& halfway = {}) { auto& in = h.m_app.in; in.y = 300;
        for (int i = 0; i <= n; ++i) { in.x = from + (to - from) * i / n; in.touching = true; in.pressed = i == 0; h.m_time += 1 / 60.f; h.handleGuideInput(in); if (i == n / 2 && !halfway.empty()) draw(h, halfway); }
        in.pressed = in.touching = false; in.up = in.slid = true; h.handleGuideInput(in); in.up = in.slid = false; };
    { A h; h.openGuide(); run(h, 40); CHECK(h.m_guide.open && h.m_guide.topics.size() == 12 && h.m_guide.topic == -1); draw(h, "g00-portadas");
      press(h, B::DLeft); CHECK(h.m_guide.focus == 0); press(h, B::DRight); press(h, B::DRight); press(h, B::DRight); press(h, B::DRight); CHECK(h.m_guide.focus == 3); press(h, B::DDown); press(h, B::DDown); CHECK(h.m_guide.focus == 11); press(h, B::DDown); CHECK(h.m_guide.focus == 11); press(h, B::DLeft); press(h, B::DLeft); press(h, B::DLeft); press(h, B::DDown); CHECK(h.m_guide.focus == 12); press(h, B::A); CHECK(h.tours == 1 && !h.m_guide.open); }
    { A h; h.openGuide(); run(h, 40); int n = 0;
      for (int i = 0; i < 12; ++i) { h.pressGuide(i); const int pages = int(h.m_guide.topics[i].pages.size());
          for (int p = 0; p < pages; ++p) { CHECK(h.m_guide.topic == i && h.m_guide.page == p); run(h, 90); char name[40]; std::snprintf(name, 40, "g%02d-%d", i + 1, p); draw(h, name); ++n; press(h, B::A, 5); }
          CHECK(h.m_guide.topic == -1 && h.m_guide.open); run(h, 30); }
      std::printf("%d pages\n", n); tap(h, 200, 200); CHECK(h.m_guide.topic == 0); slide(h, 900, 300, 30, "s0-pasando"); CHECK(h.m_guide.page == 1 && h.m_guide.slide > 400); run(h, 5); draw(h, "s1-sigue"); float was = h.m_guide.slide; run(h, 1); CHECK(h.m_guide.slide < was && h.m_guide.slide > 0); run(h, 60); CHECK(h.m_guide.slide == 0); draw(h, "s2-quieta");
      slide(h, 300, 900, 30); CHECK(h.m_guide.page == 0); run(h, 60); slide(h, 700, 560, 30); CHECK(h.m_guide.page == 0 && h.m_guide.slide < 0); run(h, 60); CHECK(h.m_guide.slide == 0); /* let go early: it stays */ slide(h, 700, 560, 5); CHECK(h.m_guide.page == 1); run(h, 60); /* quick: it turns */ slide(h, 300, 900, 20); run(h, 60); slide(h, 300, 900, 20); CHECK(h.m_guide.page == 0 && h.m_guide.topic == 0); run(h, 60); CHECK(h.m_guide.slide == 0); // before the first there is nothing
      { const int last = int(h.m_guide.topics[0].pages.size()) - 1; while (h.m_guide.page < last) press(h, B::R); slide(h, 700, 300, 20); CHECK(h.m_guide.topic == -1 && h.m_guide.slide == 0); run(h, 40); h.pressGuide(0); run(h, 40); } press(h, B::L); CHECK(h.m_guide.page == 0); press(h, B::R); CHECK(h.m_guide.page == 1); tap(h, 100, 684); CHECK(h.m_guide.topic == -1); press(h, B::B); CHECK(!h.m_guide.open); }
    { A h; h.m_catalog.e[0].app.cart = true; run(h, 200); CHECK(!h.m_tip.open && !h.saved); } // who already had Prisma: none
    { A h; h.m_core.c.cards.tips = 0; run(h, 200); CHECK(!h.m_tip.open); h.m_catalog.e[1].app.cart = true; run(h, 30); CHECK(!h.m_tip.open); run(h, 130); CHECK(h.m_tip.open && h.m_tip.shown == A::TipCart && h.saved == 1); run(h, 30); draw(h, "t0-cartucho"); press(h, B::A); CHECK(!h.m_tip.open && !h.m_guide.open);
      h.m_facts.drive.count = 1; run(h, 300); CHECK(!h.m_tip.open); run(h, 700); CHECK(h.m_tip.open && h.m_tip.shown == A::TipDrive && !h.m_tip.bad && h.asked > 0); draw(h, "t1-disco"); press(h, B::DLeft); press(h, B::A); CHECK(h.m_guide.open && h.m_guide.topics[h.m_guide.topic].id == "drive"); run(h, 30); draw(h, "t1-guia"); press(h, B::B); CHECK(!h.m_guide.open);
      h.m_core.c.receiveInBackground = true; h.sheet = true; run(h, 900); CHECK(!h.m_tip.open); h.sheet = false; run(h, 130); CHECK(h.m_tip.shown == A::TipReceive && h.m_tip.open); draw(h, "t2-recibir"); tap(h, 60, 60); CHECK(h.m_tip.open); for (B b : {B::B, B::DLeft, B::DRight, B::DUp, B::DDown, B::LStickL, B::LStickR, B::X, B::Y, B::Plus, B::L, B::R}) { press(h, b, 5); CHECK(h.m_tip.open); } tap(h, 940, 452); CHECK(!h.m_tip.open);
      h.m_catalog.e[0].isRom = true; h.m_catalog.e[0].romPage = 19; run(h, 900); CHECK(h.m_tip.open && h.m_tip.shown == A::TipDs); draw(h, "t3-ds"); press(h, B::A); h.m_catalog.e[0].romPage = 12; h.m_catalog.e[0].app.titleId = 4; run(h, 900); CHECK(!h.m_tip.open); h.m_catalog.e[0].romPage = 11; h.m_catalog.e[0].app.titleId = 5; run(h, 130); CHECK(h.m_tip.open && h.m_tip.shown == A::TipClassic); draw(h, "t7-clasica"); press(h, B::A);
      h.m_catalog.e[0] = {}; h.m_catalog.e[0].app.titleId = 918; run(h, 900); CHECK(h.m_tip.shown == A::TipTv && h.m_tip.open); draw(h, "t4-tv"); press(h, B::A); h.musicOpen = true; run(h, 900); CHECK(h.m_tip.shown == A::TipMusic && h.m_tip.open); draw(h, "t5-musica"); press(h, B::A); h.musicOpen = false; h.m_shareOpen = true; run(h, 900); CHECK(h.m_tip.shown == A::TipGallery && h.m_tip.open); draw(h, "t6-galeria"); press(h, B::A); CHECK(h.m_core.c.cards.tips == 255); const int n = h.saved; run(h, 900); CHECK(h.saved == n && !h.m_tip.open); }
    { A h; h.m_core.c.cards.tips = 0; h.m_core.c.receiveInBackground = true; run(h, 200); CHECK(!h.m_tip.open); h.m_facts.drive.needsFormat = true; run(h, 130); CHECK(h.m_tip.bad && h.m_tip.open); draw(h, "t1-formato"); }
    std::printf(bad ? "FAILED\n" : "all good\n"); return bad; }
