// The real welcome (CardsTour.cpp) from beginning to end, with its pictures, and
// the package (core/SharePack.cpp) made from a real ZIP (test.sh).
#include "cards/CardsHomeActivity.hpp"
#undef CardsHomeActivity
#undef CardsChrome
#define CardsChrome PadsChrome
#define PADS_FONT "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL // the menu's own
#include "../pads_test/draw.hpp"
#undef CardsChrome
#include "core/SharePack.hpp"
#include <sstream>
void cards::CardsChrome::drawCover(nxui::Renderer& r, const nxui::Texture* t, const nxui::Rect& d, float rad, const nxui::Color& k) { r.drawTextureRounded(t, d, rad, k); }
#define CardsChrome TourChrome
using namespace cards; using B = nxui::Button; static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
struct cards::TourActivity::PackJob {};
bool TourActivity::tourRehearsal() const { return trial; }
static bool lost = false; static int shows = 0;
std::vector<TourActivity::Tour::Fact> TourActivity::tourFacts() { auto& t = nxui::I18n::instance(); return {{"prisma", "Prisma HOME 4.0", t.tr("cards.tour_f_lost") + " overlay/main", !lost}, {"microsd", t.tr("cards.tour_f_card"), "1.2 GB " + t.tr("cards.tour_f_low"), !lost}, {"warning", t.tr("cards.check_patches"), t.tr("cards.check_patches_none"), !lost}, {"warning", t.tr("cards.tour_f_system"), "Firmware 23.6.0  ·  Atmosphère 1.12.2. " + t.tr("cards.check_ams_old"), !lost}, {"gamecard", t.tr("cards.tour_f_cart"), t.tr("cards.tour_f_nokeys"), false}}; }
void TourActivity::endRehearsal() { ++ended; }
int main(int, char** v) { const std::string out = v[1];
    const auto draw = [&](TourActivity& h, const std::string& name) { static auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); r.drawRect({0, 0, 1280, 720}, {.3f, 0, 0, 1}); if (h.tourCovers()) h.drawTourGround(r); h.drawTour(r); if (!name.empty()) cairo_surface_write_to_png(s, (out + "/" + name + ".png").c_str()); cairo_destroy(r.c); };
    const auto run = [&](TourActivity& h, int n, const char* film = nullptr, int each = 0) { for (int i = 0; i < n; ++i) { h.m_time += 1 / 60.f; h.pumpTour(); if ((h.tourCovers() || h.tourBuilding()) && !h.wifiShown) h.handleTourInput(h.m_app.in); if (i % 10 == 0) draw(h, ""); if (film && i % each == 0) draw(h, std::string(film) + "-" + std::to_string(100 + i / each)); } };
    const auto press = [&](TourActivity& h, B b, int after = 45) { h.m_app.in.down = std::uint64_t(b); h.handleTourInput(h.m_app.in); h.m_app.in.down = 0; run(h, after); };
    const auto tap = [&](TourActivity& h, float x, float y, float from = -1) { h.m_app.in.up = true; h.m_app.in.x = x; h.m_app.in.startX = from < 0 ? x : from; h.m_app.in.y = y; h.handleTourInput(h.m_app.in); h.m_app.in.up = false; run(h, 45); };
    using T = TourActivity::Tour;
    { TourActivity h; h.overlay = true; h.running = false; h.m_time = 0; h.locked = true; run(h, 30); CHECK(!h.m_tour.open && h.tourCovers()); h.locked = false; run(h, 2); CHECK(h.m_tour.open && h.m_tour.step == T::Hello); run(h, 350, "00-hola", 25); CHECK(h.m_tour.step == T::Hello); press(h, B::B); CHECK(h.m_tour.step == T::Hello); draw(h, "01-hola");
      press(h, B::A); CHECK(h.m_tour.step == T::Internet && h.m_core.c.cards.tourStep == T::Internet && h.m_tour.path.size() == 10); draw(h, "02-internet");
      press(h, B::A); CHECK(h.wifi == 1 && h.m_tour.step == T::Internet); h.wifiShown = false; h.m_status.wifiBars = 3; run(h, 60); draw(h, "03-conectada");
      press(h, B::A); CHECK(h.m_tour.step == T::Try); draw(h, "04-prueba"); press(h, B::A); CHECK(h.m_tour.step == T::Try); press(h, B::DRight, 10); press(h, B::DRight, 20); draw(h, "05-prueba-bien"); run(h, 60); CHECK(h.m_tour.lesson == 1); press(h, B::ZR, 8); run(h, 80); CHECK(h.m_tour.lesson == 2 && h.m_tour.tab == 1); draw(h, "06-prueba-mas"); press(h, B::Plus, 40); draw(h, "07-opciones"); run(h, 90); CHECK(h.m_tour.lesson == 3); draw(h, "08-prueba-lista"); press(h, B::B); CHECK(h.m_tour.step == T::Try && !h.m_tour.options);
      h.m_app.in.down = std::uint64_t(B::A); h.handleTourInput(h.m_app.in); h.m_app.in.down = 0; run(h, 12); draw(h, "09-entre-dos"); run(h, 40); CHECK(h.m_tour.step == T::Games); run(h, 60, "10-juegos", 70); run(h, 160); draw(h, "11-juegos"); run(h, 180); draw(h, "12-juegos"); run(h, 190); draw(h, "12b-juegos");
      press(h, B::A); CHECK(h.m_tour.step == T::Classics); run(h, 40); draw(h, "13-clasicas");
      press(h, B::A, 20); CHECK(h.m_tour.step == T::Native); draw(h, "14-nativos-suben"); run(h, 120); draw(h, "14b-nativos"); press(h, B::A, 30); CHECK(h.m_tour.step == T::Ports); draw(h, "15-ports-suben"); run(h, 140); draw(h, "15b-ports");
      press(h, B::A); CHECK(h.m_tour.step == T::More); draw(h, "16-mas"); press(h, B::A); CHECK(h.m_tour.step == T::Panel); run(h, 60); draw(h, "17-panel"); press(h, B::A); CHECK(h.m_tour.step == T::Ready && h.m_tour.restart); draw(h, "18-listo");
      press(h, B::A, 30); CHECK(h.reboots == 1 && h.m_core.c.cards.tutorialDone && h.m_core.c.cards.tourBuild && h.m_core.c.cards.whatsNewSeen == 117 && h.m_core.c.cards.tourStep == 0 && h.m_core.c.cards.tips == 0);
      TourActivity k; k.m_core.c = h.m_core.c; k.locked = true; k.m_time = 0; run(k, 200); CHECK(k.tourCovers() && !k.m_tour.open && k.m_tour.buildAt < 0 && !k.m_core.c.cards.tourBuild); k.locked = false; k.m_catalog.load = true; run(k, 120); CHECK(k.m_tour.buildAt < 0 && k.tourCovers()); k.m_catalog.load = false; run(k, 2); CHECK(k.m_tour.buildAt >= 0 && !k.tourCovers() && k.tourBuilding()); nxui::Rect r{60, 100, 164, 164}; float ink = 0; CHECK(!k.buildCard(0, r, ink)); CHECK(k.buildK(TourActivity::BuildPart::Info) == 0); run(k, 260); CHECK(k.m_tour.landed == 4 && !k.tourBuilding() && k.buildK(TourActivity::BuildPart::Info) == 1); run(k, 60); CHECK(!k.tourCovers() && !k.m_tour.open); }
    { TourActivity h; h.m_core.c.cards.tourBuild = false; h.m_catalog.e = {{true}}; h.m_status.wifiBars = 3; h.overlay = true; run(h, 30); press(h, B::A); press(h, B::A); CHECK(h.m_tour.step == T::Try && h.m_tour.path.size() == 9); // short: the network is there
      tap(h, 900, 330, 1000); CHECK(h.m_tour.pick == 1); tap(h, 700, 300); CHECK(h.m_tour.pick == 2); run(h, 60); CHECK(h.m_tour.lesson == 1); tap(h, 500, 210); run(h, 60); CHECK(h.m_tour.lesson == 2); tap(h, 480, 500); run(h, 90); CHECK(h.m_tour.lesson == 3); tap(h, 640, 615); CHECK(h.m_tour.step == T::Games); tap(h, 100, 690); CHECK(h.m_tour.step == T::Try); tap(h, 1180, 690); CHECK(h.m_tour.step == T::Ready); draw(h, "20-omitido"); press(h, B::B); CHECK(h.m_tour.step == T::Panel); press(h, B::A); CHECK(!h.m_tour.restart); press(h, B::A, 40); CHECK(!h.m_tour.open && h.page == 2 && h.tourBuilding()); press(h, B::A, 2); CHECK(!h.tourBuilding() && !h.reboots); }
    { TourActivity h; h.overlay = true; h.m_core.c.cards.tourStep = T::Panel; run(h, 100); run(h, 200); draw(h, "17b-aviso"); press(h, B::DRight); CHECK(h.m_core.c.cards.noticesTop && h.m_tour.step == T::Panel); run(h, 40); draw(h, "17c-isla"); run(h, 200); draw(h, "17d-isla"); run(h, 216); draw(h, "17e-volumen"); run(h, 216); draw(h, "17f-encendido"); tap(h, 760, 505); CHECK(!h.m_core.c.cards.noticesTop); }
    { TourActivity h; h.trial = true; h.m_status.wifiBars = 3; h.overlay = true; run(h, 400); press(h, B::A); CHECK(h.m_tour.rehearsal && h.m_tour.step == T::Internet && !h.tourOnline()); draw(h, "21-ensayo"); press(h, B::A); h.wifiShown = false; run(h, 5); CHECK(h.tourOnline()); press(h, B::X); CHECK(h.m_tour.step == T::Ready); draw(h, "22-ensayo-listo"); press(h, B::DLeft); press(h, B::A); CHECK(h.ended == 1 && h.reboots == 0); }
    { TourActivity h; h.trial = true; run(h, 400); press(h, B::A); press(h, B::X); press(h, B::A, 60); CHECK(!h.ended && h.tourBuilding()); run(h, 300); CHECK(!h.tourBuilding() && !h.tourCovers()); }
    { TourActivity h; lost = true; h.m_core.c.cards.tourStep = T::Trouble; run(h, 60); CHECK(h.m_tour.step == T::Trouble); draw(h, "23-falta"); press(h, B::A); CHECK(h.m_tour.step == T::Try); run(h, 600); CHECK(!h.tourButtons().first.empty()); lost = false; } // turned off halfway
    { TourActivity h; h.m_core.c.cards.whatsNewSeen = 100; h.m_status.wifiBars = 3; h.overlay = true; run(h, 30); h.repeatTour(); CHECK(h.tourCovers() && h.m_tour.step == T::Hello); run(h, 400); press(h, B::A); CHECK(h.m_tour.step == T::Try); press(h, B::X); press(h, B::A, 60); CHECK(h.tourBuilding() && !h.reboots && h.m_core.c.cards.tips == -1); run(h, 300); CHECK(!h.tourCovers()); } // again, from the Guide
    { TourActivity h; h.m_core.c.cards.whatsNewSeen = 100; CHECK(!h.tourCovers()); run(h, 60); CHECK(!h.m_tour.open && !h.tourCovers()); } // somebody who already used it
    { const std::string zip = out + "/pack.zip"; std::string e; CHECK(sharepack::missing(sharepack::names(zip)).empty());
      const std::string look = sharepack::lookOf(R"({"steamGridDbApiKey":"SECRET","waveColor":2,"favorites":["0100"],"cards":{"accent":5,"friendCode":"SECRET","friends":["SECRET x"],"wallpaper":"sdmc:/Prisma HOME/Imagenes/SECRET.png","sort":3,"gamesOrder":["SECRET"],"tutorialDone":true,"whatsNewSeen":116}})");
      CHECK(look.find("SECRET") == std::string::npos && look.find("\"accent\": 5") != std::string::npos && look.find("waveColor") != std::string::npos && look.find("tutorialDone") == std::string::npos && look.find("whatsNewSeen") == std::string::npos && look.find("sort") == std::string::npos);
      CHECK(sharepack::lookOf(R"({"cards":{"wallpaper":"waves","sort":1}})").find("waves") != std::string::npos); CHECK(sharepack::lookOf("{oops").empty());
      const auto before = sharepack::names(zip).size(); CHECK(sharepack::append(zip, {{"LEEME Prisma HOME.txt", sharepack::readMe("3.9")}, {sharepack::kLookInZip, look}}, e)); CHECK(sharepack::names(zip).size() == before + 2);
      std::ofstream(out + "/cut.zip") << "PK nothing"; CHECK(!sharepack::append(out + "/cut.zip", {}, e)); CHECK(sharepack::missing({"a"}) != ""); }
    std::printf(bad ? "FAILED\n" : "all good\n"); return bad; }
