#include "cards/CardsHomeActivity.hpp"
#define PADS_FONT "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL
#define CardsChrome PadsChrome
#include "../pads_test/draw.hpp"
#undef CardsChrome
namespace fs = std::filesystem; using namespace cards; using B = nxui::Button;

Result nsGetFreeSpaceSize(NcmStorageId i, s64* v) { *v = i == 5 ? 128ll << 30 : 3ll << 30; return 0; }
Result nsGetTotalSpaceSize(NcmStorageId i, s64* v) { *v = i == 5 ? 477ll << 30 : 26ll << 30; return 0; }
Result nsCalculateApplicationOccupiedSize(u64 id, NsApplicationOccupiedSize* o) { std::memset(o, 0, sizeof *o); u8* b = o->unk_x0; b[0] = id % 3 == 0 ? 4 : 5; s64 v[3] = {s64(id) * 700000000ll, 90000000, 0}; std::memcpy(b + 8, v, 24); return 0; }
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
namespace cards { void CardsHomeActivity::showDeleteProgress(const std::string&) { m_deleteProgress->on = true; } std::vector<std::string> romFiles(const std::string& r) { std::vector<std::string> o{r}; if (r.ends_with(".cue")) o.push_back(r.substr(0, r.size() - 4) + ".bin"); return o; } }
static void file(const std::string& p, int kb) { fs::create_directories(fs::path(p).parent_path()); std::ofstream(p) << std::string(std::size_t(kb) * 1024, 'x'); }
int main(int, char** v) {
    const std::string out = v[1]; fs::remove_all("sdmc:"); CardsHomeActivity h; const std::string sw = "sdmc:/switch/", ro = "sdmc:/roms/";
    for (int i = 1; i <= 9; ++i) h.m_catalog.games.push_back({std::uint64_t(i), i == 9 ? "Un juego con un nombre bastante largo para la fila de almacenamiento" : "Juego " + std::to_string(i)});
    for (auto [n, p, k] : {std::tuple{"Disco", "psx/disco.cue", 1}, {"Aventura", "snes/aventura.sfc", 900}, {"Carrera", "snes/carrera.sfc", 500}}) { file(ro + p, k); h.m_catalog.roms.push_back({std::hash<std::string>{}(p), n, ro + p}); }
    file(ro + "psx/disco.bin", 3000); file(ro + "snes/covers/aventura.png", 4);
    for (auto [n, p, k] : {std::tuple{"Reproductor", "Repro/Repro.nro", 700}, {"Suelto", "suelto.nro", 200}, {"Uno", "Dos/uno.nro", 100}, {"Otro", "Dos/otro.nro", 100}, {"DBI", "DBI/DBI.nro", 90}}) { file(sw + p, k); h.m_catalog.programs.push_back({n, sw + p}); }
    file(sw + "Repro/ajustes.ini", 5); file(sw + "DBI/dbi.config", 5);
    const std::string al = "sdmc:/Nintendo/Album/2026/12/24/"; for (int i = 10; i < 30; ++i) file(al + "202612241325" + std::to_string(i) + "00-0123456789ABCDEF0123456789ABCDEF." + (i % 5 ? "jpg" : "mp4"), i * 9);
    const auto run = [&](int n = 40) { for (int i = 0; i < n; ++i) { h.m_time += 1 / 60.f; h.updateStorage(); std::this_thread::sleep_for(std::chrono::milliseconds(2)); } };
    const nxui::Rect area{353, 96, 876, 548}; const auto press = [&](B b) { nxui::Input in; in.down = std::uint64_t(b); const bool r = h.handleStorageInput(in); run(3); return r; };
    const auto shot = [&](const char* n) { run(30); auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); r.drawRect({0, 0, 1280, 720}, {.07f, .09f, .15f, 1}); h.drawStorage(r, area, 1, true); cairo_surface_write_to_png(s, (out + "/" + n + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); };
    run(60); shot("1-juegos"); CHECK(!press(B::DLeft)); CHECK(!press(B::B)); // out, to the places
    // The open one is not touched; two at once are moved one after another, and only where they are not yet.
    for (int i = 0; i < 4; ++i) press(B::DDown); press(B::A); CHECK(h.toast == "Primero cierra el juego" || !h.toast.empty()); for (int i = 0; i < 4; ++i) press(B::DUp);
    press(B::Y); press(B::Y); press(B::Y); shot("2-marcados"); press(B::A); CHECK(h.m_userSelect->title == "3 seleccionados"); CHECK(h.m_userSelect->press("Mover a memoria interna")); CHECK(h.toast.find("Espacio") != std::string::npos && h.moved.empty()); // 3 GB free
    press(B::A); CHECK(h.m_userSelect->press("Mover a micro SD")); run(3); CHECK(h.moved.size() == 1 && h.moved[0].first == 9 && h.moved[0].second == 5); h.copy = -1; h.moved.clear(); run(5); CHECK(h.m_moveQueue.empty());
    press(B::X); press(B::B); CHECK(press(B::DDown)); // B only lets go of the marks
    h.m_moveQueue = {{8, "", 5}, {7, "", 5}}; run(2); shot("3-moviendo"); CHECK(h.m_moveQueue.size() == 1); h.copy = -1; run(3); CHECK(h.moved.size() == 2 && h.m_moveQueue.empty()); h.copy = -1; run(5);
    for (int i = 0; i < 4; ++i) press(B::DUp); press(B::Y); press(B::Y); press(B::A); h.m_userSelect->press("Eliminar"); CHECK(h.m_userSelect->title == "¿Eliminar 2 elementos?"); h.m_userSelect->press("Eliminar"); CHECK(h.deleted.size() == 1 && h.m_deleteQueue.size() == 1 && h.m_deleteMany == 2); h.m_deleteQueue.clear();
    // ROMs: all the files of the disc, and the box art.
    press(B::DRight); shot("4-roms"); press(B::Y); press(B::Y); press(B::A); h.m_userSelect->press("Eliminar"); h.m_userSelect->press("Eliminar"); run(60); CHECK(!fs::exists(ro + "psx/disco.cue") && !fs::exists(ro + "psx/disco.bin") && !fs::exists(ro + "snes/aventura.sfc") && !fs::exists(ro + "snes/covers/aventura.png") && fs::exists(ro + "snes/carrera.sfc")); CHECK(h.m_catalog.roms.size() == 1 && !h.m_deleteProgress->on);
    // Homebrew: its own folder goes whole; a shared or protected one never does.
    press(B::DRight); shot("5-homebrew"); press(B::X); press(B::Y); /* all but the first: Reproductor */ press(B::A); h.m_userSelect->press("Eliminar"); h.m_userSelect->press("Eliminar"); run(60);
    CHECK(fs::exists(sw + "Repro/ajustes.ini") && !fs::exists(sw + "suelto.nro") && !fs::exists(sw + "Dos/uno.nro") && fs::exists(sw + "Dos") && fs::exists(sw + "DBI/dbi.config") && !fs::exists(sw + "DBI/DBI.nro"));
    press(B::A); h.m_userSelect->press("Eliminar"); h.m_userSelect->press("Eliminar"); run(60); CHECK(!fs::exists(sw + "Repro") && fs::exists("sdmc:/switch")); shot("6-vacio");
    // Captures, the newest first.
    press(B::DRight); shot("7-capturas"); press(B::Y); press(B::A); h.m_userSelect->press("Eliminar"); h.m_userSelect->press("Eliminar"); run(60); CHECK(!fs::exists(al + "20261224132529" "00-0123456789ABCDEF0123456789ABCDEF.jpg") && std::distance(fs::directory_iterator(al), {}) == 19);
    // 4.7: as icons, and the finger: it follows, glides, comes back from an end, and a tap after it is a tap.
    const auto finger = [&](float y, bool down, bool up) { nxui::Input in; in.x = 700; in.y = y; in.pressed = down; in.touching = !up; in.up = up; h.handleStorageInput(in); run(1); };
    const auto drag = [&](float from, float by) { finger(from, true, false); for (int i = 1; i <= 8; ++i) finger(from + by * i, false, false); finger(from + by * 8, false, true); };
    drag(560, -30); shot("7b-arrastrado"); drag(300, 60); run(90); shot("7c-de-vuelta");
    CHECK(press(B::Minus) && h.m_core.c.cards.storageGrid); shot("7d-iconos"); drag(560, -16); shot("7e-iconos-arrastrados"); CHECK(press(B::Y)); CHECK(press(B::B)); for (int i = 0; i < 6; ++i) press(B::DUp); press(B::DDown);
    press(B::DDown); press(B::DRight); press(B::DRight); shot("7f-iconos-elegido"); CHECK(press(B::DLeft)); CHECK(press(B::DLeft));
    for (int i = 0; i < 4; ++i) press(B::DLeft); shot("1b-juegos-iconos"); press(B::Y); press(B::Y); h.m_cartInstall.id = 6; h.copy = .4f; shot("1c-iconos-marcados"); h.copy = -1; h.m_cartInstall.id = 0; press(B::B); press(B::DLeft); press(B::DLeft); CHECK(!press(B::DLeft)); // out, to the places
    CHECK(press(B::Minus) && !h.m_core.c.cards.storageGrid); for (int i = 0; i < 3; ++i) press(B::DRight);
    press(B::DUp); press(B::DUp); h.m_facts.drive = {1, 700ll << 30, 931ll << 30, 2}; shot("8-externo"); press(B::A); CHECK(h.opened == 1); press(B::X); CHECK(h.ejects == 1);
    std::printf(bad ? "%d wrong\n" : "all good\n", bad); return bad ? 1 : 0; }
