#pragma once
// PC stand-ins for CardsViewer.cpp: a Gallery with a few pictures and a video that "plays".
#define CardsHomeActivity PadsHomeActivity
#define CardsChrome PadsChrome
#define Input PadsInput
#define Texture PadsTexture
#include "../../../pads_test/stubs/fake.hpp"
#undef Input
#undef Texture
#undef CardsHomeActivity
#undef CardsChrome
#include <algorithm>
#include <array>
#include <cmath>
using Sint16 = short;
namespace nxui {
struct DecodedImage {};
struct Texture : PadsTexture { static DecodedImage decodeFile(const std::string&, int) { return {}; } };
struct Input { std::uint64_t down = 0, holding = 0; float x = 0, y = 0, rx = 0, ry = 0, lx = 0, ly = 0; bool pressed = false, touching = false, up = false;
    bool isDown(Button b) const { return down & std::uint64_t(b); } bool isHeld(Button b) const { return holding & std::uint64_t(b); }
    float leftStickX() const { return lx; } float leftStickY() const { return ly; } float rightStickX() const { return rx; } float rightStickY() const { return ry; }
    bool touchDown() const { return pressed; } bool isTouching() const { return touching; } bool touchUp() const { return up; } float touchX() const { return x; } float touchY() const { return y; } };
}
#include "../video/VideoPlayer.hpp"
struct AppConfig { float playerVolume = 1.f; };
namespace cards {
struct CardsChrome : PadsChrome { static void drawCover(nxui::Renderer& r, const nxui::Texture* t, const nxui::Rect& d, float rad, const nxui::Color& k);
    void textWords(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float y, const nxui::Color& c) { textMid(r, f, s, x, y, c); } };
struct CardsHomeActivity {
    float m_time = 1, m_inputDt = 1 / 60.f; CardsChrome m_chrome;
    struct App { nxui::Input in; nxui::Input& input() { return in; } } m_app; App& app() { return m_app; }
    struct Pool { std::future<void> submit(std::function<void()>) { return {}; } };
    struct { AppConfig c; Pool p; AppConfig& config() { return c; } Pool& threadPool() { return p; } } m_core;
    struct { bool playing = true, paused = false, source = false; void playSfx(Sfx) {} bool isPlaying() { return playing; } bool isPaused() { return paused; } void pause() { paused = true; } void resume() { paused = false; } void setExternalSource(std::function<void(Sint16*, int)> f) { source = bool(f); } } m_audio;
    void stopGalleryVideo() { closeGalleryPlayer(); if (m_galleryPausedMusic) { m_galleryPausedMusic = false; m_audio.resume(); } }
    void closeGalleryPlayer() { m_audio.setExternalSource({}); m_galleryVideoPlayer.reset(); m_viewPlayerIndex = -1; }
    int sent = -1, deleted = -1, picked = -1;
    void beginShareSend(int i) { sent = i; } void requestGalleryDelete() { deleted = m_sharePreview; } void pickBackground(int i) { picked = i; } void toggleGalleryVideo();
    nxui::Rect shareTileRect(int i, float scroll) const { return {73.f + 288.f * float(i % 4), 178.f + 170.f * float(i / 4) - scroll, 270.f, 152.f}; }
#include "state.inc"
};
}
