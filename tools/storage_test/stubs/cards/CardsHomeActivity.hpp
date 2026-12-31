#pragma once
// PC stand-ins for CardsStorage.cpp: a console with invented games and real files.
#define CardsHomeActivity PadsHomeActivity
#define CardsChrome PadsChrome
#define ThreadPool PadsThreadPool
#define Texture PadsTexture
#include "../../../pads_test/stubs/fake.hpp"
#undef CardsHomeActivity
#undef CardsChrome
#undef ThreadPool
#undef Texture
#include <filesystem>
#include <thread>
#include <chrono>
#include <tuple>
#include <algorithm>
namespace nxui { struct DecodedImage { int w = 0; bool valid() const { return w > 0; } };
struct Texture : PadsTexture { template <class... A> bool loadFromDecoded(A...) { return false; } static DecodedImage decodeFile(const std::string&, int) { return {}; } };
struct ThreadPool { std::vector<std::thread> all; bool acceptingTasks() const { return true; } ~ThreadPool() { for (auto& t : all) t.join(); }
    template <class F> std::future<void> submit(F f) { std::packaged_task<void()> p(std::move(f)); auto r = p.get_future(); all.emplace_back(std::move(p)); return r; } };
}
#include <switch/services/ns.h>
#include <cstring>
#include <set>
#include <mutex>
struct AppConfig { struct CardsPrefs { bool storageGrid = false; } cards; std::string customTitle(std::uint64_t, const std::string& t) const { return t; } };
struct AppEntry { std::uint64_t titleId; std::string title; bool isUsbGame() const { return false; } };
struct OverlayDialog { struct ButtonDef { std::string t; std::function<void()> f; bool on = true; }; std::string title, body; std::vector<ButtonDef> b; bool isActive() const { return false; }
    void show(std::string t, std::string s, std::vector<ButtonDef> k, int, std::function<void()>) { title = t; body = s; b = std::move(k); std::printf("    [%s] %s\n", t.c_str(), s.c_str()); for (auto& x : b) std::printf("       (%s)\n", x.t.c_str()); }
    bool press(const std::string& n) { for (auto& x : b) if (x.t == n) { auto f = x.f; f(); return true; } std::printf("!! no button %s\n", n.c_str()); return false; } };
struct ProgressDialog { bool on = false; bool isActive() const { return on; } void hide() { on = false; } void updateState(const std::string&, float) {} };
struct IconStreamer { struct DecodedIcon { int w = 0, h = 0; std::vector<u8> rgba; }; };
namespace switchu::titles { inline bool isProtectedTitleId(std::uint64_t) { return false; } inline bool isProtectedSwitchDir(const std::string& n) { return n == "OmniLaunch" || n == "DBI"; } }
namespace switchu { inline bool removeRecursive(const std::string& p) { std::error_code e; return std::filesystem::remove_all(p, e) > 0 && !e; } inline bool commitSdCard(const char*) { return true; } }
namespace switchu::menu { inline Result ensureNsService(const char*) { return 0; } }
namespace cards {
struct CardsChrome : PadsChrome { static inline const nxui::Color kInstallInk{.3f, .85f, .4f, 1};
    void drawConsoleIcon(nxui::Renderer& r, float x, float y, float h, float, float a) { r.drawRoundedRectOutline({x - h, y - h * .55f, h * 2, h * 1.1f}, {1, 1, 1, a}, 5, 2); }
    void drawMicroSdIcon(nxui::Renderer& r, float x, float y, float h, float a) { r.drawRoundedRect({x - h * .36f, y - h / 2, h * .72f, h}, {1, 1, 1, a * .9f}, 4); }
    void textWords(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float y, const nxui::Color& k) { textMid(r, f, s, x, y, k); } };
namespace pages { inline std::uint64_t homebrewId(const std::string& p) { return 0xFE00000000000000ULL | (std::hash<std::string>{}(p) & 0xFFFFFFFFFFFFFFULL); } inline bool forgetTitle(AppConfig::CardsPrefs&, std::uint64_t) { return false; } }
struct CardsCatalog { std::vector<AppEntry> games; std::vector<std::tuple<std::uint64_t, std::string, std::string>> roms; std::vector<std::pair<std::string, std::string>> programs;
    const std::vector<AppEntry>& all() const { return games; } auto romList() const { return roms; } auto programList() const { return programs; } int count() const { return 0; } void rebuild(const AppConfig&) {}
    void forgetRom(const std::string& p) { std::erase_if(roms, [&](auto& r) { return std::get<2>(r) == p; }); } void forgetProgram(const std::string& p) { std::erase_if(programs, [&](auto& r) { return r.second == p; }); }
    static void decodeCardIcon(IconStreamer::DecodedIcon&, std::uint64_t, const std::string&, const std::string&) {} };
struct CardsHomeActivity {
    float m_time = 0, m_scroll = 0; int m_selected = 0; bool m_overlayLatch = false; CardsChrome m_chrome; nxui::Font m_fontIcons{20}; CardsCatalog m_catalog;
    struct { void playSfx(Sfx) {} } m_audio; struct Core { nxui::ThreadPool p; AppConfig c; AppConfig& config() { return c; } nxui::ThreadPool& threadPool() { return p; } } m_core;
    struct { nxui::Rect panelArea() const { return {353, 24, 876, 620}; } bool open = true; bool isOpen() const { return open; } bool isClosing() const { return false; } std::string sectionKey() const { return "storage"; } } m_sheet;
    struct UsbDrive { int count = 0; long long free = 0, size = 0; unsigned module = 0; bool needsFormat = false, unreadable = false; }; struct { UsbDrive drive; } m_facts; void refreshSettingsFacts() {}
    std::shared_ptr<OverlayDialog> m_userSelect = std::make_shared<OverlayDialog>(); std::shared_ptr<ProgressDialog> m_deleteProgress = std::make_shared<ProgressDialog>();
    struct F { template <class T> void setFocus(T) {} }; F focusManager() { return {}; } struct App { int gpu() { return 0; } int renderer() { return 0; } }; App app() { return {}; }
    enum class SubScreenKind { Storage }; int opened = 0, ejects = 0; void ejectUsb() { ++ejects; } void openScreen(SubScreenKind, bool) { ++opened; } bool screenOpen() const { return false; }
    bool m_launching = false, m_leaving = false; std::string toast; void showToast(const std::string& s) { toast = s; std::printf("    toast: %s\n", s.c_str()); } void saveConfig(const char*) {}
    struct { std::uint64_t id = 0; } m_cartInstall; float copy = -1; bool cartInstallActive() const { return copy >= 0; } bool usbBusy() const { return copy >= 0; } float cartInstallFraction() const { return copy; } std::string installStatusText() const { return "Moviendo  42 %"; } void cancelCartInstall() { m_moveQueue.clear(); copy = -1; }
    std::vector<std::pair<std::uint64_t, int>> moved; void requestDaemonCopy(std::uint64_t id, const std::string&, int where, int) { moved.push_back({id, where}); m_cartInstall.id = id; copy = .42f; }
    bool isRunningCard(std::uint64_t id) const { return id == 5; } std::future<void> m_hbFuture; std::vector<std::uint64_t> deleted; bool deleteRunning() const { return bool(m_sweep); } void startDeleteSoftware(std::uint64_t id, const std::string&, bool) { deleted.push_back(id); m_deleteProgress->on = true; }
#include "storage.inc"
};
}
