#pragma once
// PC stand-ins for CardsLibrary.cpp and the parts of CardsHomeDraw.cpp and
// CardsHomePanel.cpp that test.sh takes out of them: a HOME with invented games.
#define CardsHomeActivity PadsHomeActivity
#define CardsChrome PadsChrome
#define Sfx PadsSfx
#include "core/VitaGames.hpp"
#include "../../../pads_test/stubs/fake.hpp"
#undef CardsHomeActivity
#undef CardsChrome
#undef Sfx
#include "cards/CardsLayout.hpp"
#include "cards/CardsMotion.hpp"
#include "cards/TouchScroll.hpp"
#include <nxui/core/Animation.hpp>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <optional>
#include <unordered_map>
enum class Sfx { Navigate, ModalShow, ModalHide, SpaceChange, Activate, ToggleOff, ConfirmPositive };
struct AppConfig { struct CardsPrefs { static constexpr int kGames = 0, kHomebrew = 1, kNintendo = 2, kMedia = 3; bool motion = true, titlePics = false; std::vector<int> order = {0, 1, 4, 2, 3}; std::vector<std::uint64_t> logoTitles;
    struct DockItem { std::uint64_t id = 0; std::string name, icon; int page = 0; }; static constexpr int kDockMost = 5; std::vector<DockItem> dock; int dockPair = 0; } cards;
    int cardsSort = 0; std::uint64_t playtimeOf(std::uint64_t id) const { return id == 3 ? 5700 : 0; } };
struct AppEntry { std::uint64_t titleId = 0; std::string title; bool cart = false, in = true, opens = true; bool isGameCard() const { return cart; } bool isGameCardInserted() const { return in; } bool canLaunch() const { return opens; } };
namespace retro { inline std::string pageName(int p) { static const char* n[] = {"Juegos", "Homebrew", "Sistema", "Multimedia", "Super Nintendo"}; return n[p]; } }
namespace switchu::menu::playtime { inline std::string format(std::uint64_t) { return "1 h 35 min"; } }
namespace hbupdate { struct Offer { std::string latest; }; struct Installed { std::string a, b, c; }; inline const Offer* pendingOffer(int, Installed) { return nullptr; } }
namespace cards {
namespace pages { inline bool forgetDock(AppConfig::CardsPrefs& p, std::uint64_t id) { for (std::size_t i = 0; i < p.dock.size(); ++i) if (p.dock[i].id == id) { if (int(i) < p.dockPair) --p.dockPair; p.dock.erase(p.dock.begin() + long(i)); return true; } return false; }
    inline std::uint64_t libraryId() { return 0xFF00000000000099ULL; } inline std::vector<int> shown(const AppConfig::CardsPrefs& p) { return p.order; }
    inline bool moveShown(AppConfig::CardsPrefs& p, int page, int d) { const auto i = std::find(p.order.begin(), p.order.end(), page) - p.order.begin(); if (i + d < 1 || i + d >= int(p.order.size())) return false; std::swap(p.order[i], p.order[i + d]); return true; }
    inline int step(const AppConfig::CardsPrefs& p, int page, int d) { const int n = int(p.order.size()), i = int(std::find(p.order.begin(), p.order.end(), page) - p.order.begin()); return p.order[(i + d + n) % n]; } }
struct CardsChrome : PadsChrome { static inline const nxui::Color kGreen{.3f, .85f, .4f, 1};
    static void drawCover(nxui::Renderer& r, const nxui::Texture* t, const nxui::Rect& d, float rad, const nxui::Color& k) { r.drawTextureRounded(t, d, rad, k); }
    void glassCircle(nxui::Renderer& r, float x, float y, float d, bool focus, const char* n, float s, float) { r.drawCircle({x, y}, d / 2, {1, 1, 1, focus ? .26f : .12f}); if (n) icon(r, n, x, y, s, kWhite); }
    void setIslandsLeftLimit(float) {} template <class... A> void drawTopBar(A...) {} };
struct CardEntry { AppEntry app; std::unique_ptr<nxui::Texture> icon; bool system = false, customIcon = false, needsDownload = false, isHomebrew = false; std::string author, homebrewPath, version, iconFile; bool isVita = false; vita::Game vita; };
struct Catalog { std::vector<CardEntry> e; std::vector<int> bySort[3]; bool lib = false; int count() const { return int(e.size()); } CardEntry& at(int i) { return e[std::size_t(i)]; } const CardEntry& at(int i) const { return e[std::size_t(i)]; }
    int indexOf(std::uint64_t id) const { for (int i = 0; i < count(); ++i) if (e[std::size_t(i)].app.titleId == id) return i; return -1; } bool loading() const { return false; } std::uint64_t incoming() const { return 0; } bool onlyInLibrary(std::uint64_t) const { return false; }
    const nxui::Texture* parkedIcon(std::uint64_t) const { return parked.get(); } std::unique_ptr<nxui::Texture> parked; void setLibraryMode(bool on) { lib = on; } std::function<void(int)> fill; void setPage(int p, const AppConfig&) { fill(p); }
    void sort(const AppConfig& c) { std::stable_sort(e.begin(), e.end(), [&](const CardEntry& a, const CardEntry& b) { const auto k = [&](std::uint64_t i) { return c.cardsSort == 0 ? i : c.cardsSort == 1 ? (i * 7) % 31 : (i * 11) % 37; }; return k(a.app.titleId) < k(b.app.titleId); }); } };
struct CardsHomeActivity {
    struct ReturnOrigin { bool valid = false; int page = 0; std::uint64_t focusId = 0; int panel = -1; } m_returnOrigin, m_launchOrigin; float m_launchOriginAt = 0;
    float m_time = 5, m_libraryScroll = 0, m_libraryIn = 0, m_libraryOutAt = -1, m_detailChangedAt = 0, m_scroll = 0, m_pageIn = 1, m_tabScroll = -1; int m_page = 0, m_pageDir = 1, m_libraryPage = 0, m_selected = 0, m_panelIndex = 0;
    bool m_waitRelease = false, m_libraryOpen = false, m_pick = false, m_topZone = false, m_panelZone = false, m_returnToLibrary = false; std::vector<std::uint64_t> m_picked; TouchScroll m_libraryFinger; bool m_libraryFree = false; float m_inputDt = 1 / 60.f;
    struct { void playSfx(Sfx) {} } m_audio; struct { AppConfig c; AppConfig& config() { return c; } const AppConfig& config() const { return c; } } m_core; struct { bool isLocked() const { return false; } } m_lock;
    struct { nxui::Texture* cover(std::uint64_t) const { return nullptr; } const nxui::Texture* logo(std::uint64_t) const { return nullptr; } bool logoMissing(std::uint64_t) const { return true; } float logoShownAt(std::uint64_t) const { return 0; } } m_art;
    struct { std::uint64_t titleId = 0; std::optional<std::uint64_t> lastPlayed; std::string version; } m_details; float m_detailsAt = 0; std::optional<int> m_hbState; bool m_hbJob = false;
    std::uint64_t m_logoId = 0, m_logoPrevId = 0, running = 0, m_leavePreviewSuspendedTitleId = 0; float m_logoA = 0, m_logoPrevA = 0, m_logoLeftAt = -10, m_titleWaitedAt = -10;
    CardsChrome m_chrome; nxui::Font m_fontIcons{24}; Catalog m_catalog; nxui::Input in; struct App { nxui::Input& i; nxui::Input& input() { return i; } }; App app() { return {in}; }
    bool isRunningCard(std::uint64_t id) const { return id == running && id; } std::string lastPlayedText(std::uint64_t) const { return ""; } float driftTime() const { return m_time; }
    int heldStep(int d, float, float) { return d; } void openCardOptions() {} void activateSelected() {} void saveConfig(const char*) {} bool m_launching = false, m_leaving = false; bool onBareHome() const { return !m_libraryOpen; }
    void drawCard(nxui::Renderer& r, int i, const nxui::Rect& b, float chosen) { if (m_catalog.at(i).app.titleId == m_eject.id) { m_eject.tile = b; m_eject.tileAt = m_time; } r.drawTextureRounded(m_catalog.at(i).icon.get(), b, 18, CardsChrome::kWhite); if (chosen < 1) r.drawRoundedRect(b, {0, 0, 0, .3f * (1 - chosen)}, 18); }
    void saveReturnState(); void loadReturnState(); void showLibraryCard(int); int findCard(std::uint64_t); void resumeLibrary(std::uint64_t); void openLibrary(bool); void closeLibrary(); bool libraryCellRect(int, nxui::Rect&) const; void handleLibraryInput(); void drawLibrary(nxui::Renderer&);
    void drawPanel(nxui::Renderer&); void drawHintChips(nxui::Renderer&, const std::string&); void leaveLibrary(); void updateLibraryOut(); float cardPresence(const AppEntry&, float*);
#include "state.inc"
    bool m_pageQuiet = false; std::string toast; void showToast(const std::string& s, const char* = "") { toast = s; } void goToPage(int p, int) { m_page = p; }
#include "tabs.inc"
#include "dock.inc"
    enum class BuildPart { Ground, Bar, Tab, Focus, Info, Shine }; struct { float buildAt = -1; int buildCards = 9; } m_tour; float buildFocusAt() const; float buildK(BuildPart, int = 0) const; bool buildCard(int, nxui::Rect&, float&) const; void drawBuildShine(nxui::Renderer&);
};
}
