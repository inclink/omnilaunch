// The real welcome (CardsTour.cpp) from beginning to end, with its pictures, and
// the package (core/SharePack.cpp) made from a real ZIP (test.sh).
#include "cards/CardsHomeActivity.hpp"
#undef CardsHomeActivity
#define CardsChrome PadsChrome
#include "../pads_test/draw.hpp"
#undef CardsChrome
#include "core/SharePack.hpp"
#include <sstream>
void cards::CardsChrome::drawCover(nxui::Renderer&, const nxui::Texture*, const nxui::Rect&, float, const nxui::Color&) {}
using namespace cards; using B = nxui::Button; static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
struct cards::TourActivity::TourJob { int n = 0; bool stop = false; }; struct cards::TourActivity::PackJob {};
bool TourActivity::tourRehearsal() const { return trial; }
std::vector<TourActivity::Tour::Fact> TourActivity::tourFacts() { auto& t = nxui::I18n::instance(); return {{"gear", t.tr("cards.tour_f_system"), "Versi\xC3\xB3n del sistema 22.5.0  \xC2\xB7  Atmosphere 1.12.2", true}, {"prisma", "Prisma HOME 3.9", t.tr("cards.tour_f_whole"), true}, {"microsd", t.tr("cards.tour_f_card"), "115.0 GB " + t.tr("cards.tour_f_free"), true}, {"gamecard", t.tr("cards.tour_f_cart"), t.tr("cards.tour_f_nokeys"), false}}; }
std::vector<TourActivity::Tour::Item> TourActivity::tourItems() { std::vector<Tour::Item> o; const char* n[][2] = {{"SNES", "../consoles/snes"}, {"Game Boy Advance", "../consoles/gameboy_advance"}, {"Nintendo 64", "../consoles/nintendo_64"}, {"PlayStation", "../consoles/psx"}, {"PSP", "../consoles/psp"}, {"Sega", "../consoles/genesis"}, {"Arcade", "../consoles/arcade"}, {"Navegador web", "browser"}, {"TikTok", "play"}};
    for (auto& e : n) { Tour::Item i{e[0], e[1], "u", "d", 11}; i.want = o.size() < 8; o.push_back(i); } return o; }
void TourActivity::startTourDownloads() { ++downloads; m_tourJob = std::make_shared<TourJob>(); m_tour.busy = true; m_tour.count = 8; } void TourActivity::cancelTourDownloads() { m_tourJob->stop = true; }
void TourActivity::pollTour() { if (!m_tourJob) return; auto& j = *m_tourJob; ++j.n; m_tour.done = m_tour.current = j.n / 20; m_tour.fraction = (j.n % 20) / 20.f;
    if (!j.stop && j.n < 160) { m_tour.items[j.n / 20].bad = false; return; } for (int i = 0; i < 8; ++i) { auto& it = m_tour.items[i]; const bool ok = j.n / 20 > i && !(downloads == 1 && i == 3); it.have |= ok; it.bad = !it.have && !j.stop; } m_tour.failed = !j.stop && downloads == 1; m_tour.busy = false; m_tour.current = -1; m_tour.focus = 9; m_tourJob.reset(); }
bool TourActivity::turnTourPanelOn() { m_tour.panelOn = true; m_tour.restart = !m_tour.rehearsal; return true; } void TourActivity::endRehearsal() { ++ended; }
int main(int, char** v) { const std::string out = v[1];
    const auto draw = [&](TourActivity& h, const std::string& name) { auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); r.drawGradientRect({0, 0, 1280, 720}, {.13f, .27f, .50f, 1}, {.05f, .09f, .20f, 1}); h.drawTour(r); if (!name.empty()) cairo_surface_write_to_png(s, (out + "/" + name + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); };
    const auto run = [&](TourActivity& h, int n) { for (int i = 0; i < n; ++i) { h.m_time += 1 / 60.f; h.pumpTour(); if (h.m_tour.open && !h.wifiShown) h.handleTourInput(h.m_app.in); draw(h, ""); } };
    const auto press = [&](TourActivity& h, B b) { h.m_app.in.down = std::uint64_t(b); h.handleTourInput(h.m_app.in); h.m_app.in.down = 0; run(h, 40); };
    using T = TourActivity::Tour;
    { TourActivity h; h.locked = true; run(h, 30); CHECK(!h.m_tour.open); h.locked = false; run(h, 60); CHECK(h.m_tour.open && h.m_tour.step == T::Hello); draw(h, "1-hello");
      press(h, B::B); CHECK(h.m_tour.step == T::Hello); press(h, B::A); CHECK(h.m_tour.step == T::Internet && h.m_core.c.cards.tourStep == 1); draw(h, "2-net-off");
      press(h, B::A); CHECK(h.wifi == 1 && h.m_tour.step == T::Internet); h.wifiShown = false; h.m_status.wifiBars = 3; run(h, 60); draw(h, "3-net-on");
      press(h, B::X); CHECK(h.wifi == 2); h.wifiShown = false; run(h, 30); press(h, B::A); CHECK(h.m_tour.step == T::Console); draw(h, "4-console"); press(h, B::A); CHECK(h.m_tour.step == T::Extras && h.m_tour.focus == 9); draw(h, "5-extras");
      press(h, B::DUp); CHECK(h.m_tour.focus == 8); press(h, B::A); CHECK(h.m_tour.items[8].want); press(h, B::A); CHECK(!h.m_tour.items[8].want); press(h, B::DUp); CHECK(h.m_tour.focus == 6); press(h, B::DRight); CHECK(h.m_tour.focus == 7); draw(h, "6-extras-focus"); press(h, B::Plus); CHECK(h.downloads == 1 && h.m_tour.busy); draw(h, "7-downloading");
      press(h, B::X); CHECK(h.m_tour.busy); run(h, 200); CHECK(!h.m_tour.busy && h.m_tour.failed && h.m_tour.items[3].bad && h.m_tour.items[0].have); draw(h, "8-one-failed"); CHECK(h.tourMegabytes() == 11);
      press(h, B::A); CHECK(h.downloads == 2); run(h, 200); CHECK(h.tourMegabytes() == 0); press(h, B::A); CHECK(h.m_tour.step == T::Panel); draw(h, "9-panel"); press(h, B::A); CHECK(h.m_tour.step == T::Ready && h.m_tour.restart); draw(h, "10-ready"); press(h, B::A); CHECK(!h.m_tour.open && h.reboots == 1 && h.m_core.c.cards.tutorialDone && h.m_core.c.cards.whatsNewSeen == 117 && h.m_core.c.cards.tourStep == 0); run(h, 60); CHECK(!h.m_tour.open); }
    { TourActivity h; h.trial = true; h.m_status.wifiBars = 3; run(h, 60); CHECK(h.m_tour.rehearsal); draw(h, "11-trial"); press(h, B::A); CHECK(!h.tourOnline()); press(h, B::A); h.wifiShown = false; run(h, 5); CHECK(h.tourOnline()); press(h, B::A); press(h, B::A); press(h, B::A); CHECK(h.m_tour.busy); press(h, B::B); run(h, 5); CHECK(!h.m_tour.busy && !h.m_tour.failed && h.m_tour.step == T::Extras); press(h, B::X); press(h, B::A); draw(h, "12-trial-ready"); press(h, B::A); CHECK(h.ended == 1 && h.reboots == 0); }
    { TourActivity h; h.m_core.c.cards.tourStep = 3; run(h, 60); CHECK(h.m_tour.step == T::Extras); CHECK(h.tourButtons().first == nxui::I18n::instance().tr("cards.tour_go_net")); press(h, B::A); CHECK(h.m_tour.step == T::Internet); } // turned off halfway; no network
    { TourActivity h; run(h, 60); press(h, B::X); CHECK(h.m_tour.step == T::Ready); press(h, B::A); CHECK(h.m_core.c.cards.tutorialDone && !h.reboots); }
    { TourActivity h; h.m_core.c.cards.whatsNewSeen = 100; run(h, 60); CHECK(!h.m_tour.open); } // somebody who already used it
    { const std::string zip = out + "/pack.zip"; std::string e; CHECK(sharepack::missing(sharepack::names(zip)).empty());
      const std::string look = sharepack::lookOf(R"({"steamGridDbApiKey":"SECRET","waveColor":2,"favorites":["0100"],"cards":{"accent":5,"friendCode":"SECRET","friends":["SECRET x"],"wallpaper":"sdmc:/Prisma HOME/Imagenes/SECRET.png","sort":3,"gamesOrder":["SECRET"],"tutorialDone":true,"whatsNewSeen":116}})");
      CHECK(look.find("SECRET") == std::string::npos && look.find("\"accent\": 5") != std::string::npos && look.find("waveColor") != std::string::npos && look.find("tutorialDone") == std::string::npos && look.find("whatsNewSeen") == std::string::npos && look.find("sort") == std::string::npos);
      CHECK(sharepack::lookOf(R"({"cards":{"wallpaper":"waves","sort":1}})").find("waves") != std::string::npos); CHECK(sharepack::lookOf("{oops").empty());
      const auto before = sharepack::names(zip).size(); CHECK(sharepack::append(zip, {{"LEEME Prisma HOME.txt", sharepack::readMe("3.9")}, {sharepack::kLookInZip, look}}, e)); CHECK(sharepack::names(zip).size() == before + 2);
      std::ofstream(out + "/cut.zip") << "PK nothing"; CHECK(!sharepack::append(out + "/cut.zip", {}, e)); CHECK(sharepack::missing({"a"}) != ""); }
    std::printf(bad ? "FAILED\n" : "all good\n"); return bad; }
