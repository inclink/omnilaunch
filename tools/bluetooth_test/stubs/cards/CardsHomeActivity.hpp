#pragma once
#include "cards/CardsSheet.hpp"
#include "sheetfake.hpp"
#include <array>
#include <functional>
#include <map>
#include <memory>
struct OverlayDialog { struct ButtonDef { std::string t; std::function<void()> f; bool on = true; }; std::string title; std::vector<ButtonDef> b; void show(std::string t, std::string, std::vector<ButtonDef> k, int, std::function<void()>) { title = t; b = std::move(k); }
    bool press(const std::string& n) { for (auto& x : b) if (x.t == n) { auto f = x.f; f(); return true; } return false; } };
enum class Sfx { ModalShow, ModalHide, ToggleOff, ConfirmPositive };
#define SWITCHU_VERSION "1.4.0"
namespace cards {
inline std::string localVersion() { return "4.7"; }
struct CardsHomeActivity {
    using SettingsMap = std::map<std::string, CardsSheet::Section>;
    float m_time = 10; CardsSheet m_sheet; CardsChrome m_chrome; bool m_waitRelease = false; std::string toast;
    struct { void playSfx(Sfx) {} } m_audio; struct { void startBluetooth() {} void startBluetoothAsync() {} } m_core;
    std::shared_ptr<OverlayDialog> m_userSelect = std::make_shared<OverlayDialog>(); struct F { template <class T> void setFocus(T) {} }; F focusManager() { return {}; }
    void showToast(const std::string& s, const char* = "") { toast = s; std::printf("    toast: %s\n", s.c_str()); }
    void addBluetoothSettings(SettingsMap&); void addAboutSettings(SettingsMap&);
#include "state.inc"
};
}
