#pragma once
#include <future>
namespace nxui { class GpuDevice; }
#include "../../../viewer_test/stubs/cards/CardsHomeActivity.hpp"
#include "cards/CardsLayout.hpp"
#define CardsHomeActivity TourActivity
namespace cards { struct TourChrome : CardsChrome { const nxui::Texture* picture(const char* n) { static std::map<std::string, nxui::Texture> all; auto& t = all[n]; if (!t.s) t.s = cairo_image_surface_create_from_png(("romfs/icons/cards/" + std::string(n) + ".png").c_str()); return &t; } static void drawBlueBackground(nxui::Renderer&, float, bool, float = 1) {} };
#define CardsChrome TourChrome
struct CardsHomeActivity { bool dockHeld() const { return false; }
    float m_time = 2, m_inputDt = 1 / 60.f; struct Chrome : CardsChrome {  } m_chrome; nxui::Font m_fontIcons{22}; int saved = 0, sfx = 0, wifi = 0, reboots = 0, ended = 0; bool slow = false, locked = false, trial = false, wifiShown = false;
    struct App { nxui::Input in; nxui::Input& input() { return in; } } m_app; App& app() { return m_app; }
    struct Cfg { struct { int tips = -1, whatsNewSeen = 0, tourStep = 0; bool tutorialDone = false, tourBuild = false, bgMotion = true, noticesTop = false, sounds = true; } cards; float sfxVolume = 1; }; struct Launcher { int* n; void reboot() { ++*n; } };
    struct Audio { std::future<void> loadFuture; void waitForLoad() {} }; struct Pool { template <class F> int submit(F f) { f(); return 0; } };
    struct { Cfg c; Launcher l; Audio a; Pool p; Audio& audioServices() { return a; } Pool& threadPool() { return p; } Cfg& config() { return c; } const Cfg& config() const { return c; } Launcher& launcher() { return l; } } m_core{{}, {&reboots}}; struct { CardsHomeActivity* o; void playSfx(Sfx) { ++o->sfx; } bool looked = false; float length = 8; int boots = 0, faded = 0; void forgetBoot() { looked = false; } bool bootLooked() const { return looked; } void loadBoot(const std::string&) { if (!o->slow) looked = true; } float playBoot(float) { ++boots; return length; } void fadeOutStart(int) { ++faded; } } m_audio{this};
    struct { CardsHomeActivity* o; bool isLocked() const { return o->locked; } } m_lock{this}; struct { bool isOpen() const { return false; } void close() {} void beginClose() {} } m_sheet, m_musicSheet, m_newsSheet; struct { bool open = false; float in = 0; } m_guide;
    struct { int wifiBars = -1; } m_status; struct { bool checked = false; int id = 117; } m_whatsNew; bool loadWhatsNew(const std::string&) { return true; }
    bool m_powerOpen = false, m_dotsOpen = false, m_cardOptOpen = false, m_moving = false, m_launching = false, m_leaving = false, m_popupBackdropValid = false, m_waitRelease = false; float m_switchFade = -1;
    float m_noticeDuckUntil = -1; enum class Bg { Covers, Waves, Picture } bg = Bg::Waves; Bg background() const { return bg; }
    nxui::Font m_fontClock{132}, m_fontLockText{34}; void ensureClockFont() {} float driftTime() const { return m_time; } bool previewBackground(nxui::Renderer& r, float) { r.drawGradientRect({0, 0, 1280, 720}, {.10f, .22f, .44f, 1}, {.04f, .08f, .20f, 1}); return true; }
    struct Entry { bool system; }; struct { std::vector<Entry> e{{false}, {false}, {false}, {true}}; bool load = false; bool loading() const { return load; } int count() const { return int(e.size()); } Entry& at(int i) { return e[std::size_t(i)]; } } m_catalog; bool ready = true; bool rowReady() const { return ready; }
    int page = 0, m_selected = 0; float m_scroll = 0, m_pageIn = 1, m_unlockEnterAt = -100; bool m_pageQuiet = false, m_topZone = false, m_panelZone = false; std::vector<int> m_rowGhosts; void goToPage(int p, int) { page = p; } bool overlay = false; bool running = true; bool overlayOn() const { return overlay; } bool overlayRunning() const { return overlay && running; }
    bool leaveSplashActive() const { return false; } bool overlayActive() const { return m_tour.open || tourBuilding(); } void saveConfig(const char*) { ++saved; }
    bool wifiOpen() const { return wifiShown; } void openWifi(bool) { ++wifi; wifiShown = true; } void startPowerOut(bool, std::function<void()> go) { go(); }
    void drawGlassCard(nxui::Renderer& r, const nxui::Rect& c, float rad, float a) { r.drawRect({0, 0, 1280, 720}, {0, 0, 0, .45f * a}); r.drawRoundedRect(c, {.10f, .115f, .16f, .95f * a}, rad); r.drawRoundedRectOutline(c, {1, 1, 1, .16f * a}, rad, 1.5f); }
#include "tour.inc"
}; }
