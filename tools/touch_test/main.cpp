// The finger from an edge (4.8): what is one and what is not (EdgeSwipe.hpp), and how
// it is seen (CardsSwipe.cpp).
//   bash tools/touch_test/test.sh [folder]
#include "cards/CardsHomeActivity.hpp"
#include "../pads_test/draw.hpp"
#include <functional>
using namespace cards; using E = nxui::EdgeSwipe; static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
static cairo_surface_t* kKept = nullptr;
void nxui::Renderer::drawOffscreenWhole(int, const Rect& r, float rad, const Color& k) { cairo_save(c); rr(r, rad); cairo_clip(c); cairo_translate(c, r.x, r.y); cairo_scale(c, r.width / 1280, r.height / 720); cairo_set_source_surface(c, kKept, 0, 0); cairo_paint_with_alpha(c, k.a); cairo_restore(c); }
struct Seen { int downs = 0, ups = 0, backs = 0, homes = 0; float x0 = -1, y0 = -1, x = 0, y = 0; bool on = false; };
static void frame(E& e, Seen& s, bool on, float x, float y, bool second = false) {
    e.feed(on, x, y, second, 1 / 60.f); if (on && !s.on) { ++s.downs; s.x0 = x; s.y0 = y; } if (!on && s.on) ++s.ups; if (on) { s.x = x; s.y = y; } s.on = on; s.backs += e.back(); s.homes += e.home(); }
static Seen path(E& e, float x0, float y0, float x1, float y1, int n, int stay = 0) {
    Seen s; for (int i = 0; i <= n; ++i) frame(e, s, true, x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n); for (int i = 0; i < stay; ++i) frame(e, s, true, x1, y1); for (int i = 0; i < 5; ++i) frame(e, s, false, x1, y1); return s; }
int main(int, char** v) {
    const std::string out = v[1]; E e; e.allow(true, true); Seen s;
    s = path(e, 4, 300, 260, 320, 15); CHECK(s.backs == 1 && s.homes == 0 && s.downs == 0); // back, and nobody else saw it
    s = path(e, 1276, 300, 1000, 320, 15); CHECK(s.backs == 1 && s.downs == 0);
    s = path(e, 640, 715, 660, 420, 15); CHECK(s.homes == 1 && s.backs == 0 && s.downs == 0);
    s = path(e, 4, 300, 60, 300, 20, 20); CHECK(s.backs == 0 && s.downs == 0); // let go early: nothing
    s = path(e, 640, 716, 640, 640, 20, 20); CHECK(s.homes == 0 && s.downs == 0);
    s = path(e, 4, 300, 70, 300, 4); CHECK(s.backs == 1); // a short, quick one
    { Seen b; for (int i = 0; i <= 12; ++i) frame(e, b, true, 4 + 20.f * i, 300); for (int i = 0; i <= 12; ++i) frame(e, b, true, 244 - 14.f * i, 300); frame(e, b, false, 0, 0); CHECK(b.backs == 0 && b.downs == 0); } // out and in again: it was regretted
    s = path(e, 10, 300, 12, 302, 3); CHECK(s.downs == 1 && s.ups == 1 && s.backs == 0 && s.x0 == 10 && s.y0 == 300); // a tap at the edge arrives, whole
    s = path(e, 10, 300, 10, 300, 40); CHECK(s.downs == 1 && s.ups == 1); // held there too
    s = path(e, 10, 300, 14, 500, 15); CHECK(s.downs == 1 && s.y0 == 300 && s.y == 500 && s.backs == 0); // along it: a list
    s = path(e, 300, 712, 700, 706, 15); CHECK(s.downs == 1 && s.homes == 0 && s.x0 == 300 && s.x == 700);
    s = path(e, 200, 300, 900, 300, 15); CHECK(s.downs == 1 && s.x0 == 200 && s.backs == 0); // not from an edge
    s = path(e, 900, 300, 2, 300, 15); CHECK(s.downs == 1 && s.x == 2 && s.backs == 0); // a slider or the row that ends at the edge
    s = path(e, 640, 200, 640, 718, 15); CHECK(s.downs == 1 && s.homes == 0);
    s = path(e, 6, 714, 200, 700, 15); CHECK(s.backs == 1 && s.homes == 0); s = path(e, 6, 714, 20, 400, 15); CHECK(s.homes == 1 && s.backs == 0); // from the corner, wherever it goes
    { Seen b; for (int i = 0; i < 12; ++i) frame(e, b, true, 10, 300 + i, i > 2); frame(e, b, false, 0, 0); CHECK(b.downs == 1 && b.backs == 0); } // two fingers: a pinch
    e.allow(false, true); s = path(e, 4, 300, 260, 320, 15); CHECK(s.backs == 0 && s.downs == 1 && s.x0 == 4); // on the row, the row has it
    e.allow(true, false); s = path(e, 640, 715, 660, 420, 15); CHECK(s.homes == 0 && s.downs == 1);
    { e.allow(true, true); Seen b; for (int i = 0; i <= 10; ++i) frame(e, b, true, 4 + 20.f * i, 300); e.allow(false, false); for (int i = 0; i < 5; ++i) frame(e, b, true, 220, 300); frame(e, b, false, 0, 0); CHECK(b.backs == 0 && b.downs == 0); } // what it was for is gone
    { e.allow(true, true); Seen b; for (int k = 0; k < 2; ++k) { frame(e, b, true, 10, 300); frame(e, b, false, 0, 0); } for (int i = 0; i < 6; ++i) frame(e, b, false, 0, 0); CHECK(b.downs >= 1 && b.downs == b.ups); }

    CardsHomeActivity h; h.home = cairo_image_surface_create_from_png(v[2]); h.now = cairo_image_surface_create_from_png(v[3]); auto* big = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720);
    const auto draw = [&](const char* name) { nxui::Renderer r; r.c = cairo_create(big); if (!h.drawSwipeHome(r)) h.picture(r, h.now); h.keepSwipePicture(r); h.drawSwipeMark(r); if (name) cairo_surface_write_to_png(big, (out + "/" + name + ".png").c_str()); cairo_destroy(r.c); };
    kKept = h.now; auto& ed = h.m_app.in.e; Seen b; ed.allow(true, true);
    const auto step = [&](bool on, float x, float y, const char* name = nullptr) { frame(ed, b, on, x, y); if (ed.home()) h.m_swipe.awayAt = 0; h.updateSwipe(1 / 60.f); draw(name); };
    for (int i = 0; i <= 24; ++i) step(true, 640 + 4.f * i, 716 - 14.f * i, i == 5 ? "h0" : i == 12 ? "h1" : i == 24 ? "h2" : nullptr); CHECK(h.m_swipe.kept);
    for (int i = 0; i < 40; ++i) step(false, 0, 0, i == 4 ? "h3-leaves" : i == 9 ? "h4-leaves" : i == 16 ? "h5-leaves" : nullptr); CHECK(b.homes == 1 && h.m_swipe.side == E::Side::None);
    for (int i = 0; i <= 14; ++i) step(true, 640, 716 - 7.f * i); for (int i = 0; i < 12; ++i) step(true, 640, 618); float was = h.m_swipe.travel; for (int i = 0; i < 60; ++i) { step(false, 0, 0, i == 3 ? "h6-back" : nullptr); CHECK(h.m_swipe.travel <= was); was = h.m_swipe.travel; } CHECK(b.homes == 1 && h.m_swipe.side == E::Side::None);
    for (int i = 0; i <= 12; ++i) step(true, 3 + 6.f * i, 330 + 2.f * i, i == 6 ? "l0" : i == 12 ? "l1" : nullptr); for (int i = 0; i < 10; ++i) step(true, 75 + 8.f * i, 350, i == 9 ? "l2-ready" : nullptr); for (int i = 0; i < 40; ++i) step(false, 0, 0, i == 3 ? "l3" : nullptr); CHECK(b.backs == 1 && h.m_swipe.side == E::Side::None);
    for (int i = 0; i <= 14; ++i) step(true, 1277 - 10.f * i, 20, i == 14 ? "r0" : nullptr); for (int i = 0; i < 40; ++i) step(false, 0, 0); CHECK(b.backs == 2);
    h.bare = true; for (int i = 0; i <= 14; ++i) step(true, 640, 716 - 12.f * i, i == 14 ? "b0-row" : nullptr); CHECK(!h.m_swipe.kept); for (int i = 0; i < 40; ++i) step(false, 0, 0); CHECK(h.m_swipe.side == E::Side::None);
    std::puts(bad ? "FAILED" : "touch: all good"); return bad; }
