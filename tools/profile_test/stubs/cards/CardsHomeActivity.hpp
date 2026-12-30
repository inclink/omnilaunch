#pragma once
#include "fakes.hpp"
#include "cards/CardsSheet.hpp"
#include "cards/CardsMotion.hpp"
#include <nxui/core/Animation.hpp>
struct Dialog { struct ButtonDef { std::string t; std::function<void()> f; bool on = true; }; std::string title; std::vector<ButtonDef> b; void show(std::string t, std::string, std::vector<ButtonDef> k, int, std::function<void()>) { title = t; b = std::move(k); }
    bool press(const std::string& n) { for (auto& x : b) if (x.t == n) { auto f = x.f; f(); return true; } return false; } };
#define OverlayDialog Dialog
struct AppEntry { std::uint64_t titleId; std::string title; };
struct Config { std::vector<std::pair<std::uint64_t, std::uint64_t>> playtime; std::vector<std::pair<int, std::uint64_t>> playDays; struct { int topUser = -1; } cards; std::string customTitle(std::uint64_t, const std::string& t) const { return t; } };
namespace cards {
struct CardsHomeActivity {
    float m_time = 10, m_inputDt = 1 / 60.f; CardsSheet m_sheet; CardsChrome m_chrome; nxui::Font m_fontIcons{20}; std::string toast; int gallery = 0, closed = 0, loads = 0;
    struct { void playSfx(Sfx) {} } m_audio; struct { Config c; nxui::ThreadPool p; Config& config() { return c; } nxui::ThreadPool& threadPool() { return p; } } m_core;
    struct { std::vector<AppEntry> a; const std::vector<AppEntry>& all() const { return a; } } m_catalog;
    struct App { nxui::GpuDevice g; nxui::Renderer r; nxui::GpuDevice& gpu() { return g; } nxui::Renderer& renderer() { return r; } } m_app; App& app() { return m_app; }
    std::shared_ptr<Dialog> m_userSelect = std::make_shared<Dialog>(); struct F { template <class T> void setFocus(T) {} }; F focusManager() { return {}; }
    enum class SubScreenKind { Faces }; void openScreen(SubScreenKind, bool) { openFaces(); } void closeScreen(bool) { stopFaces(); ++closed; } void openBackgroundGallery(int w) { gallery = w; } void saveConfig(const char*) {} void showToast(const std::string& s, const char* = "") { toast = s; }
    CardsSheet::Profile settingsProfile() { CardsSheet::Profile p; p.name = "Martín"; p.console = "Switch de Martín"; return p; }
    void drawGlassCard(nxui::Renderer& r, const nxui::Rect& b, float rad, float a) { r.drawRoundedRect(b, {.10f, .13f, .21f, .97f * a}, rad); }
    std::unique_ptr<nxui::Texture> m_avatar;
    void loadAvatar() { ++loads; m_faceStale = true; m_faceData.assign(1, 0); m_facePath.clear(); if (m_core.c.cards.topUser == 101) { const auto p = face::load(true); m_facePath = face::kFile; m_avatar = std::make_unique<nxui::Texture>(); if (!p.empty()) m_avatar->loadFromPixels(m_app.g, m_app.r, p.data(), 128, 128); } }
#include "state.inc"
};
}
