#pragma once
// PC stand-ins for CardsActivity.cpp, on those of the pads test.
#define CardsHomeActivity PadsHomeActivity
#include "../../../pads_test/stubs/fake.hpp"
#undef CardsHomeActivity
#include <algorithm>
#include <cmath>
#include <future>
#include <map>
struct AppConfig { struct CardsPrefs { static constexpr int kGames = 0; }; std::map<std::uint64_t, std::uint64_t> playtime; std::vector<std::pair<int, std::uint64_t>> playDays;
    std::string customTitle(std::uint64_t, const std::string& t) const { return t; } std::uint64_t lastOpenedAt(std::uint64_t) const { return 0; } };
struct AppEntry { std::uint64_t titleId = 0; std::string title; };
namespace IconStreamer { struct DecodedIcon { int w = 0, h = 0; std::vector<std::uint8_t> rgba; }; }
struct Pool { bool acceptingTasks() const { return true; } template <class F> std::future<void> submit(F f) { f(); std::promise<void> p; p.set_value(); return p.get_future(); } };
namespace cards {
struct CardsCatalog { std::vector<AppEntry> list; const std::vector<AppEntry>& all() const { return list; } static void decodeCardIcon(IconStreamer::DecodedIcon&, std::uint64_t, const std::string&, const std::string&) {} };
struct CardsHomeActivity {
    float m_inputDt = 1 / 60.f, m_time = 1, m_detailChangedAt = 0; bool m_waitRelease = false, m_popupBackdropValid = true; int m_page = 2, m_selected = -1;
    struct { void playSfx(Sfx) {} } m_audio; struct { Pool pool; AppConfig c; Pool& threadPool() { return pool; } AppConfig& config() { return c; } } m_core;
    struct App { int gpu() { return 0; } int renderer() { return 0; } } m_app; App& app() { return m_app; }
    CardsChrome m_chrome; nxui::Font m_fontIcons{20}; CardsCatalog m_catalog;
    void goToPage(int p, int) { m_page = p; } int findCard(std::uint64_t id) const { return static_cast<int>(id); }
    void drawGlassCard(nxui::Renderer& r, const nxui::Rect& b, float rad, float a) { r.drawRoundedRect(b, {0.12f, 0.13f, 0.19f, 0.95f * a}, rad); }
    struct ActivityView; std::shared_ptr<ActivityView> m_activity;
    bool activityOpen() const; void openActivity(); void closeActivity(bool sound = true); void updateActivity(); void handleActivityInput(nxui::Input& in); void drawActivity(nxui::Renderer& ren);
};
}
