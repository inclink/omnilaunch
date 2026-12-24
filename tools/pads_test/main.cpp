// The real Controllers screen on the PC, with a fake console. See test.sh.
#include "fake.hpp"
#include "draw.hpp"
#include <cassert>
#include <cstring>

struct Fake { u32 style = 0, attr = 0, device = 0, color = 0, color2 = 0; u64 buttons = 0; u32 bars = 4; float level = 0; int sends = 0; };
static Fake g[9]; // P1..P8, console
static int at(HidNpadIdType id) { return id == HidNpadIdType_Handheld ? 8 : static_cast<int>(id); }
static int g_sessions = 0;

extern "C" {
void padInitializeWithMask(PadState* p, u64 m) { std::memset(p, 0, sizeof *p); p->id_mask = m & 0xFF; p->read_handheld = m >> 32; }
void padUpdate(PadState* p) { const Fake& f = p->read_handheld ? g[8] : g[__builtin_ctz(p->id_mask)]; p->style_set = f.style; p->attributes = f.attr; p->buttons_cur = f.buttons; }
u32 hidGetNpadDeviceType(HidNpadIdType id) { return g[at(id)].device; }
Result hidGetNpadControllerColorSplit(HidNpadIdType id, HidNpadControllerColor* l, HidNpadControllerColor* r) { l->main = g[at(id)].color; r->main = g[at(id)].color2; return 0; }
Result hidGetNpadControllerColorSingle(HidNpadIdType id, HidNpadControllerColor* l) { l->main = g[at(id)].color; return 0; }
void hidGetNpadPowerInfoSplit(HidNpadIdType id, HidPowerInfo* l, HidPowerInfo* r) { l->battery_level = r->battery_level = g[at(id)].bars; }
void hidGetNpadPowerInfoSingle(HidNpadIdType id, HidPowerInfo* l) { l->battery_level = g[at(id)].bars; }
Result hidSwapNpadAssignment(HidNpadIdType a, HidNpadIdType b) { std::swap(g[at(a)], g[at(b)]); return 0; }
Result hidDisconnectNpad(HidNpadIdType a) { g[at(a)] = {}; return 0; }
Result hidInitializeVibrationDevices(HidVibrationDeviceHandle* h, s32 n, HidNpadIdType id, HidNpadStyleTag) { for (int i = 0; i < n; ++i) h[i].type_value = at(id); return 0; }
Result hidSendVibrationValue(HidVibrationDeviceHandle h, const HidVibrationValue* v) { g[h.type_value].level = v->amp_low; ++g[h.type_value].sends; return 0; }
Result hidGetActualVibrationValue(HidVibrationDeviceHandle h, HidVibrationValue* v) { v->amp_low = g[h.type_value].level; return 0; }
Result hidIsVibrationDeviceMounted(HidVibrationDeviceHandle, bool* f) { *f = true; return 0; }
Result hidIsVibrationPermitted(bool* f) { *f = true; return 0; }
Result hidBeginPermitVibrationSession(void) { ++g_sessions; return 0; }
Result hidEndPermitVibrationSession(void) { --g_sessions; return 0; }
AppletOperationMode appletGetOperationMode(void) { return AppletOperationMode_Handheld; }
Result hidSetNpadJoyAssignmentModeDual(HidNpadIdType) { return 0; }
Result hidSetNpadJoyAssignmentModeSingle(HidNpadIdType, HidNpadJoyDeviceType) { return 0; }
Result hidSetNpadJoyAssignmentModeSingleWithDestination(HidNpadIdType id, HidNpadJoyDeviceType, bool* m, HidNpadIdType* d) {
    int k = 0; while (k < 8 && g[k].style) ++k; Fake& a = g[at(id)]; g[k] = a; a.style = HidNpadStyleTag_NpadJoyLeft; g[k].style = HidNpadStyleTag_NpadJoyRight; g[k].color = a.color2;
    *m = true; *d = static_cast<HidNpadIdType>(k); return 0; }
Result hidMergeSingleJoyAsDualJoy(HidNpadIdType a, HidNpadIdType b) { Fake& x = g[at(a)]; Fake& y = g[at(b)]; if (x.style == HidNpadStyleTag_NpadJoyRight) std::swap(x.color, y.color); x.color2 = y.color; x.style = HidNpadStyleTag_NpadJoyDual; x.attr |= 0x3f; y = {}; return 0; }
}


static cards::CardsHomeActivity h;
static nxui::Rect kArea{368, 96, 876, 548}; // CardsSheet::panelArea
static bool g_kept = true; // the last press was for the controllers
static void show() { h.openPads(); h.updatePads(1 / 60.f); }
static void leave() { h.m_sheet.key.clear(); h.updatePads(1 / 60.f); }
static void choose(int button) { nxui::Input i; i.up = true; i.x = kArea.x + (button + 0.5f) * kArea.width / 3; i.y = kArea.bottom() - 30; h.handlePadsInput(i); h.m_waitRelease = false; }
static std::string out;
static void run(float sec) { h.m_waitRelease = false; for (int i = 0; i < static_cast<int>(sec * 60); ++i) { h.m_time += 1 / 60.f; h.updatePads(1 / 60.f); nxui::Renderer r; r.c = scratch(); h.drawPads(r, kArea, 1.f, true); } }
static void shot(const char* name) { cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1280, 720); nxui::Renderer r; r.c = cairo_create(s); cairo_set_source_rgb(r.c, 0.2, 0.22, 0.32); cairo_paint(r.c); h.drawPads(r, kArea, 1.f, true); cairo_surface_write_to_png(s, (out + "/" + name + ".png").c_str()); }
static void press(nxui::Button b) { nxui::Input i; i.down = static_cast<uint64_t>(b); g_kept = h.handlePadsInput(i); h.m_time += 1 / 60.f; h.m_waitRelease = false; h.updatePads(1 / 60.f); }
static void tap(float x, float y) { nxui::Input i; i.up = true; i.x = x; i.y = y; h.handlePadsInput(i); h.m_waitRelease = false; run(0.05f); }
static std::string who() { std::string s; for (int i = 0; i < 8; ++i) s += g[i].style ? static_cast<char>('0' + g[i].bars) : '-'; return s; }
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s (pads %s)\n", __LINE__, #c, who().c_str()); std::exit(1); } } while (0)

static Fake pro(u32 bars, u32 color) { return {HidNpadStyleTag_NpadFullKey, HidNpadAttribute_IsConnected, HidDeviceTypeBits_FullKey, color, 0, 0, bars}; }
static Fake pair(u32 bars) { return {HidNpadStyleTag_NpadJoyDual, HidNpadAttribute_IsConnected | HidNpadAttribute_IsLeftConnected | HidNpadAttribute_IsRightConnected, 0, 0xFFE6B40A, 0xFF283CFF, 0, bars}; }
static Fake kind(u32 device, u32 color, u32 bars) { Fake f = pro(bars, color); f.device = device; return f; }

int main(int, char** v) {
    using B = nxui::Button;
    out = v[1];
    std::printf("1. gaps close when it opens (J4 and J8 only)\n");
    g[3] = pro(4, 0xFF2D2D2D); g[7] = pair(3);
    show(); run(1.2f); CHECK(who() == "43------"); shot("1-two");
    std::printf("2. swap them\n");
    press(B::A); run(0.4f); shot("2-menu"); press(B::A); run(0.3f); press(B::DRight); run(0.2f); shot("3-move"); press(B::A); run(0.1f); shot("4-crossing"); run(1.2f); CHECK(who() == "34------");
    std::printf("3. buzz: J1, all the way, and the session ends\n");
    press(B::DLeft); press(B::A); run(0.3f); press(B::DDown); press(B::A); run(0.2f); CHECK(g[0].level > 0.6f && g_sessions == 1); shot("5-buzz"); run(1.f); CHECK(g[0].level == 0.f && g_sessions == 0 && g[0].sends > 30);
    press(B::B); CHECK(g_kept); run(0.5f); press(B::B); CHECK(!g_kept);
    std::printf("4. console arrives; it buzzes and has no place to change\n");
    g[8] = {HidNpadStyleTag_NpadHandheld, HidNpadAttribute_IsConnected | HidNpadAttribute_IsLeftConnected | HidNpadAttribute_IsRightConnected, 0, 0xFF2D2D2D, 0xFF2D2D2D, 0, 4};
    run(0.8f); press(B::DLeft); run(0.2f); press(B::A); run(0.4f); shot("6-console"); press(B::A); run(0.2f); CHECK(g[8].level > 0.6f); leave(); CHECK(g[8].level == 0.f && g_sessions == 0); run(0.5f); CHECK(!h.m_pads);
    std::printf("5. J1 disconnects: the rest move up\n");
    show(); run(0.5f); g[2] = pro(2, 0xFFFFFFFF); run(1.f); CHECK(who() == "342-----"); g[0] = {}; run(1.5f); CHECK(who() == "42------");
    press(B::A); run(0.3f); for (int i = 0; i < 3; ++i) press(B::DDown); press(B::A); run(1.5f); CHECK(who() == "2-------" || who() == "4-------");
    leave(); run(0.5f);
    std::printf("6. eight and the console\n");
    g[0] = pro(4, 0xFF2D2D2D); g[1] = pair(3); g[2] = kind(HidDeviceTypeBits_Lucia, 0xFFC8C8C8, 2); g[3] = kind(HidDeviceTypeBits_Lagon, 0xFFB4B4B4, 1); g[4] = kind(HidDeviceTypeBits_Lager, 0xFF202020, 4);
    g[5] = kind(HidDeviceTypeBits_LarkHvcLeft, 0xFFD0D0D0, 3); g[6] = {HidNpadStyleTag_NpadJoyLeft, 1, 0, 0xFF37E600, 0, 0, 2}; g[7] = {HidNpadStyleTag_NpadJoyRight, 1, 0, 0xFF0A55FF, 0, 0, 3};
    show(); run(1.f); shot("7-all"); press(B::DDown); press(B::DDown); press(B::A); run(0.3f); shot("8-after-down"); press(B::B); run(0.5f);
    std::printf("7. a new order: the last one first\n");
    leave(); run(0.5f); show(); choose(1); run(0.4f); g[7].buttons = HidNpadButton_RightSL | HidNpadButton_RightSR; run(0.3f); g[7].buttons = 0; g[1].buttons = HidNpadButton_L | HidNpadButton_R; run(0.4f); g[1].buttons = 0; shot("9-order"); press(B::Plus); run(1.5f); CHECK(g[0].style == HidNpadStyleTag_NpadJoyRight && g[1].style == HidNpadStyleTag_NpadJoyDual && g_sessions == 0);
    leave(); run(0.5f);
    std::printf("8. nobody; search; one arrives\n");
    for (auto& f : g) f = {}; show(); run(0.5f); shot("10-nobody"); press(B::A); run(12.3f); shot("11-search"); g[0] = pair(4); run(0.4f); shot("12-found"); run(1.f); CHECK(who() == "4-------");
    std::printf("9. apart and together\n");
    press(B::A); run(0.3f); press(B::DDown); press(B::DDown); press(B::A); run(1.f); shot("13-apart"); CHECK(g[1].style == HidNpadStyleTag_NpadJoyRight);
    press(B::A); run(0.3f); for (int i = 0; i < 3; ++i) press(B::DDown); press(B::A); run(1.5f); CHECK(g[0].style == HidNpadStyleTag_NpadJoyDual && !g[1].style);
    press(B::DLeft); CHECK(!g_kept); leave(); CHECK(!h.m_pads);
    std::printf("10. the line at the top goes back to the usual one\n");
    const auto top = [] { return g_top; };
    for (auto& f : g) f = {}; g[0] = pro(4, 0xFF2D2D2D); show(); run(0.5f); const std::string usual = top();
    press(B::DDown); press(B::A); run(0.5f); CHECK(top() != usual); shot("14-note"); run(3.f); CHECK(top() == usual);
    press(B::A); run(0.4f); CHECK(top() != usual); press(B::DLeft); run(0.4f); CHECK(top() == usual);
    g[1] = pro(3, 0xFF2D2D2D); run(4.f); press(B::DRight); press(B::A); run(0.5f); const std::string order = top(); CHECK(order != usual);
    run(15.f); CHECK(top() == order); run(6.f); CHECK(top() == usual && who() == "43------");
    std::printf("11. the pictures of the search\n");
    press(B::DLeft); press(B::A); run(1.f); shot("15-search-pro"); run(1.95f); shot("16-search-turn"); run(1.5f); shot("17-search-pair");
    press(B::B); run(0.5f); CHECK(top() == usual);
    std::printf("12. held, the menu stops at its end\n");
    press(B::DUp); press(B::A); run(0.2f); nxui::Input hold; hold.held = true; hold.down = static_cast<uint64_t>(B::DDown);
    for (int i = 0; i < 9; ++i) h.handlePadsInput(hold);
    shot("18-held"); leave(); run(0.5f);
    std::printf("13. leaving the section stops the search and the buzz; its buttons can be tried\n");
    for (auto& f : g) f = {}; g[0] = pro(3, 0xFF2D2D2D); show(); run(0.5f); press(B::A); run(0.2f); press(B::A); run(0.1f); CHECK(g_sessions == 1); leave(); CHECK(g_sessions == 0 && !h.m_pads);
    show(); run(0.5f); press(B::A); run(0.2f); press(B::DDown); press(B::A); CHECK(h.tests == 1); run(0.3f);
    choose(0); run(0.2f); CHECK(h.padsBusy()); h.m_sheet.closing = true; h.updatePads(1 / 60.f); CHECK(!h.padsBusy()); h.m_sheet.closing = false; leave();
    std::printf("the window over HOME (2.0): the same, somewhere else\n");
    leave(); kArea = h.m_sheet.area = {202, 84, 876, 548};
    for (auto& f : g) f = {};
    g[0] = pro(3, 0xFF808080); g[1] = pair(2); show(); run(1.f); CHECK(who() == "32------"); shot("window");
    choose(0); run(0.5f); CHECK(h.padsBusy()); press(B::B); CHECK(!h.padsBusy()); leave();
    std::printf("ALL OK\n");
}
