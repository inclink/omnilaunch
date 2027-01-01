#pragma once
// PC stand-ins for CardsSettingsScreens.cpp (Ronda 74): a HOME with the
// members the three screens use, a Renderer that draws with cairo, and a
// worker that really runs apart. The drawing of text and icons is the one of
// tools/pads_test/draw.hpp.
#include <switch.h>
#include <cairo.h>
#include <nxui/core/Types.hpp>
#include <nlohmann/json.hpp>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace DebugLog { template <class... A> void log(const char* f, A... a) { std::printf("    "); std::printf(f, a...); std::printf("\n"); } }
namespace nxui {
struct I18n {
    nlohmann::json j = nlohmann::json::parse(std::ifstream("romfs/i18n/es-ES.json"));
    static I18n& instance() { static I18n i; return i; }
    std::string tr(std::string_view key, std::string_view fb = "") const {
        const nlohmann::json* n = &j; std::string k(key);
        for (std::size_t p = 0; p != std::string::npos;) { const auto d = k.find('.', p); const auto part = k.substr(p, d == std::string::npos ? d : d - p);
            if (!n->is_object() || !n->contains(part)) { std::printf("!! missing text %s\n", k.c_str()); return std::string(fb); }
            n = &(*n)[part]; p = d == std::string::npos ? d : d + 1; }
        return n->get<std::string>();
    }
};
struct Font { float size; Vec2 measure(const std::string& s); };
struct Renderer {
    cairo_t* c = nullptr;
    void rr(const Rect& r, float rad) { rad = std::min({rad, r.width / 2, r.height / 2}); cairo_new_sub_path(c);
        cairo_arc(c, r.right() - rad, r.y + rad, rad, -M_PI / 2, 0); cairo_arc(c, r.right() - rad, r.bottom() - rad, rad, 0, M_PI / 2);
        cairo_arc(c, r.x + rad, r.bottom() - rad, rad, M_PI / 2, M_PI); cairo_arc(c, r.x + rad, r.y + rad, rad, M_PI, 1.5 * M_PI); cairo_close_path(c); }
    void ink(const Color& k) { cairo_set_source_rgba(c, k.r, k.g, k.b, k.a); }
    void drawRect(const Rect& r, const Color& k) { cairo_rectangle(c, r.x, r.y, r.width, r.height); ink(k); cairo_fill(c); }
    void drawRoundedRect(const Rect& r, const Color& k, float rad) { rr(r, rad); ink(k); cairo_fill(c); }
    void drawRoundedRectOutline(const Rect& r, const Color& k, float rad, float t = 1.f) { rr(r, rad); ink(k); cairo_set_line_width(c, t); cairo_stroke(c); }
    void pushClipRect(const Rect& r) { cairo_save(c); cairo_rectangle(c, r.x, r.y, r.width, r.height); cairo_clip(c); } void popClipRect() { cairo_restore(c); }
    void drawCircle(const Vec2& p, float rad, const Color& k, int = 32) { cairo_new_path(c); cairo_arc(c, p.x, p.y, rad, 0, 2 * M_PI); ink(k); cairo_fill(c); }
    void drawRectOutline(const Rect& r, const Color& k, float t = 1.f) { cairo_rectangle(c, r.x, r.y, r.width, r.height); ink(k); cairo_set_line_width(c, t); cairo_stroke(c); }
    void drawMesh(const Vec2* p, const Color* k, int n) { auto* m = cairo_pattern_create_mesh();
        for (int i = 0; i + 2 < n; i += 3) { cairo_mesh_pattern_begin_patch(m); cairo_mesh_pattern_move_to(m, p[i].x, p[i].y); cairo_mesh_pattern_line_to(m, p[i + 1].x, p[i + 1].y); cairo_mesh_pattern_line_to(m, p[i + 2].x, p[i + 2].y);
            for (int j = 0; j < 3; ++j) cairo_mesh_pattern_set_corner_color_rgba(m, j, k[i + j].r, k[i + j].g, k[i + j].b, k[i + j].a); cairo_mesh_pattern_end_patch(m); }
        cairo_set_source(c, m); cairo_paint(c); cairo_pattern_destroy(m); }
    void drawTriangle(const Vec2& a, const Vec2& b, const Vec2& d, const Color& k) { cairo_move_to(c, a.x, a.y); cairo_line_to(c, b.x, b.y); cairo_line_to(c, d.x, d.y); cairo_close_path(c); ink(k); cairo_fill(c); }
    void drawLine(const Vec2& a, const Vec2& b, const Color& k, float t = 1.f) { cairo_move_to(c, a.x, a.y); cairo_line_to(c, b.x, b.y); ink(k); cairo_set_line_width(c, t); cairo_stroke(c); }
};
enum class Button : uint64_t { A = HidNpadButton_A, B = HidNpadButton_B, X = HidNpadButton_X, Y = HidNpadButton_Y, Plus = HidNpadButton_Plus, Minus = HidNpadButton_Minus,
    DLeft = HidNpadButton_Left, DRight = HidNpadButton_Right, DUp = HidNpadButton_Up, DDown = HidNpadButton_Down,
    LStickL = HidNpadButton_StickLLeft, LStickR = HidNpadButton_StickLRight, LStickU = HidNpadButton_StickLUp, LStickD = HidNpadButton_StickLDown };
struct Input { uint64_t down = 0; bool up = false; float x = 0, y = 0, ry = 0;
    bool isDown(Button b) const { return down & static_cast<uint64_t>(b); }
    bool held = false;
    bool isStep(Button b) const { return isDown(b); } bool isRepeating() const { return held; }
    float rightStickY() const { return ry; }
    bool pressed = false, touching = false; bool touchDown() const { return pressed; } bool isTouching() const { return touching; }
    bool slid = false; bool tapped() const { return up && !slid; }
    bool touchUp() const { return up; } float touchX() const { return x; } float touchY() const { return y; } };
struct ThreadPool {
    bool acceptingTasks() const { return true; }
    std::future<void> submit(std::function<void()> f) { std::thread(std::move(f)).detach(); return {}; }
};
}
namespace ui::glyph { struct ActionHint { std::string b, t; }; inline std::string button(nxui::Button) { return "[b]"; } inline std::string dpad() { return "[+]"; }
std::vector<ActionHint>& lastHints();
inline void drawHintBar(nxui::Renderer&, nxui::Font&, nxui::Font&, const std::vector<ActionHint>& h, float, float, float) { lastHints() = h; } }
namespace home { inline bool anyInputHeld(nxui::Input&) { return false; } }
enum class Sfx { Navigate, Activate, ModalShow, ModalHide, ToggleOff, ConfirmPositive };

// The network: answered by the test.
namespace net {
struct Request { std::string url; std::vector<std::string> headers; std::size_t maxBytes = 0; int waitOnlineMs = 0; };
struct Response { int status = 0; std::string body, error; bool ok() const { return status == 200; } };
struct NetService { bool online() const { return true; } std::function<Response(const Request&)> answer; Response request(const Request& r) { return answer(r); } };
}
struct SteamGridDbManager {
    enum class KeyCheck { Good, Bad, Offline };
    static inline std::function<KeyCheck(const std::string&)> answer;
    static KeyCheck checkKey(const std::string& k) { return answer(k); }
};
struct OverlayDialog {
    struct ButtonDef { std::string label; std::function<void()> onPress; bool closeOnPress = true; };
    bool active = false; std::string title, body; std::vector<ButtonDef> buttons;
    bool isActive() const { return active; }
    void show(const std::string& t, const std::string& b, std::vector<ButtonDef> o, int, std::function<void()>) { title = t; body = b; buttons = std::move(o); active = true; }
    void press(int i) { active = false; if (buttons[i].onPress) buttons[i].onPress(); }
};

namespace cards {
struct CardsChrome { void setNewPerFrame(int) {} int newLeft() const { return 5; }
    static int consoleModel() { return 1; }
    static inline const nxui::Color kWhite{1, 1, 1, 1};
    static inline const nxui::Color kGreen{0.30f, 0.85f, 0.42f, 1};
    nxui::Font t{30}, l{22}, s{18};
    nxui::Font& titleFont() { return t; } nxui::Font& labelFont() { return l; } nxui::Font& smallFont() { return s; }
    static nxui::Color accent(float a = 1) { return {0.35f, 0.62f, 1, a}; }
    void textMid(nxui::Renderer&, nxui::Font&, const std::string&, float, float, const nxui::Color&);
    void textMarquee(nxui::Renderer& r, nxui::Font& f, const std::string& s2, float x, float y, float w, const nxui::Color& c) {
        if (f.measure(s2).x > w) std::printf("!! too long (scrolls): %s\n", s2.c_str()); textMid(r, f, s2, x, y, c); }
    std::string fit(nxui::Font& f, const std::string& s2, float w) { if (f.measure(s2).x > w) std::printf("!! cut: %s\n", s2.c_str()); return s2; }
    std::vector<std::string> wrap(nxui::Font& f, const std::string&, float, int);
    void iconWide(nxui::Renderer&, const char*, float, float, float, const nxui::Color&);
    void icon(nxui::Renderer& r, const char* n, float x, float y, float s2, const nxui::Color& c) { iconWide(r, n, x, y, s2, c); }
};
struct FakeText { bool active = false; bool isActive() const { return active; } };
struct Config {
    std::string steamGridDbApiKey, steamGridDbLanguage = "auto";
    struct { bool autoUpdateCheck = true; } cards;
    bool receiveInBackground = false, receiveAutoAccept = false, receiveLed = true;
    int receiveBgMinutes = 0; std::int64_t receiveBgUntil = 0;
};
struct CardsHomeActivity {
    struct UsbDrive {
        int count = 0; long long free = 0, size = 0; unsigned module = 0; bool exfat = false;
        bool needsFormat = false, unreadable = false; int formatIndex = 0; unsigned long long formatSize = 0;
        unsigned formatSerial = 0, formatGames = 0; std::string formatName;
    };
    static UsbDrive s_drive; static inline bool s_usb3 = false;
    static UsbDrive usbDrive() { return s_drive; }
    static bool usb3Enabled() { return s_usb3; }
    enum class SysUpdateState { Idle, Checking, Checked, NeedsCode, Downloading, Ready, Failed };
    enum class SubScreenKind { Storage, SteamGridDb, LocalSend, Nfc, TvSize, Faces };
    std::shared_ptr<int> m_faces; void openFaces() {} void stopFaces() {} void updateFaces() {} void handleFacesInput(nxui::Input&) {} void drawFaces(nxui::Renderer&, float) {}
    struct SubScreen; struct ScreenItem; std::shared_ptr<SubScreen> m_screen;
    bool screenOpen() const; bool screenShows(SubScreenKind) const; void openScreen(SubScreenKind, bool); void closeScreen(bool = false);
    void updateScreen(float); void handleScreenInput(nxui::Input&); void drawScreen(nxui::Renderer&);
    void screenItems(std::vector<ScreenItem>&); void runScreenItem(int, int); void testSgdbKey();
    void startNfcRead(); void drawTvSize(nxui::Renderer&, float); void handleTvSizeInput(nxui::Input&);
    struct Receiver { bool on = false; bool running() const { return on; } };
    std::unique_ptr<Receiver> m_receiver = std::make_unique<Receiver>();
    void toggleReceive() { asked.push_back("toggleReceive"); m_core.c.receiveInBackground = !m_core.c.receiveInBackground; m_receiver->on = m_core.c.receiveInBackground; }

    float m_time = 0; bool m_waitRelease = false, m_popupBackdropValid = true;
    struct { Sfx last{}; void playSfx(Sfx s) { last = s; } } m_audio;
    struct Core { nxui::ThreadPool p; net::NetService n; Config c; nxui::ThreadPool& threadPool() { return p; } net::NetService& net() { return n; } Config& config() { return c; } } m_core;
    CardsChrome m_chrome; nxui::Font m_fontIcons{20};
    std::unique_ptr<FakeText> m_text = std::make_unique<FakeText>();
    std::unique_ptr<OverlayDialog> m_userSelect = std::make_unique<OverlayDialog>();
    struct { int closed = 0; std::string key; nxui::Rect panelArea() const { return {353, 24, 876, 620}; } bool isClosing() const { return false; } std::string sectionKey() const { return key; } void close() { ++closed; } } m_sheet;
    struct { void setFocus(void*) {} } fm; decltype(fm)& focusManager() { return fm; }
    std::vector<std::uint64_t> m_usbGames;
    float m_ejectAskedAt = -1, m_formatAskedAt = -1;
    // what was asked of the rest of the HOME
    std::vector<std::string> asked;
    std::function<void(const std::string&)> typed; std::string initial;
    SysUpdateState upd = SysUpdateState::Idle; int latest = 0, build = 115; float progress = 0; std::string updError;
    void checkUsbModule() { asked.push_back("checkUsbModule"); }
    std::string usbModuleText() const { return "Al día"; }
    void ejectUsb() { asked.push_back("eject"); m_ejectAskedAt = m_time; }
    void askFormatUsb() { asked.push_back("format"); }
    void askUsb3() { asked.push_back("usb3"); }
    void askUsbModule() { asked.push_back("module"); }
    void requestText(const std::string&, const std::string&, const std::string& i, std::function<void(const std::string&)> f, int) { initial = i; typed = std::move(f); m_text->active = true; }
    void saveSgdbKey(const std::string& k) { asked.push_back("save:" + k); m_core.c.steamGridDbApiKey = k; }
    void loadSgdbKeyFromSd() { asked.push_back("fromSd"); }
    SysUpdateState sysUpdateState() const { return upd; }
    int sysUpdateLatest() const { return latest; }
    float sysUpdateProgress() const { return progress; }
    std::string sysUpdateError() const { return updError; }
    int localBuild() { return build; }
    static inline std::string version = "1.0", newVersion = "1.1";
    static std::string localVersion() { return version; }
    static std::string prismaName(const std::string& v) { return v.empty() ? std::string("Prisma HOME") : "Prisma HOME " + v; }
    std::string sysUpdateVersion() const { return newVersion; }
    std::uint64_t sysUpdateSize() const { return 30312448; }
    void checkSystemUpdate(bool) { asked.push_back("check"); upd = SysUpdateState::Checking; }
    bool wrongCode = false; bool sysUpdateWrongCode() const { return wrongCode; } void typeUpdateCode() { asked.push_back("code"); } void refreshReleaseNotes();
    void startSystemUpdate() { asked.push_back("download"); upd = SysUpdateState::Downloading; }
    struct HbApp { std::string path, name, version; }; struct HbOffer { std::string latest, source; };
    struct HbPending { HbApp app; HbOffer offer; }; std::vector<HbPending> m_hbPending;
    struct HbStatus { enum class Phase { Idle, Checking, Installing } phase = Phase::Idle; int done = 0, total = 0; float progress = 0; bool known = false; };
    HbStatus hb; bool known = false; HbStatus homebrewStatus() const { HbStatus s = hb; s.known = known; return s; }
    int homebrewUpdateCount() const { return static_cast<int>(m_hbPending.size()); }
    void checkHomebrewUpdates(bool, bool) { asked.push_back("hbcheck"); }
    std::vector<std::string> installed; void installHomebrewUpdates(std::vector<std::string> p) { installed = std::move(p); }
    void showToast(const std::string& t) { std::printf("    toast: %s\n", t.c_str()); } void openSettingsSection(const char* k) { m_sheet.key = k; }
    struct Updates; std::shared_ptr<Updates> m_updates; bool updatesShown() const; void updateUpdates(float); void loadReleaseNotes(); void pressUpdatesItem(int);
    void pressHomebrewEntry(int); int homebrewEntries() const; bool handleUpdatesInput(nxui::Input&); void drawUpdates(nxui::Renderer&, const nxui::Rect&, float, bool); void openUpdates(bool);
    void saveConfig(const char* w) { asked.push_back(std::string("saveConfig:") + w); }
    int settings = 0; void reopenSettings() { ++settings; }
    void drawGlassCard(nxui::Renderer& r, const nxui::Rect& b, float rad, float a) { r.drawRoundedRect(b, {0.12f, 0.13f, 0.19f, 0.95f * a}, rad); }
};
inline CardsHomeActivity::UsbDrive CardsHomeActivity::s_drive;
}
