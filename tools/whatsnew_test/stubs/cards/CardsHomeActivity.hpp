#pragma once
#include "../../../viewer_test/stubs/cards/CardsHomeActivity.hpp"
#define CardsHomeActivity NewsActivity
namespace cards { struct CardsHomeActivity {
    float m_time = 2, m_inputDt = 1 / 60.f, m_noticeSoundAt = -10; CardsChrome m_chrome; nxui::Font m_fontIcons{22}; int saved = 0, sfx = 0, buzz = 0; bool sound = true, locked = false;
    struct App { nxui::Input in; nxui::Input& input() { return in; } } m_app; App& app() { return m_app; }
    struct Cfg { struct { int whatsNewSeen = 0; bool tutorialDone = true; } cards; }; struct { Cfg c; Cfg& config() { return c; } } m_core; struct { CardsHomeActivity* o; void playSfx(Sfx) { ++o->sfx; } } m_audio{this};
    struct { CardsHomeActivity* o; bool isLocked() const { return o->locked; } } m_lock{this}; struct { bool isOpen() const { return false; } } m_sheet, m_musicSheet, m_newsSheet; struct { bool loading() const { return false; } } m_catalog;
    bool m_shareOpen = false, m_mini = false, m_powerOpen = false, m_dotsOpen = false, m_cardOptOpen = false, m_moving = false, m_framing = false, m_musicIdle = false, m_launching = false, m_leaving = false, m_popupBackdropValid = false, m_waitRelease = false; int m_tutorialCard = 0; float m_switchFade = -1;
    bool leaveSplashActive() const { return false; } bool overlayActive() const { return m_whatsNew.open; } void saveConfig(const char*) { ++saved; } void notifyBuzz() { ++buzz; if (sound) m_noticeSoundAt = m_time; }
    void drawGlassCard(nxui::Renderer& r, const nxui::Rect& c, float rad, float a) { r.drawRect({0, 0, 1280, 720}, {0, 0, 0, .45f * a}); r.drawRoundedRect(c, {.10f, .115f, .16f, .95f * a}, rad); r.drawRoundedRectOutline(c, {1, 1, 1, .16f * a}, rad, 1.5f); }
    struct { bool open = false; } m_tour; bool tourNeeded() const { return false; }
#include "news.inc"
}; }
