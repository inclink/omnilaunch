#pragma once
inline unsigned long long armGetSystemTick() { return 0; } inline unsigned long long armTicksToNs(unsigned long long t) { return t; }
// PC stand-ins for what CardsPads.cpp uses: a console with fake controllers,
// and a Renderer that draws with cairo.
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
#ifdef FAKE_TEXTURE // a test that makes them itself (tools/profile_test)
struct Texture FAKE_TEXTURE;
#else
struct Texture { cairo_surface_t* s = nullptr; int width() const { return cairo_image_surface_get_width(s); } int height() const { return cairo_image_surface_get_height(s); } bool valid() const { return s != nullptr; } template <class... A> bool loadFromPixels(A...) { return false; } };
#endif
struct Font { float size; Vec2 measure(const std::string& s); };
struct Renderer {
    cairo_t* c = nullptr; float op = 1.f; void setOpacity(float a) { op = a; } float opacity() const { return op; } float bx = 0, by = 0; void setBaseShift(float x, float y) { bx = x; by = y; setShift(0, 0); } void setShift(float x, float y) { cairo_matrix_t m; cairo_matrix_init_translate(&m, x + bx, y + by); cairo_set_matrix(c, &m); }
    void rr(const Rect& r, float rad) { rad = std::min({rad, r.width / 2, r.height / 2}); cairo_new_sub_path(c);
        cairo_arc(c, r.right() - rad, r.y + rad, rad, -M_PI / 2, 0); cairo_arc(c, r.right() - rad, r.bottom() - rad, rad, 0, M_PI / 2);
        cairo_arc(c, r.x + rad, r.bottom() - rad, rad, M_PI / 2, M_PI); cairo_arc(c, r.x + rad, r.y + rad, rad, M_PI, 1.5 * M_PI); cairo_close_path(c); }
    void ink(const Color& k) { cairo_set_source_rgba(c, k.r, k.g, k.b, k.a * op); }
    void drawRoundedRect(const Rect& r, const Color& k, float rad) { rr(r, rad); ink(k); cairo_fill(c); }
    void drawRoundedRectOutline(const Rect& r, const Color& k, float rad, float t = 1.f) { rr(r, rad); ink(k); cairo_set_line_width(c, t); cairo_stroke(c); }
    void pushClipRect(const Rect& r) { cairo_save(c); cairo_rectangle(c, r.x, r.y, r.width, r.height); cairo_clip(c); } void popClipRect() { cairo_restore(c); }
    void drawRect(const Rect& r, const Color& k) { cairo_rectangle(c, r.x, r.y, r.width, r.height); ink(k); cairo_fill(c); }
    void drawTriangle(const Vec2& a, const Vec2& b, const Vec2& d, const Color& k) { cairo_new_path(c); cairo_move_to(c, a.x, a.y); cairo_line_to(c, b.x, b.y); cairo_line_to(c, d.x, d.y); cairo_close_path(c); ink(k); cairo_fill(c); }
    void drawGradientRect(const Rect& r, const Color& a, const Color& b) { auto* p = cairo_pattern_create_linear(0, r.y, 0, r.bottom()); cairo_pattern_add_color_stop_rgba(p, 0, a.r, a.g, a.b, a.a); cairo_pattern_add_color_stop_rgba(p, 1, b.r, b.g, b.b, b.a); cairo_rectangle(c, r.x, r.y, r.width, r.height); cairo_set_source(c, p); cairo_fill(c); cairo_pattern_destroy(p); }
    void drawTextureRounded(const Texture* t, const Rect& r, float rad, const Color& k) { cairo_save(c); rr(r, rad); cairo_clip(c); cairo_translate(c, r.x, r.y); cairo_scale(c, r.width / cairo_image_surface_get_width(t->s), r.height / cairo_image_surface_get_height(t->s)); cairo_set_source_surface(c, t->s, 0, 0); cairo_paint_with_alpha(c, k.a * op); cairo_restore(c); }
    void drawMesh(const Vec2* p, const Color* k, int n) { auto* m = cairo_pattern_create_mesh();
        for (int i = 0; i + 2 < n; i += 3) { cairo_mesh_pattern_begin_patch(m); cairo_mesh_pattern_move_to(m, p[i].x, p[i].y); cairo_mesh_pattern_line_to(m, p[i + 1].x, p[i + 1].y); cairo_mesh_pattern_line_to(m, p[i + 2].x, p[i + 2].y);
            for (int j = 0; j < 3; ++j) cairo_mesh_pattern_set_corner_color_rgba(m, j, k[i + j].r, k[i + j].g, k[i + j].b, k[i + j].a); cairo_mesh_pattern_end_patch(m); }
        cairo_set_source(c, m); cairo_paint(c); cairo_pattern_destroy(m); }
    void drawLine(const Vec2& a, const Vec2& b, const Color& k, float t = 1.f) { cairo_new_path(c); cairo_move_to(c, a.x, a.y); cairo_line_to(c, b.x, b.y); ink(k); cairo_set_line_width(c, t); cairo_stroke(c); }
    void drawTexture(const Texture* t, const Rect& r, const Color& k) { drawTextureRounded(t, r, 0.f, k); }
    void drawText(const std::string& t, const Vec2& p, Font* f, const Color& k, float z = 1.f) { if (z == 1.f) return; cairo_select_font_face(c, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL); cairo_set_font_size(c, f->size * z); ink(k); cairo_move_to(c, p.x, p.y + f->size * z * 0.96f); cairo_show_text(c, t.c_str()); cairo_new_path(c); }
    // An offscreen target, for tools/touch_test: whatever kKept is.
    struct Gpu { bool overlayOffscreenReady() const { return true; } }; Gpu gpu() { return {}; } void captureToOffscreenSharp() {} void copyOffscreen(int, int) {}
    void drawOffscreenWhole(int, const Rect& r, float rad, const Color& k);
    void drawCircle(const Vec2& p, float rad, const Color& k, int = 32) { cairo_new_path(c); cairo_arc(c, p.x, p.y, rad, 0, 2 * M_PI); ink(k); cairo_fill(c); }
};
enum class Button : uint64_t { A = HidNpadButton_A, B = HidNpadButton_B, X = HidNpadButton_X, Y = HidNpadButton_Y, Plus = HidNpadButton_Plus, Minus = HidNpadButton_Minus,
    DLeft = HidNpadButton_Left, DRight = HidNpadButton_Right, DUp = HidNpadButton_Up, L = HidNpadButton_L, R = HidNpadButton_R, DDown = HidNpadButton_Down,
    LStickL = HidNpadButton_StickLLeft, LStickR = HidNpadButton_StickLRight, LStickU = HidNpadButton_StickLUp, LStickD = HidNpadButton_StickLDown, ZL = HidNpadButton_ZL, ZR = HidNpadButton_ZR, LStick = HidNpadButton_StickL, RStick = HidNpadButton_StickR,
    RStickL = HidNpadButton_StickRLeft, RStickR = HidNpadButton_StickRRight, RStickU = HidNpadButton_StickRUp, RStickD = HidNpadButton_StickRDown };
struct Input { uint64_t down = 0; bool up = false; float x = 0, y = 0;
    bool isDown(Button b) const { return down & static_cast<uint64_t>(b); }
    bool held = false; // a repeat, not a press
    bool isStep(Button b) const { return isDown(b); } bool isRepeating() const { return held; }
    uint64_t holding = 0; bool isHeld(Button b) const { return (holding | down) & static_cast<uint64_t>(b); }
    bool pressed = false, touching = false; bool touchDown() const { return pressed; } bool isTouching() const { return touching; }
    bool slid = false; bool tapped() const { return up && !slid; } // tapped: it came down there too
    bool touchUp() const { return up; } float startX = 0; float touchStartX() const { return startX; } float touchX() const { return x; } float touchY() const { return y; }
    float startY = 0; float touchDeltaX() const { return x - startX; } float touchDeltaY() const { return y - startY; } bool twoFingers() const { return false; } };
struct ThreadPool { bool acceptingTasks() const { return false; } std::future<void> submit(std::function<void()>) { return {}; } };
}
namespace ui::glyph { struct ActionHint { std::string b, t; }; inline std::string button(nxui::Button) { return {}; } inline std::string dpad() { return {}; }
inline void drawHintBar(nxui::Renderer&, nxui::Font&, nxui::Font&, const std::vector<ActionHint>&, float, float, float) {} }
namespace home { inline bool anyInputHeld(nxui::Input&) { return false; } }
namespace settings::system_prefs { inline float vibrationVolume() { return 1.f; } }
namespace bluetooth { inline bool IsAvailable() { return true; } inline bool IsRadioEnabled() { return true; } inline void StartGamepadPairing() {}
inline void StopGamepadPairing() {} inline void KeepGamepadPairing() {} inline bool GamepadPairingFailed() { return false; } }
enum class Sfx { HomeReturn = 900, ThemeToggle = 99, Navigate, Activate, ModalShow, ModalHide, ToggleOff, ConfirmPositive, PageChange, GiftOpen, ConfirmNegative };

namespace cards {
struct CardsSheet { struct Panel { std::function<void(nxui::Renderer&, const nxui::Rect&, float, bool)> draw; std::function<bool(nxui::Input&)> input; std::function<bool()> busy; };
    struct Section { std::string title; std::vector<int> rows; std::string icon; nxui::Color iconColor; std::string key; Panel panel; int category = 0; bool inside = false; }; };
struct CardsChrome { void setNewPerFrame(int) {} int newLeft() const { return 5; }
    static inline const nxui::Color kWhite{1, 1, 1, 1};
    nxui::Font t{30}, l{22}, s{18};
    nxui::Font& titleFont() { return t; } nxui::Font& labelFont() { return l; } nxui::Font& smallFont() { return s; }
    static nxui::Color accent(float a = 1) { return {0.35f, 0.62f, 1, a}; } static nxui::Color chargeColor() { return {0.3f, 0.85f, 0.4f, 1}; }
    void textMid(nxui::Renderer&, nxui::Font&, const std::string&, float, float, const nxui::Color&);
    void textMarquee(nxui::Renderer& r, nxui::Font& f, const std::string& s2, float x, float y, float w, const nxui::Color& c, bool = false) {
        if (f.measure(s2).x > w) std::printf("!! too long (scrolls): %s\n", s2.c_str()); textMid(r, f, s2, x, y, c); }
    static int currentGlass() { return 1; }
    std::string fit(nxui::Font& f, const std::string& s2, float w) { if (f.measure(s2).x > w) std::printf("!! cut: %s\n", s2.c_str()); return s2; }
    std::vector<std::string> wrap(nxui::Font& f, const std::string&, float, int);
    static bool consoleIsOled() { return false; } const nxui::Texture* picture(const char* n) { static std::map<std::string, nxui::Texture> all; auto& t = all[n]; if (!t.s) t.s = cairo_image_surface_create_from_png(("romfs/icons/cards/" + std::string(n) + ".png").c_str()); return cairo_surface_status(t.s) ? nullptr : &t; }
    void iconWide(nxui::Renderer&, const char*, float, float, float, const nxui::Color&);
    void icon(nxui::Renderer& r, const char* n, float x, float y, float s2, const nxui::Color& c) { iconWide(r, n, x, y, s2, c); }
};
struct CardsHomeActivity {
    struct Pads; std::shared_ptr<Pads> m_pads;
    float m_time = 0; bool m_waitRelease = false, m_popupBackdropValid = true;
    struct { void playSfx(Sfx) {} } m_audio;
    struct L { void launchControllerRemapping() { std::printf("    -> remapping\n"); } };
    struct Cfg { bool receiveInBackground = false; }; struct Core { nxui::ThreadPool p; L l; Cfg c; Cfg& config() { return c; } void startBluetooth() {} nxui::ThreadPool& threadPool() { return p; } L& launcher() { return l; } } m_core;
    CardsChrome m_chrome; nxui::Font m_fontIcons{20};
    void reopenSettings() {} void drawGlassCard(nxui::Renderer& r, const nxui::Rect& b, float rad, float a) { r.drawRoundedRect(b, {0.12f, 0.13f, 0.19f, 0.95f * a}, rad); }
    struct PadWatch; std::shared_ptr<PadWatch> m_padWatch; void watchPadArrivals();
    
    struct { std::string key; bool closing = false; bool isOpen() const { return !key.empty(); } bool isClosing() const { return closing; } nxui::Rect area{353, 24, 876, 620}; nxui::Rect panelArea() const { return area; } void open(const std::string&, std::vector<CardsSheet::Section> s) { key = s.front().key; } std::string sectionKey() const { return key; } void close() { key.clear(); } void goInside(const std::string& k) { key = k; } } m_sheet;
    std::function<void(nxui::Renderer&, float, float, float)> m_toastArt; CardsSheet::Section remapSection() { CardsSheet::Section s; s.key = "buttons"; s.inside = true; return s; }
    CardsSheet::Section padsSection(); void openSettingsSection(const char* k) { m_sheet.key = k; } int tests = 0; void openPadTest() { ++tests; }
    std::string m_subSheetTitle; bool m_btAudioSheet = false, m_leaving = false, m_launching = false;
    struct { bool isLocked() const { return false; } } m_lock;
    enum class OverlayAsk { None, Pads, ReceiveOn, ReceiveOff, Music, Settings }; OverlayAsk takeOverlayAsk(); void pumpOverlayAsk(); OverlayAsk m_overlayAsk = OverlayAsk::None; bool m_overlayAskChecked = false;
    struct { bool isOpen() const { return false; } } m_musicSheet; void openMusicSheet() {} void openSettingsSheet() {} struct { bool receiveListening = true; } m_status; void toggleReceive() { m_core.c.receiveInBackground = !m_core.c.receiveInBackground; }
    void showToast(const std::string& s, const char* = nullptr) { std::printf("    toast: %s\n", s.c_str()); }
    bool padsOpen() const; void openPads(); void startPads(); void endPads(); void updatePads(float); bool padsBusy() const; bool handlePadsInput(nxui::Input&);
    void drawPads(nxui::Renderer&, const nxui::Rect&, float, bool); void startPadSearch(); void stopPadSearch(); void openPadMenu(int); void runPadMenu(int); void runPadButton(int);
    bool swapPads(int, int); void compactPads(); void finishPadOrder();
};
}
