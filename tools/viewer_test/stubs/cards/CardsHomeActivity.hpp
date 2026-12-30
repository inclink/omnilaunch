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
struct DecodedImage { bool valid() const { return true; } };
struct Texture : PadsTexture { static DecodedImage decodeFile(const std::string&, int) { return {}; } };
struct Input { std::uint64_t down = 0, holding = 0; float x2 = 0, y2 = 0; bool two = false; bool twoFingers() const { return touching && two; } float touch2X() const { return x2; } float touch2Y() const { return y2; } bool isStep(Button b) const { return isDown(b); }
    float x = 0, y = 0, rx = 0, ry = 0, lx = 0, ly = 0; bool pressed = false, touching = false, up = false;
    bool isDown(Button b) const { return down & std::uint64_t(b); } bool isHeld(Button b) const { return holding & std::uint64_t(b); }
    float leftStickX() const { return lx; } float leftStickY() const { return ly; } float rightStickX() const { return rx; } float rightStickY() const { return ry; }
    bool slid = false; bool tapped() const { return up && !slid; }
    bool touchDown() const { return pressed; } bool isTouching() const { return touching; } bool touchUp() const { return up; } float touchX() const { return x; } float touchY() const { return y; } float startX = 0; float touchStartX() const { return startX; } };
}
#include "../video/VideoPlayer.hpp"
struct AppConfig { float playerVolume = 1.f; struct CardsPrefs { int topUser = -1; static constexpr int kNintendo = 2; int galleryCols = 4; } cards; };
#include "cards/TouchScroll.hpp"
#include <set>
namespace cards {
struct CardsChrome : PadsChrome { static void drawCover(nxui::Renderer& r, const nxui::Texture* t, const nxui::Rect& d, float rad, const nxui::Color& k);
    void textWords(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float y, const nxui::Color& c) { textMid(r, f, s, x, y, c); } };
struct CardsHomeActivity { bool dockHeld() const { return false; }
    float m_time = 1, m_inputDt = 1 / 60.f; CardsChrome m_chrome;
    struct App { nxui::Input in; nxui::Input& input() { return in; } } m_app; App& app() { return m_app; }
    struct Pool { std::future<void> submit(std::function<void()>) { return {}; } };
    struct { AppConfig c; Pool p; AppConfig& config() { return c; } Pool& threadPool() { return p; } } m_core;
    struct { bool playing = true, paused = false, source = false; void playSfx(Sfx) {} bool isPlaying() { return playing; } bool isPaused() { return paused; } void pause() { paused = true; } void resume() { paused = false; } void setExternalSource(std::function<void(Sint16*, int)> f) { source = bool(f); } } m_audio;
    void stopGalleryVideo() { closeGalleryPlayer(); if (m_galleryPausedMusic) { m_galleryPausedMusic = false; m_audio.resume(); } }
    void closeGalleryPlayer() { m_audio.setExternalSource({}); m_galleryVideoPlayer.reset(); m_viewPlayerIndex = -1; }
    int sent = -1, deleted = -1, picked = -9;
    void beginShareSend(int i) { sent = i; } void requestGalleryDelete() { deleted = m_sharePreview >= 0 ? m_sharePreview : 1000 + shareSelectedCount(); } void pickBackground(int i) { picked = i; } void toggleGalleryVideo();
#include "state.inc"
    void drawGlassCard(nxui::Renderer& r, const nxui::Rect& c, float rad, float a) { r.drawRect({0, 0, 1280, 720}, {0, 0, 0, .5f * a}); r.drawRoundedRect(c, {.12f, .135f, .18f, .96f * a}, rad); r.drawRoundedRectOutline(c, {1, 1, 1, .16f * a}, rad, 1.5f); }
    nxui::Font m_fontIcons{22}; bool m_configSaveDirty = false, m_shareReport = false, m_usb = false; struct { int id = 0; } m_cartInstall; static constexpr int kUsbFilesId = 9; bool cartInstallActive() const { return false; } std::string installStatusText() const { return {}; } std::string background; int closed = 0, panels = 0;
    bool pickable(const ShareShot& s) const { return !m_sharePickBg || !s.video; } std::string pickedBackground() const { return background; } void closeShare() { ++closed; } void leaveBackgroundGallery() { ++closed; } void openGamePanel() { ++panels; } int shareSelectedCount() const { return int(std::count(m_shareSel.begin(), m_shareSel.end(), 1)); }
    std::string albumGameName(std::uint64_t id) const { return id == 0 ? "Todos los juegos" : id == 2 ? "Mario Kart 8 Deluxe" : "The Legend of Zelda: Tears of the Kingdom"; } void applyAlbumFilter(bool = false) { m_shots.clear(); for (auto& s : m_albumShots) if (m_albumFilter == AlbumFilter::All || (m_albumFilter == AlbumFilter::Videos ? s.video : m_albumFilter == AlbumFilter::Received ? s.received : !s.received)) m_shots.push_back(s); m_shareSel.assign(m_shots.size(), 0); m_shareFocus = 0; m_shareScroll = 0; m_shareMarking = false; layoutGallery(); }
};
}
