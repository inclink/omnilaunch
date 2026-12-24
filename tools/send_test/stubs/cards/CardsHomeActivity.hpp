#pragma once
// PC stand-ins for CardsSendPanel.cpp and the copy animation of CardsChrome.cpp.
#define CardsHomeActivity PadsHomeActivity
#define CardsChrome PadsChrome
#include "../../../pads_test/stubs/fake.hpp"
#undef CardsHomeActivity
#undef CardsChrome
#include <algorithm>
#include <cmath>
struct AppConfig { struct CardsPrefs { static constexpr int kGames = 0; } cards; std::vector<std::uint64_t> opened; void noteOpened(std::uint64_t id, std::uint64_t) { opened.push_back(id); } std::uint64_t nextLastOpenedAt() { return 1; } };
struct AppEntry { std::uint64_t titleId = 0; std::string title, englishTitle; };
namespace cards {
namespace layout { inline constexpr float kCardRadius = 18.f; }
enum class CopyPlace { None = 0, GameCard = 1, Console = 2, MicroSd = 3, External = 4, Captures = 5 };
struct StatusSnapshot { float installProgress = 0; CopyPlace installFrom{}, installTo{}; bool installPaused = false; };
struct CardsChrome : PadsChrome {
    static inline const nxui::Color kInstallInk{0.36f, 0.78f, 1.f, 1.f};
    void textWords(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float cy, const nxui::Color& c, float = 1.f) { textMid(r, f, s, x, cy, c); }
    static void drawConsoleIcon(nxui::Renderer& r, float cx, float cy, float h, float fill, float a);
    void drawMicroSdIcon(nxui::Renderer& r, float cx, float cy, float h, float a);
    void drawCopyPlace(nxui::Renderer& r, CopyPlace place, float cx, float cy, float scale, float fill, float a);
    void drawCopyRoute(nxui::Renderer& r, const StatusSnapshot& st, const nxui::Rect& box, float cy, float time, float a);
};
struct CardEntry { AppEntry app; std::unique_ptr<nxui::Texture> icon; };
struct Catalog { // the row: the games of the console, with the one that arrives first
    std::vector<CardEntry> e; std::vector<std::uint64_t> own{1, 2, 3}; std::uint64_t in = 0;
    std::vector<AppEntry> list{{1}, {2}, {3}}; const std::vector<AppEntry>& all() const { return list; }
    int count() const { return int(e.size()); } CardEntry& at(int i) { return e[std::size_t(i)]; }
    int indexOf(std::uint64_t id) const { for (int i = 0; i < count(); ++i) if (e[std::size_t(i)].app.titleId == id) return i; return -1; }
    std::vector<std::uint64_t> pageIds() const { std::vector<std::uint64_t> o; for (auto& c : e) o.push_back(c.app.titleId); return o; }
    void setIncoming(std::uint64_t id, std::string, std::string) { in = id; } std::uint64_t incoming() const { return in; } bool loading() const { return false; }
    template <class C> void rebuild(const C&) { e.clear(); auto add = [&](std::uint64_t id) { CardEntry c; c.app.titleId = id; e.push_back(std::move(c)); }; if (in) add(in); for (auto id : own) add(id); }
};
struct CardsHomeActivity {
    float m_time = 1, m_scroll = 0, m_detailChangedAt = 0, m_switchFade = -1; bool m_waitRelease = false, m_moving = false, m_shareOpen = false, m_libraryOpen = false, m_cardOptOpen = false, m_launching = false, m_leaving = false, m_topZone = false, m_panelZone = false;
    int m_page = 0, m_selected = 0, reflows = 0; std::vector<std::string> commands; int canceled = 0;
    struct { void playSfx(Sfx) {} } m_audio; struct Core { AppConfig c; AppConfig& config() { return c; } } m_core; bool m_configSaveDirty = false; bool rowInSight() { return !overlayActive() && !m_libraryOpen; } int homePage(std::uint64_t, const std::string&, const std::string&, const std::string&) const { return 0; }
    struct Shut { bool isOpen() const { return false; } } m_sheet, m_musicSheet, m_newsSheet; struct { bool isLocked() const { return false; } } m_lock;
    CardsChrome m_chrome; nxui::Font m_fontIcons{20}; Catalog m_catalog;
    bool overlayActive() const { return m_send.open; } bool isRunningCard(std::uint64_t) const { return false; }
    void goToPage(int p, int) { m_page = p; } void beginReflow(const std::vector<std::uint64_t>& b) { if (b != m_catalog.pageIds()) ++reflows; }
    void otherSwitchCommand(const std::string& s) { commands.push_back(s); } void cancelTransfer() { ++canceled; }
    std::string transferLabel() const { return "Reconectando"; }
    void drawGlassCard(nxui::Renderer& r, const nxui::Rect& b, float rad, float a) { r.drawRoundedRect(b, {0.12f, 0.13f, 0.19f, 0.95f * a}, rad); }
#include "state.inc"
};
}
