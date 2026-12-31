#pragma once
// What CardsTweaks.cpp sees of the HOME. The sheet is the real one; the list is a copy on the PC.
#include "cards/CardsSheet.hpp"
#include "core/Tweaks.hpp"
#include <nxui/core/I18n.hpp>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <vector>
struct DebugLog { template <class... A> static void log(const char* f, A... a) { std::printf(f, a...); std::puts(""); } };
enum class Sfx { ModalShow, ToggleOff };
struct OverlayDialog { struct ButtonDef { std::string label; std::function<void()> onPress; bool closeOnPress = true; };
    bool active = false; std::string title, body; std::vector<ButtonDef> buttons;
    void show(const std::string& t, const std::string& b, std::vector<ButtonDef> bs, int, std::function<void()>) { active = true; title = t; body = b; buttons = std::move(bs); }
    void press(std::size_t i) { active = false; auto f = buttons.at(i).onPress; f(); } };
extern std::string g_list; extern bool g_online; extern int g_downloads;
namespace net {
struct Result { bool good; long status = 200; std::string error; bool ok() const { return good; } };
struct Download { std::string url, path; std::uint64_t maxBytes; long timeoutMs; const std::atomic<bool>* cancel; };
struct NetService { bool online() { return g_online; }
    Result download(const Download& d) { ++g_downloads; std::error_code ec; const std::string base = tweaks::kList;
        return {d.url.rfind(base, 0) == 0 && std::filesystem::copy_file(g_list + "/" + d.url.substr(base.size()), d.path, std::filesystem::copy_options::overwrite_existing, ec)}; } };
}
struct Pool { bool acceptingTasks() { return true; } template <class F> std::future<void> submit(F f) { return std::async(std::launch::async, std::move(f)); } };
struct Launcher {}; struct Config { struct { bool tweaksSaid = false; } cards; };
struct Core { net::NetService n; Pool p; Config c; net::NetService& net() { return n; } Pool& threadPool() { return p; } Config& config() { return c; } };
struct Audio { void playSfx(Sfx) {} }; struct Focus { void setFocus(void*) {} };
namespace cards {
struct CardEntry { bool system = false, isHomebrew = false, isRom = false, isVita = false, needsDownload = false; struct { std::uint64_t titleId = 0; } app; };
struct CardsHomeActivity {
    Core m_core; Audio m_audio; Focus m_focus; CardsSheet m_sheet; float m_time = 1.f; std::uint64_t running = 0; std::vector<std::string> toasts;
    std::shared_ptr<OverlayDialog> m_userSelect = std::make_shared<OverlayDialog>();
    struct { std::string title; std::function<void()> run; } m_sheetBack;
    CardsHomeActivity() { m_sheet.onClosed([this] { if (m_sheetBack.run && m_sheet.title() == m_sheetBack.title) { auto run = std::move(m_sheetBack.run); m_sheetBack = {}; run(); } }); }
    void sheetBackTo(std::function<void()> run) { m_sheetBack = {m_sheet.title(), std::move(run)}; }
    Focus& focusManager() { return m_focus; }
    std::uint64_t runningCardId() const { return running; }
    bool isRunningCard(std::uint64_t id) const { return id != 0 && id == running; }
    void saveConfig(const char*) {}
    void showToast(const std::string& s, const char* = "") { toasts.push_back(s); std::printf("  toast: %s\n", s.c_str()); }
#include "tweaks.inc"
};
}
