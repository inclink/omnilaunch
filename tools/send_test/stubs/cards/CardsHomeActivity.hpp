#pragma once
// PC stand-ins for CardsSendPanel.cpp and the copy animation of CardsChrome.cpp.
#define CardsHomeActivity PadsHomeActivity
#define CardsChrome PadsChrome
#include "../../../pads_test/stubs/fake.hpp"
#undef CardsHomeActivity
#undef CardsChrome
#include "cards/TouchScroll.hpp"
#include <algorithm>
#include <cmath>
struct AppConfig { struct CardsPrefs { static constexpr int kGames = 0; std::vector<std::uint64_t> gifts; } cards; int cartInstallTarget = 5; std::string customTitle(std::uint64_t, const std::string& t) const { return t; } std::vector<std::uint64_t> opened; void noteOpened(std::uint64_t id, std::uint64_t) { opened.push_back(id); } std::uint64_t nextLastOpenedAt() { return 1; } };
struct AppEntry { std::uint64_t titleId = 0; std::string title, englishTitle; bool isUsbGame() const { return false; } };
namespace IconStreamer { struct DecodedIcon { int w = 0, h = 0; std::vector<std::uint8_t> rgba; }; }
struct OverlayDialog { struct ButtonDef { std::string label; std::function<void()> go; bool on = true; }; std::string title, body; std::vector<ButtonDef> buttons; bool up = false; bool isActive() const { return up; }
    void show(std::string t, std::string b, std::vector<ButtonDef> d, int, std::function<void()>) { title = t; body = b; buttons = std::move(d); up = true; } void press(int i) { up = false; auto go = buttons[std::size_t(i)].go; go(); } };
struct ProgressDialog { bool isActive() const { return false; } };
struct Pool { bool acceptingTasks() const { return true; } template <class F> std::future<void> submit(F f) { f(); std::promise<void> p; p.set_value(); return p.get_future(); } };
namespace cards {
namespace layout { inline constexpr float kCardRadius = 18.f; }
enum class CopyPlace { None = 0, GameCard = 1, Console = 2, MicroSd = 3, External = 4, Captures = 5 };
struct StatusSnapshot { float installProgress = 0; CopyPlace installFrom{}, installTo{}; bool installPaused = false; };
struct CardsChrome : PadsChrome {
    static inline const nxui::Color kInstallInk{0.36f, 0.78f, 1.f, 1.f};
    void textWords(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float cy, const nxui::Color& c, float = 1.f) { textMid(r, f, s, x, cy, c); }
    void drawConsoleIcon(nxui::Renderer& r, float cx, float cy, float h, float fill, float a);
    void drawMicroSdIcon(nxui::Renderer& r, float cx, float cy, float h, float a);
    void drawCopyPlace(nxui::Renderer& r, CopyPlace place, float cx, float cy, float scale, float fill, float a);
    void drawCopyRoute(nxui::Renderer& r, const StatusSnapshot& st, const nxui::Rect& box, float cy, float time, float a);
};
struct CardsCatalog { static void decodeCardIcon(IconStreamer::DecodedIcon&, std::uint64_t, const std::string&, const std::string&) {} };
struct CardEntry { AppEntry app; std::unique_ptr<nxui::Texture> icon; };
struct Catalog { // the row: the games of the console, with the one that arrives first
    std::vector<CardEntry> e; std::vector<std::uint64_t> own{1, 2, 3}; std::uint64_t in = 0;
    std::vector<AppEntry> list{{1}, {2}, {3}}; std::vector<std::tuple<std::uint64_t, std::string, std::string>> roms; auto romList() const { return roms; } void forgetRom(const std::string& p) { std::erase_if(roms, [&](auto& r) { return std::get<2>(r) == p; }); } const std::vector<AppEntry>& all() const { return list; }
    int count() const { return int(e.size()); } CardEntry& at(int i) { return e[std::size_t(i)]; }
    int indexOf(std::uint64_t id) const { for (int i = 0; i < count(); ++i) if (e[std::size_t(i)].app.titleId == id) return i; return -1; }
    std::vector<std::uint64_t> pageIds() const { std::vector<std::uint64_t> o; for (auto& c : e) o.push_back(c.app.titleId); return o; }
    void setIncoming(std::uint64_t id, std::string, std::string) { in = id; } std::uint64_t incoming() const { return in; } bool loading() const { return false; }
    template <class C> void rebuild(const C&) { e.clear(); auto add = [&](std::uint64_t id) { CardEntry c; c.app.titleId = id; e.push_back(std::move(c)); }; if (in) add(in); for (auto id : own) add(id); }
};
struct CardsHomeActivity {
    float m_inputDt = 1 / 60.f, m_time = 1, m_scroll = 0, m_detailChangedAt = 0, m_switchFade = -1; bool m_waitRelease = false, m_moving = false, m_shareOpen = false, m_libraryOpen = false, m_cardOptOpen = false, m_launching = false, m_leaving = false, m_topZone = false, m_panelZone = false;
    int m_page = 0, m_selected = 0, reflows = 0; std::vector<std::string> commands; int canceled = 0;
    struct { void playSfx(Sfx) {} } m_audio; struct Core { Pool pool; Pool& threadPool() { return pool; } AppConfig c; AppConfig& config() { return c; } } m_core; bool m_configSaveDirty = false; bool rowInSight() { return !overlayActive() && !m_libraryOpen; } int homePage(std::uint64_t, const std::string&, const std::string&, const std::string&) const { return 0; }
    struct Shut { bool isOpen() const { return false; } } m_sheet, m_musicSheet, m_newsSheet; struct { bool isLocked() const { return false; } } m_lock;
    std::shared_ptr<OverlayDialog> m_userSelect = std::make_shared<OverlayDialog>(); std::shared_ptr<ProgressDialog> m_deleteProgress; struct { template <class T> void setFocus(T) {} } m_focus; auto& focusManager() { return m_focus; } struct App { int gpu() { return 0; } int renderer() { return 0; } } m_app; App& app() { return m_app; }
    bool m_popupBackdropValid = true, deleting = false; bool deleteRunning() const { return deleting; } void reopenSettings() {} void showToast(const std::string& s, const char* = nullptr) { toast = s; } std::string toast; void saveConfig(const char*) {}
    struct { std::uint64_t id = 0; } m_cartInstall; std::string installStatusText() const { return "Moviendo 42% · 38 MB/s"; } void cancelCartInstall() { ++canceled; } void requestDaemonCopy(std::uint64_t id, const std::string&, int to, int what) { commands.push_back("copy " + std::to_string(id) + " " + std::to_string(to) + " " + std::to_string(what)); m_cartInstall.id = id; } void startDeleteSoftware(std::uint64_t id, const std::string&, bool) { commands.push_back("delete " + std::to_string(id)); } bool usbBusy() const { return cartInstallActive(); } bool cartInstallActive() const { return m_cartInstall.id != 0; } float cartInstallFraction() const { return .42f; }
    CardsChrome m_chrome; nxui::Font m_fontIcons{20}; Catalog m_catalog;
    bool overlayActive() const { return m_send.open || m_recv.open; } bool isRunningCard(std::uint64_t) const { return false; }
    void goToPage(int p, int) { m_page = p; } void beginReflow(const std::vector<std::uint64_t>& b) { if (b != m_catalog.pageIds()) ++reflows; }
    void shareCommand(const std::string& s) { commands.push_back(s); } void cancelTransfer() { ++canceled; }
    std::string transferLabel() const { return "Reconectando"; } std::string transferWhat() const; std::string transferCount() const;
    void drawGlassCard(nxui::Renderer& r, const nxui::Rect& b, float rad, float a) { r.drawRoundedRect(b, {0.12f, 0.13f, 0.19f, 0.95f * a}, rad); }
#include "state.inc"
};
}
