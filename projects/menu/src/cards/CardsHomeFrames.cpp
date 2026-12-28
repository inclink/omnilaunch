// CardsHomeActivity, the first frame, the frame kept when leaving, and the performance log.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsPages.hpp"
#include "cards/Ps3Background.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include <sys/stat.h>
#include <cstring>
#include <nxui/Application.hpp>
#include <algorithm>
#include <cmath>
#include <switch.h>
#include <sys/statvfs.h>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace cards {

namespace {
constexpr const char* kWaveFile = "sdmc:/config/OmniLaunch/wave_state.bin"; // with the picture of the way back
}

bool CardsHomeActivity::presentInitialFrame(nxui::Renderer& ren) {
#ifdef SWITCHU_MENU
    if (!m_fastReturn)
        return false;
    if (m_core.transitionReason() == switchu::smi::MenuTransitionReason::WakeLock ||
        m_core.transitionReason() == switchu::smi::MenuTransitionReason::SleepLock) {
        // Opened to show the lock screen after a wake: black until it is up.
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.f, 0.f, 0.f, 1.f));
        m_leaveSplashDrawn = true;
        m_leaveSplashPhase = LeaveSplashPhase::None;
        m_leaveSplashFade = 0.f;
        return true;
    }

    LeaveFrameImage image;
    if (LeaveFrameCache::load(m_leaveSession, image) && image.valid()
        && m_leaveSplashTex.loadFromPixels(app().gpu(), ren,
                                           image.rgba.data(), image.width, image.height)) {
        // Return animation start (OmniLaunch-Mod): the HOME comes forward from
        // slightly zoomed in and dark, like stepping back out of the game.
        // The first frame is shown while the menu loads (it cannot move then),
        // so it is already close to the HOME: barely zoomed, lightly dimmed.
        constexpr float kStartScale = kReturnStartScale;
        ren.drawTexture(&m_leaveSplashTex, {640.f * (1.f - kStartScale), 360.f * (1.f - kStartScale),
                                            1280.f * kStartScale, 720.f * kStartScale});
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.f, 0.f, 0.f, kReturnStartDim));
        m_returnAnimT = 0.f;
        m_returnAnimStarted = false;
        m_returnFrames = 0;
        m_returnWait = 0.f;
        m_leaveSplashDrawn = true;
        m_driftBase = std::isfinite(m_leaveSession.drift) ? std::clamp(m_leaveSession.drift, 0.f, 1.0e5f) : 0.f;
        m_leaveSplashPhase = LeaveSplashPhase::Hold;
        ps3bg::resume(kWaveFile);
        m_leaveSplashHoldRemaining = kLeaveSplashHoldDur;
        m_leaveSplashFade = 1.f;
        DebugLog::log("[cards] splash %dx%d page=%d focus=%016llX",
                      image.width, image.height, m_leaveSession.page,
                      static_cast<unsigned long long>(m_leaveSession.focusTitleId));
        return true;
    }

    // No cached frame — still avoid pure black while onCreate runs.
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.07f, 0.12f, 0.18f, 1.f));
    m_leaveSplashDrawn = true;
    m_leaveSplashPhase = LeaveSplashPhase::None;
    m_leaveSplashFade = 0.f;
    DebugLog::log("[cards] splash fallback solid");
    return true;
#else
    (void)ren;
    return false;
#endif
}

void CardsHomeActivity::onAfterPresent(nxui::Renderer& ren) {
#ifdef SWITCHU_MENU
    if (!m_leaveCapturePending)
        return;

    m_leaveCapturePending = false;
    saveLeaveFrame(ren);
    m_leaveKeep = -1;
    m_leavePreviewSuspendedTitleId = 0;
    if (m_leaveCaptureAfter) {
        auto after = std::move(m_leaveCaptureAfter);
        m_leaveCaptureAfter = {};
        after();
    }
#else
    (void)ren;
#endif
}

void CardsHomeActivity::scheduleLeaveCapture(std::function<void()> afterCapture,
                                             std::uint64_t previewSuspendedTitleId) {
#ifdef SWITCHU_MENU
    if (previewSuspendedTitleId != 0)
        m_leavePreviewSuspendedTitleId = previewSuspendedTitleId;

    if (m_leaveCapturePending) {
        if (!afterCapture)
            return;
        if (m_leaveCaptureAfter) {
            auto prev = std::move(m_leaveCaptureAfter);
            m_leaveCaptureAfter = [prev = std::move(prev),
                                   next = std::move(afterCapture)]() mutable {
                if (prev) prev();
                if (next) next();
            };
        } else {
            m_leaveCaptureAfter = std::move(afterCapture);
        }
        return;
    }
    m_leaveCapturePending = true;
    m_leaveCaptureAfter = std::move(afterCapture);
#else
    (void)previewSuspendedTitleId;
    if (afterCapture)
        afterCapture();
#endif
}

// The launch covers the screen: under it the HOME becomes what it will be on
// the way back. The game goes first in its row, with the focus on it, also when
// it was opened from the library. Coming back shows it already there, never on
// its way.
void CardsHomeActivity::settleReturnView() {
    m_returnSettled = true;
#ifdef SWITCHU_MENU
    const std::uint64_t card = m_leaveIsResume ? runningCardId() : m_leaveTitleId;
    if (card == 0)
        return;
    auto& config = m_core.config();
    if (!m_leaveIsResume)
        config.noteOpened(card, config.nextLastOpenedAt());
    if (m_libraryOpen) {
        m_libraryOpen = false;
        m_pick = false;
        m_libraryClosedAt = -10.f;
        m_catalog.setLibraryMode(false);
    }
    m_catalog.setPage(m_page, config);
    m_topZone = false;
    m_panelZone = false;
    const int at = m_catalog.indexOf(card);
    m_selected = std::clamp(at, 0, std::max(0, m_catalog.count() - 1));
    m_scroll = static_cast<float>(m_selected);
    m_leaveIndex = m_selected;
    m_reflowAt = -10.f;
    m_leavePreviewSuspendedTitleId = card;
    m_closeK = -1.f; // as it will be, at once
    m_rowGhosts.clear();
#endif
}

bool CardsHomeActivity::rowReady() const {
    const int last = std::min(m_catalog.count() - 1, m_selected + layout::kVisibleAhead - 1);
    for (int i = std::max(0, m_selected - 1); i <= last; ++i) {
        const auto& c = m_catalog.at(i);
        if (!c.system && !c.needsDownload && !c.iconFailed && !(c.icon && c.icon->valid()))
            return false;
    }
    return true;
}

bool CardsHomeActivity::saveLeaveFrame(nxui::Renderer& ren) {
#ifdef SWITCHU_MENU
    std::vector<std::uint8_t> rgba;
    int width = 0;
    int height = 0;
    if (!ren.downloadFramebufferRgba(rgba, width, height, false, m_leaveKeep)) {
        // Fall back to half resolution if full-res allocation failed under transient memory pressure
        if (!ren.downloadFramebufferRgba(rgba, width, height, true, m_leaveKeep)) {
            DebugLog::log("[cards] framebuffer download failed");
            return false;
        }
    }

    LeaveFrameSession session;
    session.valid = true;
    // Cards page index; the next fast return opens on it (Nintendo page applets).
    session.page = m_page;
    session.openFolderId = 0;
    session.focusTitleId = (m_selected >= 0 && m_selected < m_catalog.count())
        ? m_catalog.at(m_selected).app.titleId : 0;
    session.drift = driftTime();

    if (!LeaveFrameCache::save(session, rgba.data(), width, height)) {
        DebugLog::log("[cards] leave cache write failed");
        return false;
    }

    ps3bg::keep(kWaveFile);
    DebugLog::log("[cards] leave saved %dx%d focus=%016llX",
                  width, height, static_cast<unsigned long long>(session.focusTitleId));
    return true;
#else
    (void)ren;
    return false;
#endif
}

void CardsHomeActivity::updateLeaveSplashHandoff(float dt) {
    // OmniLaunch-Mod: the return animation starts as soon as frames flow
    // (or the HOME is ready), and the hand-off from the picture to the live
    // HOME waits until its background is decoded, so the art never blinks.
    // The first frames after process start carry huge dt values: skip them.
    bool liveReady = true;
    ps3bg::hold(m_leaveSplashPhase == LeaveSplashPhase::Hold);
    if (m_leaveSplashPhase == LeaveSplashPhase::Hold) {
        ++m_returnFrames;
        m_returnWait += std::min(dt, 0.1f);
        const auto& plainTitles = m_core.config().cards.plainBackgroundTitles;
        const bool plain = std::find(plainTitles.begin(), plainTitles.end(), m_bgId) != plainTitles.end();
        const bool wall = (m_wallTex && m_wallTex->valid()) || background() == Bg::Waves || background() == Bg::Blue;
        // Also its cards, and the one the game was opened from (files arrive a
        // moment after their page): the picture stays until all of it is there.
        liveReady = !m_catalog.loading() && m_catalog.count() > 0 && m_bgId != 0 && m_deferredPageFocus == 0 && rowReady() &&
                    (wall || plain || (pages::isSystemId(m_bgId) && !tileHasArt(m_bgId)) ||
                     m_art.backgroundSettled(m_bgId));
        if (!m_returnAnimStarted && m_returnFrames >= 2 && (liveReady || m_returnWait >= 0.3f)) {
            m_returnAnimStarted = true;
            m_returnSfxPending = true;
        }
        if (!m_returnAnimStarted)
            return;
    }
    if (m_returnSfxPending) {
        m_returnSfxPending = false;
        m_audio.playSfx(Sfx::HomeReturn);
    }
    if (m_returnAnimT < 1.f)
        m_returnAnimT = std::min(1.f, m_returnAnimT + std::min(dt, 1.f / 30.f) / 0.55f);
    if (m_leaveSplashPhase == LeaveSplashPhase::Hold) {
        m_leaveSplashHoldRemaining -= std::min(dt, 1.f / 30.f);
        if (m_leaveSplashHoldRemaining <= 0.f && m_returnAnimT >= 1.f && (liveReady || m_returnWait >= 2.2f)) {
            m_leaveSplashHoldRemaining = 0.f;
            m_leaveSplashPhase = LeaveSplashPhase::Fade;
            m_driftFrom = m_time;
            DebugLog::log("[cards] splash crossfade begin");
        }
        return;
    }
    if (m_leaveSplashPhase == LeaveSplashPhase::Fade) {
        m_leaveSplashFade = std::max(0.f, m_leaveSplashFade - dt / kLeaveSplashFadeDur);
        if (m_leaveSplashFade <= 0.f) {
            m_leaveSplashFade = 0.f;
            m_leaveSplashPhase = LeaveSplashPhase::None;
            m_leaveSplashTex = nxui::Texture();
            DebugLog::log("[cards] splash handoff complete");
        }
    }
}

float CardsHomeActivity::sinceStartMs() const {
#ifdef SWITCHU_MENU
    return static_cast<float>(armTicksToNs(armGetSystemTick() - m_perfCreateTick) / 1000000ULL);
#else
    return m_time * 1000.f;
#endif
}

void CardsHomeActivity::perfLine(const std::string& line) {
    if (!m_core.config().cards.perfLog)
        return; // Settings > About > Performance log (C-PF-6 toggle)
    char head[32];
    std::snprintf(head, sizeof(head), "[%8.1f s] ", sinceStartMs() / 1000.f);
    std::lock_guard<std::mutex> lk(m_perfMutex);
    m_perfOut += head;
    m_perfOut += line;
    m_perfOut += "\n";
}

void CardsHomeActivity::flushPerfLog() {
    // A pending write never makes a frame wait. Teardown drains the pool.
    if (m_perfWrite.valid()) {
        if (m_perfWrite.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        try { m_perfWrite.get(); } catch (...) {}
    }
    std::string out;
    {
        std::lock_guard<std::mutex> lk(m_perfMutex);
        if (m_perfOut.empty())
            return;
        out.swap(m_perfOut);
    }
#ifdef SWITCHU_MENU
    m_perfWrite = m_core.threadPool().submit([out = std::move(out)] {
        std::error_code ec;
        std::filesystem::create_directories("sdmc:/config/OmniLaunch", ec);
        std::ofstream f("sdmc:/config/OmniLaunch/perf.log", std::ios::app);
        if (f) f << out;
    });
#else
    (void)out;
#endif
}

void CardsHomeActivity::initPerfLog(bool isSwitch, bool isColdBoot) {
#ifdef SWITCHU_MENU
    m_perfCreateTick = armGetSystemTick();
    m_perfLastFrameTick = 0;
    m_perfFirstFrameLogged = false;

    std::error_code ec;
    if (std::filesystem::file_size("sdmc:/config/OmniLaunch/perf.log", ec) > (512u << 10) && !ec) {
        std::filesystem::remove("sdmc:/config/OmniLaunch/perf.old.log", ec);
        std::filesystem::rename("sdmc:/config/OmniLaunch/perf.log", "sdmc:/config/OmniLaunch/perf.old.log", ec);
    }

    const char* kind = isSwitch ? "(HOME, frontend switch)"
                                : (isColdBoot ? "(HOME, console start)"
                                              : "(HOME, back from game or applet)");
    char head[128];
    std::snprintf(head, sizeof(head), "=== OmniLaunch Cards %s %s ===", SWITCHU_VERSION, kind);
    perfLine(head);

    u64 total = 0, used = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    std::snprintf(head, sizeof(head), "memory: %llu MB total, %llu MB used, %llu MB image budget",
                  static_cast<unsigned long long>(total >> 20),
                  static_cast<unsigned long long>(used >> 20),
                  static_cast<unsigned long long>(app().gpu().imageMemoryBudget() >> 20));
    perfLine(head);

    if (m_core.launcher().suspendedTitleId() != 0) {
        std::snprintf(head, sizeof(head), "suspended title: 0x%016llX",
                      static_cast<unsigned long long>(m_core.launcher().suspendedTitleId()));
        perfLine(head);
    }
#else
    (void)isSwitch;
    (void)isColdBoot;
#endif
}

void CardsHomeActivity::samplePerfFrame() {
#ifdef SWITCHU_MENU
    const uint64_t frameTick = armGetSystemTick();
    if (!m_perfFirstFrameLogged) {
        m_perfFirstFrameLogged = true;
        const auto firstFrameMs = static_cast<unsigned long>(
            armTicksToNs(frameTick - m_perfCreateTick) / 1000000ULL);
        char line[64];
        std::snprintf(line, sizeof(line), "first frame: %lu ms", firstFrameMs);
        perfLine(line);
        m_perfLastFrameTick = frameTick;
        return;
    }

    // Lock screen, low-power (render disabled) and sleep are not frames: the
    // first frame after them would otherwise report the whole idle gap as one
    // slow frame (D5 console run: "slow frame: 12810.0 ms" across a lock).
    if (m_lock.isLocked() || !app().renderEnabled()) {
        m_perfLastFrameTick = 0;
        return;
    }

    if (m_perfLastFrameTick != 0) {
        // With its decimals: whole milliseconds made 60 a second look like 62.
        const float interval = static_cast<float>(armTicksToNs(frameTick - m_perfLastFrameTick)) / 1000000.f;
        m_perfFrames++;
        m_perfWindow += interval;
        if (interval > m_perfWorst)
            m_perfWorst = interval;
        if (interval > 20.f)
            m_perfSlow++;
        if (interval > 33.3f) {
            m_perfVerySlow++;
            char line[128];
            std::snprintf(line, sizeof(line), "slow frame: %.1f ms (budget 16.6 ms)", interval);
            perfLine(line);
        }

        // 10 second rolling summary window
        if (m_perfWindow >= 10000.f) {
            const float fps = m_perfWindow > 0.f ? (m_perfFrames * 1000.f / m_perfWindow) : 60.f;
            char line[160];
            std::snprintf(line, sizeof(line),
                          "10 s: %.1f fps, worst frame %.1f ms, %d over 20 ms, %d over 33 ms",
                          fps, m_perfWorst, m_perfSlow, m_perfVerySlow);
            perfLine(line);
            m_perfFrames = 0;
            m_perfSlow = 0;
            m_perfVerySlow = 0;
            m_perfWorst = 0.f;
            m_perfWindow = 0.f;
            flushPerfLog();
        }
    }
    m_perfLastFrameTick = frameTick;
#endif
}

} // namespace cards
