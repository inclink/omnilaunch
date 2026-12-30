// A finger from the edge of the screen (4.8), as on a phone. From the bottom,
// what is open gets smaller under the finger, with the HOME behind it, and
// letting go it leaves; from a side, a drop with an arrow comes out and letting
// go is B. Let go early, all of it goes back. Which finger is one of these:
// nxui/core/EdgeSwipe.hpp; what each one does: the HOME button and B.
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/ProgressDialog.hpp"
#include "settings/ControllerTestScreen.hpp"
#include "settings/TextEntryScreen.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Input.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

using Side = nxui::EdgeSwipe::Side;

namespace {
constexpr float kAway = 0.38f; // seconds it takes to leave: what is closed under the picture needs up to 0.36
constexpr int kPicture = nxui::GpuDevice::OFF_SETTINGS; // only the controller test uses it, and there is no gesture there
} // namespace

/// The row, with nothing over it.
bool CardsHomeActivity::onBareHome() const {
    return !m_sheet.isOpen() && !m_musicSheet.isOpen() && !m_newsSheet.isOpen() && !m_shareOpen && !m_libraryOpen && !m_cardOptOpen &&
           !m_powerOpen && !m_dotsOpen && !m_mini && !m_moving && !m_egg.open && !overlayActive();
}

// Which edges do something in the next frame.
void CardsHomeActivity::updateSwipe(float dt) {
    auto& in = app().input();
    auto& edges = in.edges();
    auto& s = m_swipe;
    dt = std::min(dt, 1.f / 30.f);
    bool sides = false, bottom = false;
#ifdef SWITCHU_MENU
    const bool nobody = m_lock.isLocked() || m_launching || m_leaving || poweringOut() || m_switchFade >= 0.f || m_musicIdle || m_framing ||
                        m_tabMove.on || dockHeld() || leaveSplashActive() || tourCovers() || tourBuilding() || m_tip.open || m_tutorialCard > 0 ||
                        deleteRunning() || (m_fetchProgress && m_fetchProgress->isActive()) || (m_padTest && m_padTest->isActive()) || s.awayAt >= 0.f;
    if (!nobody) {
        const bool bare = onBareHome();
        sides = !bare;
        bottom = !bare || !atLastGame(); // already there, HOME would open the game again: not by a slip of the finger
    }
#endif
    edges.allow(sides, bottom);
    in.setBackAs(m_text && m_text->isActive() ? nxui::Button::X : nxui::Button::B); // the keyboard: B is one letter less

    if (edges.active()) {
        if (s.side != edges.side()) {
            s.side = edges.side();
            s.travel = 0.f;
            s.kept = false;
            s.over = s.side == Side::Bottom && !onBareHome();
        }
        s.travel += (edges.travel() - s.travel) * (1.f - std::exp(-dt * 34.f));
        s.along = edges.along();
        s.start = edges.start();
        s.readyK = std::clamp(s.readyK + (edges.ready() ? 1.f : -1.f) * dt / 0.12f, 0.f, 1.f);
        return;
    }
    if (s.awayAt >= 0.f) { // done: it leaves
        s.awayAt += dt;
        if (s.awayAt < kAway) return;
        s = {};
        return;
    }
    if (s.side == Side::None) return;
    s.travel *= std::exp(-dt * 15.f); // back to where it was
    s.along += (s.start - s.along) * (1.f - std::exp(-dt * 15.f));
    s.readyK = std::max(0.f, s.readyK - dt / 0.12f);
    if (s.travel < 0.8f) s = {};
}

// Let go: to the HOME, from however deep it was. Each one closes as with the HOME
// button (handleSystemAction), which takes one press for each.
void CardsHomeActivity::finishSwipeHome() {
#ifdef SWITCHU_MENU
    if (!app().input().edges().home()) return;
    if (m_lock.isLocked() || m_launching || m_leaving || poweringOut()) return;
    auto& s = m_swipe;
    s.awayAt = 0.f;
    const bool bare = onBareHome();
    DebugLog::log("[swipe] home%s", bare ? " (the row)" : s.kept ? "" : " (no picture)");
    const float closedAt = m_libraryClosedAt;
    const bool library = m_libraryOpen;
    const auto hide = [this](auto& window, auto&&... how) {
        if (!window || !window->isActive()) return;
        window->hide(how...);
        m_overlayLatch = true;
    };
    hide(m_userSelect);
    hide(m_text, false);
    hide(m_profiles);
    hide(m_picker);
    m_egg.open = false;
    if (m_whatsNew.open) closeWhatsNew();
    if (m_send.open) closeSendPanel(true);
    if (m_recv.open) answerTransfer("reject");
    closeActivity();
    if (wifiOpen()) closeWifi();
    if (m_guide.open) closeGuide();
    if (screenOpen()) closeScreen();
    m_installDlgOpen = false;
    if (m_cardOptOpen) closeCardOptions();
    if (m_powerOpen) closePowerMenu();
    m_dotsOpen = false;
    closeMiniPlayer();
    closeShare();
    if (m_moving) finishMove(false);
    if (m_musicSheet.isOpen()) m_musicSheet.beginClose();
    if (m_newsSheet.isOpen()) m_newsSheet.close();
    leaveSheetHome();
    m_cardOptReturn.valid = false;
    if (library || (bare && !atLastGame())) goToLastGame();
    if (s.kept && !library) m_libraryClosedAt = closedAt; // it is already seen behind: it does not come in again
    m_waitRelease = true;
#endif
}

// The HOME in place of what is on screen, and that as a picture over it.
bool CardsHomeActivity::drawSwipeHome(nxui::Renderer& ren) {
    const auto& s = m_swipe;
    if (s.side != Side::Bottom || !s.kept) return false;
    if (s.awayAt >= 0.f) { // these go away as they are drawn: they do, under the HOME
        drawDots(ren);
        drawPower(ren);
        drawCardOptions(ren);
        drawInstallDialog(ren);
        drawWifi(ren);
        drawScreen(ren);
#ifdef SWITCHU_MENU
        drawSendPanel(ren);
        drawActivity(ren);
        drawReceivePanel(ren);
#endif
        drawShare(ren);
        drawGuide(ren);
        drawWhatsNew(ren);
        drawEgg(ren);
        drawMiniPlayer(ren);
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 1.f});
    }
    drawHomeBackground(ren);
    if (!m_libraryOpen) drawHomeFront(ren); // its games are not the row's: only the background until it closes
    const float gone = s.awayAt < 0.f ? 0.f : std::clamp(s.awayAt / kAway, 0.f, 1.f), e = 1.f - (1.f - gone) * (1.f - gone) * (1.f - gone);
    // The lower edge goes with the finger, and it gets smaller as it rises.
    const float t = s.travel, small = 1.f - 0.62f * (1.f - std::exp(-t / 420.f)), size = small * (1.f - 0.45f * e);
    const float w = 1280.f * size, h = 720.f * size;
    const float cx = 640.f + (s.along - s.start) * 0.45f * (1.f - e), low = 720.f - t * 0.62f - 40.f * e;
    const nxui::Rect r{cx - w * 0.5f, low - h - (low - h) * 0.35f * e, w, h};
    const float in = std::clamp(t / 60.f, 0.f, 1.f), a = 1.f - e, round = 6.f + 26.f * in;
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, (0.52f - 0.22f * std::clamp(t / 360.f, 0.f, 1.f)) * in * a + (1.f - in) * a});
    for (int i = 4; i > 0; --i) // its shadow
        ren.drawRoundedRect(r.expanded(static_cast<float>(i) * 5.f), {0.f, 0.f, 0.f, 0.07f * a * in}, round + static_cast<float>(i) * 5.f);
    ren.drawRoundedRect(r.shrunk(1.f), {0.f, 0.f, 0.f, a}, round);
    ren.drawOffscreenWhole(kPicture, r, round, CardsChrome::kWhite.withAlpha(a));
    ren.drawRoundedRectOutline(r, {1.f, 1.f, 1.f, 0.16f * a * in}, round, 1.5f);
    return true;
}

// The last of a whole frame: the picture that goes with the finger, taken once.
void CardsHomeActivity::keepSwipePicture(nxui::Renderer& ren) {
    auto& s = m_swipe;
    if (s.side != Side::Bottom || s.kept || !s.over || s.awayAt >= 0.f) return;
    ren.captureToOffscreenSharp();
    if (!ren.gpu().overlayOffscreenReady()) {
        s.over = false; // no memory for it: only the bar
        return;
    }
    ren.copyOffscreen(nxui::GpuDevice::OFF_SHARP_A, kPicture);
    s.kept = true;
}

// The drop of the sides, and the bar of the bottom where nothing is open.
void CardsHomeActivity::drawSwipeMark(nxui::Renderer& ren) const {
    const auto& s = m_swipe;
    if (s.side == Side::None || s.travel <= 0.f) return;
    const float ready = s.readyK * s.readyK * (3.f - 2.f * s.readyK);
    if (s.side == Side::Bottom) {
        if (s.kept || s.over) return;
        const float a = std::clamp(s.travel / 40.f, 0.f, 1.f) * (s.awayAt < 0.f ? 1.f : std::max(0.f, 1.f - s.awayAt / 0.2f));
        const float w = 130.f + 40.f * ready, y = 712.f - 34.f * (1.f - std::exp(-s.travel / 90.f));
        ren.drawRoundedRect({640.f - w * 0.5f, y, w, 5.f}, CardsChrome::kWhite.withAlpha((0.55f + 0.40f * ready) * a), 2.5f);
        return;
    }
    // Out of the edge like something soft: quick at first, then it resists.
    const float out = 66.f * (1.f - std::exp(-s.travel / 62.f)), a = std::clamp(s.travel / 24.f, 0.f, 1.f);
    const float tall = 96.f + 26.f * (1.f - std::exp(-s.travel / 80.f)), cy = std::clamp(s.along, 90.f, 630.f);
    const bool left = s.side == Side::Left;
    const auto at = [&](float x, float y) { return nxui::Vec2{left ? x : 1280.f - x, y}; };
    constexpr int kParts = 36;
    constexpr float kSoft = 1.6f; // its edge, not a staircase
    const nxui::Color blue = CardsChrome::accent(1.f); // once letting go does it
    const auto mix = [ready](float from, float to) { return from + (to - from) * ready; };
    const nxui::Color body{mix(0.20f, blue.r * 0.85f), mix(0.23f, blue.g * 0.85f), mix(0.33f, blue.b * 0.85f), 0.96f * a}, none = body.withAlpha(0.f);
    nxui::Vec2 points[kParts * 12];
    nxui::Color inks[kParts * 12];
    int n = 0;
    const auto put = [&](nxui::Vec2 p, const nxui::Color& c) { points[n] = p; inks[n++] = c; };
    const auto edge = [&](int i) {
        const float k = static_cast<float>(i) / kParts * 2.f - 1.f, c = std::cos(k * 1.5707963f);
        return nxui::Vec2{out * c * c, cy + tall * k};
    };
    for (int i = 0; i < kParts; ++i) {
        const nxui::Vec2 p = edge(i), q = edge(i + 1);
        put(at(0.f, p.y), body); put(at(p.x, p.y), body); put(at(q.x, q.y), body);
        put(at(0.f, p.y), body); put(at(q.x, q.y), body); put(at(0.f, q.y), body);
        put(at(p.x, p.y), body); put(at(p.x + kSoft, p.y), none); put(at(q.x + kSoft, q.y), none);
        put(at(p.x, p.y), body); put(at(q.x + kSoft, q.y), none); put(at(q.x, q.y), body);
    }
    ren.drawMesh(points, inks, n);
    // Its arrow, whole once letting go does it.
    const float ink = a * std::clamp((out - 18.f) / 26.f, 0.f, 1.f), x = left ? out * 0.52f : 1280.f - out * 0.52f, size = 8.f + 2.f * ready;
    if (ink <= 0.f) return;
    const nxui::Color white = CardsChrome::kWhite.withAlpha(ink * (0.45f + 0.55f * ready));
    const float half = size * 0.5f;
    ren.drawLine({x + half, cy - size}, {x - half, cy}, white, 3.4f);
    ren.drawLine({x - half, cy}, {x + half, cy + size}, white, 3.4f);
    for (const nxui::Vec2 p : {nxui::Vec2{x + half, cy - size}, nxui::Vec2{x - half, cy}, nxui::Vec2{x + half, cy + size}})
        ren.drawCircle(p, 1.7f, white, 12);
}

} // namespace cards
