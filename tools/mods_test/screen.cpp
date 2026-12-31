// The sheet of the mods (CardsMods.cpp) with the real CardsSheet, over a card in this folder.
#include "sheetfake.hpp"
#include "cards/CardsHomeActivity.hpp"
#include "chrome.hpp"
#include "themeshop/ZipReader.hpp"
#define SWITCHU_MENU // only its own code, not the sheet's
#include "../../projects/menu/src/cards/CardsMods.cpp"
#undef CHECK
#include <thread>
namespace fs = std::filesystem;
static int g_bad = 0; static std::string g_out;
#define CHECK(x) do { if (!(x)) { ++g_bad; std::printf("!! line %d %s\n", __LINE__, #x); } } while (0)
using cards::CardsHomeActivity; using B = nxui::Button;
// "Unpacks" any .zip into one file of the game; the ones called Bad fail.
themeshop::ZipExtractResult themeshop::extractZipFile(const std::string& zip, const std::string& to, const std::function<void(int, int)>& p, const ZipExtractPolicy& how) {
    CHECK(how.allowExecutablePayload); fs::create_directories(to + "/Inside/romfs"); std::ofstream(to + "/Inside/" + (zip.find("Other") == std::string::npos ? "romfs/new.bin" : "readme.txt")) << "new"; p(1, 2); p(2, 2);
    if (zip.find("Bad") != std::string::npos) return {false, 0, 0, "bad"};
    return {true, 1, 3, {}}; }
static void spill(const std::string& p, const std::string& t) { fs::create_directories(fs::path(p).parent_path()); std::ofstream(p) << t; }
static void frames(CardsHomeActivity& h, int n = 60) { while (n--) { h.m_time += 0.016f; h.m_sheet.update(0.016f); h.pollMods(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); } }
static void done(CardsHomeActivity& h) { for (int i = 0; i < 3000 && (h.m_modJob.valid() || i < 5); ++i) frames(h, 1); frames(h, 40); }
static void press(CardsHomeActivity& h, B b) { nxui::Input in; in.down = static_cast<int>(b); h.m_sheet.handleInput(in, 0.016f); nxui::Input none; h.m_sheet.handleInput(none, 0.016f); }
static void picture(CardsHomeActivity& h, const char* what) { static cards::CardsChrome chrome;
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720); nxui::Renderer r; r.c = cairo_create(s);
    for (int i = 0; i < 24; ++i) { cairo_set_source_rgb(r.c, 0.1, 0.12, 0.2); cairo_paint(r.c); h.m_sheet.render(r, chrome); }
    cairo_surface_write_to_png(s, (g_out + "/" + what + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); }
static void go(CardsHomeActivity& h, int row) { while (h.m_sheet.row() < row) { const int at = h.m_sheet.row(); press(h, B::DDown); frames(h, 12); if (h.m_sheet.row() == at) break; } while (h.m_sheet.row() > row) { const int at = h.m_sheet.row(); press(h, B::DUp); frames(h, 12); if (h.m_sheet.row() == at) break; } CHECK(h.m_sheet.row() == row); }

int main(int, char** argv) {
    g_out = argv[1]; fs::remove_all("sdmc:"); fs::create_directories("sdmc:");
    const std::uint64_t id = 0x0100ABCDEF012000ULL; const std::string at = "sdmc:/atmosphere/contents/0100ABCDEF012000/romfs/", mine = "sdmc:/mods/Juego de prueba/";
    { CardsHomeActivity h; h.openMods(id, {"Juego de prueba", "Test Game"}); picture(h, "0-looking"); done(h); picture(h, "1-none"); CHECK(h.m_sheet.row() == 2);
      press(h, B::A); done(h); CHECK(fs::is_directory("sdmc:/mods/Juego de prueba [0100ABCDEF012000]") && !h.toasts.empty()); picture(h, "2-made"); }
    fs::remove_all("sdmc:/mods");
    spill(mine + "Colores vivos/romfs/a.bin", std::string(3000000, 'a')); spill(mine + "Interfaz limpia/romfs/a.bin", "b"); spill(mine + "Interfaz limpia/exefs/subsdk9", "b"); spill(mine + "Nuevo.zip", "z"); spill(mine + "Bad.zip", "z"); spill(mine + "Other.zip", "z"); spill(mine + "Viejo.rar", "z");
    CardsHomeActivity h; h.openMods(id, {"Juego de prueba"}); done(h); picture(h, "3-list"); // Bad, Colores, Interfaz, Nuevo, Other, Viejo
    go(h, 1); press(h, B::A); CHECK(h.m_userSelect->active && !fs::exists(at + "a.bin")); h.m_userSelect->press(1); picture(h, "4-copying"); done(h);
    CHECK(fs::file_size(at + "a.bin") == 3000000 && h.m_mods->all.mods[1].on && h.m_sheet.row() == 1 && h.m_core.c.cards.modsSaid); picture(h, "5-on");
    go(h, 2); press(h, B::A); CHECK(h.m_userSelect->active); std::printf("%s: %s\n", h.m_userSelect->title.c_str(), h.m_userSelect->body.c_str()); h.m_userSelect->press(1); done(h);
    CHECK(fs::file_size(at + "a.bin") == 1 && !h.m_mods->all.mods[1].on && h.m_mods->all.mods[2].on);
    go(h, 3); press(h, B::A); done(h); CHECK(fs::exists(at + "new.bin") && h.m_mods->all.mods[3].on && h.m_mods->all.mods[3].kind == mods::Mod::Kind::Folder); picture(h, "6-zip");
    go(h, 0); press(h, B::A); done(h); CHECK(!fs::exists(mine + ".unpacking-Bad") && !fs::exists(mine + "Bad"));
    go(h, 4); press(h, B::A); done(h); CHECK(h.toasts.back().find("nada") != std::string::npos);
    h.running = id; go(h, 1); h.openMods(id, {"Juego de prueba"}); done(h); picture(h, "7-open"); { const auto n = h.toasts.size(); go(h, 3); press(h, B::A); done(h); CHECK(h.toasts.size() == n + 1 && h.m_mods->all.mods[2].on); } h.running = 0;
    h.openMods(id, {"Juego de prueba"}); done(h); go(h, 2); press(h, B::A); done(h); go(h, 3); press(h, B::A); done(h); CHECK(!fs::exists("sdmc:/atmosphere/contents/0100ABCDEF012000"));
    // The HOME goes away in the middle: nothing is left half done, and nothing hangs.
    go(h, 1); press(h, B::A); h.finishMods(id); CHECK(!h.m_modJob.valid()); { const bool on = mods::look({}, id, {"Juego de prueba"}).mods[1].on; CHECK(on == fs::exists(at + "a.bin")); }
    press(h, B::B); frames(h); h.openMods(id, {"x"}); press(h, B::B); done(h); CHECK(!h.m_sheet.isOpen());
    fs::remove_all("sdmc:"); std::puts(g_bad ? "FAILED" : "mods sheet: all well"); return g_bad ? 1 : 0;
}
