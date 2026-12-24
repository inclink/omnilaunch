// The real viewer of the Gallery (CardsViewer.cpp) on the PC (test.sh).
#include "cards/CardsHomeActivity.hpp"
#define PADS_FONT "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL
#define CardsChrome PadsChrome
#include "../pads_test/draw.hpp"
#undef CardsChrome
using namespace cards; using B = nxui::Button; using Player = switchu::video::VideoPlayer;
static nxui::Rect g_last; // where the last picture was drawn
void cards::CardsChrome::drawCover(nxui::Renderer& r, const nxui::Texture* t, const nxui::Rect& d, float rad, const nxui::Color& k) {
    g_last = d; const double w = t->width(), h = t->height(), z = std::max(d.width / w, d.height / h);
    cairo_save(r.c); r.rr(d, rad); cairo_clip(r.c); cairo_translate(r.c, d.x + (d.width - w * z) / 2, d.y + (d.height - h * z) / 2); cairo_scale(r.c, z, z); cairo_set_source_surface(r.c, t->s, 0, 0); cairo_paint_with_alpha(r.c, k.a); cairo_restore(r.c); }
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
static cairo_surface_t* art(int w, int h, float hue) { auto* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h); nxui::Renderer r; r.c = cairo_create(s); const float W = float(w), H = float(h);
    r.drawGradientRect({0, 0, W, H}, {.95f, .5f + hue * .4f, .3f + hue * .6f, 1}, {.6f - hue * .5f, .2f, .4f + hue * .3f, 1}); r.drawCircle({W * .7f, H * .3f}, H * .12f, {1, 1, .85f, 1}); r.drawTriangle({0, H}, {W * .7f, H}, {W * .35f, H * .5f}, {.2f, .1f, .3f, 1}); r.drawRoundedRectOutline({4, 4, W - 8, H - 8}, {1, 1, 1, .8f}, 0, 4); cairo_destroy(r.c); return s; }
int main(int, char** v) {
    const std::string out = v[1]; CardsHomeActivity h; h.m_shareAlbumMode = true; Player::frame.s = art(1280, 720, .9f);
    for (int i = 0; i < 8; ++i) { CardsHomeActivity::ShareShot s; s.path = "x"; s.video = i == 2 || i == 3 || i == 6; s.name = "2026122413000000-0123456789ABCDEF0123456789ABCDEF.jpg"; h.m_shots.push_back(s); if (i != 6) h.m_shareThumbs[i].tex = std::make_unique<nxui::Texture>(nxui::Texture{{i == 4 ? art(180, 320, .5f) : art(320, 180, i / 7.f)}}); }
    h.m_shots[7].path = "bad"; h.m_shots[7].video = true; h.m_shareStage = 0;
    int loadIn = -1; float jump = 0, lastX = 0; bool watch = false;
    const auto draw = [&](const std::string& name) { auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); r.drawRect({0, 0, 1280, 720}, {.05f, .06f, .09f, 1});
        for (int i = 0; i < 8; ++i) if (i != h.m_sharePreviewDrawIndex) { const auto t = h.shareTileRect(i, 0); auto& th = h.m_shareThumbs[i]; if (th.tex) CardsChrome::drawCover(r, th.tex.get(), t, 12, {1, 1, 1, 1}); else r.drawRoundedRect(t, {.14f, .16f, .21f, 1}, 12); }
        g_last = {}; h.drawViewer(r, 1); if (!name.empty()) cairo_surface_write_to_png(s, (out + "/" + name + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); };
    // The full photo arrives six frames after it is asked for.
    const auto frame = [&](nxui::Input in = {}) { h.m_time += 1 / 60.f; h.m_app.in = in; if (h.m_sharePreviewDrawIndex >= 0) h.handleViewerInput();
        if (h.m_sharePreviewJobIndex >= 0 && loadIn < 0) loadIn = 6; if (loadIn >= 0 && loadIn-- == 0) { if (h.m_sharePreviewJobIndex >= 0 && h.m_sharePreviewJobIndex == h.m_sharePreview) h.m_sharePreviewTex = std::make_unique<nxui::Texture>(nxui::Texture{{h.m_sharePreview == 4 ? art(720, 1280, .5f) : art(1280, 720, h.m_sharePreview / 7.f)}}); h.m_sharePreviewJobIndex = -1; }
        if (h.m_galleryVideoPlayer) h.m_galleryVideoPlayer->tick(1 / 60.f); h.updateViewer(1 / 60.f); };
    const auto run = [&](int n) { for (int i = 0; i < n; ++i) { frame(); draw(""); } };
    const auto press = [&](B b) { nxui::Input in; in.down = std::uint64_t(b); frame(in); };
    const auto drag = [&](float x0, float y0, float x1, float y1) { nxui::Input in; in.x = x0; in.y = y0; in.pressed = in.touching = true; frame(in); in.pressed = false; for (int i = 1; i <= 10; ++i) { in.x = x0 + (x1 - x0) * i / 10; in.y = y0 + (y1 - y0) * i / 10; frame(in); } in.touching = false; in.up = true; frame(in); };
    const auto tap = [&](float x, float y) { drag(x, y, x, y); };
    const auto whole = [&] { draw(""); return std::abs(g_last.x) < .5f && std::abs(g_last.y) < .5f && std::abs(g_last.width - 1280) < .5f && std::abs(g_last.height - 720) < .5f; };
    // In: it grows without a jump, and then it is the whole screen with nothing on it.
    h.openSharePreview(1); float w = 0; for (int i = 0; i < 25; ++i) { frame(); draw(i == 6 ? "view0-in" : ""); CHECK(g_last.width >= w - .01f); CHECK(g_last.width - w < 300); w = g_last.width; }
    CHECK(whole() && h.viewerCovers() && h.m_viewBarK == 0); draw("view1-photo");
    press(B::A); run(15); CHECK(h.m_viewBarK == 1); draw("view2-photo-buttons"); run(200); CHECK(h.m_viewBarK == 0);
    // Along the row, also quickly and with the finger.
    press(B::DRight); CHECK(h.m_sharePreview == 2 && !h.m_galleryVideoPlayer); run(5); draw("view3-next"); run(30); CHECK(h.m_galleryVideoPlayer && Player::alive == 1 && h.m_audio.paused && h.m_audio.source); CHECK(whole()); draw("view4-video");
    press(B::A); CHECK(h.m_galleryVideoPlayer->paused); run(12); draw("view5-video-paused"); press(B::R); CHECK(h.m_galleryVideoPlayer->at > 5); tap(640, 657); CHECK(std::abs(h.m_galleryVideoPlayer->at - 10) < .1); tap(640, 360); CHECK(!h.m_galleryVideoPlayer->paused);
    press(B::DRight); press(B::DLeft); CHECK(h.m_sharePreview == 2); run(40); CHECK(!h.m_galleryVideoPlayer->paused && h.m_galleryVideoPlayer->at > 9 && Player::alive == 1); // the same one goes on
    press(B::DRight); run(40); CHECK(h.m_sharePreview == 3 && Player::alive == 1 && h.m_audio.paused); drag(900, 300, 500, 310); CHECK(h.m_sharePreview == 4 && h.m_viewX > .5f); run(40); CHECK(h.m_viewX == 0 && Player::alive == 0 && !h.m_audio.paused); draw("view6-tall"); CHECK(std::abs(g_last.height - 720) < 1 && g_last.width < 420);
    drag(500, 300, 540, 300); CHECK(h.m_sharePreview == 4); run(30); CHECK(h.m_viewX == 0); drag(300, 300, 800, 300); CHECK(h.m_sharePreview == 3); press(B::DRight); run(40); CHECK(h.m_sharePreview == 4);
    // Closer, moved, never off its edges; out from there.
    press(B::DRight); run(40); { nxui::Input in; in.ry = 1; for (int i = 0; i < 40; ++i) frame(in); } run(30); CHECK(h.m_shareZoom > 2 && h.m_viewZoom == h.m_shareZoom); { nxui::Input in; in.lx = 1; for (int i = 0; i < 200; ++i) frame(in); } draw("view7-zoom"); CHECK(std::abs(g_last.right() - 1280) < 1); CHECK(h.m_sharePreview == 5);
    press(B::B); CHECK(h.m_sharePreview == -1 && h.m_sharePreviewDrawIndex == 5); w = 1e9f; for (int i = 0; i < 8; ++i) { frame(); draw(i == 6 ? "view8-out" : ""); CHECK(g_last.width <= w); w = g_last.width; } run(20); CHECK(h.m_sharePreviewDrawIndex == -1 && !h.m_sharePreviewTex);
    // A video goes back as it is, and only then it closes and the music comes back.
    h.openSharePreview(6); run(40); CHECK(Player::alive == 1); draw("view9-no-thumb"); press(B::B); CHECK(Player::alive == 1 && h.m_audio.paused); run(20); CHECK(Player::alive == 0 && !h.m_audio.paused);
    h.openSharePreview(7); run(30); CHECK(h.m_sharePreviewFailed && !h.m_audio.paused); draw("view10-failed"); press(B::DRight); CHECK(h.m_sharePreview == 7); press(B::X); CHECK(h.sent == 7); press(B::Minus); CHECK(h.deleted == 7); drag(600, 200, 610, 500); CHECK(h.m_sharePreview == -1); run(30);
    h.m_sharePickBg = 1; h.openSharePreview(0); run(40); CHECK(h.m_viewBarK == 1); draw("view11-pick"); press(B::A); CHECK(h.picked == 0); tap(1200, 46); CHECK(h.picked == 0);
    std::printf(bad ? "%d wrong\n" : "all good\n", bad); return bad ? 1 : 0; }
