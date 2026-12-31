// The sheet of the graphics tweaks (CardsTweaks.cpp) with the real CardsSheet, and the files it leaves on the card.
#include "sheetfake.hpp"
#include "cards/CardsHomeActivity.hpp"
#include "chrome.hpp"
#include "switch.h"
#define SWITCHU_MENU // only its own code, not the sheet's
#include "../../projects/menu/src/cards/CardsTweaks.cpp"
#undef CHECK
#include <iterator>
#include <thread>
namespace fs = std::filesystem;
std::string g_list; bool g_online = true; int g_downloads = 0; std::uint32_t g_version = 0; std::uint8_t g_build[8] = {}; std::uint8_t g_on = 1;
static int g_bad = 0; static std::string g_out;
#define CHECK(x) do { if (!(x)) { ++g_bad; std::printf("!! line %d %s\n", __LINE__, #x); } } while (0)
using cards::CardsHomeActivity; using B = nxui::Button;
static std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void spill(const std::string& p, const std::string& t) { fs::create_directories(fs::path(p).parent_path()); std::ofstream(p) << t; }
static void frames(CardsHomeActivity& h, int n = 60) { while (n--) { h.m_time += 0.016f; h.m_sheet.update(0.016f); h.pollTweaks(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); } }
static void found(CardsHomeActivity& h) { for (int i = 0; i < 2000 && h.m_tweakJob.valid(); ++i) frames(h, 1); frames(h, 40); }
static void press(CardsHomeActivity& h, B b) { nxui::Input in; in.down = static_cast<int>(b); h.m_sheet.handleInput(in, 0.016f); nxui::Input none; h.m_sheet.handleInput(none, 0.016f); frames(h, 30); }
static void picture(CardsHomeActivity& h, const char* what) { static cards::CardsChrome chrome;
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720); nxui::Renderer r; r.c = cairo_create(s);
    for (int i = 0; i < 24; ++i) { cairo_set_source_rgb(r.c, 0.1, 0.12, 0.2); cairo_paint(r.c); h.m_sheet.render(r, chrome); }
    cairo_surface_write_to_png(s, (g_out + "/" + what + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); }

int main(int, char** argv) {
    g_list = argv[1]; g_out = argv[2]; fs::remove_all("sdmc:");
    const auto index = tweaks::readIndex(slurp(g_list + "/GAMES.md"));
    // Sonic Superstars, or any with several kinds of both pages, and one the list has no version for.
    std::uint64_t id = 0, blind = 0; std::string build, blindBuild;
    for (const auto& [k, t] : index) for (const auto& b : t.builds) {
        if (b.versions.empty()) { if (!blind && t.builds.size() == 1) { blind = k; blindBuild = b.id; } continue; }
        const auto a = tweaks::arrange(tweaks::readOptions(slurp(g_list + "/titles/" + t.id + "/cheats/" + b.id + ".txt")));
        if (!id && a.groups.size() > 25 && a.groups[0].key == "fps" && a.groups[1].key == "res" && a.groups.back().place == tweaks::Place::Other) { id = k; build = b.id; g_version = b.versions[0]; }
    }
    CHECK(id && blind);
    char hex[24]; std::snprintf(hex, sizeof hex, "%016llX", static_cast<unsigned long long>(id));
    const std::string dir = std::string("sdmc:/atmosphere/contents/") + hex + "/cheats/", file = dir + build + ".txt";
    { CardsHomeActivity h; h.openTweaks(id); picture(h, "0-looking"); found(h); picture(h, "1-found");
      CHECK(h.m_tweaks->all.groups.size() > 25 && g_downloads == 2);
      press(h, B::A); CHECK(h.m_sheet.title() == "Cuadros por segundo"); picture(h, "2-choices");
      press(h, B::DDown); press(h, B::A); CHECK(h.m_userSelect->active && !fs::exists(file)); std::printf("%s\n%s\n", h.m_userSelect->title.c_str(), h.m_userSelect->body.c_str());
      h.m_userSelect->press(1); frames(h, 80); CHECK(h.m_sheet.title() == "Mejoras gráficas" && h.m_core.c.cards.tweaksSaid);
      std::printf("%s", slurp(file).substr(0, 60).c_str()); std::puts("");
      CHECK(slurp(file).rfind("[Prisma: ", 0) == 0 && !fs::exists(dir + "toggles.txt"));
      press(h, B::DDown); press(h, B::A); press(h, B::DDown); press(h, B::DDown); press(h, B::A); CHECK(h.m_sheet.row() == 2); picture(h, "3-chosen");
      press(h, B::A); CHECK(h.m_sheet.title() == "Resolución"); press(h, B::B); frames(h); CHECK(h.m_sheet.isOpen() && h.m_sheet.title() == "Mejoras gráficas" && h.m_sheet.row() == 2);
      for (int i = 0; i < 6; ++i) press(h, B::DDown); picture(h, "4-graphics"); for (int i = 0; i < 24; ++i) press(h, B::DDown); picture(h, "5-others");
      h.finishTweaks(); }
    { // Again, without internet and with the game open: the same is chosen. Then all of it goes, and leaves nothing.
      g_online = false; const int before = g_downloads; CardsHomeActivity h; h.m_core.c.cards.tweaksSaid = true; h.running = id; for (int i = 0; i < 8; ++i) g_build[i] = static_cast<std::uint8_t>(std::stoi(build.substr(i * 2, 2), nullptr, 16));
      h.openTweaks(id); found(h); CHECK(g_downloads == before && h.m_tweaks->all.chosen[0] >= 0 && h.m_tweaks->all.chosen[1] >= 0); picture(h, "6-open");
      h.m_tweaks->all.clear(); h.m_tweaks->dirty = true; h.finishTweaks(); CHECK(!fs::exists(std::string("sdmc:/atmosphere/contents/") + hex) && fs::exists("sdmc:/atmosphere/contents")); g_online = true; }
    { // The owner's own cheats stay; cheats start turned off here; and the version before had some chosen.
      const std::string own = "[Infinite money]\n04000000 00ABCDEF 0000270F\n", gone = dir + "0123456789ABCDEF.txt"; g_on = 0;
      const auto a = tweaks::arrange(tweaks::readOptions(slurp(g_list + "/titles/" + index.at(id).id + "/cheats/" + build + ".txt")));
      const std::string name = a.options[a.groups[0].choices[0].option].name;
      spill(file, own); spill(gone, own + "\n[Prisma: " + name + "]\n04000000 00000001 00000002\n");
      CardsHomeActivity h; h.openTweaks(id); found(h); frames(h, 80);
      CHECK(slurp(file).rfind(own, 0) == 0 && slurp(file).find("[Prisma: " + name + "]") != std::string::npos);
      CHECK(slurp(gone) == own && slurp(dir + "toggles.txt") == "[Prisma: " + name + "]\ntrue\n");
      h.m_tweaks->all.clear(); h.m_tweaks->dirty = true; h.finishTweaks(); CHECK(slurp(file) == own && !fs::exists(dir + "toggles.txt")); g_on = 1; }
    { // One the list has no version for: the game says it when it is open, and it is remembered.
      g_version = 65536; CardsHomeActivity h; h.openTweaks(blind); found(h); CHECK(h.m_tweaks->all.groups.empty()); picture(h, "7-open-once");
      for (int i = 0; i < 8; ++i) g_build[i] = static_cast<std::uint8_t>(std::stoi(blindBuild.substr(i * 2, 2), nullptr, 16));
      CardsHomeActivity again; again.running = blind; again.m_time = 7.f; frames(again, 3); found(again); again.running = 0;
      again.openTweaks(blind); found(again); CHECK(!again.m_tweaks->all.groups.empty()); }
    { CardsHomeActivity h; h.openTweaks(0x0100000000001000ULL); found(h); picture(h, "8-none"); press(h, B::B); frames(h); CHECK(!h.m_sheet.isOpen()); }
    { // A graphics pack: 720p handheld, written as one file and taken out again. This game is not in the list.
      const std::uint64_t pack = 0x010009900947A000ULL; const std::string at = "sdmc:/atmosphere/exefs_patches/prisma-010009900947A000";
      g_version = 327680; g_online = true; CardsHomeActivity h; h.m_core.c.cards.tweaksSaid = true; h.openTweaks(pack); found(h); picture(h, "10-pack");
      CHECK(!h.m_tweaks->all.groups.empty()); press(h, B::A); frames(h, 80); picture(h, "11-pack-on");
      CHECK(fs::exists(at) && !fs::is_empty(at) && !fs::exists("sdmc:/atmosphere/contents/010009900947A000")); h.m_tweaks->all.clear(); h.m_tweaks->dirty = true; h.finishTweaks(); CHECK(!fs::exists(at)); }
    { fs::remove_all("sdmc:/config"); g_online = false; CardsHomeActivity h; h.openTweaks(id); found(h); picture(h, "9-offline"); h.openTweaks(id); h.finishTweaks(); }
    fs::remove_all("sdmc:");
    std::puts(g_bad ? "FAILED" : "tweaks sheet: all well");
    return g_bad ? 1 : 0;
}
