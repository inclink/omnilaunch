#pragma once
// PC stand-ins for CardsCardMenuView.cpp: a HOME with one game chosen.
#define CardsHomeActivity PadsHomeActivity
#define CardsChrome PadsChrome
#include "../../../pads_test/stubs/fake.hpp"
#undef CardsHomeActivity
#undef CardsChrome
#include "cards/TouchScroll.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
struct AppConfig { struct CardsPrefs { static constexpr int kGames = 0; }; std::uint64_t played = 45120; std::uint64_t playtimeOf(std::uint64_t) const { return played; } };
struct AppEntry { std::uint64_t titleId = 0; bool isUsbGame() const { return false; } bool isGameCard() const { return false; } };
namespace cards {
struct CardsChrome : PadsChrome { static void drawCover(nxui::Renderer& r, const nxui::Texture* t, const nxui::Rect& d, float rad, const nxui::Color& k); };
struct CardEntry { AppEntry app; std::unique_ptr<nxui::Texture> icon; bool system = false, customIcon = false, needsDownload = false, isRom = false; std::string author, homebrewPath, romPath; };
struct Catalog { std::vector<CardEntry> e; int count() const { return int(e.size()); } const CardEntry& at(int i) const { return e[std::size_t(i)]; } };
struct Pic : nxui::Texture { int width() const { return cairo_image_surface_get_width(s); } int height() const { return cairo_image_surface_get_height(s); } };
struct CardsHomeActivity {
    float m_inputDt = 1 / 60.f, m_time = 1; bool m_waitRelease = false, m_popupBackdropValid = true; int m_page = 0, m_selected = 0;
    struct { void playSfx(Sfx) {} } m_audio; struct { AppConfig c; AppConfig& config() { return c; } } m_core;
    CardsChrome m_chrome; nxui::Font m_fontIcons{20}; Catalog m_catalog;
    struct { nxui::Texture c, b, l; const nxui::Texture* cover(std::uint64_t) const { return c.s ? &c : nullptr; } const nxui::Texture* background(std::uint64_t) const { return b.s ? &b : nullptr; } const nxui::Texture* logo(std::uint64_t) const { return l.s ? &l : nullptr; } } m_art;
    struct { std::uint64_t titleId = 1; std::optional<std::uint64_t> lastPlayed = 5; std::string version = "1.4.2"; std::uint64_t sizeBytes = 14ull << 30; bool hasUpdate = true, hasDlc = true; } m_details;
    std::string lastPlayedText(std::uint64_t) const { return "Jugado hace 2 días"; }
    void drawGlassCard(nxui::Renderer& r, const nxui::Rect& b, float rad, float a) { r.drawRect({0, 0, 1280, 720}, {0, 0, 0, .45f * a}); r.drawRoundedRect(b, {0.12f, 0.13f, 0.19f, 0.95f * a}, rad); }
    std::vector<std::string> ran; std::function<void(CardsHomeActivity&)> fill;
    void openCardOptions() { m_cardOptItems.clear(); fill(*this); finishCardOptions(); } void closeCardOptions() { m_cardOptOpen = false; }
#include "state.inc"
};
}
