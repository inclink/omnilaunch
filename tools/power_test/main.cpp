#include <cairo.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "cards/CardsMotion.hpp"

static int g_bad = 0;
#define CHECK(x) do { if (!(x)) { ++g_bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
namespace DebugLog { template <class... A> void log(const char* f, A... a) { std::printf("    "); if constexpr (sizeof...(a)) std::printf(f, a...); else std::fputs(f, stdout); std::puts(""); } }
namespace nxui {
struct Color { float r, g, b, a; Color withAlpha(float x) const { return {r, g, b, x}; } };
struct Vec2 { float x, y; };
struct Rect { float x, y, width, height; };
struct I18n {
    nlohmann::json j = nlohmann::json::parse(std::ifstream("es-ES.json"));
    static I18n& instance() { static I18n i; return i; }
    std::string tr(const std::string& k, const char* fb) { const auto d = k.find('.');
        const auto& g = j[k.substr(0, d)]; const auto n = k.substr(d + 1);
        if (!g.contains(n)) { ++g_bad; std::printf("!! missing text %s\n", k.c_str()); return fb; } return g[n]; }
};
struct Renderer { cairo_t* c; void ink(Color k) { cairo_set_source_rgba(c, k.r, k.g, k.b, k.a); }
    void drawRect(Rect r, Color k) { ink(k); cairo_rectangle(c, r.x, r.y, r.width, r.height); cairo_fill(c); }
    void drawCircle(Vec2 p, float r, Color k, int) { ink(k); cairo_new_path(c); cairo_arc(c, p.x, p.y, r, 0, 2 * M_PI); cairo_fill(c); } };
struct Font { float size; cairo_t* c() { static cairo_t* x = cairo_create(cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1)); return x; }
    void use(cairo_t* k) { cairo_select_font_face(k, "Rounded Mplus 1c", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD); cairo_set_font_size(k, size); }
    Vec2 measure(const std::string& s) { use(c()); cairo_text_extents_t e; cairo_text_extents(c(), s.c_str(), &e); return {static_cast<float>(e.x_advance), size}; } };
}
enum class Sfx { ModalShow };
struct Dialog { struct Button { std::string label; std::function<void()> go; bool main; }; bool open = false; std::string title; std::vector<Button> b;
    bool isActive() const { return open; } void show(const std::string& t, const std::string& m, std::vector<Button> o, int, std::nullptr_t) { title = t; b = o; open = true; std::printf("    [%s] %s\n", t.c_str(), m.c_str()); }
    void press(int i) { open = false; auto f = b[static_cast<std::size_t>(i)].go; f(); } };
namespace cards {
struct CardsChrome { static inline const nxui::Color kWhite{1, 1, 1, 1}; nxui::Font l{24}, s{19}; nxui::Font& labelFont() { return l; } nxui::Font& smallFont() { return s; }
    void textMid(nxui::Renderer& r, nxui::Font& f, const std::string& t, float x, float y, nxui::Color k) { f.use(r.c); r.ink(k); cairo_move_to(r.c, x, y + f.size * 0.35f); cairo_show_text(r.c, t.c_str()); }
    void icon(nxui::Renderer& r, const char* n, float x, float y, float s2, nxui::Color k) { auto* p = cairo_image_surface_create_from_png((std::string(n) + ".png").c_str());
        CHECK(cairo_surface_status(p) == CAIRO_STATUS_SUCCESS); const double z = s2 / cairo_image_surface_get_width(p); cairo_save(r.c); cairo_translate(r.c, x - s2 / 2, y - s2 / 2); cairo_scale(r.c, z, z); r.ink(k); cairo_mask_surface(r.c, p, 0, 0); cairo_restore(r.c); cairo_surface_destroy(p); } };
struct CardsHomeActivity {
    struct UsbDrive { int count = 0; unsigned module = 0; bool needsFormat = false; } drive; UsbDrive usbDrive() { return drive; }
    bool copying = false; bool usbBusy() const { return copying; }
#include "state.inc"
    bool poweringOut() const { return m_powerOut.step != PowerOut::Step::None; }
    float m_time = 10, m_ejectAskedAt = -1; bool m_waitRelease = false; std::function<void()> m_afterClose;
    struct { float fade = 1; void setMusicFade(float f) { fade = f; } void playSfx(Sfx) {} } m_audio;
    struct L { unsigned long long id = 0; float closeIn = -1; unsigned long long suspendedTitleId() { return id; } void terminateApplication() { closeIn = 2; } };
    struct { L l; L& launcher() { return l; } } m_core;
    std::shared_ptr<Dialog> m_userSelect = std::make_shared<Dialog>(); struct F { void setFocus(Dialog*) {} } f; F& focusManager() { return f; }
    CardsChrome m_chrome;
    void startPowerOut(bool, std::function<void()>, std::function<void()> = {}); void tickPowerOut(); void drawPowerOut(nxui::Renderer&); void endPowerOut();
};
#include "power.inc"
}
using namespace cards;
static const std::string kDir = "sdmc:/config/OmniLaunch/cart_install/";
struct Run { CardsHomeActivity h; float daemonAfter = 1; std::string says = "ok"; bool went = false, canceled = false; float seen = 0, at = 0, wentAt = 0, askedAt = -1; bool black = false, gameOpenWhenAsked = false;
    Run() { for (auto n : {"request.txt", "cancel", "eject.txt"}) std::filesystem::remove(kDir + n); }
    void start(bool restart) { at = h.m_time; h.startPowerOut(restart, [this] { went = true; wentAt = h.m_time; black = h.m_powerOut.black >= 1.f && h.m_powerOut.blackFrames > 4; }, [this] { canceled = true; }); }
    void go(float seconds, bool stopAtDialog = true) { for (int i = 0; i < seconds * 60 && !went && !canceled && !(stopAtDialog && h.m_userSelect->open); ++i) { h.m_time += 1 / 60.f; auto& l = h.m_core.l;
            if (l.closeIn > 0 && (l.closeIn -= 1 / 60.f) <= 0) l.id = 0;
            if (std::filesystem::exists(kDir + "request.txt") && askedAt < 0) { std::string s; std::getline(std::ifstream(kDir + "request.txt"), s); CHECK(s == "0 0 8"); CHECK(std::filesystem::exists(kDir + "cancel")); askedAt = h.m_time; gameOpenWhenAsked = l.id != 0; }
            if (askedAt > 0 && daemonAfter >= 0 && h.m_time - askedAt > daemonAfter && std::filesystem::exists(kDir + "request.txt")) { std::filesystem::remove(kDir + "request.txt"); std::filesystem::remove(kDir + "cancel"); std::ofstream(kDir + "eject.txt") << says << "\n"; }
            h.tickPowerOut(); } }
    void picture(const char* name) { auto* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1280, 720); auto* c = cairo_create(s); cairo_set_source_rgb(c, .2, .35, .6); cairo_paint(c); nxui::Renderer r{c}; h.drawPowerOut(r); cairo_surface_write_to_png(s, name); cairo_destroy(c); cairo_surface_destroy(s); } };
int main() {
    std::puts("nothing connected, no module"); { Run r; r.start(false); r.go(5); CHECK(r.went && r.black && r.askedAt < 0); std::printf("  %.1f s\n", r.wentAt - r.at); CHECK(r.wentAt - r.at < 2.5f); }
    std::puts("drive in, ejected in 3 s"); { Run r; r.h.drive = {1, 2}; r.daemonAfter = 3; r.start(false); r.go(1.5f); r.picture("off-drive.png"); CHECK(!r.went); r.go(10); CHECK(r.went && r.black && r.wentAt - r.askedAt > 3); CHECK(r.h.m_audio.fade == 0); }
    std::puts("a game open: it closes before the drive is asked for"); { Run r; r.h.drive = {1, 2}; r.h.m_core.l.id = 5; r.start(true); r.go(1); r.picture("restart.png"); r.go(10); CHECK(r.went && r.askedAt > 0 && !r.gameOpenWhenAsked); }
    std::puts("in use: stay"); { Run r; r.h.drive = {1, 2}; r.says = "busy"; r.start(false); r.go(20); CHECK(!r.went && r.h.m_userSelect->open); r.h.m_userSelect->press(0); CHECK(r.canceled && !r.h.poweringOut() && r.h.m_audio.fade == 1); }
    std::puts("in use: anyway"); { Run r; r.h.drive = {1, 2}; r.says = "busy"; r.start(false); r.go(20); r.go(1, false); CHECK(r.h.m_powerOut.in == 0); r.h.m_userSelect->press(1); r.go(5); CHECK(r.went && r.black && !r.canceled); }
    std::puts("in use: B"); { Run r; r.h.drive = {1, 2}; r.says = "failed"; r.start(false); r.go(20); r.h.m_userSelect->open = false; r.go(2); CHECK(r.canceled && !r.went); }
    std::puts("no answer"); { Run r; r.h.drive = {1, 2}; r.daemonAfter = -1; r.start(false); r.go(44); CHECK(!r.h.m_userSelect->open); r.go(5); CHECK(r.h.m_userSelect->open && !r.went); }
    std::puts("copy to the console, no module"); { Run r; r.h.copying = true; r.says = "none"; r.start(false); r.go(10); CHECK(r.went && r.askedAt > 0); }
    std::puts("the console never turned off"); { Run r; r.start(false); r.go(5); r.went = false; r.go(59); CHECK(r.h.poweringOut()); r.go(3); CHECK(!r.h.poweringOut()); }
    std::printf("%s\n", g_bad ? "FAILED" : "all good"); return g_bad != 0;
}
