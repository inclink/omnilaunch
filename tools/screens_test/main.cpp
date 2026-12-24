// The real screens of Ronda 74 (CardsSettingsScreens.cpp) on the PC, with a
// fake HOME: what each one shows and what A does. Writes pictures.
//   bash tools/screens_test/test.sh [folder for the pictures]
#include "fake.hpp"
#include "draw.hpp"
#include "cards/CardsHomeShared.hpp"
#include <cassert>
#include <chrono>
#include <cstring>

std::vector<ui::glyph::ActionHint>& ui::glyph::lastHints() { static std::vector<ActionHint> h; return h; }

// Ronda 76: a console with a TV, an address, and an amiibo that comes after a moment.
static SetSysTvSettings g_tv{};
static bool g_docked = true;
static std::atomic<int> g_nfcPolls{0};
static int g_nfcFoundAfter = 8;  // polls; -1 never
static bool g_nfcReader = true;
static bool g_two = false; // two versions to read about
extern "C" {
Result setsysGetTvSettings(SetSysTvSettings* out) { *out = g_tv; return 0; }
Result setsysSetTvSettings(const SetSysTvSettings* in) { g_tv = *in; return 0; }
Result nifmInitialize(NifmServiceType) { return 0; }
void nifmExit(void) {}
Result nifmGetCurrentIpAddress(u32* ip) { *ip = 0x2A01A8C0; return 0; } // 192.168.1.42
AppletOperationMode appletGetOperationMode(void) { return g_docked ? AppletOperationMode_Console : AppletOperationMode_Handheld; }
void svcSleepThread(s64 ns) { std::this_thread::sleep_for(std::chrono::nanoseconds(ns / 10)); } // ten times faster
Result nfpInitialize(NfpServiceType) { g_nfcPolls = 0; return 0; }
void nfpExit(void) {}
Result nfpListDevices(s32* total, NfcDeviceHandle*, s32) { *total = g_nfcReader ? 1 : 0; return 0; }
Result nfpStartDetection(const NfcDeviceHandle*) { return 0; }
Result nfpStopDetection(const NfcDeviceHandle*) { return 0; }
Result nfpGetDeviceState(const NfcDeviceHandle*, NfpDeviceState* st) {
    *st = g_nfcFoundAfter >= 0 && ++g_nfcPolls > g_nfcFoundAfter ? NfpDeviceState_TagFound : NfpDeviceState_SearchingForTag; return 0; }
Result nfpMount(const NfcDeviceHandle*, NfpDeviceType, NfpMountTarget) { return 0; }
Result nfpUnmount(const NfcDeviceHandle*) { return 0; }
Result nfpGetRegisterInfo(const NfcDeviceHandle*, NfpRegisterInfo* r) {
    std::memset(r, 0, sizeof(*r)); std::strcpy(r->amiibo_name, "Link de Martín");
    const char16_t name[] = u"Martín"; std::memcpy(r->mii.mii_name, name, sizeof(name));
    r->first_write_year = 2023; r->first_write_month = 5; r->first_write_day = 12; return 0; }
Result nfpGetCommonInfo(const NfcDeviceHandle*, NfpCommonInfo* c) { std::memset(c, 0, sizeof(*c)); c->last_write_year = 2026; c->last_write_month = 11; c->last_write_day = 3; c->write_counter = 47; return 0; }
Result nfpGetModelInfo(const NfcDeviceHandle*, NfpModelInfo* m) { const u8 id[8] = {0x01, 0x00, 0x00, 0x00, 0x00, 0x34, 0x09, 0x02}; std::memset(m, 0, sizeof(*m)); std::memcpy(m->amiibo_id, id, 8); return 0; }
}

using cards::CardsHomeActivity;
using Kind = CardsHomeActivity::SubScreenKind;
using St = CardsHomeActivity::SysUpdateState;
static CardsHomeActivity h;
static std::string out;
static const nxui::Rect kArea{368, 96, 876, 548};
static void draw(nxui::Renderer& r) { if (h.updatesShown()) h.drawUpdates(r, kArea, 1.f, true); h.drawScreen(r); }
static void frame() { h.m_time += 1 / 60.f; h.updateScreen(1 / 60.f); h.updateUpdates(1 / 60.f); nxui::Renderer r; r.c = scratch(); draw(r); }
static void run(float s) { for (int i = 0; i < static_cast<int>(s * 60); ++i) { frame(); h.m_waitRelease = false; } }
static void pass(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static void idle(int ms = 300) { for (int i = 0; i < ms / 10; ++i) { pass(10); run(0.02f); } run(0.3f); }
static void shot(const char* n) {
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720); nxui::Renderer r; r.c = cairo_create(s);
    cairo_set_source_rgb(r.c, 0.2, 0.22, 0.32); cairo_paint(r.c); draw(r);
    // the hint bar, as text, bottom right
    std::string hints; for (auto& x : ui::glyph::lastHints()) hints += x.b + " " + x.t + "   ";
    font(r.c, 16); cairo_set_source_rgba(r.c, 1, 1, 1, 0.8); cairo_text_extents_t e; cairo_text_extents(r.c, hints.c_str(), &e); cairo_move_to(r.c, 1240 - e.x_advance, 700); cairo_show_text(r.c, hints.c_str());
    cairo_surface_write_to_png(s, (out + "/" + n + ".png").c_str()); cairo_destroy(r.c); cairo_surface_destroy(s); }
static void press(nxui::Button b) { nxui::Input i; i.down = static_cast<uint64_t>(b); h.m_waitRelease = false; h.handleScreenInput(i); run(0.05f); }
static bool upd(nxui::Button b) { nxui::Input i; i.down = static_cast<uint64_t>(b); const bool k = h.handleUpdatesInput(i); run(0.05f); return k; }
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

    std::printf("12. updates: checks by itself once it is really shown; notes of the versions after this one\n");
    h.m_core.n.answer = [](const net::Request& r) {
        pass(100);
        net::Response res; res.status = 200;
        nlohmann::json j = nlohmann::json::array();
        j.push_back({{"tag_name", "b114"}, {"published_at", "2026-12-17T20:00:00Z"}, {"name", "Prisma HOME build 114"}, {"body", "Ronda 72: Ajustes ordenados"}});
        j.push_back({{"tag_name", "b117"}, {"published_at", "2026-12-18T03:10:00Z"}, {"name", "Prisma HOME 1.1"}, {"body", "Prisma HOME 1.1\n\nNuevo:\n- Boost ahora tiene tres niveles y dos barras para ajustarlo a tu gusto.\n- El menú lateral cambia según estés en un juego o en HOME.\n\nMejorado:\n- El menú lateral se va suave, junto con el oscurecido.\n\nCorregido:\n- Un clic de volumen ya sube un solo paso.\nCo-Authored-By: X <x@y>"}});
        if (g_two) j.push_back({{"tag_name", "b116"}, {"published_at", "2026-12-18T01:00:00Z"}, {"name", "Prisma HOME build 116"}, {"body", "Arreglo pequeño"}});
        j.push_back({{"tag_name", "b115"}, {"published_at", "2026-12-18T00:39:08Z"}, {"name", "Prisma HOME 1.0"}, {"body", "Ronda 73: aspecto de Ajustes\n- Un punto."}});
        res.body = j.dump(); (void)r; return res; };
    h.m_sheet.key = "updates"; run(0.3f); CHECK(!askedFor("check")); shot("12-updates-waiting"); run(0.6f); CHECK(askedFor("check")); shot("12b-updates-checking"); idle(300);
    h.upd = St::Checked; h.latest = 117; run(0.2f); shot("13-updates-new");
    upd(B::A); CHECK(askedFor("download")); h.progress = 0.45f; run(0.2f); shot("14-updates-downloading"); h.upd = St::Checked;
    CHECK(!upd(B::B) && !upd(B::DLeft)); // back to the sections
    std::printf("13. homebrew in the same place: the list, one, all, again\n");
    h.known = true; h.m_hbPending = {{{"a.nro", "Sphaira", "1.0.0"}, {"1.1.0", "GitHub"}}, {{"b.nro", "NX-Shell", "4.0"}, {"4.1", "HB"}}, {{"c.nro", "DBI", ""}, {"810", "HB"}}};
    upd(B::DDown); shot("15-homebrew"); upd(B::DRight); shot("15b-homebrew-in"); upd(B::DDown); upd(B::DDown); upd(B::A); CHECK(h.installed == std::vector<std::string>{"b.nro"});
    upd(B::DUp); upd(B::DUp); upd(B::A); CHECK(h.installed.size() == 3); for (int i = 0; i < 9; ++i) upd(B::DDown); upd(B::A); CHECK(askedFor("hbcheck"));
    h.hb.phase = CardsHomeActivity::HbStatus::Phase::Installing; h.hb.done = 2; h.hb.total = 3; h.hb.progress = 0.5f; run(0.2f); shot("15c-homebrew-installing"); h.hb = {};
    CHECK(upd(B::B)); h.m_hbPending.clear(); run(0.2f); shot("15d-homebrew-none");
    for (int i = 0; i < 14; ++i) h.m_hbPending.push_back({{"x" + std::to_string(i), "Aplicación " + std::to_string(i), "1"}, {"2", "HB"}});
    upd(B::DRight); for (int i = 0; i < 12; ++i) upd(B::DDown); run(0.5f); shot("15e-homebrew-many"); upd(B::B); h.m_hbPending.clear();
    upd(B::DDown); upd(B::A); CHECK(!h.m_core.c.cards.autoUpdateCheck);
    std::printf("14. up to date; two versions behind; offline\n");
    h.upd = St::Checked; h.latest = 117; h.build = 117; upd(B::DUp); upd(B::DUp); upd(B::A); idle(300); h.upd = St::Checked; run(0.2f); shot("16-updates-current");
    g_two = true; h.build = 115; h.upd = St::Failed; upd(B::A); idle(300); h.upd = St::Checked; run(0.2f); shot("16b-updates-two"); upd(B::DRight); upd(B::DDown); upd(B::DDown); run(0.5f); shot("16c-updates-scrolled"); upd(B::B);
    h.m_updates.reset(); h.m_core.n.answer = [](const net::Request&) { net::Response r; r.status = 0; r.error = "offline"; return r; };
    run(1.f); idle(300); h.upd = St::Failed; h.latest = 0; run(0.2f); shot("17-updates-offline");
    { using cards::versionOfTitle; CHECK(versionOfTitle("Prisma HOME 1.0") == "1.0" && versionOfTitle("Prisma HOME build 132").empty() && versionOfTitle("1.0.1") == "1.0.1" && versionOfTitle("").empty() && versionOfTitle("x 1.").empty()); }
    h.m_sheet.key.clear(); run(0.2f); h.openScreen(Kind::LocalSend, true); run(0.5f);
    std::printf("14. a finger: out of the window closes\n");
    tap(30, 30); CHECK(!h.screenOpen()); run(0.5f);

    std::printf("15. LocalSend: on in the background, for how long, the light; its screen\n");
    h.openScreen(Kind::LocalSend, true); idle(); shot("18-localsend-off");
    press(B::A); CHECK(askedFor("toggleReceive") && h.m_core.c.receiveInBackground);
    press(B::DDown); press(B::DRight); CHECK(h.m_core.c.receiveBgMinutes == 5); press(B::DLeft); press(B::DLeft); CHECK(h.m_core.c.receiveBgMinutes == 30);
    press(B::DDown); press(B::A); CHECK(h.m_core.c.receiveAutoAccept); press(B::DDown); press(B::A); CHECK(!h.m_core.c.receiveLed);
    run(0.2f); shot("19-localsend-on");
    h.closeScreen(); run(0.5f);

    std::printf("16. amiibo: it waits, reads, says who it belongs to\n");
    h.openScreen(Kind::Nfc, true); run(0.1f); shot("20-nfc-waiting"); idle(400); run(0.2f); shot("21-nfc-read");
    std::printf("17. none comes: stop; no reader\n");
    g_nfcFoundAfter = -1; press(B::A); run(0.1f); press(B::A); idle(300); shot("22-nfc-stopped");
    h.closeScreen(); run(0.5f); g_nfcReader = false; h.openScreen(Kind::Nfc, true); idle(500); shot("23-nfc-no-reader"); h.closeScreen(); run(0.5f);
    g_nfcReader = true; g_nfcFoundAfter = 8;

    std::printf("18. TV size: bigger and smaller within 95-100 %%, B puts it back, A keeps it\n");
    g_tv.underscan = 2; h.openScreen(Kind::TvSize, true); idle(); shot("24-tv-98");
    press(B::DDown); press(B::DDown); press(B::DDown); press(B::DDown); CHECK(g_tv.underscan == 5); shot("25-tv-95");
    press(B::B); CHECK(g_tv.underscan == 2 && !h.screenOpen()); run(0.5f);
    h.openScreen(Kind::TvSize, true); idle(); press(B::DUp); press(B::DUp); press(B::DUp); CHECK(g_tv.underscan == 0); press(B::A); CHECK(g_tv.underscan == 0 && !h.screenOpen()); run(0.5f);
    g_docked = false; h.openScreen(Kind::TvSize, true); idle(); press(B::DDown); CHECK(g_tv.underscan == 0); shot("26-tv-handheld"); press(B::B); run(0.5f);
    std::printf("19. Where the notices come out: tried by eye, B leaves it, Y resets, A keeps it\n");
    auto& nc = h.m_core.config().cards;
    h.openScreen(Kind::NoticePlace, true); run(1.4f); shot("27-notices");
    press(B::DUp); press(B::DUp); press(B::DRight); CHECK(nc.noticeHeight == 0); press(B::B); CHECK(nc.noticeHeight == 0 && nc.noticeSize == 0 && !h.screenOpen()); run(0.5f);
    h.openScreen(Kind::NoticePlace, true); idle(); press(B::DUp); press(B::DUp); press(B::DRight); press(B::A);
    CHECK(nc.noticeHeight == 558 && nc.noticeSize == 62 && !h.screenOpen()); run(0.5f);
    h.openScreen(Kind::NoticePlace, true); idle(); for (int i = 0; i < 300; ++i) press(B::DDown); for (int i = 0; i < 40; ++i) press(B::DLeft); press(B::A);
    CHECK(nc.noticeHeight == 640 && nc.noticeSize == 36); run(0.5f);
    h.openScreen(Kind::NoticePlace, true); idle(); press(B::Y); press(B::A); CHECK(nc.noticeHeight == 0 && nc.noticeSize == 0); run(0.5f);
    std::printf("ALL OK\n"); std::fflush(stdout); std::_Exit(0);
}
