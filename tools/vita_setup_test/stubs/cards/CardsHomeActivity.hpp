#pragma once
// What CardsVitaSetup.cpp sees of the HOME, with everything it does written down.
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <vector>
#include "core/Xenosphere.hpp"
using u64 = std::uint64_t;
struct Log { std::vector<std::string> all; void add(const std::string& s) { all.push_back(s); } };
extern Log g_log;
namespace nxui {
struct I18n { static I18n& instance() { static I18n i; return i; } std::string tr(const char*, const std::string& d) { return d; } };
}
struct DebugLog { template <class... A> static void log(const char*, A...) {} };
enum class Sfx { ModalShow, ConfirmPositive, ToggleOff };
struct OverlayDialog {
    struct ButtonDef { std::string label; std::function<void()> onPress; bool closeOnPress = true; };
    bool active = false; std::string title, body; std::vector<ButtonDef> buttons; int at = 0;
    bool isActive() const { return active; }
    void show(const std::string& t, const std::string& b, std::vector<ButtonDef> bs, int sel, std::function<void()>) { active = true; title = t; body = b; buttons = std::move(bs); at = sel; g_log.add("ask: " + t); }
    void press(std::size_t i) { active = false; auto f = buttons.at(i).onPress; f(); }
};
struct ProgressDialog {};
namespace net {
struct Result { bool good = true; long status = 200; std::string error; bool ok() const { return good; } };
struct Download { std::string url, path; std::size_t maxBytes; int timeoutMs; const std::atomic<bool>* cancel; };
struct NetService { bool on = true, works = true; bool online() const { return on; } Result download(const Download&) { g_log.add("download xeno"); return {works, works ? 200 : 0, {}}; } };
}
namespace themeshop {
struct ZipExtractPolicy { bool allowExecutablePayload; std::vector<std::string> requiredRoots, onlyRoots; };
struct Unzipped { bool success = true; std::string error; };
inline Unzipped extractZipFile(const std::string&, const std::string&, int, const ZipExtractPolicy&) { return {}; }
}
namespace hekate { inline bool prepareEntryReboot(int, std::string&) { g_log.add("hekate entry"); return true; } }
namespace vita { inline constexpr const char* kProgram = "sdmc:/switch/vista/vista.nro"; }
struct Pool { bool acceptingTasks() { return true; } template <class F> std::future<void> submit(F f) { std::promise<void> p; f(); p.set_value(); return p.get_future(); } };
struct Launcher { u64 game = 0; u64 suspendedTitleId() const { return game; } void reboot() { g_log.add("REBOOT"); } };
struct Config { struct { int vitaSaid = 0; } cards; };
struct Core { net::NetService n; Pool p; Launcher l; Config c; net::NetService& net() { return n; } Pool& threadPool() { return p; } Launcher& launcher() { return l; } Config& config() { return c; } };
struct Card { u64 id; };
struct Catalog { bool games = true; u64 icon = 0; Card one{7}; u64 vistaIcon() const { return icon; } bool hasVitaGames() const { return games; } int indexOf(u64 id) const { return id == 7 ? 0 : -1; } const Card& at(int) const { return one; } void refreshPageFiles(Pool&, Config&) {} };
struct Audio { void playSfx(Sfx) {} };
struct Focus { void setFocus(void*) {} };
struct Lock { bool isLocked() const { return false; } };
struct Fetch { bool r = false; bool running() const { return r; } };
namespace cards {
struct CardsHomeActivity {
    Core m_core; Catalog m_catalog; Audio m_audio; Focus m_focus; Lock m_lock; Fetch m_fetch;
    std::shared_ptr<OverlayDialog> m_userSelect = std::make_shared<OverlayDialog>();
    float m_time = 10.f; int m_selected = 0, m_tutorialCard = 0; bool m_launching = false, m_leaving = false, copying = false;
    struct { bool open = false; } m_tip;
    Focus& focusManager() { return m_focus; }
    bool usbBusy() const { return copying; }
    bool onBareHome() const { return !overlayActive(); }
    bool overlayActive() const { return m_userSelect->isActive(); }
    bool tourCovers() const { return false; }
    bool tourBuilding() const { return false; }
    void saveConfig(const char*) {}
    void saveConfigNow(const char*) {}
    void showToast(const std::string& s, const char* = "") { g_log.add("toast: " + s); }
    void openWifi(bool) { g_log.add("wifi"); }
    void launchVita(const Card&) { g_log.add("LAUNCH"); }
    void startPowerOut(bool, std::function<void()> go, std::function<void()> = {}) { go(); }
    void endPowerOut() {}
    bool beginFetch(u64 id, const std::string& name, const std::string&, const std::string&, const std::string&) { m_fetchVista = m_vitaThenTry = false; fetched = id; g_log.add("fetch " + name); return true; }
    u64 fetched = 0;
#include "setup.inc"
};
}
