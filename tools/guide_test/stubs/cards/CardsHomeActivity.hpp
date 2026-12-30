#pragma once
#include "../../../viewer_test/stubs/cards/CardsHomeActivity.hpp"
#include "cards/TouchScroll.hpp"
#include <map>
#define CardsHomeActivity GuideActivity
namespace cards { struct GuideChrome : CardsChrome { static void drawBlueBackground(nxui::Renderer&, float, bool, float = 1) {} };
#define CardsChrome GuideChrome
namespace pages { enum class SystemTile { LiveTv = 18 }; inline std::uint64_t systemId(SystemTile t) { return 900 + int(t); } }
struct CardEntry { struct { std::uint64_t titleId = 0; bool cart = false; bool isGameCardInserted() const { return cart; } } app; bool isRom = false; int romPage = 0; };
struct CardsHomeActivity { bool dockHeld() const { return false; }
    struct App { nxui::Input in; nxui::Input& input() { return in; } } m_app; float m_time = 20, m_inputDt = 1 / 60.f; CardsChrome m_chrome; nxui::Font m_fontIcons{22}, m_fontLockText{34}; int saved = 0, sfx = 0, toasts = 0, tours = 0; bool locked = false, sheet = false, musicOpen = false;
    struct Cfg { struct { int tips = -1; bool bgMotion = true; } cards; bool receiveInBackground = false; }; struct { Cfg c; Cfg& config() { return c; } } m_core;
    struct { CardsHomeActivity* o; void playSfx(Sfx) { ++o->sfx; } } m_audio{this}; struct { CardsHomeActivity* o; bool isLocked() const { return o->locked; } } m_lock{this};
    struct { CardsHomeActivity* o; bool isOpen() const { return o->sheet; } } m_sheet{this}; struct { CardsHomeActivity* o; bool isOpen() const { return o->musicOpen; } } m_musicSheet{this}; struct { bool isOpen() const { return false; } } m_newsSheet;
    struct { std::vector<CardEntry> e{CardEntry{}, CardEntry{}}; int count() const { return int(e.size()); } CardEntry& at(int i) { return e[std::size_t(i)]; } bool loading() const { return false; } } m_catalog; struct { bool checked = true; } m_whatsNew;
    struct { struct { int count = 0; bool needsFormat = false; } drive; } m_facts; bool m_factsKnown = true; int asked = 0; void refreshSettingsFacts() { ++asked; } void pollSettingsFacts() {} std::string onlineCore(const CardEntry& c) const { return c.romPage == 12 ? "" : "snes9x"; }
    bool m_shareOpen = false, m_shareAlbumMode = true, m_mini = false, m_powerOpen = false, m_dotsOpen = false, m_cardOptOpen = false, m_moving = false, m_framing = false, m_musicIdle = false, m_launching = false, m_leaving = false, m_topZone = false, m_panelZone = false, m_popupBackdropValid = false, m_waitRelease = false; int m_sharePreview = -1, m_tutorialCard = 0, m_selected = 0; float m_switchFade = -1; std::vector<int> m_shots{1, 2};
    bool leaveSplashActive() const { return false; } bool overlayActive() const { return m_guide.open || m_tip.open; } void saveConfig(const char*) { ++saved; } void ensureClockFont() {} float driftTime() const { return m_time; } void showToast(const std::string&) { ++toasts; } void repeatTour() { ++tours; closeGuide(); }
    bool previewBackground(nxui::Renderer& r, float a) { r.drawGradientRect({0, 0, 1280, 720}, {.10f, .22f, .44f, a}, {.04f, .08f, .20f, a}); return true; }
    void drawGlassCard(nxui::Renderer& r, const nxui::Rect& c, float rad, float a) { r.drawRect({0, 0, 1280, 720}, {0, 0, 0, .45f * a}); r.drawRoundedRect(c, {.10f, .115f, .16f, .95f * a}, rad); r.drawRoundedRectOutline(c, {1, 1, 1, .16f * a}, rad, 1.5f); }
#include "guide.inc"
}; }
