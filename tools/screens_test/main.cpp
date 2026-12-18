// The real screens of Ronda 74 (CardsSettingsScreens.cpp) on the PC, with a
// fake HOME: what each one shows and what A does. Writes pictures.
//   bash tools/screens_test/test.sh [folder for the pictures]
#include "fake.hpp"
#include "draw.hpp"
#include <cassert>
#include <chrono>

std::vector<ui::glyph::ActionHint>& ui::glyph::lastHints() { static std::vector<ActionHint> h; return h; }

using cards::CardsHomeActivity;
using Kind = CardsHomeActivity::SubScreenKind;
using St = CardsHomeActivity::SysUpdateState;
static CardsHomeActivity h;
static std::string out;
static void frame() { h.m_time += 1 / 60.f; h.updateScreen(1 / 60.f); nxui::Renderer r; r.c = scratch(); h.drawScreen(r); }
static void run(float s) { for (int i = 0; i < static_cast<int>(s * 60); ++i) { frame(); h.m_waitRelease = false; } }
static void pass(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static void idle(int ms = 300) { for (int i = 0; i < ms / 10; ++i) { pass(10); run(0.02f); } run(0.3f); }
static void shot(const char* n) {
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720); nxui::Renderer r; r.c = cairo_create(s);
    cairo_set_source_rgb(r.c, 0.2, 0.22, 0.32); cairo_paint(r.c); h.drawScreen(r);
    // the hint bar, as text, bottom right
    std::string hints; for (auto& x : ui::glyph::lastHints()) hints += x.b + " " + x.t + "   ";
    font(r.c, 16); cairo_set_source_rgba(r.c, 1, 1, 1, 0.8); cairo_text_extents_t e; cairo_text_extents(r.c, hints.c_str(), &e); cairo_move_to(r.c, 1240 - e.x_advance, 700); cairo_show_text(r.c, hints.c_str());
    cairo_surface_write_to_png(s, (out + "/" + n + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); }
static void press(nxui::Button b) { nxui::Input i; i.down = static_cast<uint64_t>(b); h.m_waitRelease = false; h.handleScreenInput(i); run(0.05f); }
static void tap(float x, float y) { nxui::Input i; i.x = x; i.y = y; i.pressed = true; i.touching = true; h.handleScreenInput(i); i.pressed = false; i.touching = false; i.up = true; h.m_waitRelease = false; h.handleScreenInput(i); run(0.05f); }
static bool askedFor(const std::string& s) { for (auto& a : h.asked) if (a == s) return true; return false; }
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s (top: %s)\n", __LINE__, #c, g_top.c_str()); std::_Exit(1); } } while (0)
static std::string tr(const char* k) { return nxui::I18n::instance().tr(k); }

int main(int, char** v) {
    using B = nxui::Button;
    out = v[1];

    std::printf("1. storage: nothing connected\n");
    h.openScreen(Kind::Storage, true); CHECK(askedFor("checkUsbModule")); idle(); shot("1-storage-none");
    press(B::A); CHECK(g_top == tr("cards.usb_not_there") && !askedFor("eject"));
    std::printf("2. a drive in exFAT: space, eject; format says why it cannot\n");
    h.s_drive = {}; h.s_drive.count = 1; h.s_drive.size = 500107862016LL; h.s_drive.free = 121457664000LL; h.s_drive.module = 2; h.s_drive.exfat = true;
    h.m_usbGames = {1, 2, 3, 4, 5, 6, 7};
    run(2.2f); idle(); shot("2-storage-exfat");
    press(B::DDown); press(B::A); CHECK(g_top == tr("cards.usb_format_only") && !askedFor("format"));
    press(B::DUp); press(B::A); CHECK(askedFor("eject")); run(0.1f); shot("3-storage-ejecting"); h.m_ejectAskedAt = -1;
    std::printf("3. almost full: the bar turns red\n");
    h.s_drive.free = 9000000000LL; run(2.2f); idle(); shot("4-storage-full");
    std::printf("4. FAT32: format asks (the HOME's two questions)\n");
    h.s_drive = {}; h.s_drive.module = 2; h.s_drive.needsFormat = true; h.s_drive.formatSize = 64023257088ULL; h.s_drive.formatName = "SanDisk Ultra"; h.s_drive.formatGames = 2;
    run(2.2f); idle(); shot("5-storage-fat32"); press(B::DDown); press(B::A); CHECK(askedFor("format"));
    std::printf("5. one that cannot be read\n");
    h.s_drive.unreadable = true; h.s_drive.formatGames = 0; run(2.2f); idle(); shot("6-storage-unreadable");
    std::printf("6. USB 3.0 and the module\n");
    press(B::DDown); press(B::A); CHECK(askedFor("usb3")); press(B::DDown); press(B::A); CHECK(askedFor("module") && !h.screenOpen() && h.m_sheet.closed == 1);
    run(0.5f); CHECK(!h.m_screen);

    std::printf("7. SteamGridDB: no key\n");
    SteamGridDbManager::answer = [](const std::string& k) { pass(150); return k == "0123456789abcdef0123456789abcdef" ? SteamGridDbManager::KeyCheck::Good : SteamGridDbManager::KeyCheck::Bad; };
    h.openScreen(Kind::SteamGridDb, true); idle(); shot("7-sgdb-none");
    press(B::DDown); press(B::DDown); press(B::A); CHECK(g_top == tr("cards.sgdb_no_key"));
    std::printf("8. typed: the box starts empty; tested at once\n");
    press(B::DUp); press(B::DUp); press(B::A); CHECK(h.m_text->active && h.initial.empty());
    h.m_text->active = false; h.typed(" 0123456789abcdef 0123456789abcdef "); run(0.1f); CHECK(h.m_core.c.steamGridDbApiKey == "0123456789abcdef0123456789abcdef");
    shot("8-sgdb-testing"); idle(400); shot("9-sgdb-good");
    std::printf("9. a wrong key, written over it\n");
    press(B::A); h.m_text->active = false; CHECK(h.initial.empty()); h.typed("ffff"); idle(400); shot("10-sgdb-bad");
    std::printf("10. nothing typed keeps the key\n");
    press(B::A); h.m_text->active = false; h.typed("   "); run(0.1f); CHECK(h.m_core.c.steamGridDbApiKey == "ffff");
    std::printf("11. the language steps both ways; remove asks first, Cancel first\n");
    press(B::DDown); press(B::DDown); press(B::DDown); press(B::DRight); CHECK(h.m_core.c.steamGridDbLanguage == "en"); press(B::DLeft); press(B::DLeft); CHECK(h.m_core.c.steamGridDbLanguage == "ko");
    shot("11-sgdb-language");
    press(B::DDown); press(B::A); CHECK(h.m_userSelect->active && h.m_userSelect->buttons[0].label == tr("button.cancel"));
    press(B::DUp); CHECK(h.m_userSelect->active); // the dialog has the controller
    h.m_userSelect->press(1); run(0.1f); CHECK(h.m_core.c.steamGridDbApiKey.empty());
    press(B::B); CHECK(!h.screenOpen() && h.settings == 1); run(0.5f);

    std::printf("12. updates: checks on opening; notes of the builds after this one\n");
    h.m_core.n.answer = [](const net::Request& r) {
        pass(100);
        net::Response res; res.status = 200;
        nlohmann::json j = nlohmann::json::array();
        j.push_back({{"tag_name", "b114"}, {"published_at", "2026-12-17T20:00:00Z"}, {"body", "Ronda 72: Ajustes ordenados"}});
        j.push_back({{"tag_name", "b117"}, {"published_at", "2026-12-18T03:10:00Z"}, {"body", "Ronda 74: pantallas propias\n\n- Almacenamiento externo: espacio en una barra, expulsar y formatear.\n- SteamGridDB: la clave nunca se ve completa; probarla.\n- Actualizaciones: estas notas.\n\nCo-Authored-By: no debe verse"}});
        j.push_back({{"tag_name", "b116"}, {"published_at", "2026-12-18T01:00:00Z"}, {"body", "Arreglo pequeño"}});
        j.push_back({{"tag_name", "b115"}, {"published_at", "2026-12-18T00:39:08Z"}, {"body", "Ronda 73: aspecto de Ajustes"}});
        res.body = j.dump(); (void)r; return res; };
    h.openScreen(Kind::Updates, true); CHECK(askedFor("check")); run(0.1f); shot("12-updates-checking"); idle(300);
    h.upd = St::Checked; h.latest = 117; run(0.2f); shot("13-updates-new");
    press(B::A); CHECK(askedFor("download")); h.progress = 0.45f; run(0.2f); shot("14-updates-downloading");
    press(B::DRight); CHECK(true); for (int i = 0; i < 4; ++i) press(B::DDown); shot("15-updates-notes-scrolled"); press(B::DLeft);
    press(B::DDown); press(B::A); CHECK(!h.m_core.c.cards.autoUpdateCheck); press(B::DDown); press(B::A); CHECK(askedFor("homebrew") && !h.screenOpen()); run(0.5f);
    std::printf("13. up to date: the notes of this build; offline: says so\n");
    h.upd = St::Checked; h.latest = 117; h.build = 117; h.openScreen(Kind::Updates, true); idle(300); shot("16-updates-current"); h.closeScreen(); run(0.5f);
    h.m_core.n.answer = [](const net::Request&) { net::Response r; r.status = 0; r.error = "offline"; return r; };
    h.upd = St::Failed; h.latest = 0; h.updError = "no internet"; h.openScreen(Kind::Updates, true); idle(300); shot("17-updates-offline");
    std::printf("14. a finger: out of the window closes\n");
    tap(30, 30); CHECK(!h.screenOpen()); run(0.5f);
    std::printf("ALL OK\n"); std::fflush(stdout); std::_Exit(0);
}
