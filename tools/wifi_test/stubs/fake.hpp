#pragma once
// PC stand-ins for CardsWifi.cpp: the ones of the controllers' test, with a
// worker that really runs apart and the members that this screen uses.
#define CardsHomeActivity PadsHomeActivity
#define ThreadPool IdlePool
#include "../../pads_test/stubs/fake.hpp"
#undef CardsHomeActivity
#undef ThreadPool
#include <thread>

namespace nxui {
struct ThreadPool {
    bool acceptingTasks() const { return true; }
    std::future<void> submit(std::function<void()> f) { std::thread(std::move(f)).detach(); return {}; }
};
}
namespace cards {
namespace pages { enum class SystemTile { Internet }; inline std::uint64_t systemId(SystemTile) { return 7; } }
struct FakeText { bool active = false; bool isActive() const { return active; } };
struct CardsHomeActivity {
    struct Wifi; std::shared_ptr<Wifi> m_wifi;
    float m_time = 0, m_netStateNext = 0; bool m_waitRelease = false, m_popupBackdropValid = true;
    struct { Sfx last{}; void playSfx(Sfx s) { last = s; } } m_audio;
    struct Core { nxui::ThreadPool p; nxui::ThreadPool& threadPool() { return p; } } m_core;
    CardsChrome m_chrome; nxui::Font m_fontIcons{20};
    std::unique_ptr<FakeText> m_text = std::make_unique<FakeText>();
    std::function<void(const std::string&)> typed; std::string initial; int nintendo = 0, settings = 0;
    void requestText(const std::string&, const std::string&, const std::string& i, std::function<void(const std::string&)> f, int) { initial = i; typed = std::move(f); m_text->active = true; }
    void openSystemTile(std::uint64_t, bool n) { nintendo += n; }
    void reopenSettings() { ++settings; }
    void drawGlassCard(nxui::Renderer& r, const nxui::Rect& b, float rad, float a) { r.drawRoundedRect(b, {0.12f, 0.13f, 0.19f, 0.95f * a}, rad); }
    bool wifiOpen() const; void openWifi(bool); void closeWifi(bool = false); void updateWifi(float); void handleWifiInput(nxui::Input&); void drawWifi(nxui::Renderer&);
    void showWifiOptions(int); void chooseWifi(int); void runWifiButton(int); void runWifiAsk(int); void askWifiPassword(); void startWifiConnect(const std::string&); void endWifiConnect();
    void drawWifiList(nxui::Renderer&, float, float); void openWifiDetails(); void openWifiSettings(); void saveWifiSettings(); void leaveWifiPage(); void buildWifiLines(); float wifiPageMost() const; void updateWifiPage(float); void typeWifiSetting(int); void runWifiLine(int); void handleWifiPage(nxui::Input&); void drawWifiPage(nxui::Renderer&, float, float, float);
};
}
