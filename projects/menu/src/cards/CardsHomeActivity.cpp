#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsArtSources.hpp"
#include "localsend/LocalSendServer.hpp"
#include "usb/Mtp.hpp"
#include "core/IconPack.hpp"
#include "core/SysClk.hpp"
#include "cards/RetroSystems.hpp"
#include "core/NsService.hpp"
#include <sys/stat.h>
#include <cstring>
#include "bluetooth/BluetoothManager.hpp"
#include "cards/CardsLayout.hpp"
#include "cards/CardsAchievements.hpp"
#include "cards/CardsPages.hpp"
#include "core/ButtonGlyph.hpp"
#include "video/VideoPlayer.hpp"
#include "core/DebugLog.hpp"
#include "core/FrameProbe.hpp"
#include "core/LeaveFrameCache.hpp"
#include "net/NetService.hpp"
#include "core/PlayTime.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include "core/ThemePreset.hpp"
#include "themeshop/ThemeHttp.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/ProgressDialog.hpp"
#include "launcher/HekateReboot.hpp"
#ifdef SWITCHU_MENU
#include "smi_commands.hpp"
#include <switchu/control_cache.hpp>
#include <switchu/sd_commit.hpp>
#include <switchu/smi_protocol.hpp>
#include <switchu/title_footprint.hpp>
#endif
#include <nxui/Application.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>
#include <switch.h>
#include <switchu/hardware_status.hpp>
#include <sys/statvfs.h>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace cards {

namespace {
// Return to HOME (OmniLaunch-Mod): where the HOME starts from.
constexpr float kReturnStartScale = 1.05f;
constexpr float kReturnStartDim = 0.6f;
} // namespace


namespace {

#ifdef SWITCHU_HOMEBREW
constexpr const char* kAssets = "romfs:";
#else
constexpr const char* kAssets = "sdmc:/switch/OmniLaunch";
#endif
constexpr const char* kRunningRomFile = "sdmc:/config/OmniLaunch/running_rom.txt";

constexpr float kRepeatDelay = 0.35f;
constexpr float kRepeatRate = 0.09f;
constexpr float kSwitchFadeOut = 0.18f;
constexpr float kSwitchFadeIn = 0.25f;


#ifdef SWITCHU_MENU
// Same 32-hex-digit form Classic stores (WiiUMenuApp.cpp hexToAccountUid).
bool parseAccountUid(const std::string& s, AccountUid& out) {
    if (s.size() != 32)
        return false;
    for (int half = 0; half < 2; ++half) {
        u64 v = 0;
        for (int i = 0; i < 16; ++i) {
            const char ch = s[static_cast<std::size_t>(half * 16 + i)];
            int n = -1;
            if (ch >= '0' && ch <= '9') n = ch - '0';
            else if (ch >= 'a' && ch <= 'f') n = ch - 'a' + 10;
            else if (ch >= 'A' && ch <= 'F') n = ch - 'A' + 10;
            if (n < 0)
                return false;
            v = (v << 4) | static_cast<u64>(n);
        }
        out.uid[half] = v;
    }
    return accountUidIsValid(&out);
}
#endif

inline nxui::Rect lerpRect(const nxui::Rect& a, const nxui::Rect& b, float t) {
    return {
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.width + (b.width - a.width) * t,
        a.height + (b.height - a.height) * t,
    };
}

} // namespace

CardsHomeActivity::CardsHomeActivity(home::HomeCore& core)
    : m_core(core), m_audio(core.audioServices().audio) {
#ifdef SWITCHU_MENU
    const bool isSwitch = core.frontendSwitchActivation();
    const bool isColdBoot = (core.transitionReason() == switchu::smi::MenuTransitionReason::StartupBoot ||
                             core.transitionReason() == switchu::smi::MenuTransitionReason::Unknown ||
                             core.startMode() == switchu::smi::MenuStartMode::StartupBoot);
    m_fastReturn = !isSwitch && (!isColdBoot || core.launcher().suspendedTitleId() != 0);
#endif
}

CardsHomeActivity::~CardsHomeActivity() = default;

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
        m_leaveSplashPhase = LeaveSplashPhase::Hold;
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
    if (m_skipNextCapture)
        m_skipNextCapture = false; // the snapshot was taken when the launch began
    else
        saveLeaveFrame(ren);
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

    if (m_leaveCapturedEarly && afterCapture && !m_leaveCapturePending) {
        m_leaveCapturedEarly = false;
        m_skipNextCapture = true;
        m_leaveCapturePending = true;
        m_leaveCaptureAfter = std::move(afterCapture);
        return;
    }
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

void CardsHomeActivity::armEarlyLeaveCapture() {
#ifdef SWITCHU_MENU
    m_leaveCapturedEarly = false;
    if (m_leaveCapturePending)
        return; // a capture is already queued; the end-of-launch one will run
    scheduleLeaveCapture([this]() { m_leaveCapturedEarly = true; }, m_leaveTitleId);
#endif
}

bool CardsHomeActivity::saveLeaveFrame(nxui::Renderer& ren) {
#ifdef SWITCHU_MENU
    std::vector<std::uint8_t> rgba;
    int width = 0;
    int height = 0;
    if (!ren.downloadFramebufferRgba(rgba, width, height, false)) {
        // Fall back to half resolution if full-res allocation failed under transient memory pressure
        if (!ren.downloadFramebufferRgba(rgba, width, height, true)) {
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

    if (!LeaveFrameCache::save(session, rgba.data(), width, height)) {
        DebugLog::log("[cards] leave cache write failed");
        return false;
    }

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
    if (m_leaveSplashPhase == LeaveSplashPhase::Hold) {
        ++m_returnFrames;
        m_returnWait += std::min(dt, 0.1f);
        const auto& plainTitles = m_core.config().cards.plainBackgroundTitles;
        const bool plain = std::find(plainTitles.begin(), plainTitles.end(), m_bgId) != plainTitles.end();
        const bool wall = m_wallTex && m_wallTex->valid();
        liveReady = !m_catalog.loading() && m_catalog.count() > 0 && m_bgId != 0 &&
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
        if (m_leaveSplashHoldRemaining <= 0.f && m_returnAnimT >= 1.f && (liveReady || m_returnWait >= 1.5f)) {
            m_leaveSplashHoldRemaining = 0.f;
            m_leaveSplashPhase = LeaveSplashPhase::Fade;
            DebugLog::log("[cards] splash crossfade begin");
        }
        return;
    }
    if (m_returnSfxPending) {
        m_returnSfxPending = false;
        m_audio.playSfx(Sfx::HomeReturn);
    }
    if (m_returnAnimT < 1.f)
        m_returnAnimT = std::min(1.f, m_returnAnimT + std::min(dt, 1.f / 30.f) / 0.5f);
    if (m_leaveSplashPhase == LeaveSplashPhase::Hold) {
        m_leaveSplashHoldRemaining -= std::min(dt, 1.f / 30.f);
        if (m_leaveSplashHoldRemaining <= 0.f && m_returnAnimT >= 1.f) {
            m_leaveSplashHoldRemaining = 0.f;
            m_leaveSplashPhase = LeaveSplashPhase::Fade;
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
        const float interval = static_cast<float>(
            armTicksToNs(frameTick - m_perfLastFrameTick) / 1000000ULL);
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

bool CardsHomeActivity::onCreate() {
    DebugLog::log("[cards] activity create");
    app().setPresent30Fps(false);
    loadReturnState();
    // The card a launch started from is looked for in every update of the
    // page until it shows up (the Homebrew page fills in batches), whichever
    // update comes first (OmniLaunch-Mod).
    if (m_returnOrigin.valid && m_returnOrigin.focusId != 0)
        m_deferredPageFocus = m_returnOrigin.focusId;
    // A performance preset chosen before a restart is applied again (sys-clk
    // forgets overrides when the console restarts).
    if (m_core.config().clockPreset > 0)
        sysclk::applyPreset(m_core.config().clockPreset);
    const bool isSwitch = m_core.frontendSwitchActivation();
    if (isSwitch) {
        // Reached by a live switch (D2): fade in, and wait for the buttons
        // that confirmed the switch to be released before reacting.
        m_core.frontendSwitchConsumed();
        m_waitRelease = true;
        m_fadeIn = 1.f;
        m_fastReturn = false;
        DebugLog::log("[cards] activated by frontend switch");
    } else {
        m_fadeIn = 0.f;
    }
    // Sleep keeps every picture in memory: dropping them (as a launch or a
    // power-off does) made the wake load the whole HOME again.
    m_core.setFrontendSleepPrep([this] {
        if (m_perfWrite.valid()) { try { m_perfWrite.get(); } catch (...) {} }
        flushConfigSave("cards sleep");
    });
    m_core.setFrontendQuiesce([this] {
        // Cancel the artwork requests before joining anything: a slow artwork
        // server would otherwise hold the launch hand-off for every attempt.
        cancelArtJobs();
        if (m_achievementsCancel) m_achievementsCancel->store(true);
        stopSpeedTest();
        stopHomebrewUpdates();
        stopBrowserDownload();
        if (m_saveAllFuture.valid())
            m_saveAllFuture.wait();
        if (m_singleArtFuture.valid())
            m_singleArtFuture.wait();
        if (m_applyFuture.valid())
            m_applyFuture.wait();
        if (m_browseFuture.valid())
            m_browseFuture.wait();
        if (m_picker)
            m_picker->wait();
        m_catalog.releaseAll();
        m_art.releaseAll();
        waitWallpaper();
        if (m_perfWrite.valid()) { try { m_perfWrite.get(); } catch (...) {} }
        flushConfigSave("cards quiesce");
    });
    m_core.frontendStarted();
    const uint64_t createStartTick = armGetSystemTick();

#ifdef SWITCHU_MENU
    const bool isColdBoot = (m_core.transitionReason() == switchu::smi::MenuTransitionReason::StartupBoot ||
                             m_core.transitionReason() == switchu::smi::MenuTransitionReason::Unknown ||
                             m_core.startMode() == switchu::smi::MenuStartMode::StartupBoot);
    m_fastReturn = !isSwitch && (!isColdBoot || m_core.launcher().suspendedTitleId() != 0);
    m_hbReturnActivation = m_fastReturn; // kept: m_fastReturn clears after the first frame
    m_tutorialBlocked = m_fastReturn; // first-frame code clears m_fastReturn
    m_fastReturnStartupTick = m_fastReturn ? createStartTick : 0;
    initPerfLog(isSwitch, isColdBoot);
    DebugLog::log("[cards] return mode: fastReturn=%d (startMode=%u reason=%u switch=%d suspended=0x%016llX)",
                  m_fastReturn ? 1 : 0,
                  static_cast<unsigned>(m_core.startMode()),
                  static_cast<unsigned>(m_core.transitionReason()),
                  isSwitch ? 1 : 0,
                  static_cast<unsigned long long>(m_core.launcher().suspendedTitleId()));
#endif

    auto& config = m_core.config();
#ifdef SWITCHU_MENU
    if (m_core.safeModeRequested()) {
        // Same in-memory recovery restrictions as Classic; config.json keeps
        // the player's choices.
        config.enterSafeMode();
        DebugLog::log("[safe-mode] active (cards): built-in sounds, no music");
    }
#endif
    auto& i18n = nxui::I18n::instance();
    i18n.initialize(std::string(kAssets) + "/i18n", "en-US");
    if (config.uiLanguageOverride == "auto" || config.uiLanguageOverride.empty())
        i18n.setLanguageAuto();
    else
        i18n.setLanguage(config.uiLanguageOverride);
    m_core.audioServices().configureAccessibility(config, i18n.activeLanguageTag());
    // Same process-lifetime music/SFX as Classic: started once, kept across
    // frontends (HomeAudio::startClassic is idempotent). Booting straight into
    // Cards resolves the theme's own songs first, as Classic's theme apply
    // does, or Cards played the preset music and Classic then swapped it.
    if (!m_core.audioServices().started)
        resolveThemeMusic();
    m_core.audioServices().startClassic(m_core.threadPool(), config, {});

    auto& gpu = app().gpu();
    auto& ren = app().renderer();
    const std::string fontPath = std::string(kAssets) + "/fonts/DejaVuSans.ttf";
    if (!m_font.load(gpu, ren, fontPath, 24) || !m_fontSmall.load(gpu, ren, fontPath, 18) ||
        !m_fontTitle.load(gpu, ren, fontPath, 30)) {
        // Not fatal: a failed onCreate stops the run loop and the daemon would
        // relaunch into the same failure. Text is simply not drawn.
        DebugLog::log("[cards] font load failed: %s", fontPath.c_str());
    }

    m_chrome.load(gpu, ren, kAssets);
    CardsChrome::setStyle(m_core.config().cards.accent, m_core.config().cards.glass);
    loadAvatar();
    updateStatus(1.f);

    m_userSelect = std::make_shared<OverlayDialog>();
    m_userSelect->setFont(&m_font);
    m_userSelect->setSmallFont(&m_fontSmall);
    m_userSelect->setRect({0, 0, 1280, 720});
    m_userSelect->onNavigateSfx([this] { m_audio.playSfx(Sfx::Navigate); });
    m_userSelect->onActivateSfx([this] { m_audio.playSfx(Sfx::Activate); });
    m_userSelect->onCloseSfx([this] { m_audio.playSfx(Sfx::ModalHide); });
    // Kept out of rootBox: the tree renders before onRender, and the dialog
    // must sit above the card row. Updated and drawn by this activity.

    // Lock screen (Classic's widget). The clock font loads on first lock.
    m_lock.setFonts(&m_fontClock, &m_fontSmall);
    m_lock.setPs5Fonts(&m_fontClock, &m_fontLockText);
    m_lock.setTheme(&m_lockTheme);
    m_lock.setUse12HourClock(m_core.config().clockUse12Hour);
    // OmniLaunch-Mod: PS5-style lock screen on wake (no password): the focused
    // or running game's art, a large clock, battery and "now playing".
    m_lock.setBackdrop([this](nxui::Renderer& r, float alpha) {
        // The default background first, then the art fading in over it once
        // decoded (it never pops in after a wake). (OmniLaunch-Mod)
        CardsChrome::drawDefaultBackground(r, m_time, m_core.config().cards.bgMotion, alpha);
        const bool wall = m_wallTex && m_wallTex->valid();
        if (wall) {
            CardsChrome::drawArt(r, m_wallTex.get(), alpha);
        } else {
            const std::uint64_t running = lockArtId();
            const std::uint64_t id = running ? running : m_bgId;
            if (const auto* bg = id ? m_art.background(id) : nullptr) {
                const float in = id == m_splashBgId ? 1.f
                    : std::clamp(m_art.backgroundAge(id, m_time) / 0.45f, 0.f, 1.f);
                float frame[3];
                const bool framed = framedArtFrame(id, frame) > 0.f; // the owner's framing here too
                CardsChrome::drawFramedArt(r, bg, m_art.backgroundBlur(id), alpha * in, framed ? frame : nullptr, m_time,
                                           0, m_core.config().cards.bgMotion);
            }
        }
    });
    m_lock.setDim(m_core.config().cards.lockDim / 100.f);
    m_lock.setMediaControl([this](int action) {
        auto& service = m_core.audioServices();
        if (!service.song().any)
            return;
        const bool wasParked = service.hasParked();
        if (wasParked && !service.unpark(m_core.config(), true))
            return;
        if (action < 0) m_audio.previousTrack();
        else if (action > 0) m_audio.nextTrack();
        else if (!wasParked) m_audio.togglePlayPause();
        m_audio.playSfx(Sfx::Navigate);
    });
    m_lock.setInfo([this]() {
        LockScreen::Info info;
        info.batteryPercent = m_status.batteryPercent;
        info.charging = m_status.charging;
        // The owner's own song (not the automatic menu music).
        if (const auto song = m_core.audioServices().song(); song.any) {
            info.musicTitle = song.title;
            info.musicPaused = song.paused;
            info.musicProgress = song.duration > 0.0 ? static_cast<float>(song.position / song.duration) : -1.f;
        }
#ifdef SWITCHU_MENU
        const std::uint64_t running = runningCardId();
        if (running != 0) {
            const int idx = m_catalog.indexOf(running);
            info.playingTitle = idx >= 0 ? m_catalog.at(idx).app.title : std::string();
        }
#endif
        return info;
    });
    m_lock.onSleepRequested([this]() {
        if (m_userSelect)
            m_userSelect->hide();
#ifdef SWITCHU_MENU
        m_core.enterSleep();
#endif
    });
    m_lock.onLocked([this]() {
        // Whatever was open goes with it, as Classic.
        if (m_userSelect)
            m_userSelect->hide();
        m_sheet.close();
        if (m_galleryVideoPlayer)
            m_galleryVideoPlayer->setPaused(true); // no sound behind the lock screen
        if (m_quick && m_quick->isActive())
            m_quick->hide();
        if (m_text && m_text->isActive())
            m_text->hide(false);
        if (m_picker && m_picker->isActive())
            m_picker->hide();
        if (m_padTest && m_padTest->isActive())
            m_padTest->hide();
        if (m_moving)
            finishMove(false);
        m_closeConfirmQueued = false;
        m_switchQueued = false;
        m_switchFade = -1.f;
        m_topZone = false;
        m_panelZone = false;
        // Settings > Lock screen > Music on the lock screen (HomeNX lockMusic).
        // OmniLaunch-Mod: the owner's own songs keep playing on the lock
        // screen (its music widget shows them); only the menu music pauses.
        if (!m_core.config().cards.lockMusic &&
            m_core.audioServices().queue == home::HomeAudio::Queue::Home)
            m_audio.suspendForLifecycle();
    });
    m_lock.onProgress([this]() { m_audio.playSfx(Sfx::KeyboardMove); });
    m_lock.onRejected([this]() { m_audio.playSfx(Sfx::ToggleOff); });
    m_lock.onReleased([this]() {
        if (m_audioLate) {
            // Unlocked before the sound had finished loading (start-up): the
            // music that was held back by the lock starts now.
            m_audioLate = false;
            if (m_audioStarted && !m_leaving)
                m_core.audioServices().resumeAfterLock(m_core.config());
        }
        // Arriving in the HOME menu after the unlock (not when going back to a game).
        if (!m_resumeFromLock && !m_leaving)
            m_audio.playSfx(Sfx::HomeReturn);
    });
    m_lock.onUnlocked([this]() {
        // The extra presses of an unlock mash must not reach the Cards view
        // (L opened Discord on its own): wait until every button is released.
        m_waitRelease = true;
        if (!m_resumeOnUnlock || m_homeUnlocking)
            m_unlockEnterAt = m_time;
        m_audio.playSfx(Sfx::ConfirmPositive); // the unlock itself
        if (m_homeUnlocking)
            m_resumeOnUnlock = false;
        if (m_resumeOnUnlock) {
            // Woke with a title running: unlocking goes straight back to it.
            // No new leave frame: it would be the lock screen, shown later
            // when HOME is pressed in the game.
            m_resumeOnUnlock = false;
            m_resumeFromLock = true;
            resumeSuspended();
            return;
        }
        if (m_audioStarted)
            m_core.audioServices().resumeAfterLock(m_core.config());
        else
            m_audioLate = true;
    });

#ifdef SWITCHU_MENU
    applyPin();
    const auto why = m_core.transitionReason();
    const bool sleepLock = why == switchu::smi::MenuTransitionReason::SleepLock;
    if ((sleepLock || why == switchu::smi::MenuTransitionReason::WakeLock) &&
        m_core.launcher().suspendedTitleId() != 0) {
        // Over a game. SleepLock: the console is about to sleep, so the menu
        // waits behind a black frame and is already here when it wakes.
        ensureClockFont();
        m_lock.lockNow();
        if (sleepLock) {
            m_lock.goDark();
            m_sleepAsked = true; // the daemon is doing it
        } else {
            m_lock.showAfterSystemWake();
            m_lock.showInstant();
        }
        m_resumeOnUnlock = true;
        DebugLog::log("[cards] %s lock over suspended %016llX", sleepLock ? "sleep" : "wake",
                      static_cast<unsigned long long>(m_core.launcher().suspendedTitleId()));
    } else if (why == switchu::smi::MenuTransitionReason::StartupBoot && !isSwitch &&
               (m_core.config().cards.lockBoot || m_lock.pinActive()) && !m_core.safeModeRequested()) {
        // Turning the console on lands on the lock screen, not inside the HOME.
        ensureClockFont();
        m_lock.lockNow();
        m_lock.showAfterSystemWake(45.f); // unhurried: it was just turned on
        m_lock.showInstant();
        DebugLog::log("[cards] start-up lock");
    }
#endif

    // Sheets (E3+): sfx hooks; QS / keyboard reuse Classic's widgets (E6, E9).
    m_sheet.onNavigate([this] { m_audio.playSfx(Sfx::Navigate); });
    m_sheet.onActivate([this] { m_audio.playSfx(Sfx::Activate); });
    // Switches sound like switches (PS5 "Switch On/Off"), values like sliders.
    m_sheet.onToggle([this](bool on) { m_audio.playSfx(on ? Sfx::ThemeToggle : Sfx::ToggleOff); });
    m_sheet.onStep([this](int d) { m_audio.playSfx(d < 0 ? Sfx::SliderDown : Sfx::SliderUp); });
    m_sheet.onClosed([this] {
        if (m_achievementsCancel) m_achievementsCancel->store(true);
        m_audio.playSfx(Sfx::ModalHide);
        // B on a sub-sheet opened from Settings goes back to that Settings row.
        if (!m_subSheetTitle.empty() && m_sheet.title() == m_subSheetTitle) {
            if (m_btAudioSheet && bluetooth::IsDiscovering())
                bluetooth::StopDiscovery();
            openSettingsAt(m_settingsReturnSection, m_settingsReturnRow);
            return;
        }
        m_subSheetTitle.clear();
        m_btAudioSheet = false;
    });
    m_fontIcons.load(gpu, ren, std::string(kAssets) + "/fonts/switch_icons.ttf", 24);
    m_text = std::make_shared<TextEntryScreen>();
    m_text->setFont(&m_font);
    m_text->setSmallFont(&m_fontSmall);
    m_text->setTheme(&m_overlayTheme);
    m_text->onKeySfx([this]() { m_audio.playSfx(Sfx::Activate); });
    m_text->onNavigateSfx([this]() { m_audio.playSfx(Sfx::KeyboardMove); });
    m_text->onCloseSfx([this]() { m_audio.playSfx(Sfx::ModalHide); });

    m_picker = std::make_shared<SteamGridDbPickerScreen>(gpu, ren, m_core.threadPool());
    m_picker->setFont(&m_font);
    m_picker->setSmallFont(&m_fontSmall);
    m_picker->setTheme(&m_overlayTheme);
    m_picker->setNetService(&m_core.net());
    m_picker->onClosed([this]() {
        m_overlayLatch = true;
    });
    m_picker->onSearch([this]() {
        if (!m_picker || !m_picker->isActive())
            return;
        const auto kind = m_picker->artworkKind();
        const auto titleId = m_picker->titleId();
        const auto title = m_picker->title();
        requestText(nxui::I18n::instance().tr("settings.steamgriddb.scan", "Search artwork"),
                    m_pickerRetro ? "RetroArch (libretro)" : "SteamGridDB", m_picker->query(),
                    [this, titleId, title, kind](const std::string& typed) {
                        if (!typed.empty())
                            openTitlePicker(titleId, title, kind, typed, m_pickerRetro);
                    });
    });
    m_picker->onDimensionChange([this](const std::string& /* dim */) {
        if (!m_picker || !m_picker->isActive())
            return;
        const auto kind = m_picker->artworkKind();
        const auto titleId = m_picker->titleId();
        const auto title = m_picker->title();
        const auto query = m_picker->query();
        openTitlePicker(titleId, title, kind, query, m_pickerRetro);
    });
    m_picker->onApply([this](const SteamGridDbManager::BrowseResult& browse,
                             const SteamGridDbManager::Candidate& candidate) {
        applyPickerCandidate(browse, candidate);
    });

    // Pages (E1): open on the first shown page of the user's order.
    m_catalog.ensureRetroPages(); // retro tabs known before the page is chosen
    m_page = pages::first(m_core.config().cards);
    // Back from a game or applet: reopen the page it was started from
    // (console run 2026-11-09: Nintendo tiles returned to Games).
    if (m_fastReturn && m_leaveSession.valid) {
        const auto shownPages = pages::shown(m_core.config().cards);
        if (std::find(shownPages.begin(), shownPages.end(), m_leaveSession.page) != shownPages.end())
            m_page = m_leaveSession.page;
    }
    // The page the last launch started from wins (a homebrew opened from
    // Media comes back to Media, not to the Homebrew page).
    if (m_returnOrigin.valid) {
        const auto shownPages = pages::shown(m_core.config().cards);
        if (std::find(shownPages.begin(), shownPages.end(), m_returnOrigin.page) != shownPages.end())
            m_page = m_returnOrigin.page;
    }
    m_art.setConfig(&m_core.config());
    if (!m_core.config().safeMode())
        startWallpaper(m_core.config().cards.shuffleWall);
    m_catalog.setAssetsRoot(kAssets);
    m_catalog.setPage(m_page, m_core.config());
    if (!m_core.config().safeMode())
        requestPageSnapshot(m_page); // queued ahead of the catalogue load
    m_catalog.startLoad(m_core.catalog(), m_core.threadPool(), m_core.config());

#ifdef SWITCHU_MENU
    if (m_fastReturn && m_core.launcher().suspendedTitleId() != 0) {
        m_deferredBluetoothInitFrames = 120;
        DebugLog::log("[cards] Bluetooth manager initialization deferred for fast return");
    } else {
        m_core.startBluetoothAsync();
    }
#else
    // Bluetooth is a Core service; starting it is idempotent.
    m_core.startBluetooth();
#endif

#ifdef SWITCHU_MENU
    m_sysMsg.setCallback([this](SysAction a) { handleSystemAction(a); });

    const auto& initTrace = app().initializeTrace();
    switchu::smi::MenuReadyArgs ready{};
    ready.transition_origin_tick = m_core.transitionOriginTick();
    ready.menu_main_tick = m_core.menuMainTick();
    ready.initialize_start_tick = initTrace.initializeStartTick;
    ready.gpu_ready_tick = initTrace.gpuReadyTick;
    ready.renderer_ready_tick = initTrace.rendererReadyTick;
    ready.blank_frame_tick = initTrace.blankFrameTick;
    ready.activity_create_start_tick = createStartTick;
    ready.activity_create_end_tick = armGetSystemTick();
    ready.menu_main_core = m_core.menuMainCore();
    ready.activity_core = svcGetCurrentProcessorNumber();
    ready.catalog_count = 0;
    switchu::menu::smi_cmd::menuReady(ready);

    app().setFirstFrameCallback([this](uint64_t firstInputTick, uint64_t firstFrameTick) {
        switchu::smi::MenuFirstFrameArgs first{};
        first.transition_origin_tick = m_core.transitionOriginTick();
        first.first_input_tick = firstInputTick;
        first.first_frame_tick = firstFrameTick;
        first.image_memory_bytes = app().gpu().imageMemoryUsed();
        first.core = svcGetCurrentProcessorNumber();
        first.catalog_count = static_cast<uint32_t>(m_catalog.count());
        switchu::menu::smi_cmd::menuFirstFrame(first);
    });
#else
    (void)createStartTick;
#endif
    DebugLog::log("[cards] activity ready (suspended=%016llX)",
                  static_cast<unsigned long long>(m_core.launcher().suspendedTitleId()));
    return true;
}

void CardsHomeActivity::onDestroy() {
    DebugLog::log("[cards] activity destroy");
    app().setPresent30Fps(false);
    stopGalleryVideo(); // the mixer outlives this view and reads from it
    m_leaveCapturePending = false;
    m_leaveCaptureAfter = {};
    m_leavePreviewSuspendedTitleId = 0;
    m_leaving = false;
    m_leaveIsResume = false;
    m_leaveT = 0.f;
    m_core.setFrontendQuiesce(nullptr);
    m_core.setFrontendSleepPrep(nullptr);
    // The mixer is shared: hand Classic its own sound and shuffle settings
    // back, since its audio restore skips an already loaded mixer.
    m_audio.setSfxVolume(m_core.config().sfxVolume);
    m_audio.setDuck(1.f);
    m_audio.setShuffle(m_core.config().customBgmShuffle);
#ifdef SWITCHU_MENU
    auto& closingTrace = m_core.closingTrace();
    const auto& shutdownTrace = app().shutdownTrace();
    closingTrace.shutdown_start_tick = shutdownTrace.shutdownStartTick;
    closingTrace.gpu_drain_start_tick = shutdownTrace.gpuDrainStartTick;
    closingTrace.gpu_drain_end_tick = shutdownTrace.gpuDrainEndTick;
    closingTrace.on_destroy_start_tick = shutdownTrace.activityDestroyStartTick;
#endif
    m_core.frontendStopping();
    m_core.status().cancel();
#ifdef SWITCHU_MENU
    m_core.playtime().cancel();
    if (m_achievementsCancel) m_achievementsCancel->store(true);
    closingTrace.http_cancel_done_tick = armGetSystemTick();
#endif
    // Close sheets before draining workers and flushing the configuration:
    // any callback triggered by closing (such as saving music options) must
    // run before the pool is drained and before persistLastFocus flushes writes.
    m_sheet.close();
    m_musicSheet.close();
    m_newsSheet.close();
    m_newsSheet.clearTextures();
    m_moving = false;
    // Stop our decodes and wait for our pool work before the Core loader is
    // handed to the next frontend.
    if (m_detailsPending)
        m_detailsPending.reset();
    if (m_netCheck.valid())
        m_netCheck.wait(); // the scope closed above cancels the request
    stopSpeedTest();
    stopHomebrewUpdates();
    stopBrowserDownload();
    if (m_detailsFuture.valid())
        m_detailsFuture.wait();
    cancelArtJobs();
    if (m_saveAllFuture.valid())
        m_saveAllFuture.wait();
    if (m_singleArtFuture.valid())
        m_singleArtFuture.wait();
    if (m_applyFuture.valid())
        m_applyFuture.wait();
    if (m_browseFuture.valid())
        m_browseFuture.wait();
    if (m_picker) {
        m_picker->wait();
        m_picker.reset();
    }
    m_catalog.releaseAll();
    m_art.releaseAll();
    m_snapCache.wait(); // a page snapshot still being written finishes first
    m_snapItems.clear();
    m_snapKept.clear();
    waitWallpaper();
    m_wallImage.reset();
    m_wallPending.reset();
    m_wallTex.reset();
    m_core.catalog().waitIdle();
    m_core.threadPool().waitForIdle();
#ifdef SWITCHU_MENU
    closingTrace.worker_drain_done_tick = armGetSystemTick();
#endif
    persistLastFocus();
#ifdef SWITCHU_MENU
    closingTrace.state_persist_done_tick = armGetSystemTick();
#endif
    if (m_userSelect)
        m_userSelect->hide();
    // The pool is idle (above), so a delete worker has finished with `this`.
    m_deleteProgress.reset();
    m_fetchProgress.reset();
    m_quick.reset();
    m_text.reset();
    m_padTest.reset();
    m_profiles.reset();
    // Frontend-owned GPU resources (audit §6.1 rule 3).
    m_chrome.release();
    m_avatar.reset();
    flushPerfLog();
    if (m_perfWrite.valid()) { try { m_perfWrite.get(); } catch (...) {} }
}

nxui::Widget* CardsHomeActivity::focusRoot() {
    if (m_lock.isLocked())
        return nullptr;
    if (m_userSelect && m_userSelect->isActive())
        return m_userSelect.get();
    if (m_fetchProgress && m_fetchProgress->isActive())
        return m_fetchProgress.get(); // A or B cancels the download
    if (m_text && m_text->isActive())
        return m_text.get();
    if (m_profiles && m_profiles->isOpen())
        return m_profiles.get();
    if (m_picker && m_picker->isActive())
        return m_picker.get();
    if (m_padTest && m_padTest->isActive())
        return m_padTest.get();
    if (m_quick && m_quick->isActive())
        return m_quick.get();
    // The row and the sheets handle their own input.
    return nullptr;
}

// Teardown writes the configuration once: the focused title and any settings
// change still queued go out in the same save.
void CardsHomeActivity::persistLastFocus() {
    if (m_selected >= 0 && m_selected < m_catalog.count()) {
        auto& config = m_core.config();
        const std::uint64_t id = m_catalog.at(m_selected).app.titleId;
        if (!pages::isSystemId(id) && config.lastPageTitleId != id) {
            config.lastPageTitleId = id;
            m_configSaveDirty = true;
        }
    }
    flushConfigSave("cards last focus");
}

// Classic resolves theme music in applyThemeResources (resolveThemeAssetPath):
// absolute paths as they are, package and built-in themes relative to their
// folder, anything else relative to the OmniLaunch folder.
void CardsHomeActivity::resolveThemeMusic() {
    auto& audio = m_core.audioServices();
    const auto& config = m_core.config();
    if (config.safeMode())
        return;
    std::optional<ThemePreset> theme;
    for (const auto& preset : ThemePreset::builtInPresets())
        if (preset.id == config.themePreset || preset.name == config.themePreset)
            theme = preset;
    if (!theme)
        theme = ThemePreset::loadSinglePackage(config.themePreset);
    if (!theme || theme->music.empty())
        return;
    std::vector<std::string> tracks;
    for (const auto& raw : theme->music) {
        if (raw.empty())
            continue;
        std::string path;
        if (raw.front() == '/' || raw.find(":/") != std::string::npos)
            path = raw;
        else if (!theme->installPath.empty())
            path = theme->installPath + (theme->installPath.back() == '/' ? "" : "/") + raw;
        else
            path = std::string(kAssets) + "/" + raw;
        std::error_code ec;
        if (std::filesystem::exists(path, ec))
            tracks.push_back(std::move(path));
    }
    if (!tracks.empty()) {
        audio.themeMusicTracks = std::move(tracks);
        audio.themeMusicName = theme->name;
        DebugLog::log("[cards] theme music: %zu track(s) from %s", audio.themeMusicTracks.size(),
                      config.themePreset.c_str());
    }
}

float CardsHomeActivity::wantedMusicVolume() {
    const auto& c = m_core.config();
    return m_core.audioServices().queue == home::HomeAudio::Queue::Home ? c.musicVolume : c.playerVolume;
}

void CardsHomeActivity::finishAudioLoad() {
    // HomeAudio::startClassic queues the mixer/preset load on the pool; the
    // frontend applies volumes and starts music when it lands (as Classic).
    auto& audio = m_core.audioServices();
    if (m_audioStarted)
        return;
    if (audio.loadFuture.valid() &&
        audio.loadFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    audio.waitForLoad();
    const auto& config = m_core.config();
    m_audio.setVolume(config.musicVolume);
    m_audio.setSfxVolume(config.cards.sounds ? config.sfxVolume : 0.f);
    m_audio.setShuffle(config.customBgmShuffle); // one setting for both frontends
    m_audio.setRepeat(config.bgmRepeat);
    // The player's song that was playing when a game opened carries on from
    // where it was; the menu music only starts when there is none.
    const bool restored = !m_lock.isLocked() && audio.restoreUserSession(config);
    if (!restored && config.musicEnabled && !m_lock.isLocked() && !m_audio.isPaused())
        m_audio.play();
    m_audioStarted = true;
    // Shared with Classic: a later startClassic keeps the mixer and track
    // instead of reloading them after a live switch (D2).
    audio.started = true;
    DebugLog::log("[cards] audio ready (music=%d)", config.musicEnabled ? 1 : 0);
}

void CardsHomeActivity::pollPlaytime() {
#ifdef SWITCHU_MENU
    auto& playtime = m_core.playtime();
    auto& config = m_core.config();
    if (playtime.syncProfile(config)) {
        m_playtimeQueued = true;
        m_details = {};
        m_detailsWanted = 0;
    }
    if (playtime.running()) {
        const int changed = playtime.poll(config);
        if (changed > 0 && config.cardsSort == 2 && m_moving)
            m_playtimeSortDeferred = true;
        if (changed > 0 && config.cardsSort == 2 && m_page == AppConfig::CardsPrefs::kGames && !m_moving &&
            m_catalog.count() > 0) {
            const std::uint64_t keep = m_catalog.at(m_selected).app.titleId;
            m_catalog.sort(config);
            const int index = m_catalog.indexOf(keep);
            m_selected = index >= 0 ? index : 0;
            m_scroll = static_cast<float>(m_selected);
        }
        return;
    }
    if (!m_playtimeQueued || m_catalog.loading() || m_catalog.all().empty())
        return;
    m_playtimeQueued = false;
    // Same rule as Classic mode: titles with no figure, opened since the
    // cache was confirmed, or still suspended.
    const std::uint64_t suspended = m_core.launcher().suspendedTitleId();
    std::vector<std::uint64_t> ids;
    // Every installed title, whatever page is shown (E1).
    for (const auto& entry : m_catalog.all()) {
        const std::uint64_t id = entry.titleId;
        if (id == suspended || !config.hasPlaytime(id) ||
            config.lastOpenedAt(id) > config.playtimeCheckedSequence)
            ids.push_back(id);
    }
    if (ids.empty())
        return;
    std::uint64_t confirms = config.lastOpenedSequence;
    if (suspended != 0) {
        const std::uint64_t openedAt = config.lastOpenedAt(suspended);
        if (openedAt != 0 && openedAt - 1 < confirms)
            confirms = openedAt - 1;
    }
    playtime.start(m_core.threadPool(), std::move(ids), confirms);
#endif
}

// NetService::state() asks nifm for the connection status (55-285 ms on the
// console, 2026-11-16) and starts the network runtime on first use (350 ms).
// Run on the render thread every second for Nextendo, it stalled the frame.
// A worker reads it at most once a second; the frame uses the last answer.
void CardsHomeActivity::pollNetState() {
    if (m_netStateFuture.valid()) {
        if (m_netStateFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try { m_netStateFuture.get(); } catch (...) {}
        m_netOnline = m_netStateResult && m_netStateResult->load(std::memory_order_acquire);
        if (m_netBarsResult)
            m_status.wifiBars = m_netBarsResult->load(std::memory_order_acquire);
        m_netStateNext = m_time + 2.f;
    }
    if (m_time < m_netStateNext || !m_core.threadPool().acceptingTasks())
        return;
    auto result = std::make_shared<std::atomic<bool>>(false);
    auto bars = std::make_shared<std::atomic<int>>(-1);
    net::NetService* service = &m_core.net();
    try {
        m_netStateFuture = m_core.threadPool().submit([service, result, bars] {
            result->store(service->online(), std::memory_order_release);
#ifdef SWITCHU_MENU
            // Wi-Fi signal for the top bar (OmniLaunch-Mod), off the UI thread.
            int b = -1;
            if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
                NifmInternetConnectionType type{};
                u32 strength = 0;
                NifmInternetConnectionStatus st{};
                if (R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &st)) &&
                    st == NifmInternetConnectionStatus_Connected)
                    b = type == NifmInternetConnectionType_WiFi ? static_cast<int>(std::min<u32>(strength, 3)) : 4;
                nifmExit();
            }
            bars->store(b, std::memory_order_release);
#endif
        });
        m_netStateResult = std::move(result);
        m_netBarsResult = std::move(bars);
    } catch (...) {
        m_netStateNext = m_time + 1.f;
    }
}

void CardsHomeActivity::refreshCatalogue() {
    if (m_catalog.loading())
        return;
    m_catalog.startLoad(m_core.catalog(), m_core.threadPool(), m_core.config());
}

void CardsHomeActivity::onUpdate(float dt) {
    switchu::menu::frame_probe::begin();
    m_core.status().poll(m_core.threadPool(), home::HomeStatus::Clock::now(), m_core.config().cards.showFree);
    m_time += dt;
    m_inputDt = dt;
#ifdef SWITCHU_MENU
    // Startup logs line by line (a hang leaves a trace); after the first
    // frames, buffer and let the background thread write the card. Every
    // unbuffered line is a synchronous SD write + commit on this thread, which
    // over 300 frames (about 5 s) cost visible stutter after a return.
    if (m_logImmediateFrames > 0 && --m_logImmediateFrames == 0) {
        DebugLog::log("[cards] run loop healthy, log buffering enabled");
        switchu::FileLog::setImmediate(false);
        switchu::FileLog::startBackgroundFlush();
    }
    // onRender stops while the lock screen has the display off; restart the
    // frame-interval measurement instead of bridging the idle gap (D5 fix).
    if (m_lock.isLocked() || !app().renderEnabled())
        m_perfLastFrameTick = 0;
#endif

    switchu::menu::frame_probe::mark("cards-pre-catalog");
    const std::uint64_t previousId =
        (m_selected >= 0 && m_selected < m_catalog.count()) ? m_catalog.at(m_selected).app.titleId : 0;
    const std::vector<std::uint64_t> idsBeforePoll = m_catalog.pageIds();
    if (!m_moving && !m_sheet.isOpen() && !m_musicSheet.isOpen() && !m_newsSheet.isOpen() && !overlayActive() &&
        m_catalog.poll(m_core.catalog(), m_core.config())) {
        // Keep the card in focus; on first load, prefer the suspended title,
        // then the leave-session title (PoloNX #104), then the last-opened one (C-SW-5).
        std::uint64_t want = previousId;
        // Still waiting for the card a launch started from: it wins over
        // whatever got the focus while the page was filling in.
        if (m_deferredPageFocus && m_returnOrigin.valid && m_page == m_returnOrigin.page &&
            m_catalog.indexOf(m_deferredPageFocus) >= 0) {
            want = m_deferredPageFocus;
            m_deferredPageFocus = 0;
        }
        // Back from a launch: the card it was started from (OmniLaunch-Mod).
        const bool fromOrigin = previousId == 0 && m_returnOrigin.valid && m_returnOrigin.focusId != 0 &&
                                m_page == m_returnOrigin.page && m_catalog.indexOf(m_returnOrigin.focusId) >= 0;
        if (fromOrigin)
            want = m_returnOrigin.focusId;
        else if (previousId == 0 && m_returnOrigin.valid && m_returnOrigin.focusId != 0 &&
                 m_page == m_returnOrigin.page)
            m_deferredPageFocus = m_returnOrigin.focusId; // a page card still loading
#ifdef SWITCHU_MENU
        if (want == 0)
            want = runningCardId();
#endif
        if (want == 0 && m_leaveSession.valid && m_leaveSession.focusTitleId != 0) {
            want = m_leaveSession.focusTitleId;
            DebugLog::log("[cards] focus restored from leave session: %016llX",
                          static_cast<unsigned long long>(want));
        }
        if (want == 0) {
            // Whatever the sort, land on the last-opened title.
            const int land = landingIndex();
            if (land >= 0)
                want = m_catalog.at(land).app.titleId;
        }
        int index = want != 0 ? m_catalog.indexOf(want) : -1;
        const int movedTo = want != 0 ? m_core.config().cards.movedPage(want) : -1;
        if (index < 0 && movedTo >= 0 && movedTo != m_page &&
            !m_core.config().cards.pageHidden(movedTo)) {
            m_page = movedTo;
            m_catalog.setPage(m_page, m_core.config());
            index = m_catalog.indexOf(want);
        }
        if (index < 0 && want != 0 && !pages::isHomebrewId(want)) {
            const auto& installed = m_catalog.all();
            const auto found = std::find_if(installed.begin(), installed.end(),
                [want](const AppEntry& app) { return app.titleId == want; });
            if (found != installed.end() && pages::isPsVitaTitle(want, found->title, found->englishTitle) &&
                m_page != AppConfig::CardsPrefs::kPsVita &&
                !m_core.config().cards.pageHidden(AppConfig::CardsPrefs::kPsVita)) {
                m_page = AppConfig::CardsPrefs::kPsVita;
                m_catalog.setPage(m_page, m_core.config());
                index = m_catalog.indexOf(want);
            }
        }
        // The title to land on may live on the Media page (E1).
        if (index < 0 && want != 0 && previousId == 0 && !m_returnOrigin.valid && m_page != AppConfig::CardsPrefs::kMedia &&
            m_core.config().cards.isMedia(want) &&
            !m_core.config().cards.pageHidden(AppConfig::CardsPrefs::kMedia)) {
            m_page = AppConfig::CardsPrefs::kMedia;
            m_catalog.setPage(m_page, m_core.config());
            index = m_catalog.indexOf(want);
        }
        // A homebrew left open in its host game lives on the Homebrew page.
        if (index < 0 && want != 0 && previousId == 0 && !m_returnOrigin.valid && pages::isHomebrewId(want) &&
            m_page != AppConfig::CardsPrefs::kHomebrew &&
            !m_core.config().cards.pageHidden(AppConfig::CardsPrefs::kHomebrew)) {
            m_page = AppConfig::CardsPrefs::kHomebrew;
            m_catalog.setPage(m_page, m_core.config());
            index = m_catalog.indexOf(want);
        }
        // A suspended game stays in focus even when the reopened page is
        // another one (leave session page, below in onCreate).
        if (index < 0 && want != 0 && previousId == 0 && !m_returnOrigin.valid && !pages::isHomebrewId(want) &&
            !pages::isSystemId(want) && m_page != AppConfig::CardsPrefs::kGames &&
            !m_core.config().cards.isMedia(want) &&
            !m_core.config().cards.pageHidden(AppConfig::CardsPrefs::kGames)) {
            m_page = AppConfig::CardsPrefs::kGames;
            m_catalog.setPage(m_page, m_core.config());
            index = m_catalog.indexOf(want);
        }
        if (index < 0 && pages::isHomebrewId(want) && !m_deferredPageFocus) m_deferredPageFocus = want;
        if (index < 0)
            index = 0;
        m_selected = std::clamp(index, 0, std::max(0, m_catalog.count() - 1));
        m_scroll = static_cast<float>(m_selected);
        // Back from a game that was opened from the library: the library
        // again, on that game (not the HOME row).
        if (previousId == 0)
            resumeLibrary(want);
        // Launched from a bottom-bar shortcut: focus it again.
        if (previousId == 0 && m_returnOrigin.valid && m_returnOrigin.panel >= 0 && !m_libraryOpen &&
            m_returnOrigin.panel <= 1 + pinCount()) {
            m_panelZone = true;
            m_topZone = false;
            m_panelIndex = m_returnOrigin.panel;
        }
        if (previousId == 0)
            m_returnOrigin.valid = false;
        m_leaveSession.valid = false;
        trackGameCards(!m_gameCardsSeen);
        if (previousId != 0)
            beginReflow(idsBeforePoll); // the list changed under the owner: glide
        m_gameCardsSeen = true;
        maybeShowTutorial();
    }

    switchu::menu::frame_probe::mark("cards-catalog");
    const auto pageFocus = (m_selected >= 0 && m_selected < m_catalog.count())
        ? m_catalog.at(m_selected).app.titleId : 0;
    if (!m_moving && !overlayActive() && !m_sheet.isOpen() && !m_musicSheet.isOpen() && !m_newsSheet.isOpen() &&
        m_catalog.pollPageFiles(m_core.threadPool(), m_core.config())) {
        resumeLibrary(m_deferredPageFocus ? m_deferredPageFocus : pageFocus);
        const int deferred = m_deferredPageFocus ? m_catalog.indexOf(m_deferredPageFocus) : -1;
        const int index = deferred >= 0 ? deferred : m_catalog.indexOf(pageFocus);
        // The card to come back to may arrive with a later batch of page
        // files (OmniLaunch-Mod): keep waiting for it for a few seconds.
        if (deferred >= 0 || (m_time > 8.f && !m_catalog.loading()) || m_time > 25.f)
            m_deferredPageFocus = 0;
        m_selected = std::clamp(index, 0, std::max(0, m_catalog.count() - 1));
        m_scroll = static_cast<float>(m_selected);
    }
    if (m_refreshQueued && !m_moving && !m_sheet.isOpen() && !m_musicSheet.isOpen() && !m_newsSheet.isOpen() &&
        --m_refreshDelayFrames <= 0 && !m_catalog.loading()) {
        m_refreshQueued = false;
        refreshCatalogue();
    }

    if (m_deferredBluetoothInitFrames > 0 && --m_deferredBluetoothInitFrames == 0) {
        m_core.startBluetoothAsync();
    }
    switchu::menu::frame_probe::mark("cards-init");
    pollConfigSave();
    switchu::menu::frame_probe::mark("cards-config-save");
    updateLeaveSplashHandoff(dt);
    if (!m_receiveBgChecked) {
        m_receiveBgChecked = true;
        startBackgroundReceive();
        loadDefaultBackground();
    }
    pollReceive();
    pollShare(); // after: a transfer's progress is shown in the same island
    pollCartInstall();
    pollOtherSwitch();
    if (m_time > 2.f)
        pumpAutoArt();
#ifdef SWITCHU_MENU
    // A game still open behind HOME keeps where it was started from: every
    // HOME press comes back there (the Game library, for one opened there).
    const bool appOpen = runningCardId() != 0;
#else
    const bool appOpen = false;
#endif
    if (!m_returnFileCleared && m_time > 3.f && !appOpen) {
        // This menu really ran (one closed before it was ready keeps it for
        // the next one): where the last launch started is used up now.
        m_returnFileCleared = true;
        std::error_code ec;
        noticeUsbDrive();
        std::filesystem::remove("sdmc:/config/OmniLaunch/return_view.txt", ec);
    }
#ifdef SWITCHU_MENU
    // A homebrew left open behind HOME keeps running and slows the menu down:
    // close it (setting, on by default). Once, on the first frame.
    if (!m_hbCloseChecked) {
        m_hbCloseChecked = true;
        const std::string hbRunning = m_core.launcher().runningHomebrew();
        if (m_core.config().closeHomebrewOnHome && !hbRunning.empty() &&
            !m_core.config().keepHomebrewOpen(hbRunning) && // TV players and apps marked "keep open"
            m_core.transitionReason() != switchu::smi::MenuTransitionReason::WakeLock &&
            m_core.transitionReason() != switchu::smi::MenuTransitionReason::SleepLock) {
            DebugLog::log("[cards] closing homebrew left open: %s", m_core.launcher().runningHomebrew().c_str());
            m_core.launcher().terminateApplication();
        }
    }
#endif

    nxui::AnimationManager::instance().update(dt);
    finishAudioLoad();
    m_core.audioServices().update(m_core.config(), {},
                                  m_audioStarted && !m_lock.isLocked() && !m_leaving && !m_launching,
                                  m_audioStarted && !m_lock.isLocked() && !m_leaving && !m_launching &&
                                      !m_musicSheet.isOpen() && !m_galleryPausedMusic);
    updateNoticeSound(dt);
    m_status.musicPlaying = m_audio.isPlaying() && !m_audio.isPaused();
    {
        const bool playerSong = m_status.musicPlaying && m_core.audioServices().queue != home::HomeAudio::Queue::Home;
        m_audio.setSpectrumWanted((m_core.config().waveEnabled && playerSong) || m_musicSheet.isOpen());
    }
    if (m_core.config().waveEnabled) {
        float target[AudioManager::kBands]{};
        // Only the owner's music (the player) moves the wave, not the menu's.
        const bool playing = m_audio.isPlaying() && !m_audio.isPaused() &&
                             m_core.audioServices().queue != home::HomeAudio::Queue::Home;
        if (playing)
            m_audio.spectrum(target);
        float peak = 0.f;
        for (int i = 0; i < AudioManager::kBands; ++i) {
            const float t = playing ? target[i] : 0.f;
            float& v = m_wave[i];
            v = t > v ? v + (t - v) * 0.55f : std::max(t, v - dt * 1.2f);
            // Caps jump up with the bar and fall slowly.
            float& pk = m_wavePeak[i];
            pk = v > pk ? v : std::max(0.f, pk - dt * 0.45f);
            peak = std::max(peak, v);
        }
        // The wave as a whole fades in with music and out in silence, slowly
        // enough that a quiet moment does not make it blink.
        const float want = playing && peak > 0.04f ? 1.f : 0.f;
        const float rate = want > m_waveVis ? 4.f : 1.2f;
        m_waveVis += (want - m_waveVis) * std::min(1.f, dt * rate);
        if (m_waveVis < 0.002f) m_waveVis = 0.f;
    }
    {
        const float want = m_musicIdle ? 1.f : 0.f;
        const float rate = m_musicIdle ? 0.9f : 5.f; // slow in, quick out
        m_musicIdleT += (want - m_musicIdleT) * std::min(1.f, dt * rate);
        if (std::abs(want - m_musicIdleT) < 0.002f) m_musicIdleT = want;
    }
    if (m_audioStarted && !m_leaving && !m_launching) {
        // Two volumes (OmniLaunch-Mod): the menu music keeps its own, the
        // player has another; whichever is playing gets its volume. Not while
        // the launch fade owns it (that fought the fade: the song got louder).
        const float want = wantedMusicVolume();
        if (std::abs(m_audio.volume() - want) > 0.002f)
            m_audio.setVolume(want);
    }
    {
        const auto song = m_core.audioServices().song();
        m_status.localSong = song.title;
        m_status.localPaused = song.paused;
    }
    switchu::menu::frame_probe::mark("cards-audio");
    pollPlaytime();
    switchu::menu::frame_probe::mark("cards-profile-playtime");
    pollNetCheck();
    switchu::menu::frame_probe::mark("svc-netcheck");
    pollArtJobs();
    switchu::menu::frame_probe::mark("svc-artjobs");
    pollHomebrewUpdates();
    pollSystemUpdate();
    tickSystemUpdateReboot();
    switchu::menu::frame_probe::mark("svc-hbupdates");
    switchu::menu::frame_probe::mark("svc-selfupdate");
    pollBrowserDownload();
    switchu::menu::frame_probe::mark("svc-browser");
    pollNetState();
    switchu::menu::frame_probe::mark("cards-services");
    updateLock(dt);
    pollUsbPrompt();
    focusInsertedGameCard();
    m_rumble.update(m_time);
    CardsChrome::setChargeColorChoice(m_core.config().batteryChargeColor);
    battery_icon::g_showNumber = m_core.config().batteryNumber;
    m_lock.setChargeColor(CardsChrome::chargeColor());
    switchu::menu::frame_probe::mark("cards-lock");
    m_sheet.update(dt);
    m_musicSheet.update(dt, m_core.audioServices());
    m_newsSheet.update(dt, app().gpu(), app().renderer(), m_core.threadPool(), m_chrome, m_time);
    if (m_quick)
        m_quick->update(dt);
    if (m_text && m_text->isActive())
        m_text->update(dt);
    if (m_profiles && m_profiles->isActive()) {
        m_profiles->update(dt);
        if (m_profiles->isOpen() && !m_lock.isLocked())
            m_profiles->handleTouch(app().input());
    }
    if (m_picker)
        m_picker->update(dt);
    if (m_padTest)
        m_padTest->update(dt);
    pumpWallpaper();
    pumpBluetoothAudioSheet();
    switchu::menu::frame_probe::mark("cards-overlays");
    if (m_pageIn < 1.f)
        m_pageIn = std::min(1.f, m_pageIn + dt / 0.36f); // OmniLaunch-Mod: a softer, staggered page change
    if (m_tutorialCard > 0)
        m_tutorialIn = std::min(1.f, m_tutorialIn + dt / 0.2f);
    if (m_lock.isLocked() && m_text)
        m_text->cancelTouchGesture();
    if (!m_lock.isLocked()) {
        if (m_userSelect) {
            m_userSelect->update(dt);
            if (m_userSelect->isActive())
                m_userSelect->handleTouch(app().input());
        }
        if (m_text && m_text->isActive()) {
            m_text->handleTouch(app().input());
        } else if (m_padTest && m_padTest->isActive()) {
            m_padTest->handleTouch(app().input());
        } else if (m_picker && m_picker->isActive()) {
            m_picker->handleTouch(app().input());
        }
        updateSgdbKeyPairing();
        {
            const bool pickerActive = m_picker && m_picker->isActive();
            if (m_pickerWasActive && !pickerActive) {
                const bool back = app().input().isDown(nxui::Button::B);
                const std::uint64_t fromSheet = m_pickerFromArtSheet;
                m_pickerFromArtSheet = 0;
                if (back && fromSheet != 0) {
                    // One step back: the Images sheet it was chosen from.
                    m_overlayLatch = false;
                    openArtSheet(fromSheet);
                    m_waitRelease = true;
                } else if (back && m_cardOptReturn.valid) {
                    m_overlayLatch = false;
                    reopenCardOptions();
                    m_waitRelease = true;
                } else {
                    m_cardOptReturn.valid = false;
                }
            }
            m_pickerWasActive = pickerActive;
        }
#ifdef SWITCHU_MENU
        // The software closed after "Close and open": open the chosen one.
        if (m_afterClose && m_afterCloseReady && !overlayActive() && !m_leaving && !m_launching &&
            m_core.launcher().suspendedTitleId() == 0) {
            auto next = std::move(m_afterClose);
            m_afterClose = nullptr;
            m_afterCloseReady = false;
            next();
        } else if (m_afterClose && !m_afterCloseReady && m_time - m_afterCloseAt > 15.f) {
            m_afterClose = nullptr; // it never closed: forget it
        }
        if (m_closeConfirmQueued && !(m_userSelect && m_userSelect->isActive())) {
            m_closeConfirmQueued = false;
            if (m_selected >= 0 && m_selected < m_catalog.count() &&
                isRunningCard(m_catalog.at(m_selected).app.titleId))
                confirmCloseSuspended();
        }
        if (m_deleteConfirmId != 0 && !(m_userSelect && m_userSelect->isActive()))
            confirmDeleteSoftware();
        if (m_hekateQueued && !(m_userSelect && m_userSelect->isActive())) {
            // Stage the payload (or RTC reason), then the standard reboot.
            m_hekateQueued = false;
            std::string error;
            if (hekate::prepareMenuReboot(error)) {
                m_core.launcher().reboot();
            } else {
                auto& t = nxui::I18n::instance();
                m_audio.playSfx(Sfx::ModalShow);
                m_userSelect->show(t.tr("power.hekate_failed_title", "Cannot restart to Hekate"), error,
                                   {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
                focusManager().setFocus(m_userSelect.get());
            }
        }
        if (m_deleteProgress)
            m_deleteProgress->update(dt);
        if (m_fetchProgress)
            m_fetchProgress->update(dt);
        pollDeleteSoftware();
#endif        // D2/D4: input is held off during the switch fade, leaving launch animation,
        // and, after arriving by a switch, until the confirming press is released.
        bool rowInput = false; // reached the card row: only then does a finger count
        auto& gin = app().input();
        const bool lrCombo = (gin.isDown(nxui::Button::L) && gin.isHeld(nxui::Button::R)) ||
                             (gin.isDown(nxui::Button::R) && gin.isHeld(nxui::Button::L));
        // Music screen (OmniLaunch-Mod): after 30 s untouched with the
        // owner's music playing on the plain row, the menu steps aside for
        // the wave; any button or touch brings it back (and does nothing else).
        bool wokeMusic = false;
        {
            const bool anyIn = home::anyInputHeld(gin) || gin.isTouching();
            if (anyIn) m_lastInputAt = m_time;
            const bool playerSong = m_status.musicPlaying &&
                                    m_core.audioServices().queue != home::HomeAudio::Queue::Home;
            const bool calm = !m_framing && !m_mini && !m_powerOpen && !m_dotsOpen && !m_installDlgOpen &&
                              !m_cardOptOpen && !m_sheet.isOpen() && !m_musicSheet.isOpen() &&
                              !m_newsSheet.isOpen() && !m_receiveOpen && !m_shareOpen && !m_moving && !m_libraryOpen &&
                              !overlayActive() && !m_launching && !m_leaving && m_switchFade < 0.f;
            if (m_musicIdle) {
                if (anyIn || !playerSong || !calm) {
                    m_musicIdle = false;
                    m_lastInputAt = m_time;
                    if (m_idlePrevPage >= 0) { // back to the page it was on
                        const int back = m_idlePrevPage;
                        m_idlePrevPage = -1;
                        m_pageQuiet = true;
                        goToPage(back, 0);
                        m_pageQuiet = false;
                        m_pageIn = 1.f;
                        // Its art straight back (no pass through the plain background).
                        if (m_selected >= 0 && m_selected < m_catalog.count())
                            m_bgId = m_catalog.at(m_selected).app.titleId;
                    }
                    if (anyIn) { wokeMusic = true; m_waitRelease = true; }
                }
            } else if (m_core.config().cards.musicScreen > 0 && playerSong && calm &&
                       m_time - m_lastInputAt > 30.f) {
                m_musicIdle = true;
                m_idleTex.clear(); // a new random set each time
                // Behind it go the games: from a page of apps, homebrew or
                // media the Games page is taken (quietly) and given back after.
                if (m_page != AppConfig::CardsPrefs::kGames && !retro::isRetroPage(m_page)) {
                    m_idlePrevPage = m_page;
                    m_pageQuiet = true;
                    goToPage(AppConfig::CardsPrefs::kGames, 0);
                    m_pageQuiet = false;
                    m_pageIn = 1.f;
                }
            }
        }
        if (m_switchFade >= 0.f || m_leaving || m_musicIdle || wokeMusic) {
            // no input
        } else if (m_framing) {
            if (m_waitRelease) {
                if (!home::anyInputHeld(gin))
                    m_waitRelease = false;
            } else {
                handleFramingInput(dt);
            }
        } else if (m_mini) {
            handleMiniPlayerInput(); // the mini player has the controller, wherever it opened
        } else if (lrCombo && !m_launching && !m_waitRelease && !overlayActive() && !m_overlayLatch) {
            openMiniPlayer(); // L + R from anywhere (OmniLaunch-Mod)
        } else if (m_powerOpen) {
            handlePowerInput(app().input());
        } else if (m_dotsOpen) {
            handleDotsInput(app().input());
        } else if (m_installDlgOpen) {
            handleInstallDialogInput(app().input());
        } else if (m_cardOptOpen) {
            handleCardOptionsInput(app().input());
        } else if (m_waitRelease) {
            if (!home::anyInputHeld(app().input()))
                m_waitRelease = false;
        } else if (m_overlayLatch || overlayActive()) {
            // An overlay that was open when this frame's input was dispatched
            // (and may have closed on it) owns the press: wait for release.
            if (!home::anyInputHeld(app().input()))
                m_overlayLatch = false;
        } else if (!m_launching) {
            if (m_tutorialCard > 0) {
                auto& in = app().input();
                if (in.isDown(nxui::Button::A)) {
                    m_audio.playSfx(Sfx::Navigate);
                    if (++m_tutorialCard > 4)
                        m_tutorialCard = 0;
                } else if (in.isDown(nxui::Button::B)) {
                    m_tutorialCard = 0;
                }
                if (m_tutorialCard == 0) {
                    m_core.config().cards.tutorialDone = true;
                    saveConfig("cards tutorial");
                }
            } else if (m_sheet.isOpen()) {
                const bool back = app().input().isDown(nxui::Button::B);
                m_sheet.handleInput(app().input(), dt);
                // A sheet opened from the + menu: B goes back to that menu.
                if (back && !m_sheet.isOpen() && m_cardOptReturn.valid)
                    reopenCardOptions();
                else if (!m_sheet.isOpen() && !(m_picker && m_picker->isActive()))
                    m_cardOptReturn.valid = false; // left for good (not to a picker)
            } else if (m_shareOpen) {
                handleShareInput();
            } else if (m_musicSheet.isOpen()) {
                m_musicSheet.handleInput(app().input(), m_core.audioServices(), m_core.config());
            } else if (m_newsSheet.isOpen()) {
                m_newsSheet.handleInput(app().input(), dt, m_chrome, m_audio);
            } else if (m_receiveOpen) {
                handleReceiveInput();
            } else if (m_moving) {
                handleMoveInput(); // also inside the Game library
            } else if (m_libraryOpen) {
                handleLibraryInput();
            } else {
                rowInput = true;
                if (!handleTouchInput())
                    handleInput();
            }
        }
        if (!rowInput)
            m_touch.cancel(); // an overlay took the frame: drop a half-made gesture
    } else if (m_userSelect) {
        m_userSelect->update(dt);
    }
    switchu::menu::frame_probe::mark("cards-input");
    if (overlayActive())
        m_overlayLatch = true;
    if (m_fadeIn > 0.f)
        m_fadeIn = std::max(0.f, m_fadeIn - dt / kSwitchFadeIn);
    if (m_leaving) {
        m_leaveT += dt / m_leaveDur;
        const float vol = wantedMusicVolume() * std::max(0.f, 1.f - m_leaveT);
        m_audio.setVolume(vol);
        if (m_leaveT >= 1.f) {
            m_leaveT = 1.f;
            m_leaving = false;
            m_launching = true;
            m_launchElapsed = 0.f;
            m_core.audioServices().saveUserSession();
            saveReturnState();
#ifdef SWITCHU_MENU
            if (!m_leaveHomebrewPath.empty()) {
                const std::string hbPath = m_leaveHomebrewPath;
                m_leaveHomebrewPath.clear();
                // Remembered before the hand-off (the menu ends with it).
                if (m_leaveTitleId != 0) {
                    auto& config = m_core.config();
                    config.noteOpened(m_leaveTitleId, config.nextLastOpenedAt());
                    // The one just opened leads its page even when cards were
                    // moved there by hand (the others shift along).
                    auto& own = config.cards.gamesOrder;
                    if (!own.empty()) {
                        own.erase(std::remove(own.begin(), own.end(), m_leaveTitleId), own.end());
                        own.insert(own.begin(), m_leaveTitleId);
                    }
                    saveConfigNow("last used homebrew");
                }
                const std::string romPath = m_leaveRomPath;
                m_leaveRomPath.clear();
                {
                    // The daemon closes this homebrew on HOME unless it is
                    // marked "keep open" (+ on its card). OmniLaunch-Mod.
                    const auto& cfg = m_core.config();
                    const bool keep = !cfg.closeHomebrewOnHome || cfg.keepHomebrewOpen(hbPath);
                    std::error_code kec;
                    if (keep) {
                        if (FILE* kf = std::fopen("sdmc:/config/OmniLaunch/hbl_keep_open.txt", "w")) {
                            std::fputs(hbPath.c_str(), kf);
                            std::fclose(kf);
                        }
                    } else {
                        std::filesystem::remove("sdmc:/config/OmniLaunch/hbl_keep_open.txt", kec);
                    }
                }
                scheduleLeaveCapture([this, hbPath, romPath]() {
                    if (m_core.launcher().launchNro(hbPath, 0, m_leaveUid, true, romPath))
                        return;
                    // Failed before the hand-off: the menu stays, say why.
                    m_launching = false;
                    m_audio.setVolume(wantedMusicVolume());
                    showToast(nxui::I18n::instance().tr("launcher.launch_failed_title",
                                                        "Could not open the software"));
                }, m_leaveTitleId);
            } else if (m_leaveIsResume) {
                switchu::smi::LaunchTransitionTrace trace{};
                trace.activation_tick = armGetSystemTick();
                trace.user_selected_tick = trace.activation_tick;
                trace.animation_complete_tick = trace.activation_tick;
                trace.recency_commit_complete_tick = trace.activation_tick;
                scheduleLeaveCapture([this, trace]() mutable {
                    m_core.launcher().resumeApplication(trace);
                }, m_leaveTitleId);
            } else {
                switchu::smi::LaunchTransitionTrace trace{};
                trace.activation_tick = armGetSystemTick();
                trace.user_selected_tick = trace.activation_tick;
                m_core.launcher().prepareApplication(m_leaveTitleId, m_leaveUid, trace);
                themeshop::http::cancelPendingRequests();

                auto& config = m_core.config();
                config.noteOpened(m_leaveTitleId, config.nextLastOpenedAt());
                config.lastPageTitleId = m_leaveTitleId;
                trace.recency_submit_tick = armGetSystemTick();
                // Synchronous, before the hand-off. It carries every pending
                // settings change, and a queued older snapshot skips itself.
                if (!saveConfigNow("last opened"))
                    DebugLog::log("[cards] could not save last-opened title=%016llX",
                                  static_cast<unsigned long long>(m_leaveTitleId));
                trace.animation_complete_tick = armGetSystemTick();
                trace.recency_commit_complete_tick = trace.animation_complete_tick;

                scheduleLeaveCapture([this, trace]() mutable {
                    m_core.launcher().launchApplication(m_leaveTitleId, m_leaveUid, trace);
                }, m_leaveTitleId);
            }
#endif
        }
    }
    if (m_launching) {
        m_launchElapsed += dt;
        if (m_launchElapsed > 5.f) {
            DebugLog::log("[cards] launch did not close the menu; input restored");
            m_launching = false;
            m_audio.setVolume(wantedMusicVolume());
        }
    }
    switchu::menu::frame_probe::mark("cards-launch");
    pollDaemonNotifications();
    switchu::menu::frame_probe::mark("cards-daemon");
    updateFrontendSwitch(dt);
    // Its own mark: the switch request used to be charged to the details
    // adoption below, which made a frontend switch read as a slow pdm query.
    switchu::menu::frame_probe::mark("cards-frontend-switch");
    updateDetails(dt);

    switchu::menu::frame_probe::mark("cards-details");
    // Ease the row toward the selection (snaps when motion is disabled: E8).
    const float target = static_cast<float>(m_selected);
    if (!m_core.config().cards.motion) {
        m_scroll = target;
    } else {
        m_scroll += (target - m_scroll) * std::min(1.f, dt * 12.f);
        if (std::abs(target - m_scroll) < 0.001f)
            m_scroll = target;
    }

    updateStatus(dt);
    switchu::menu::frame_probe::mark("cards-status");
    const std::uint64_t focusedId =
        (m_selected >= 0 && m_selected < m_catalog.count()) ? m_catalog.at(m_selected).app.titleId : 0;
    if (focusedId != previousId)
        m_detailChangedAt = m_time;
    // The background follows the focus once it has settled for a moment, so
    // scrolling past a dozen cards does not decode a dozen backgrounds.
    if (focusedId != m_bgId && std::abs(m_scroll - static_cast<float>(m_selected)) < 0.05f) {
        // The art to fade from is the one actually on screen: when the current
        // id never got its art up (fast scrolling), the older one is still
        // showing and must stay the "previous", or it vanishes at once.
        // Fade from whatever is really on screen (alphas from the last frame):
        // the current art, or the older one still showing under it, or none.
        // A stale art that had already faded away is never brought back.
        if (m_lastBgAlpha >= 0.05f && m_lastBgAlpha >= m_lastPrevAlpha) {
            m_bgPrevId = m_bgId;
            m_bgPrevStart = m_lastBgAlpha;
        } else if (m_lastPrevAlpha >= 0.05f) {
            m_bgPrevStart = m_lastPrevAlpha; // keep m_bgPrevId
        } else {
            m_bgPrevId = 0;
            m_bgPrevStart = 0.f;
        }
        m_bgId = focusedId;
        m_bgChangedAt = m_time;
        if (m_bgId != m_splashBgId)
            m_splashBgId = 0; // only the background under the return splash skips its fade
    }
    ensureVisibleIcons();
    switchu::menu::frame_probe::mark("cards-images");
    app().setPresent30Fps(m_musicIdle && m_core.config().cards.musicScreen30Fps);
}

void CardsHomeActivity::requestPageSnapshot(int page) {
    m_snapPage = page;
    m_snapItems.clear();
    m_snapKept.clear();
    // The file is read starting with the cards the page opens on: the
    // suspended game if any, else the last-opened title (only known before
    // the catalogue is in through the configuration, not its page).
    std::uint64_t focus = 0;
#ifdef SWITCHU_MENU
    focus = runningCardId();
#endif
    if (focus == 0) {
        std::uint64_t best = 0;
        for (const auto& e : m_core.config().lastOpened)
            if (e.second > best) {
                best = e.second;
                focus = e.first;
            }
    }
    m_snapCache.load(m_core.threadPool(), page, focus);
}

// Card of the current page with the latest last-opened mark, or -1: where a
// frontend switch or a cold start lands (onUpdate, first catalogue).
int CardsHomeActivity::landingIndex() const {
    int index = -1;
    std::uint64_t best = 0;
    for (int i = 0; i < m_catalog.count(); ++i) {
        const std::uint64_t at = m_core.config().lastOpenedAt(m_catalog.at(i).app.titleId);
        if (at > best) {
            best = at;
            index = i;
        }
    }
    return index;
}

// Saved images of the page go on their cards as soon as both the read and the
// catalogue are in, and the page is offered back for saving. On a small page
// (every cover stays resident) the whole page is saved, in card order: the
// page can open on any card -- the landing card moves whenever a title is
// started from Classic, or a game is suspended -- and a file holding only the
// window last looked at opened those cards as square icons for half a
// second. A larger page saves the shown window and the landing window.
void CardsHomeActivity::pumpPageSnapshot(int first, int last, int landFirst, int landLast) {
    const int page = m_catalog.page();
    if (page != m_snapPage)
        requestPageSnapshot(page); // every way of changing page lands here
    // The read hands over its items as they come off the card, so the first
    // ones are on screen while a large page file is still being read.
    const std::size_t before = m_snapItems.size();
    if (m_snapCache.take(page, m_snapItems)) {
        // Also kept for the next save of the page: a card not decoded again
        // this session is written back with its saved images, not dropped.
        m_snapKept.insert(m_snapKept.end(), m_snapItems.begin() + static_cast<std::ptrdiff_t>(before),
                          m_snapItems.end());
        // Portraits determine the card face. Upload them before square icons
        // so the per-frame budget cannot expose an avoidable icon-only frame.
        std::stable_sort(m_snapItems.begin(), m_snapItems.end(), [](const SnapItem& a, const SnapItem& b) {
            return a.kind > b.kind;
        });
    }
    // Kept until the catalogue is in: its first load drops every icon texture
    // (CardsCatalog::poll -> releaseAll), and the saved icons go back on then.
    if (!m_snapItems.empty()) {
        int uploads = 0;
        for (const auto& item : m_snapItems) {
            if (uploads >= 8)
                break; // the rest next frame
            if (item.kind == 0) {
                if (m_catalog.adoptSnapshotIcon(app().gpu(), app().renderer(), item) > 0)
                    ++uploads;
            } else if (const int idx = m_catalog.indexOf(item.titleId); idx >= 0) {
                const auto& card = m_catalog.at(idx);
                if (!card.system && !card.needsDownload &&
                    m_art.adoptSnapshotCover(app().gpu(), app().renderer(), item, m_time))
                    ++uploads;
            }
        }
        if (uploads < 8 && !m_catalog.loading())
            m_snapItems.clear(); // every image placed or not on this page
    }

    // Offer the shown window: complete only when every image in it is a fresh
    // decode (a snapshot image is never saved back as if it were).
    if (m_catalog.loading() || m_catalog.count() == 0)
        return;
    // Not while leaving: onDestroy waits for the write, and one started in the
    // switch fade held the switch to Classic for ~1.1 s (a 23-image page).
    // The page is saved again the next time it settles.
    // activityChangePending: the switch was requested earlier this same frame
    // (updateFrontendSwitch runs first and has already cleared the fade).
    if (m_switchQueued || m_switchFade >= 0.f || m_leaving || app().activityChangePending())
        return;
    std::vector<SnapItem> items;
    // Images of the window not freshly decoded yet. They used to make the
    // whole offer incomplete, and one image that never became fresh kept the
    // page file from ever being written again: after the last-opened title
    // changed, the old file opened every switch on square icons. What is
    // fresh is offered anyway; a partial window is written only after it has
    // stayed the same for longer (CardsSnapshotCache::offer).
    int pending = 0;
    std::uint64_t firstPending = 0;
    int firstPendingKind = 0;
    const auto notePending = [&](std::uint64_t id, int kind) {
        if (pending++ == 0) {
            firstPending = id;
            firstPendingKind = kind;
        }
    };
    // Saved covers may be stale after a live art change (CardsArt::invalidate).
    if (m_snapKeptArtGen != m_art.generation()) {
        m_snapKeptArtGen = m_art.generation();
        std::erase_if(m_snapKept, [](const SnapItem& it) { return it.kind == 1; });
    }
    const auto kept = [this](std::uint64_t id, std::uint8_t kind) -> const SnapItem* {
        for (const auto& it : m_snapKept)
            if (it.titleId == id && it.kind == kind)
                return &it;
        return nullptr;
    };
    std::vector<int> order;
    const auto addRange = [&](int a, int b) {
        for (int i = std::max(0, a); i <= std::min(m_catalog.count() - 1, b); ++i)
            if (std::find(order.begin(), order.end(), i) == order.end())
                order.push_back(i);
    };
    if (m_catalog.count() <= kKeepAllCoversUpTo) {
        // Whole page in card order: moving the focus or the landing card
        // does not change the file, so it is not written again for that.
        // The read starts with the cards the page opens on (load()).
        addRange(0, m_catalog.count() - 1);
    } else {
        // Landing cards first: their covers are uploaded first on the next
        // read, and the size limits drop images from the end of the list.
        if (landFirst >= 0)
            addRange(landFirst, landLast);
        addRange(first, last);
    }
    const auto inWindow = [&](int i) {
        return (i >= first && i <= last) || (landFirst >= 0 && i >= landFirst && i <= landLast);
    };
    for (int i : order) {
        const auto& card = m_catalog.at(i);
        // Outside the windows nothing is decoded: the card keeps the images
        // of the file it was read from, and counts as pending only without.
        const bool window = inWindow(i);
        if (card.icon && card.iconFresh && card.iconSnap)
            items.push_back(*card.iconSnap);
        else if (const SnapItem* k = card.iconFailed ? nullptr : kept(card.app.titleId, 0))
            items.push_back(*k);
        else if (!card.iconFailed && window)
            notePending(card.app.titleId, 0);
        if (card.system || card.needsDownload)
            continue;
        std::shared_ptr<const SnapItem> cover;
        const auto state = m_art.coverSnapshot(card.app.titleId, cover);
        if (state == CardsArt::SnapState::Ready)
            items.push_back(*cover);
        else if (const SnapItem* k = state == CardsArt::SnapState::Pending ? kept(card.app.titleId, 1) : nullptr)
            items.push_back(*k);
        else if (state == CardsArt::SnapState::Pending && window)
            notePending(card.app.titleId, 1);
    }
    m_snapCache.offer(m_core.threadPool(), page, std::move(items), pending, firstPending, firstPendingKind);
}

void CardsHomeActivity::ensureVisibleIcons() {
    int first = static_cast<int>(std::floor(m_scroll)) - 1;
    int last = static_cast<int>(std::ceil(m_scroll)) + layout::kVisibleAhead;
    if (m_libraryOpen) {
        // Library grid: the rows on screen plus one row each side.
        // Two rows each side (OmniLaunch-Mod): ready before they scroll in.
        first = (static_cast<int>(std::floor(m_libraryScroll)) - 2) * layout::kLibCols;
        last = (static_cast<int>(std::floor(m_libraryScroll)) + layout::kLibRowsVisible + 2) * layout::kLibCols - 1;
        first = std::max(0, first);
    }
    // The landing window is decoded and saved too, on pages whose images all
    // stay resident anyway (no extra eviction pressure).
    int landFirst = -1, landLast = -1;
    if (m_catalog.count() <= kKeepAllCoversUpTo && !m_catalog.loading()) {
        const int land = landingIndex();
        if (land >= 0) {
            landFirst = std::max(0, land - 1);
            landLast = land + layout::kVisibleAhead;
        }
    }
    if (!m_core.config().safeMode())
        pumpPageSnapshot(first, last, landFirst, landLast); // saved images show first
    switchu::menu::frame_probe::mark("cards-snapshot");
    // The music screen (OmniLaunch-Mod): exactly the games it shows, chosen
    // once; nothing else is loaded or looked for while it is up.
    std::vector<int> idleSet;
    if (m_musicIdle && !m_libraryOpen)
        for (const auto& [id, kind] : m_idleTex) {
            (void)kind;
            const int at = m_catalog.indexOf(id);
            if (at >= 0) idleSet.push_back(at);
        }
    if (!idleSet.empty()) {
        // The row under it keeps its icons too: nothing to reload on waking.
        for (int i = std::max(0, first); i <= last && i < m_catalog.count(); ++i)
            if (std::find(idleSet.begin(), idleSet.end(), i) == idleSet.end()) idleSet.push_back(i);
        m_catalog.pumpIcons(app().gpu(), app().renderer(), m_core.threadPool(), 0, 0, 0, 2, &idleSet);
        switchu::menu::frame_probe::mark("cards-icon-upload");
        return;
    }
    m_catalog.pumpIcons(app().gpu(), app().renderer(), m_core.threadPool(), first, last, 4, m_libraryOpen ? 3 : 2);
    if (m_core.config().safeMode()) {
        switchu::menu::frame_probe::mark("cards-icon-upload");
        return; // essential visible icons above; no optional artwork or snapshots
    }
    if (landFirst >= 0) // queues decodes only; the visible window keeps upload priority
        m_catalog.pumpIcons(app().gpu(), app().renderer(), m_core.threadPool(), landFirst, landLast, 4, 0);
    switchu::menu::frame_probe::mark("cards-icon-upload");
    std::vector<std::uint64_t> wanted, keep;
    for (int i = std::max(0, first); i <= std::min(m_catalog.count() - 1, last); ++i)
        if (!m_catalog.at(i).system)
            wanted.push_back(m_catalog.at(i).app.titleId);
    if (landFirst >= 0)
        for (int i = landFirst; i <= std::min(m_catalog.count() - 1, landLast); ++i)
            if (!m_catalog.at(i).system &&
                std::find(wanted.begin(), wanted.end(), m_catalog.at(i).app.titleId) == wanted.end())
                wanted.push_back(m_catalog.at(i).app.titleId);
    // A small catalogue keeps every cover it has decoded (about 1 MB each).
    // Dropping those beyond three cards meant that scrolling to the end and
    // back showed each card with its icon until its cover was decoded again.
    const bool keepAll = m_catalog.count() <= kKeepAllCoversUpTo;
    const int keepLo = keepAll ? 0 : std::max(0, first - 3);
    const int keepHi = keepAll ? m_catalog.count() - 1 : std::min(m_catalog.count() - 1, last + 3);
    for (int i = keepLo; i <= keepHi; ++i)
        if (!m_catalog.at(i).system)
            keep.push_back(m_catalog.at(i).app.titleId);
    std::uint64_t bg = pages::isSystemId(m_bgId) && !tileHasArt(m_bgId) ? 0 : m_bgId;
    // On the lock screen the game that is open wins over the last one
    // browsed to (OmniLaunch-Mod).
    if (m_lock.isLocked())
        if (const std::uint64_t running = lockArtId())
            bg = running;
    // The focused title's background is asked for once the focus rests a
    // moment (fast scrolling passes titles without decoding their art).
    const bool focusRests = m_lock.isLocked() || m_time - m_bgChangedAt >= 0.14f || m_bgChangedAt <= 0.f;
    m_art.pump(app().gpu(), app().renderer(), m_core.threadPool(), wanted, keep, bg, m_time, 1, focusRests);
}

void CardsHomeActivity::updateStatus(float dt) {
    m_statusTimer -= dt;
    if (m_statusTimer > 0.f)
        return;
    m_statusTimer = 2.f;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    char buf[16];
    if (m_core.config().clockUse12Hour) {
        const int h = local.tm_hour % 12 == 0 ? 12 : local.tm_hour % 12;
        std::snprintf(buf, sizeof(buf), "%d:%02d", h, local.tm_min);
    } else {
        std::snprintf(buf, sizeof(buf), "%02d:%02d", local.tm_hour, local.tm_min);
    }
    m_status.clock = buf;
#ifdef SWITCHU_MENU
    m_status.usbConnected = switchu::usb::mtpRunning() && switchu::usb::mtpConnected();
    // Battery figures come from the daemon's BatteryStatusChanged notification
    // (pollDaemonNotifications): psm gives nothing inside the menu applet.
    const auto& reading = m_core.status().latest();
    m_status.socCelsius = m_core.config().cards.showTemp ? reading.soc : -1.f;
#endif
    m_status.freeSpace.clear();
    const auto& space = m_core.status().latest();
    if (m_core.config().cards.showFree && space.freeValid) {
        const double gb = static_cast<double>(space.freeBytes) / 1e9;
        char free[24];
        std::snprintf(free, sizeof(free), "%.1f GB", gb);
        m_status.freeSpace = free;
    }
    m_status.avatar = m_avatar.get();
    m_status.musicPlaying = m_audio.isPlaying() && !m_audio.isPaused();
    {
        const auto song = m_core.audioServices().song();
        m_status.localSong = song.title;
        m_status.localPaused = song.paused;
    }
}

void CardsHomeActivity::loadAvatar() {
#ifdef SWITCHU_MENU
    // The icon chosen in Settings (OmniLaunch-Mod): your own picture, one of
    // the accounts, or (by default) the last one that played.
    const int pick = m_core.config().cards.topUser;
    if (pick == 100) {
        for (const char* p : {"sdmc:/config/OmniLaunch/user_icon.png", "sdmc:/config/OmniLaunch/user_icon.jpg"}) {
            auto tex = std::make_unique<nxui::Texture>();
            if (tex->loadFromFile(app().gpu(), app().renderer(), p, 128)) {
                m_avatar = std::move(tex);
                return;
            }
        }
    }
    AccountUid uid{};
    if (pick >= 0 && pick < 8) {
        AccountUid uids[8]{};
        s32 count = 0;
        if (R_SUCCEEDED(accountListAllUsers(uids, 8, &count)) && pick < count && accountUidIsValid(&uids[pick]))
            uid = uids[pick];
    }
    if (!accountUidIsValid(&uid) && (R_FAILED(accountGetLastOpenedUser(&uid)) || !accountUidIsValid(&uid))) {
        // Nothing has been opened yet on a cold boot: show the first account.
        AccountUid uids[8]{};
        s32 count = 0;
        if (R_FAILED(accountListAllUsers(uids, 8, &count)) || count <= 0 ||
            !accountUidIsValid(&uids[0]))
            return;
        uid = uids[0];
    }
    AccountProfile profile{};
    if (R_FAILED(accountGetProfile(&profile, uid)))
        return;
    u32 size = 0;
    if (R_SUCCEEDED(accountProfileGetImageSize(&profile, &size)) && size > 0) {
        std::vector<std::uint8_t> data(size);
        u32 real = 0;
        if (R_SUCCEEDED(accountProfileLoadImage(&profile, data.data(), size, &real)) && real > 0) {
            auto tex = std::make_unique<nxui::Texture>();
            if (tex->loadFromMemory(app().gpu(), app().renderer(), data.data(), real, 128))
                m_avatar = std::move(tex);
        }
    }
    accountProfileClose(&profile);
#endif
}

void CardsHomeActivity::updateFrontendSwitch(float dt) {
    // D2. Runs after daemon notifications, so a HOME, sleep or launch handled
    // this frame vetoes the switch before it is requested.
    const bool blocked = m_launching || m_lock.isLocked() || !app().isRunning();
    if (m_switchQueued && !(m_userSelect && m_userSelect->isActive())) {
        m_switchQueued = false;
        if (!blocked && m_switchFade < 0.f) {
            m_switchFade = 0.f;
            m_audio.playSfx(Sfx::Activate);
        } else {
            DebugLog::log("[cards] frontend switch refused (busy)");
        }
    }
    if (m_switchFade < 0.f)
        return;
    if (blocked) {
        m_switchFade = -1.f;
        DebugLog::log("[cards] frontend switch cancelled");
        return;
    }
    m_switchFade += dt;
    if (m_switchFade < kSwitchFadeOut)
        return;
    m_switchFade = -1.f;
    // A queued settings snapshot must land before the switch saves the new
    // style, or it would write Cards back over it.
    flushConfigSave("cards before switch");
    if (!home::switchFrontend(app(), m_core, m_switchTarget))
        DebugLog::log("[cards] frontend switch not started");
}

// The stored PIN reaches the lock screen, and the daemon learns whether a wake
// may go straight back to the game (never with a PIN set).
void CardsHomeActivity::applyPin() {
    m_lock.setPin(lockpin::storedLength(), [](const std::string& pin) { return lockpin::check(pin); });
#ifdef SWITCHU_MENU
    const bool direct = m_core.config().cards.wakeToGame && !m_lock.pinActive();
    std::error_code ec;
    const bool marked = std::filesystem::exists(switchu::smi::kWakeToGameFlag, ec);
    if (direct == marked)
        return;
    if (direct) {
        if (FILE* f = std::fopen(switchu::smi::kWakeToGameFlag, "wb")) std::fclose(f);
    } else {
        std::filesystem::remove(switchu::smi::kWakeToGameFlag, ec);
    }
    switchu::commitSdCard("wake mode");
#endif
}

// Back at once from a game that lives on the external drive: it did not open.
// Nexus USB offers no way to ask whether the drive is there, so this goes by
// what happened instead of warning beforehand (and being wrong).
void CardsHomeActivity::noticeUsbDrive() {
#ifdef SWITCHU_MENU
    const auto why = m_core.transitionReason();
    const bool failed = why == switchu::smi::MenuTransitionReason::LaunchFailure;
    if (!m_returnOrigin.valid || (!failed && why != switchu::smi::MenuTransitionReason::ApplicationFinished))
        return;
    const int i = m_catalog.indexOf(m_returnOrigin.focusId);
    if (i < 0 || !m_catalog.at(i).app.isUsbGame())
        return;
    if (!failed) {
        // The file was written as the game was opened.
        struct stat st{};
        if (::stat("sdmc:/config/OmniLaunch/return_view.txt", &st) != 0)
            return;
        const double ago = std::difftime(std::time(nullptr), st.st_mtime);
        if (ago < 0.0 || ago > 15.0)
            return;
    }
    DebugLog::log("[usb] title %016llX came straight back (failed=%d)",
                  static_cast<unsigned long long>(m_returnOrigin.focusId), failed ? 1 : 0);
    showToast(nxui::I18n::instance().tr("cards.usb_not_opened", "The game did not open. Check that the USB drive is connected"),
              "usb");
#endif
}

void CardsHomeActivity::ensureClockFont() {
    if (m_fontClock.valid())
        return;
    // Lock screen faces (OmniLaunch-Mod): rounded, iOS-like; DejaVu if missing.
    const std::string fallback = std::string(kAssets) + "/fonts/DejaVuSans.ttf";
    const std::string bold = std::string(kAssets) + "/fonts/RoundedMplus1c-Bold.ttf";
    const std::string medium = std::string(kAssets) + "/fonts/RoundedMplus1c-Medium.ttf";
    if (!m_fontClock.load(app().gpu(), app().renderer(), bold, 132) &&
        !m_fontClock.load(app().gpu(), app().renderer(), fallback, 120))
        DebugLog::log("[cards] clock font load failed");
    if (!m_fontLockText.load(app().gpu(), app().renderer(), medium, 34))
        m_fontLockText.load(app().gpu(), app().renderer(), fallback, 30);
}

#ifdef SWITCHU_MENU
namespace {
// Same table as Classic (WiiUMenuApp.cpp sleepPlanSeconds).
float sleepPlanSeconds(bool docked, std::uint8_t plan) {
    static const float kHandheld[] = {60.f, 180.f, 300.f, 600.f, 1800.f};
    static const float kDocked[] = {3600.f, 7200.f, 10800.f, 21600.f, 43200.f};
    const int index = static_cast<int>(plan);
    if (index < 0 || index > 4)
        return -1.f;
    return docked ? kDocked[index] : kHandheld[index];
}
} // namespace
#endif

void CardsHomeActivity::updateLock(float dt) {
    // As Classic (WiiUMenuApp onUpdate tail): the suspend countdown is held
    // off while a title runs or a launch is under way; the black low-power
    // frame stops presentation after one frame.
#ifdef SWITCHU_MENU
    const bool sleepSuppressed = m_launching || m_core.launcher().isAppRunning() ||
                                 m_fetch.running() ||
                                 (!app().renderEnabled() && !m_lockLowPowerPrimed);
    m_sleepPlanTimer += dt;
    if (m_sleepPlanTimer >= 3.f) {
        m_sleepPlanTimer = 0.f;
        const auto& plan = m_core.status().latest();
        if (plan.sleepValid) {
            const bool docked = appletGetOperationMode() != AppletOperationMode_Handheld;
            m_lock.setSleepDelaySeconds(
                sleepPlanSeconds(docked, docked ? plan.consoleSleep : plan.handheldSleep));
        }
    }
#else
    const bool sleepSuppressed = true;
#endif
    m_lock.update(dt, app().input(), sleepSuppressed);
    if (!m_lock.hidesScene()) {
        m_lockLowPowerPrimed = false;
        m_sleepAsked = false;
        if (!app().renderEnabled())
            app().setRenderEnabled(true);
    } else if (!m_lockLowPowerPrimed) {
        m_lockLowPowerPrimed = true;
    } else if (app().renderEnabled()) {
        DebugLog::log("[cards] lock low power: presentation stopped");
        app().setRenderEnabled(false);
    }
#ifdef SWITCHU_MENU
    // A lock screen nobody touched goes to sleep for real. It only went black
    // before: the console stayed awake behind it (a game could be heard) and
    // POWER had to be pressed twice, once to sleep it and once to wake it.
    if (m_lock.hidesScene() && m_lockLowPowerPrimed && !m_sleepAsked && idleSleepAllowed()) {
        m_sleepAsked = true;
        DebugLog::log("[cards] lock left alone: sleeping");
        m_core.enterSleep();
    }
#endif
}

// Nothing under way that sleeping would cut short.
bool CardsHomeActivity::idleSleepAllowed() {
    if (m_launching || m_leaving || cartInstallActive() || m_fetch.running() || deleteRunning() || m_shareOpen)
        return false;
    const SysUpdateState update = sysUpdateState();
    if (update == SysUpdateState::Downloading || update == SysUpdateState::Ready)
        return false;
    if (m_receiver && m_receiver->running()) {
        using P = localsend::Status::Phase;
        const auto phase = m_receiver->snapshot().phase;
        if (phase == P::Asking || phase == P::Receiving)
            return false;
    }
    // The owner's music goes on playing behind a dark lock screen.
    const auto song = m_core.audioServices().song();
    return !song.any || song.paused;
}

std::string CardsHomeActivity::lastPlayedText(std::uint64_t at) const {
    auto& i18n = nxui::I18n::instance();
    const std::uint64_t now = static_cast<std::uint64_t>(std::time(nullptr));
    if (at == 0 || now < 1000000000ULL)
        return {};
    const std::uint64_t s = now > at ? now - at : 0;
    auto ago = [&i18n](std::uint64_t n, const char* one, const char* oneFb, const char* many,
                       const char* manyFb) {
        std::string t = n == 1 ? i18n.tr(one, oneFb) : i18n.tr(many, manyFb);
        const auto pos = t.find("{n}");
        if (pos != std::string::npos)
            t.replace(pos, 3, std::to_string(n));
        return t;
    };
    if (s < 60)
        return i18n.tr("cards.played_now", "Played just now");
    if (s < 3600)
        return ago(s / 60, "cards.played_min", "Played {n} minute ago", "cards.played_mins",
                   "Played {n} minutes ago");
    if (s < 86400)
        return ago(s / 3600, "cards.played_hour", "Played {n} hour ago", "cards.played_hours",
                   "Played {n} hours ago");
    if (s < 30ULL * 86400ULL)
        return ago(s / 86400, "cards.played_day", "Played {n} day ago", "cards.played_days",
                   "Played {n} days ago");
    const std::time_t t = static_cast<std::time_t>(at);
    std::tm local{};
    localtime_r(&t, &local);
    char date[16];
    std::snprintf(date, sizeof(date), "%02d/%02d/%04d", local.tm_mday, local.tm_mon + 1, local.tm_year + 1900);
    std::string text = i18n.tr("cards.played_on", "Played on {date}");
    const auto pos = text.find("{date}");
    if (pos != std::string::npos)
        text.replace(pos, 6, date);
    return text;
}

void CardsHomeActivity::updateDetails(float dt) {
    // Adopt a finished query.
    if (m_detailsFuture.valid() &&
        m_detailsFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        m_detailsFuture.get();
        if (m_detailsPending && m_detailsPending->titleId == m_detailsWanted &&
            m_detailsPending->profile == switchu::menu::playtime::currentProfile(m_core.config()))
            m_details = *m_detailsPending;
            m_detailsAt = m_time;
        m_detailsPending.reset();
    }
    switchu::menu::frame_probe::mark("cards-details-adopt");
    const std::uint64_t id =
        (m_selected >= 0 && m_selected < m_catalog.count()) ? m_catalog.at(m_selected).app.titleId : 0;
    if (id != m_detailsWanted) {
        m_detailsWanted = id;
        m_detailsDelay = 0.2f; // let fast scrolling settle before asking pdm
    }
    if (id == 0 || pages::isSystemId(id) || m_details.titleId == id || m_detailsFuture.valid() || m_launching)
        return;
    m_detailsDelay -= dt;
    if (m_detailsDelay > 0.f)
        return;
    auto pending = std::make_shared<Details>();
    pending->titleId = id;
    pending->profile = switchu::menu::playtime::currentProfile(m_core.config());
    switchu::menu::frame_probe::mark("cards-details-profile");
    m_detailsPending = pending;
    m_detailsFuture = m_core.threadPool().submit([pending]() {
#ifdef SWITCHU_MENU
        switchu::control_cache::Meta meta{};
        if (switchu::control_cache::readMeta(pending->titleId, meta) && meta.display_version[0] != '\0')
            pending->version = meta.display_version;
        pending->lastPlayed = switchu::menu::playtime::queryLastPlayed(pending->titleId, pending->profile);
        if (!pages::isHomebrewId(pending->titleId) && !retro::isRomId(pending->titleId) &&
            R_SUCCEEDED(switchu::menu::ensureNsService("cards-details"))) {
            // Occupied size: up to 4 storages, each with the game, its update
            // and its DLC sizes (0x20 bytes per storage).
            NsApplicationOccupiedSize occ{};
            if (R_SUCCEEDED(nsCalculateApplicationOccupiedSize(pending->titleId, &occ))) {
                long long sum = 0;
                for (int k = 0; k < 4; ++k) {
                    s64 v[3] = {};
                    std::memcpy(v, occ.unk_x0 + k * 0x20 + 8, sizeof(v));
                    for (s64 x : v)
                        if (x > 0) sum += x;
                }
                pending->sizeBytes = sum;
            }
            NsApplicationContentMetaStatus st[32] = {};
            s32 n = 0;
            if (R_SUCCEEDED(nsListApplicationContentMetaStatus(pending->titleId, 0, st, 32, &n)))
                for (s32 k = 0; k < n; ++k) {
                    if (st[k].meta_type == NcmContentMetaType_Patch) pending->hasUpdate = true;
                    if (st[k].meta_type == NcmContentMetaType_AddOnContent) pending->hasDlc = true;
                }
        }
#endif
    });
}

void CardsHomeActivity::showToast(const std::string& text, const char* icon) {
    const bool showing = m_time < m_toastUntil;
    if (showing && text == m_toast) {
        // The same notice again: the island bounces to say so (it blinked).
        m_toastBumpAt = m_time;
        m_toastUntil = std::max(m_toastUntil, m_time + 2.f);
        return;
    }
    if (!showing)
        m_toastAt = m_time;
    m_noticeLedUntil = m_time + 2.2f; // the HOME button light swells with it
    m_toastFromW = m_toastW;
    m_toastChangedAt = showing ? m_time : -10.f;
    m_toast = text;
    m_toastIcon = icon ? icon : "";
    m_toastUntil = m_time + std::clamp(1.8f + 0.03f * static_cast<float>(text.size()), 2.2f, 4.5f);
    playNoticeSound(m_toastUntil);
}

// The owner's notice sound (OmniLaunch-Mod): with every island and every
// notice that also taps the controller. The music sinks until `until`.
void CardsHomeActivity::playNoticeSound(float until) {
    const auto& c = m_core.config();
    if (!c.cards.noticeSound || !m_audioStarted || m_lock.isLocked() || m_leaving || m_launching)
        return;
    // A notice often taps and shows its island at once: one sound for both.
    if (m_time - m_noticeSoundAt >= 0.6f) {
        if (!m_audio.playNotice(c.sfxVolume))
            return;
        m_noticeSoundAt = m_time;
        m_noticeSounding = true;
    }
    m_noticeDuckUntil = std::max(m_noticeDuckUntil, until);
}

void CardsHomeActivity::updateNoticeSound(float dt) {
    const bool under = m_time < m_noticeDuckUntil;
    if (!under && m_noticeSounding) {
        m_noticeSounding = false;
        m_audio.fadeOutNotice(450); // a long file ends with the island
    }
    const float want = under ? 0.35f : 1.f;
    const float now = m_audio.duck();
    if (now == want)
        return;
    const float step = dt * (under ? 5.f : 0.8f); // down at once, back up slowly
    m_audio.setDuck(under ? std::max(want, now - step) : std::min(want, now + step));
}

int CardsHomeActivity::heldStep(int dir, float delay, float rate) {
    if (dir == 0 || dir != m_repeatDir) {
        m_repeatDir = dir;
        m_repeatTimer = delay;
        return dir;
    }
    m_repeatTimer -= 1.f / 60.f;
    if (m_repeatTimer > 0.f)
        return 0;
    m_repeatTimer = rate;
    return dir;
}

void CardsHomeActivity::moveSelection(int delta) {
    if (m_catalog.count() == 0)
        return;
    const int next = std::clamp(m_selected + delta, 0, m_catalog.count() - 1);
    if (next == m_selected)
        return;
    m_selected = next;
    m_audio.playSfx(Sfx::Navigate);
}

// Touch on the row, top bar and panel (C-IN-4). The decision logic is the pure
// cards::touch::Gesture; this only adapts input and runs the same actions the
// controller reaches. A finger moves the focus out of the top/panel zones, as
// a button press would.
bool CardsHomeActivity::handleTouchInput() {
    static_assert(static_cast<int>(TopButton::Settings) == static_cast<int>(touch::kSettings) &&
                      static_cast<int>(TopButton::User) == static_cast<int>(touch::kUser) &&
                      static_cast<int>(TopButton::Bell) == static_cast<int>(touch::kBell),
                  "touch::TopSlot must follow cards::TopButton");
    auto& in = app().input();
    if (m_mini) {
        // A tap outside the mini player closes it; nothing behind reacts.
        if (in.touchDown() && !(in.touchY() < 210.f && std::abs(in.touchX() - 640.f) < 310.f))
            closeMiniPlayer();
        return in.isTouching() || in.touchUp() || in.touchDown();
    }
    touch::Pointer p;
    p.down = in.touchDown();
    p.up = in.touchUp();
    p.touching = in.isTouching();
    p.x = in.touchX();
    p.y = in.touchY();
    p.startX = in.touchStartX();
    p.startY = in.touchStartY();
    using B = nxui::Button;
    const bool controllerDown = (in.isDown(B::A) && !in.pointerConsumesButton(B::A)) ||
        in.isDown(B::Minus) || in.isDown(B::Plus) ||
        in.isDown(B::DLeft) || in.isDown(B::DRight) || in.isDown(B::DUp) || in.isDown(B::DDown) ||
        in.isDown(B::LStickL) || in.isDown(B::LStickR) || in.isDown(B::LStickU) || in.isDown(B::LStickD) ||
        in.isDown(B::RStickL) || in.isDown(B::RStickR) || in.isDown(B::RStickU) || in.isDown(B::RStickD) ||
        in.isDown(B::B) || in.isDown(B::X) || in.isDown(B::Y) || in.isDown(B::L) || in.isDown(B::R) ||
        in.isDown(B::ZL) || in.isDown(B::ZR) || in.isDown(B::LStick) || in.isDown(B::RStick);
    if (controllerDown || (m_touchWasVirtual && !in.virtualPointerEnabled())) {
        m_touch.cancel();
        m_touchPageIds.clear();
        m_touchWasVirtual = false;
        return false; // deliver this controller edge to handleInput()
    }
    if (p.down) {
        m_touchWasVirtual = in.virtualPointerEnabled();
        m_touchPageIds = m_catalog.pageIds();
        if (m_touchPageIds != m_lastRenderedTouchPageIds) {
            m_touch.cancel();
            m_touchPageIds.clear();
            return true;
        }
    } else if ((p.touching || p.up) && m_touchPageIds != m_catalog.pageIds()) {
        // Never activate a different title if a catalogue refresh reordered it.
        m_touch.cancel();
        m_touchPageIds.clear();
        return true;
    }
    touch::Context c;
    c.count = m_catalog.count();
    c.selected = m_selected;
    c.scroll = m_scroll;
    c.panelButtonEnabled = pinCount() > 0;
    c.panelPins = pinCount();
    c.interactive = m_pageIn >= 1.f;
    c.userHit = m_chrome.userHit();
    c.musicHit = m_chrome.musicHit();
    c.playersHit = m_chrome.playersHit();
    const touch::Result r = m_touch.update(p, c);
    switch (r.act) {
    case touch::Act::None:
        return p.touching || p.up; // a finger on the screen owns the frame
    case touch::Act::DragSelect:
    case touch::Act::SelectCard:
        m_topZone = m_panelZone = false;
        if (r.index != m_selected) {
            m_selected = r.index;
            m_audio.playSfx(Sfx::Navigate);
        }
        return true;
    case touch::Act::ActivateCard:
    case touch::Act::PanelPlay:
        m_topZone = m_panelZone = false;
        activateSelected();
        return true;
    case touch::Act::PanelDots:
        m_topZone = false;
        m_panelZone = true;
        m_panelIndex = 1;
        openCardOptions();
        return true;
    case touch::Act::PanelButton:
        m_topZone = false;
        m_panelZone = true;
        m_panelIndex = r.index;
        activatePanelSlot(r.index);
        return true;
    case touch::Act::TopButton:
        m_topZone = true;
        m_panelZone = false;
        m_topIndex = r.index;
        activateTop();
        return true;
    }
    return false;
}

void CardsHomeActivity::handleInput() {
    auto& in = app().input();
    using B = nxui::Button;
    if (m_plusPending) {
        if (in.isHeld(B::Plus)) {
            if (m_time - m_plusAt >= 0.45f) {
                m_plusPending = false;
                openCardOptions(true);
            }
            return;
        }
        m_plusPending = false;
        openCardOptions(false);
        return;
    }
    m_cardOptReturn.valid = false; // back on the row: no + menu to return to
    // The owner moved: a card still coming back from a launch no longer takes focus.
    if (in.isDown(B::DLeft) || in.isDown(B::DRight) || in.isDown(B::LStickL) || in.isDown(B::LStickR) ||
        in.isDown(B::ZL) || in.isDown(B::ZR)) {
        m_deferredPageFocus = 0;
        m_returnToLibrary = false;
    }
    // Mini player (OmniLaunch-Mod): L / R drop it; while open it has the controller.
    if (m_mini) {
        handleMiniPlayerInput();
        return;
    }
    if ((in.isDown(B::L) && in.isHeld(B::R)) || (in.isDown(B::R) && in.isHeld(B::L))) {
        openMiniPlayer(); // L + R together
        return;
    }
    // Global shortcuts are available from every focus zone.
    if (in.isDown(B::ZL) || in.isDown(B::ZR)) {
        const int d = in.isDown(B::ZR) ? 1 : -1;
        goToPage(pages::step(m_core.config().cards, m_page, d), d);
        return;
    }
    // OmniLaunch-Mod: the HOME row is always "recent"; sorting lives in the
    // Game library (Y there). On the row Y does nothing: the library opens
    // from its own tile at the end of the row.
    if (in.isDown(B::LStick)) { openQuickSettings(); return; }
    if (in.isDown(B::Plus)) {
        // Tap: the game's info and main actions. Hold: every option.
        m_plusPending = true;
        m_plusAt = m_time;
        return;
    }
    if (m_topZone) {
        constexpr int kTopCount = static_cast<int>(TopButton::Count);
        const bool l = in.isDown(B::DLeft) || (in.isDown(B::LStickL) || in.isDown(B::RStickL));
        const bool r = in.isDown(B::DRight) || (in.isDown(B::LStickR) || in.isDown(B::RStickR));
        // Only User, Power and Settings are shown (OmniLaunch-Mod).
        const bool miniPlayer = !m_status.localSong.empty();
        auto hidden = [miniPlayer](int i) {
            const auto b = static_cast<TopButton>(i);
            return b == TopButton::Menu || b == TopButton::Sort || b == TopButton::Bell ||
                   b == TopButton::Power || b == TopButton::Settings || // next to Play now
                   b == TopButton::User ||                               // decorative now
                   (b == TopButton::Music && !miniPlayer);
        };
        if (hidden(m_topIndex)) {
            if (!miniPlayer) { m_topZone = false; return; } // nothing up there to choose
            m_topIndex = static_cast<int>(TopButton::Music);
        }
        // Left / right follow what is on screen, left to right: the song
        // island, your user, power, settings (OmniLaunch-Mod).
        static const TopButton kScreenOrder[] = {TopButton::Music, TopButton::User, TopButton::Power,
                                                 TopButton::Settings};
        constexpr int kOrderN = static_cast<int>(sizeof(kScreenOrder) / sizeof(kScreenOrder[0]));
        int pos = 0;
        for (int k = 0; k < kOrderN; ++k)
            if (static_cast<int>(kScreenOrder[k]) == m_topIndex) pos = k;
        if (l || r) {
            int k = pos + (l ? -1 : 1);
            while (k >= 0 && k < kOrderN && hidden(static_cast<int>(kScreenOrder[k]))) k += l ? -1 : 1;
            if (k >= 0 && k < kOrderN) {
                m_topIndex = static_cast<int>(kScreenOrder[k]);
                m_audio.playSfx(Sfx::Navigate);
            }
        }
        (void)kTopCount;
        if (in.isDown(B::DDown) || (in.isDown(B::LStickD) || in.isDown(B::RStickD)) || in.isDown(B::B)) {
            m_topZone = false;
            m_audio.playSfx(Sfx::Navigate);
        } else if (in.isDown(B::A)) {
            activateTop();
        }
        return;
    }
    if (m_panelZone) {
        // Play, Options, Settings, Power (OmniLaunch-Mod).
        const bool empty = m_catalog.count() == 0;
        if (empty && m_panelIndex < 2)
            m_panelIndex = 2; // no card: only Settings and Power
        const bool l = in.isDown(B::DLeft) || (in.isDown(B::LStickL) || in.isDown(B::RStickL));
        const bool r = in.isDown(B::DRight) || (in.isDown(B::LStickR) || in.isDown(B::RStickR));
        if (l && m_panelIndex > (empty ? 2 : 0)) { --m_panelIndex; m_audio.playSfx(Sfx::Navigate); }
        if (r && m_panelIndex < 3) { ++m_panelIndex; m_audio.playSfx(Sfx::Navigate); }
        if (in.isDown(B::DUp) || (in.isDown(B::LStickU) || in.isDown(B::RStickU)) || in.isDown(B::B)) {
            m_panelZone = false;
            m_audio.playSfx(Sfx::Navigate);
        } else if (in.isDown(B::A)) {
            if (m_panelIndex == 0) {
                activateSelected();
                return;
            }
            if (m_panelIndex >= 2)
                activatePanelSlot(m_panelIndex);
            else
                openCardOptions();
        }
#ifdef SWITCHU_MENU
        else if (!empty && in.isDown(B::X) && isRunningCard(m_catalog.at(m_selected).app.titleId)) {
            confirmCloseSuspended();
        }
#endif
        return;
    }
    if (in.isDown(B::DUp) || (in.isDown(B::LStickU) || in.isDown(B::RStickU))) {
        // Up never leaves the row (OmniLaunch-Mod): the top bar is reached by
        // touch only (the song island), so a stick nudged up while scrolling
        // no longer jumps there. L + R opens the player.
        return;
    }
    if (in.isDown(B::DDown) || (in.isDown(B::LStickD) || in.isDown(B::RStickD))) {
        m_panelZone = true;
        m_panelIndex = m_catalog.count() > 0 ? 0 : 2;
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    const bool left = in.isHeld(B::DLeft) || (in.isHeld(B::LStickL) || in.isHeld(B::RStickL));
    const bool right = in.isHeld(B::DRight) || (in.isHeld(B::LStickR) || in.isHeld(B::RStickR));
    const int dir = left == right ? 0 : (left ? -1 : 1);
    if (const int step = heldStep(dir, kRepeatDelay, kRepeatRate))
        moveSelection(step);

    if (in.isDown(B::A)) {
        activateSelected();
        return; // nothing else on the frame a launch/resume starts
    }
#ifdef SWITCHU_MENU
    // X on the suspended game's card asks to close it (as Classic does).
    if (in.isDown(B::X) && m_selected >= 0 && m_selected < m_catalog.count() &&
        isRunningCard(m_catalog.at(m_selected).app.titleId))
        confirmCloseSuspended();
#endif
}

void CardsHomeActivity::activateSelected() {
    if (m_selected < 0 || m_selected >= m_catalog.count())
        return;
    if (m_catalog.at(m_selected).app.titleId == pages::libraryId()) {
        openLibrary();
        return;
    }
    if (m_catalog.at(m_selected).system) {
        const std::uint64_t id = m_catalog.at(m_selected).app.titleId;
        noteUse(id);
        openSystemTile(id);
        return;
    }
    launchTitle(m_catalog.at(m_selected));
}

// Last use of a tile or homebrew (OmniLaunch-Mod): its page puts the last one
// used first the next time it is built (not under the cursor right now).
void CardsHomeActivity::noteUse(std::uint64_t id) {
    if (id == 0 || id == pages::libraryId())
        return;
    auto& config = m_core.config();
    config.noteOpened(id, config.nextLastOpenedAt());
    saveConfig("last used");
}

// Live TV (OmniLaunch-Mod): the menu has no video player of its own, so the
// tile opens an IPTV homebrew that is on the SD card (TsVitch, which comes
// with a list of free channels, or IPTV Player). Without one it says how to
// get it.
void CardsHomeActivity::openLiveTv() {
    static const char* kPlayers[] = {
        "sdmc:/switch/PrismaTV/PrismaTV.nro", // Prisma TV first (OmniLaunch-Mod)
        "sdmc:/switch/PrismaTV.nro",
        "sdmc:/switch/tsvitch.nro",
        "sdmc:/switch/tsvitch/tsvitch.nro",
        "sdmc:/switch/IptvPlayerSwitch.nro",
        "sdmc:/switch/IptvPlayerSwitch/IptvPlayerSwitch.nro",
    };
    std::string found;
    for (const char* p : kPlayers) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(p, ec)) { found = p; break; }
    }
    auto& t = nxui::I18n::instance();
    if (found.empty()) {
        if (!m_userSelect)
            return;
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(t.tr("cards.tv_missing_title", "Live TV needs an IPTV player"),
                           t.tr("cards.tv_missing_body",
                                "Put tsvitch.nro (TsVitch, it comes with free channels) in the switch folder of the SD card, "
                                "or send it with Receive files. Then open Live TV again."),
                           {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
#ifdef SWITCHU_MENU
    // The TV player left open behind HOME: straight back into it.
    if (m_core.launcher().suspendedTitleId() != 0) {
        std::string running = m_core.launcher().runningHomebrew();
        auto low = [](std::string v) {
            for (auto& ch : v) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return v;
        };
        if (!running.empty() && low(running) == low(found)) {
            resumeSuspended();
            return;
        }
        showSuspendedCloseDialog([this]() { openLiveTv(); },
                                 nxui::I18n::instance().tr("cards.tile_tv", "Live TV"));
        return;
    }
    startLaunchHomebrew(found);
#endif
}

void CardsHomeActivity::startLaunchHomebrew(const std::string& path) {
    if (m_launching || m_leaving)
        return;
    m_leaveHomebrewPath = path;
    m_leaving = true;
    m_leaveIsResume = false;
    m_leaveT = 0.f;
    m_leaveIndex = m_selected;
    m_leaveTitleId = (m_selected >= 0 && m_selected < m_catalog.count())
                         ? m_catalog.at(m_selected).app.titleId
                         : 0;
    m_leaveUid = {};
    m_leaveDur = m_core.config().cardsLaunchStyle == 1 ? 0.90f : 1.4f; // PS5 style: the art stays up longer
    m_audio.playSfx(Sfx::LaunchGame);
    armEarlyLeaveCapture();
}

// A ROM (OmniLaunch-Mod): its system's RetroArch core opens straight into it.
void CardsHomeActivity::launchRom(const CardEntry& card) {
    const retro::System* sys = retro::byPage(card.romPage);
    if (!sys)
        return;
    const std::string core = retro::coreFor(*sys, card.romPath);
    auto& t = nxui::I18n::instance();
    if (core.empty()) {
        if (!m_userSelect)
            return;
        std::string want = std::string(sys->cores.empty() ? "" : sys->cores.front()) + "_libretro_libnx.nro";
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(t.tr("cards.retro_no_core_title", "Missing emulator"),
                           t.tr("cards.retro_no_core_body",
                                "This system opens with RetroArch. Copy RetroArch for Switch to the SD card "
                                "(its cores go in /retroarch/cores/). Needed here:") + "\n" + want,
                           {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
#ifdef SWITCHU_MENU
    if (isRunningCard(card.app.titleId)) { // this game, left open: back into it
        resumeSuspended();
        return;
    }
    if (m_core.launcher().suspendedTitleId() != 0) {
        showSuspendedCloseDialog(
            [this, id = card.app.titleId]() {
                const int i = m_catalog.indexOf(id);
                if (i < 0) return;
                m_selected = i;
                launchTitle(m_catalog.at(i));
            },
            card.app.title);
        return;
    }
    if (m_launching || m_leaving)
        return;
    // RetroArch saves the game when HOME closes it, and loads it back the next
    // time (the loader appends this to its settings). OmniLaunch-Mod.
    if (FILE* f = std::fopen("sdmc:/config/OmniLaunch/retroarch_resume.cfg", "w")) {
        std::fputs("savestate_auto_save = \"true\"\nsavestate_auto_load = \"true\"\n", f);
        std::fclose(f);
    }
    m_leaveRomPath = card.romPath;
    startLaunchHomebrew(core);
    if (!m_leaving) {
        m_leaveRomPath.clear();
        return;
    }
    // Which ROM the core has open: its card glows and resumes it after HOME.
    if (FILE* f = std::fopen(kRunningRomFile, "w")) {
        std::fputs(card.romPath.c_str(), f);
        std::fclose(f);
    }
#endif
}

void CardsHomeActivity::launchTitle(const CardEntry& card) {
    if (card.isRom) {
        launchRom(card);
        return;
    }
    if (cartInstallActive() && m_cartInstall.id == card.app.titleId) {
        // Not while it is being copied from the game card (OmniLaunch-Mod):
        // both would read the card at once, and the game's record changes
        // at the end of the copy.
        showToast(nxui::I18n::instance().tr("cards.install_wait",
                                            "It is being installed: you can play it when it finishes"));
        return;
    }
    if (card.needsDownload) {
        // Media app not on the SD card (TikTok, BrowseNX, as CardsNX).
        startAppFetch(card);
        return;
    }
    if (card.isHomebrew) {
#ifdef SWITCHU_MENU
        if (isRunningCard(card.app.titleId)) {
            // This homebrew is the one left open in its host game: go back to it.
            resumeSuspended();
            return;
        }
        if (m_core.launcher().suspendedTitleId() != 0) {
            showSuspendedCloseDialog(
            [this, id = card.app.titleId]() {
                const int i = m_catalog.indexOf(id);
                if (i < 0) return;
                m_selected = i;
                launchTitle(m_catalog.at(i));
            },
            card.app.title);
            return;
        }
        startLaunchHomebrew(card.homebrewPath);
#endif
        return;
    }
    const AppEntry& entry = card.app;
#ifdef SWITCHU_MENU
    if (isRunningCard(entry.titleId)) {
        resumeSuspended();
        return;
    }
    if (!entry.isLaunchable()) {
        m_audio.playSfx(Sfx::ModalShow);
        DebugLog::log("[cards] title %016llX not launchable (flags=%08X)",
                      static_cast<unsigned long long>(entry.titleId), entry.viewFlags);
        return;
    }
    if (m_core.launcher().suspendedTitleId() != 0) {
        // Another game is suspended; the stock HOME asks to close it first.
        DebugLog::log("[cards] launch: another title is suspended, asking to close it");
        showSuspendedCloseDialog(
            [this, id = entry.titleId]() {
                const int i = m_catalog.indexOf(id);
                if (i < 0) return;
                m_selected = i;
                launchTitle(m_catalog.at(i));
            },
            entry.title);
        return;
    }

    const std::uint64_t titleId = entry.titleId;
    if (entry.startupUserKnown && entry.startupUserAccount == 0) {
        startLaunch(titleId, AccountUid{});
        return;
    }
    // HomeNX D4: "Perguntar quem vai jogar" (cardsAskUser).
    if (m_core.config().cardsAskUser && m_userSelect) {
        s32 userCount = 0;
        AccountUid uids[8] = {};
        if (R_SUCCEEDED(accountListAllUsers(uids, 8, &userCount)) && userCount > 1) {
            if (m_userSelect->loadUsers(app().gpu(), app().renderer()))
                m_audio.playSfx(Sfx::ModalShow);
            m_userSelect->showUserSelect([this, titleId](AccountUid uid) { startLaunch(titleId, uid); });
            focusManager().setFocus(m_userSelect.get());
            return;
        }
    }
    if (m_core.config().defaultProfileEnabled) {
        AccountUid defaultUid{};
        if (parseAccountUid(m_core.config().defaultProfileUid, defaultUid)) {
            startLaunch(titleId, defaultUid);
            return;
        }
    }
    // Ask who's playing is off: start as the HOME user (the avatar in the
    // top bar: last opened account, else the first), as HomeNX does.
    if (!m_core.config().cardsAskUser) {
        AccountUid homeUid{};
        if (R_FAILED(accountGetLastOpenedUser(&homeUid)) || !accountUidIsValid(&homeUid)) {
            AccountUid uids[8]{};
            s32 count = 0;
            if (R_SUCCEEDED(accountListAllUsers(uids, 8, &count)) && count > 0)
                homeUid = uids[0];
        }
        if (accountUidIsValid(&homeUid)) {
            startLaunch(titleId, homeUid);
            return;
        }
    }
    AccountUid silentUid{};
    const bool networkRequired = entry.startupUserAccount == 2;
    if (R_SUCCEEDED(accountTrySelectUserWithoutInteraction(&silentUid, networkRequired)) &&
        accountUidIsValid(&silentUid)) {
        startLaunch(titleId, silentUid);
        return;
    }
    if (entry.startupUserKnown && !entry.userRequired) {
        startLaunch(titleId, AccountUid{});
        return;
    }
    if (m_userSelect) {
        if (m_userSelect->loadUsers(app().gpu(), app().renderer()))
            m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->showUserSelect([this, titleId](AccountUid uid) { startLaunch(titleId, uid); });
        focusManager().setFocus(m_userSelect.get());
    }
#else
    (void)entry;
#endif
}

void CardsHomeActivity::startLaunch(std::uint64_t titleId, AccountUid uid) {
#ifdef SWITCHU_MENU
    if (m_launching || m_leaving)
        return;
    m_leaving = true;
    m_leaveIsResume = false;
    m_leaveT = 0.f;
    m_leaveIndex = m_selected;
    m_leaveTitleId = titleId;
    m_leaveUid = uid;
    const int style = m_core.config().cardsLaunchStyle;
    m_leaveDur = (style == 1) ? 0.60f : 1.4f; // 0: PS5-style launch, art held longer
    m_audio.playSfx(Sfx::LaunchGame);
    armEarlyLeaveCapture();
#else
    (void)titleId;
    (void)uid;
#endif
}

#ifdef SWITCHU_MENU
std::uint64_t CardsHomeActivity::runningCardId() const {
    const std::uint64_t suspended = m_core.launcher().suspendedTitleId();
    if (suspended == 0)
        return 0;
    const std::string nro = m_core.launcher().runningHomebrew();
    if (nro.empty())
        return suspended;
    // BrowseNX is the Media-page card keyed by its download path, wherever
    // the running copy lives, so its glow and X-to-close work.
    if (nro == home::kLegacyBrowserNro)
        return pages::homebrewId(home::kBrowserNro);
    // A RetroArch core: the card is the ROM it was opened with (OmniLaunch-Mod).
    if (nro.find("/retroarch/cores/") != std::string::npos) {
        // Read once per menu (it changes only with a launch, which ends it).
        if (!m_runningRomRead) {
            m_runningRomRead = true;
            if (FILE* f = std::fopen(kRunningRomFile, "r")) {
                char buf[1024] = {};
                const std::size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
                std::fclose(f);
                if (n > 0)
                    m_runningRomId = retro::romId(std::string(buf, n));
            }
        }
        if (m_runningRomId)
            return m_runningRomId;
    }
    // The TV player is the Live TV tile on the Media page (OmniLaunch-Mod).
    {
        std::string low = nro;
        for (auto& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (low.find("prismatv") != std::string::npos || low.find("tsvitch") != std::string::npos ||
            low.find("iptvplayer") != std::string::npos)
            return pages::systemId(pages::SystemTile::LiveTv);
    }
    return pages::homebrewId(nro);
}

void CardsHomeActivity::showSuspendedCloseDialog(std::function<void()> then, const std::string& nextName) {
    const auto suspended = m_core.launcher().suspendedTitleId();
    if (!suspended || !m_userSelect)
        return;
    auto& i18n = nxui::I18n::instance();
    char id[17];
    std::snprintf(id, sizeof(id), "%016llX", static_cast<unsigned long long>(suspended));
    std::string hostName = id;
    for (const auto& entry : m_catalog.all()) {
        if (entry.titleId == suspended && !entry.title.empty()) {
            hostName = entry.title;
            break;
                             }
    }
    std::string initial = m_core.launcher().runningHomebrew();
    if (initial.empty()) {
        std::ifstream f("sdmc:/config/OmniLaunch/hbl_running.txt");
        if (f.is_open()) {
            std::getline(f, initial);
            while (!initial.empty() && (initial.back() == '\r' || initial.back() == '\n'))
                initial.pop_back();
        }
    }

    std::string hbName;
    if (!initial.empty()) {
        hbName = switchu::titles::readNroNacpTitle(initial);
        if (hbName.empty()) {
            std::string stem = std::filesystem::path(initial).stem().string();
            if (stem.size() > 3 && (stem.ends_with("-nx") || stem.ends_with("_nx")))
                stem.resize(stem.size() - 3);
            if (!stem.empty()) {
                stem[0] = static_cast<char>(std::toupper(stem[0]));
                for (size_t i = 1; i < stem.size(); ++i) {
                    if (stem[i - 1] == '-' || stem[i - 1] == '_')
                        stem[i] = static_cast<char>(std::toupper(stem[i]));
                }
                std::replace(stem.begin(), stem.end(), '-', ' ');
                std::replace(stem.begin(), stem.end(), '_', ' ');
            }
            hbName = stem;
        }
    }

    const bool isHb = !hbName.empty() || (suspended >> 56) == 0x05;
    std::string titleText = isHb ? i18n.tr("cards.suspended_hb_title", "Homebrew suspended")
                                 : i18n.tr("cards.suspended_title", "Software suspended");
    std::string body;
    if (isHb) {
        const std::string displayName = !hbName.empty() ? hbName : hostName;
        body = i18n.tr("suspended.homebrew", "Suspended homebrew: ") + displayName;
        if (!hostName.empty() && hostName != displayName && (suspended >> 56) != 0x05) {
            body += "\n" + i18n.tr("suspended.host_note", "(Host: ") + hostName + ")";
        }
    } else {
        body = i18n.tr("suspended.active", "Suspended software: ") + hostName;
    }
    if (then) {
        // OmniLaunch-Mod: say what opens after it.
        titleText = isHb ? i18n.tr("cards.running_hb_title", "An app is open")
                         : i18n.tr("cards.running_title", "A game is in progress");
        if (!nextName.empty())
            body += "\n\n" + i18n.tr("cards.close_then_open", "Close it and open") + " " + nextName + "?";
    }
    body += "\n" + i18n.tr("suspended.unsaved", "Unsaved progress will be lost if closed. Press HOME to resume instead.");

    m_audio.playSfx(Sfx::ModalShow);
    const std::string closeLabel = then ? i18n.tr("button.close_open", "Close and open") : i18n.tr("button.close", "Close");
    m_userSelect->show(titleText, body,
                       {{i18n.tr("button.cancel", "Cancel"), [this]() { m_afterClose = nullptr; }, true},
                        {closeLabel, [this, suspended, then]() {
                             if (m_core.launcher().suspendedTitleId() == suspended) {
                                 m_afterClose = then;
                                 m_afterCloseReady = false;
                                 m_afterCloseAt = m_time;
                                 m_core.launcher().terminateApplication();
                             }
                         }, true}}, 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::confirmCloseSuspended() {
    if (!m_userSelect)
        return;
    auto& i18n = nxui::I18n::instance();
    const std::string title = m_catalog.at(m_selected).app.title;
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(
        i18n.tr("game.close_title", "Close game"),
        i18n.tr("game.close_prefix", "Close") + std::string(" ") + title +
            i18n.tr("game.close_suffix", "?\nUnsaved progress will be lost."),
        {
            {i18n.tr("button.cancel", "Cancel"), []() {}, true},
            {i18n.tr("button.close", "Close"), [this]() {
                // The suspended state stays until the daemon sends
                // ApplicationExited.
                m_core.launcher().terminateApplication();
            }, true},
        },
        1, {});
    focusManager().setFocus(m_userSelect.get());
}
#endif

void CardsHomeActivity::resumeSuspended() {
#ifdef SWITCHU_MENU
    if (m_launching || m_leaving)
        return;
    const std::uint64_t suspendedId = m_core.launcher().suspendedTitleId();
    if (suspendedId == 0)
        return;
    m_leaving = true;
    m_leaveIsResume = true;
    m_leaveT = 0.f;
    m_leaveIndex = m_selected;
    m_leaveTitleId = suspendedId;
    m_leaveUid = {};
    m_leaveDur = 0.45f;
    if (m_resumeFromLock) {
        // From the wake lock: the unlock sound already played, and the lock
        // must not become the frame shown on the next HOME.
        m_leaveCapturedEarly = true;
    } else {
        m_audio.playSfx(Sfx::LaunchGame);
        armEarlyLeaveCapture();
    }
#endif
}

void CardsHomeActivity::pollDaemonNotifications() {
#ifdef SWITCHU_MENU
    AppletStorage st;
    while (R_SUCCEEDED(appletPopInteractiveInData(&st))) {
        switchu::smi::DaemonNotification notif{};
        s64 size = 0;
        appletStorageGetSize(&st, &size);
        if (size >= static_cast<s64>(sizeof(notif)))
            appletStorageRead(&st, 0, &notif, sizeof(notif));
        appletStorageClose(&st);
        if (notif.magic != switchu::smi::kNotifyMagic)
            continue;
        DebugLog::log("[cards] notify msg=%u", static_cast<unsigned>(notif.msg));
        auto& launcher = m_core.launcher();
        switch (notif.msg) {
        case switchu::smi::MenuMessage::HomeRequest:
            m_sysMsg.pushAction(SysAction::HomeDismiss);
            break;
        case switchu::smi::MenuMessage::ApplicationExited:
            launcher.setAppRunning(false);
            launcher.setAppHasForeground(false);
            launcher.setSuspendedTitleId(0);
            m_launching = false;
            if (m_afterClose)
                m_afterCloseReady = true; // open what was chosen (OmniLaunch-Mod)
            m_playtimeQueued = true;
            break;
        case switchu::smi::MenuMessage::ApplicationSuspended:
            launcher.setAppRunning(true);
            launcher.setAppHasForeground(false);
            launcher.setSuspendedTitleId(notif.app_id);
            break;
        case switchu::smi::MenuMessage::BatteryStatusChanged: {
            const bool wasCharging = m_status.charging;
            m_status.batteryPercent =
                static_cast<int>(switchu::smi::batteryPayloadPercentage(notif.payload));
            m_status.charging = switchu::smi::batteryPayloadCharging(notif.payload);
            handleUsbHost(static_cast<int>(switchu::smi::batteryPayloadChargerType(notif.payload)));
            // Charger just plugged in (not the first report after start).
            if (m_batteryKnown && !wasCharging && m_status.charging) {
                m_chargeAnimAt = m_time;
                m_audio.playSfx(Sfx::ThemeToggle); // toggle_on
                // The notice comes down from the top, as the other notices.
                showToast(nxui::I18n::instance().tr("cards.charging", "Charging") + "  " +
                          std::to_string(m_status.batteryPercent) + "%", "bolt");
                if (m_lock.isLocked()) {
                    // A dark lock screen lights up to show it, as on a phone.
                    m_lock.showAfterSystemWake();
                    m_lockLowPowerPrimed = false;
                    app().setRenderEnabled(true);
                }
            }
            m_batteryKnown = true;
            break;
        }
        case switchu::smi::MenuMessage::AppRecordsChanged:
        case switchu::smi::MenuMessage::GameCardMountFailure:
            m_refreshQueued = true;
            m_refreshDelayFrames = 3;
            break;
        case switchu::smi::MenuMessage::SleepSequence:
            m_homeLed.off(); // no light left breathing on a sleeping console
            m_touch.cancel();
            m_touchPageIds.clear();
            // Lock on the way under (OmniLaunch-Mod: always, PS5 style); WakeUp
            // locks too in case Horizon suspended the applet first.
            ensureClockFont();
            m_lock.lockNow();
            // Black before it sleeps: what is on screen now is what the panel
            // shows first on waking.
            m_lock.goDark();
            m_sleepAsked = true;
            m_lockLowPowerPrimed = false;
            app().setRenderEnabled(true);
            break;
        case switchu::smi::MenuMessage::WakeUp:
            m_touch.cancel();
            m_touchPageIds.clear();
            ensureClockFont();
            m_wakeTick = armGetSystemTick();
            m_lock.lockNow();
            // Already black from going to sleep; if that notice came too late,
            // no slow fade over the HOME either.
            if (!m_lock.fullyShown())
                m_lock.showInstant();
            m_lock.showAfterSystemWake();
            m_lock.resetSleepCountdown();
            m_lockLowPowerPrimed = false;
            app().setRenderEnabled(true);
            break;
        case switchu::smi::MenuMessage::AppViewFlagsUpdate:
            m_catalog.updateViewFlags(notif.app_id, notif.payload);
            trackGameCards(false);
            break;
        default:
            break;
        }
    }
    m_sysMsg.pump();
#endif
}

#ifdef SWITCHU_MENU
void CardsHomeActivity::handleSystemAction(SysAction action) {
    switch (action) {
    case SysAction::HomeDismiss:
        // E4: nothing leaves HOME while a delete runs (as Classic's progress
        // dialog); the result has to land in this frontend's preferences.
        if (deleteRunning())
            break;
        // D2: HOME during a frontend switch cancels it.
        if (m_switchQueued || m_switchFade >= 0.f) {
            m_switchQueued = false;
            m_switchFade = -1.f;
            DebugLog::log("[cards] frontend switch cancelled by HOME");
            break;
        }
        // HOME is a system-authenticated unlock, as in Classic.
        if (m_lock.isLocked()) {
            // A password lock only opens its recovery window on HOME (E9).
            // Three HOME presses unlock into the HOME menu (not the game).
            m_homeUnlocking = true;
            m_lock.homePressed();
            m_homeUnlocking = false;
            m_lockLowPowerPrimed = false;
            app().setRenderEnabled(true);
            break;
        }
        if (m_userSelect && m_userSelect->isActive()) {
            m_userSelect->hide();
            m_overlayLatch = true;
            break;
        }
        if (m_text && m_text->isActive()) {
            m_text->hide(false);
            m_overlayLatch = true;
            break;
        }
        if (m_profiles && m_profiles->isActive()) {
            m_profiles->hide();
            m_overlayLatch = true;
            break;
        }
        if (m_picker && m_picker->isActive()) {
            m_picker->hide();
            m_overlayLatch = true;
            break;
        }
        if (m_padTest && m_padTest->isActive()) {
            m_padTest->hide();
            m_overlayLatch = true;
            break;
        }
        if (m_quick && m_quick->isActive()) {
            closeQuickSettings();
            m_overlayLatch = true;
            break;
        }
        if (m_tutorialCard > 0) {
            m_tutorialCard = 0;
            m_core.config().cards.tutorialDone = true;
            saveConfig("cards tutorial dismissed");
            m_waitRelease = true;
            break;
        }
        if (m_sheet.isOpen()) {
            m_sheet.close();
            m_waitRelease = true;
            break;
        }
        if (m_musicSheet.isOpen()) {
            m_musicSheet.close();
            m_waitRelease = true;
            break;
        }
        if (m_newsSheet.isOpen()) {
            m_newsSheet.close();
            m_waitRelease = true;
            break;
        }
        if (m_moving) {
            finishMove(false);
            m_waitRelease = true;
            break;
        }
        // OmniLaunch-Mod: HOME inside the menu goes back to the last game,
        // the first card of the Games row (closing the library, Receive
        // files, the power menu or a card's menu). Pressed again there with a
        // game open, it goes back into that game.
        if (m_cardOptOpen) { closeCardOptions(); m_waitRelease = true; }
        if (m_powerOpen) { closePowerMenu(); m_waitRelease = true; }
        if (m_dotsOpen) { m_dotsOpen = false; m_waitRelease = true; }
        if (m_receiveOpen) closeReceive();
        if (!atLastGame()) {
            goToLastGame();
            break;
        }
        if (m_core.launcher().suspendedTitleId() != 0) {
            resumeSuspended();
        } else {
            m_homeEmphasisAt = m_time; // already on it: show it
            m_audio.playSfx(Sfx::Navigate);
        }
        break;
    default:
        break;
    }
}
#endif

// Back from the library (OmniLaunch-Mod): the row's cards spring back in,
// from the focused one outwards. False = not shown yet.
bool CardsHomeActivity::libraryReturnRect(int index, nxui::Rect& r) const {
    const float since = m_time - m_libraryClosedAt;
    if (since >= 0.8f || true) // OmniLaunch-Mod: no cascade (the owner preferred it plain)
        return true;
    const float d = 0.045f * std::min(6.f, std::abs(static_cast<float>(index - m_selected)));
    const float t = std::clamp((since - d) / 0.34f, 0.f, 1.f);
    if (t <= 0.f)
        return false;
    const float k = 0.7f + 0.3f * nxui::Easing::outBack(t);
    const float cx = r.x + r.width * 0.5f, cy = r.y + r.height * 0.5f;
    r = {cx - r.width * k * 0.5f, cy - r.height * k * 0.5f + 26.f * (1.f - nxui::Easing::outCubic(t)), r.width * k,
         r.height * k};
    return true;
}

// Icons that are still loading (OmniLaunch-Mod). Just after a page opens
// (a tab, the library) a card whose icon is not there yet is not drawn at
// all, and its icon fades in when it arrives: no grey tiles with names
// flashing while the page fills. Later, a card still without one shows the
// glass tile with its name, and its icon fades in over it. An icon that
// replaces another shows at once.
bool CardsHomeActivity::pageJustOpened() const {
    const float since = m_time - std::max(m_pageChangedAt, m_libraryOpen ? m_libraryIn : -100.f);
    return since < 0.7f || m_time < 1.5f;
}

float CardsHomeActivity::iconFade(std::uint64_t id, bool hasIcon, bool* underlay) {
    if (m_iconShownAt.size() > 1500)
        m_iconShownAt.clear();
    auto it = m_iconShownAt.find(id);
    if (!hasIcon) {
        const bool hidden = pageJustOpened();
        if (it == m_iconShownAt.end())
            m_iconShownAt.emplace(id, IconSeen{-1.f, !hidden});
        else if (it->second.at < 0.f)
            it->second.under = it->second.under || !hidden;
        else if (m_time - it->second.at > 0.3f)
            it->second = IconSeen{-1.f, !hidden};
        return 0.f;
    }
    if (it == m_iconShownAt.end()) {
        m_iconShownAt.emplace(id, IconSeen{-10.f, false}); // first seen with its icon: no fade
        return 1.f;
    }
    if (it->second.at == -1.f)
        it->second.at = m_time; // it was empty: fade in from now
    if (underlay) *underlay = it->second.under;
    const float t = std::clamp((m_time - it->second.at) / 0.25f, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

void CardsHomeActivity::drawCard(nxui::Renderer& ren, int index, const nxui::Rect& card, float chosen) {
    // PS5-style square tile: the installed icon fills the tile edge to edge.
    // System tiles, downloads and titles without an icon get a glass tile.
    const auto& entry = m_catalog.at(index);
    [[maybe_unused]] const std::uint64_t id = entry.app.titleId;
    const bool wantsIcon = !entry.system && !entry.needsDownload && id != pages::libraryId();
    const bool iconHere = entry.icon && entry.icon->valid();
    if (wantsIcon && !iconHere && pageJustOpened()) {
        (void)iconFade(id, false); // still loading: not drawn yet (no grey flash)
        return;
    }
    bool underlay = true;
    const float arrive = (wantsIcon && iconHere) ? iconFade(id, true, &underlay) : 1.f;
    // An icon arriving on a card that was not drawn: the whole card fades in.
    const float cardA = underlay ? 1.f : arrive;
    const float shadow = (0.22f + 0.18f * chosen) * cardA;
    ren.drawRoundedRect({card.x - 2.f, card.y + 4.f + 4.f * chosen, card.width + 4.f, card.height + 4.f},
                        {0.f, 0.f, 0.f, shadow}, layout::kCardRadius + 2.f);

    const bool hasIcon = entry.icon && entry.icon->valid();
    if (id == pages::libraryId()) {
        // "Game library" tile (OmniLaunch-Mod): glass with a 3x3 grid glyph.
        ren.drawRoundedRect(card, {0.20f, 0.23f, 0.31f, 0.88f}, layout::kCardRadius);
        ren.drawRoundedRectOutline(card, {1.f, 1.f, 1.f, 0.16f}, layout::kCardRadius, 1.f);
        const float cell = card.width * 0.13f, gap = card.width * 0.05f;
        const float gx = card.x + (card.width - (cell * 3.f + gap * 2.f)) * 0.5f;
        const float gy = card.y + card.height * 0.22f;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                ren.drawRoundedRect({gx + c * (cell + gap), gy + r * (cell + gap), cell, cell},
                                    {1.f, 1.f, 1.f, 0.9f}, cell * 0.25f);
        auto& f = m_chrome.smallFont();
        const std::string name = m_chrome.fit(f, entry.app.title, card.width - 12.f);
        const float w = f.measure(name).x;
        const float scale = std::min(1.f, card.width / 150.f);
        m_chrome.textMid(ren, f, name, card.x + (card.width - w) * 0.5f, card.bottom() - card.height * 0.16f,
                         CardsChrome::kWhite.withAlpha(0.6f + 0.4f * scale));
    } else if (hasIcon && (!entry.system || entry.customIcon) && !entry.needsDownload) {
        // A freshly loaded icon fades in over the glass tile (OmniLaunch-Mod):
        // no pop while scrolling the library.
        const float fade = arrive;
        if (fade < 1.f && underlay)
            ren.drawRoundedRect(card, {0.20f, 0.23f, 0.31f, 0.88f}, layout::kCardRadius);
        ren.drawTextureRounded(entry.icon.get(), card, layout::kCardRadius, CardsChrome::kWhite.withAlpha(fade));
    } else {
        ren.drawRoundedRect(card, {0.20f, 0.23f, 0.31f, 0.88f}, layout::kCardRadius);
        ren.drawRoundedRectOutline(card, {1.f, 1.f, 1.f, 0.12f}, layout::kCardRadius, 1.f);
        if (hasIcon) {
            const float side = card.width * (entry.needsDownload ? 0.46f : 0.58f);
            const float top = entry.needsDownload ? card.y + card.height * 0.14f : card.y + (card.height - side) * 0.5f;
            const nxui::Rect art{card.x + (card.width - side) * 0.5f, top, side, side};
            ren.drawTextureRounded(entry.icon.get(), art, 12.f, CardsChrome::kWhite);
        }
        if (!hasIcon && !entry.system && !entry.needsDownload)
            (void)iconFade(id, false); // waiting for its icon
        if (!hasIcon || entry.needsDownload) {
            auto& f = m_chrome.smallFont();
            const std::string name = m_chrome.fit(f, entry.app.title, card.width - 16.f);
            const float w = f.measure(name).x;
            m_chrome.textMid(ren, f, name, card.x + (card.width - w) * 0.5f,
                             hasIcon ? card.bottom() - 18.f : card.y + card.height * 0.5f, CardsChrome::kWhite);
        }
    }
    // Neighbours dimmed.
    if (chosen < 1.f)
        ren.drawRoundedRect(card, {0.f, 0.f, 0.f, 0.30f * (1.f - chosen) * cardA}, layout::kCardRadius);
#ifdef SWITCHU_MENU
    if (isRunningCard(id) ||
        (m_leavePreviewSuspendedTitleId != 0 && m_leavePreviewSuspendedTitleId == id)) {
        // Running (OmniLaunch-Mod): a soft glow around the tile that breathes
        // slowly, green or white (Settings). No dot, no bar.
        const nxui::Color glow = m_core.config().cards.runGlowWhite ? nxui::Color(1.f, 1.f, 1.f, 1.f)
                                                                    : CardsChrome::kGreen;
        const float breathe = 0.6f + 0.4f * std::sin(m_time * 2.2f);
        for (int i = 0; i < 6; ++i) {
            const float grow = 4.f + i * 3.5f;
            const float alpha = (0.30f - i * 0.045f) * breathe;
            ren.drawRoundedRectOutline(card.expanded(grow), glow.withAlpha(alpha), layout::kCardRadius + grow, 3.5f);
        }
    }
#endif
    if (entry.app.isGameCard()) {
        // Game card badge (OmniLaunch-Mod): a small cartridge at the lower
        // right, bright while it is in the slot, faint when it is not.
        const bool in = entry.app.isGameCardInserted();
        const float k = std::clamp(card.width / 150.f, 0.6f, 1.25f);
        const float bw = 15.f * k, bh = 18.f * k;
        const nxui::Vec2 c{card.right() - 17.f * k, card.bottom() - 17.f * k};
        ren.drawCircle(c, 15.f * k, {0.f, 0.f, 0.f, in ? 0.55f : 0.40f}, 28);
        const nxui::Color ink = CardsChrome::kWhite.withAlpha(in ? 1.f : 0.5f);
        const float x = c.x - bw * 0.5f, y = c.y - bh * 0.5f;
        ren.drawRoundedRect({x, y, bw, bh}, ink, 2.f * k);
        // The cut corner and the label of a Switch game card.
        const float cut = 4.5f * k;
        ren.drawTriangle({x + bw - cut, y - 0.5f}, {x + bw + 0.5f, y - 0.5f}, {x + bw + 0.5f, y + cut},
                         {0.f, 0.f, 0.f, 1.f});
        ren.drawRoundedRect({x + 2.5f * k, y + bh * 0.42f, bw - 5.f * k, bh * 0.40f}, {0.f, 0.f, 0.f, 0.55f}, 1.5f * k);
    }
    if (entry.app.isUsbGame() && !entry.app.isGameCard()) {
        // On the external drive (Nexus USB): its mark at the lower right.
        const float k = std::clamp(card.width / 150.f, 0.6f, 1.25f);
        const nxui::Vec2 c{card.right() - 17.f * k, card.bottom() - 17.f * k};
        ren.drawCircle(c, 15.f * k, {0.f, 0.f, 0.f, 0.55f}, 28);
        m_chrome.icon(ren, "usb", c.x, c.y, 21.f * k, CardsChrome::kWhite);
    }
    if (entry.isHomebrew && homebrewHasUpdate(entry.homebrewPath, entry.version)) {
        // Update badge (G5): an accent dot with an arrow at the top right.
        const nxui::Vec2 c{card.right() - 18.f, card.y + 18.f};
        ren.drawCircle(c, 12.f, {0.f, 0.f, 0.f, 0.45f}, 24);
        ren.drawCircle(c, 9.f, CardsChrome::accent(1.f), 24);
        ren.drawRect({c.x - 1.5f, c.y - 4.f, 3.f, 8.f}, CardsChrome::kWhite);
        ren.drawRect({c.x - 4.f, c.y - 4.f, 8.f, 2.f}, CardsChrome::kWhite);
    }
    if (cartInstallActive() && m_cartInstall.id == id) {
        // Installing from the game card: a real progress bar in the install
        // colour, with what is happening under it.
        const float bh = 6.f;
        const nxui::Rect bar{card.x + 8.f, card.bottom() + 10.f + 6.f * chosen, card.width - 16.f, bh};
        ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.22f}, bh * 0.5f);
        const float p = std::clamp(cartInstallFraction(), 0.f, 1.f);
        if (m_cartInstall.pending || m_cartInstall.total <= 0) {
            const float seg = bar.width * 0.3f;
            const float t = std::fmod(m_time * 0.8f, 1.f);
            const float x0 = bar.x + (bar.width + seg) * t - seg;
            const float l = std::max(bar.x, x0), r = std::min(bar.right(), x0 + seg);
            if (r > l) ren.drawRoundedRect({l, bar.y, r - l, bh}, CardsChrome::kInstallInk, bh * 0.5f);
        } else if (p > 0.f) {
            ren.drawRoundedRect({bar.x, bar.y, std::max(bh, bar.width * p), bh}, CardsChrome::kInstallInk, bh * 0.5f);
        }
        // One text at a time (OmniLaunch-Mod): with the game open, its
        // "Now playing" capsule above the logo says how the install goes.
#ifdef SWITCHU_MENU
        const bool runningHere = isRunningCard(id);
#else
        const bool runningHere = false;
#endif
        auto& sf = m_chrome.smallFont();
        const std::string text = runningHere ? std::string() : installStatusText();
        if (!text.empty()) {
            const std::string fitText = m_chrome.fit(sf, text, card.width + 40.f);
            const float tw = sf.measure(fitText).x;
            m_chrome.textMid(ren, sf, fitText, card.x + (card.width - tw) * 0.5f, bar.bottom() + 16.f,
                             CardsChrome::kWhite.withAlpha(0.9f));
        }
    } else if (singleArtRunningFor(id)) {
        // Downloading this card's pictures: a thin bar under the tile with a
        // sliding light (the download has no known size).
        const float bh = 5.f;
        const nxui::Rect bar{card.x + 10.f, card.bottom() + 10.f + 6.f * chosen, card.width - 20.f, bh};
        ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.22f}, bh * 0.5f);
        const float seg = bar.width * 0.35f;
        const float t = std::fmod((m_time - m_singleArtStart) * 0.9f, 1.f);
        const float x0 = bar.x + (bar.width + seg) * t - seg;
        const float l = std::max(bar.x, x0), r = std::min(bar.right(), x0 + seg);
        if (r > l)
            ren.drawRoundedRect({l, bar.y, r - l, bh}, CardsChrome::accent(1.f), bh * 0.5f);
    }
    if (chosen > 0.5f && !m_topZone && !m_panelZone) {
        // PS5 focus: a white ring just outside the tile.
        const float pulse = 0.75f + 0.25f * std::sin(m_time * 4.f);
        const float a = std::clamp((chosen - 0.5f) * 2.f, 0.f, 1.f);
        ren.drawRoundedRectOutline(card.expanded(4.f), {1.f, 1.f, 1.f, pulse * a}, layout::kCardRadius + 4.f, 3.f);
        // HOME pressed while already here (OmniLaunch-Mod): a ring that
        // spreads out from the card says "this is it".
        const float since = m_time - m_homeEmphasisAt;
        if (since >= 0.f && since < 0.6f) {
            const float k = since / 0.6f;
            ren.drawRoundedRectOutline(card.expanded(4.f + 18.f * k), {1.f, 1.f, 1.f, (1.f - k) * 0.9f * a},
                                       layout::kCardRadius + 4.f + 18.f * k, 3.f);
        }
    }
}

// The panel's right button (C-SK-5): News by default, a pinned title's icon, or nothing.
void CardsHomeActivity::drawPanelButton(nxui::Renderer& ren, float cy) {
    // Shortcuts next to Play (OmniLaunch-Mod): up to three apps, each with its
    // own icon, wherever its card lives.
    const int n = pinCount();
    for (int i = 0; i < n; ++i) {
        const bool focus = m_panelZone && m_panelIndex == 2 + i;
        const float cx = layout::kPanelBtnCx + layout::kPinPitch * static_cast<float>(i);
        const nxui::Texture* pic = pinIcon(i);
        m_chrome.glassCircle(ren, cx, cy, layout::kBtnD, focus, pic ? nullptr : "play", 24.f, m_time);
        if (pic) {
            const float s = 36.f;
            ren.drawTextureRounded(pic, {cx - s * 0.5f, cy - s * 0.5f, s, s}, 10.f, CardsChrome::kWhite);
        }
    }
}

int CardsHomeActivity::pinCount() const {
    // OmniLaunch-Mod: the shortcuts next to Play gave their place to Settings
    // and Power.
    return 0;
}

void CardsHomeActivity::activatePanelSlot(int index) {
    if (index == 2) {
        openSettingsSheet();
    } else if (index == 3) {
        m_topIndex = static_cast<int>(TopButton::Power);
        openPowerMenu();
    }
}

const nxui::Texture* CardsHomeActivity::pinIcon(int i) {
    const auto& c = m_core.config().cards;
    if (i < 0 || i >= static_cast<int>(c.panelPins.size()))
        return nullptr;
    const std::uint64_t id = c.panelPins[static_cast<std::size_t>(i)];
    // On this page: its card's icon.
    const int idx = m_catalog.indexOf(id);
    if (idx >= 0 && m_catalog.at(idx).icon && m_catalog.at(idx).icon->valid())
        return m_catalog.at(idx).icon.get();
    auto it = m_pinIcons.find(id);
    if (it != m_pinIcons.end())
        return it->second && it->second->valid() ? it->second.get() : nullptr;
    // Elsewhere: decode it once (small: 256 px) on the pool, then keep it.
    auto job = m_pinJobs.find(id);
    if (job == m_pinJobs.end()) {
        const std::string how = i < static_cast<int>(c.panelPinIcons.size())
                                    ? c.panelPinIcons[static_cast<std::size_t>(i)] : std::string();
        std::string file, hb;
        bool plainTitle = false;
        if (how.rfind("file:", 0) == 0)
            file = how.substr(5);
        else if (how.rfind("hb:", 0) == 0)
            hb = how.substr(3);
        else if (pages::isSystemId(id) && !CardsCatalog::customTileIcon(id).empty())
            file = CardsCatalog::customTileIcon(id);
        else if (pages::isSystemId(id)) {
            if (const char* rel = systemTileIcon(id))
                file = iconpack::resolve(rel, std::string(kAssets) + "/icons/" + rel);
        } else if (!pages::isHomebrewId(id)) {
            plainTitle = true;
        }
        if (file.empty() && hb.empty() && !plainTitle) {
            m_pinIcons[id] = nullptr;
            return nullptr;
        }
        PinJob pj;
        pj.icon = std::make_shared<IconStreamer::DecodedIcon>();
        auto out = pj.icon;
        try {
            pj.done = m_core.threadPool().submit([out, id, file, hb]() {
                CardsCatalog::decodeCardIcon(*out, id, file, hb);
            });
        } catch (...) {
            m_pinIcons[id] = nullptr;
            return nullptr;
        }
        m_pinJobs.emplace(id, std::move(pj));
        return nullptr;
    }
    if (job->second.done.valid() && job->second.done.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return nullptr;
    const auto icon = job->second.icon;
    m_pinJobs.erase(job);
    auto tex = std::make_unique<nxui::Texture>();
    if (!icon || icon->w <= 0 || !tex->loadFromPixels(app().gpu(), app().renderer(), icon->rgba.data(), icon->w, icon->h))
        tex.reset();
    auto& slot = m_pinIcons[id];
    slot = std::move(tex);
    return slot ? slot.get() : nullptr;
}

void CardsHomeActivity::togglePin(const CardEntry& card) {
    auto& c = m_core.config().cards;
    const std::uint64_t id = card.app.titleId;
    auto& t = nxui::I18n::instance();
    const auto it = std::find(c.panelPins.begin(), c.panelPins.end(), id);
    c.panelPinIcons.resize(c.panelPins.size());
    if (it != c.panelPins.end()) {
        const auto k = static_cast<std::size_t>(it - c.panelPins.begin());
        c.panelPins.erase(it);
        c.panelPinIcons.erase(c.panelPinIcons.begin() + static_cast<std::ptrdiff_t>(k));
        showToast(t.tr("cards.panel_unpinned", "Removed from the shortcuts"));
    } else {
        if (c.panelPins.size() >= 3) {
            showToast(t.tr("cards.panel_full", "Up to 3 shortcuts: remove one first"));
            return;
        }
        c.panelPins.push_back(id);
        c.panelPinIcons.push_back(!card.iconFile.empty() ? "file:" + card.iconFile
                                  : !card.homebrewPath.empty() ? "hb:" + card.homebrewPath : std::string());
        c.panelButtonEnabled = true;
        showToast(t.tr("cards.panel_pinned_toast", "Placed next to Play"));
    }
    c.panelTitleId = c.panelPins.empty() ? 0 : c.panelPins.front();
    m_pinIcons.erase(id);
    m_pinJobs.erase(id);
    if (m_panelIndex >= 2 + pinCount())
        m_panelIndex = 1;
    saveConfig("cards panel pins");
}

// Icon file of a System page tile (and the other built-in tiles).
const char* CardsHomeActivity::systemTileIcon(std::uint64_t id) {
    using T = pages::SystemTile;
    switch (pages::systemTileOf(id)) {
    case T::Album: return "album.png";
    case T::Controllers: return "controller.png";
    case T::MiiEditor: return "mii_editor.png";
    case T::Internet: return "network.png";
    case T::Users: return "switch_logo_white.png";
    case T::QuickSettings: return "toggle.png";
    case T::Receive: return "cards/download.png";
    case T::Music: return "music_player.png";
    case T::Updates: return "cards/arrows.png";
    case T::LiveTv: return "tv.png";
    default: return nullptr;
    }
}

std::string CardsHomeActivity::pinTitle(int i) const {
    const auto& c = m_core.config().cards;
    if (i < 0 || i >= static_cast<int>(c.panelPins.size()))
        return {};
    const std::uint64_t id = c.panelPins[static_cast<std::size_t>(i)];
    const int idx = m_catalog.indexOf(id);
    if (idx >= 0)
        return m_catalog.at(idx).app.title;
    for (const auto& a : m_catalog.all())
        if (a.titleId == id)
            return a.title;
    auto& t = nxui::I18n::instance();
    using T = pages::SystemTile;
    if (pages::isSystemId(id)) {
        switch (pages::systemTileOf(id)) {
        case T::Music: return t.tr("cards.menu_music", "Music");
        case T::Receive: return t.tr("cards.tile_receive", "Receive files");
        case T::QuickSettings: return t.tr("cards.tile_quick", "Quick settings");
        case T::Album: return t.tr("cards.tile_album", "Album");
        case T::Controllers: return t.tr("cards.tile_controllers", "Controllers");
        case T::Internet: return t.tr("cards.tile_internet", "Internet");
        case T::Users: return t.tr("cards.tile_users", "Users");
        case T::MiiEditor: return t.tr("cards.tile_mii", "Mii Maker");
        case T::Updates: return t.tr("cards.menu_updates", "Updates");
        case T::LiveTv: return t.tr("cards.tile_tv", "Live TV");
        default: break;
        }
    }
    const std::string how = i < static_cast<int>(c.panelPinIcons.size()) ? c.panelPinIcons[static_cast<std::size_t>(i)]
                                                                          : std::string();
    if (how.rfind("hb:", 0) == 0) {
        const std::string p = how.substr(3);
        const auto slash = p.find_last_of('/');
        const auto dot = p.find_last_of('.');
        return p.substr(slash + 1, dot != std::string::npos && dot > slash ? dot - slash - 1 : std::string::npos);
    }
    return t.tr("cards.panel_shortcut", "Shortcut");
}

// + on a shortcut next to Play: remove it or move it within the row.
void CardsHomeActivity::openPinOptions(int i) {
    if (!m_userSelect || i < 0 || i >= pinCount())
        return;
    auto& t = nxui::I18n::instance();
    auto move = [this, i](int d) {
        auto& c = m_core.config().cards;
        c.panelPinIcons.resize(c.panelPins.size());
        const int j = i + d;
        if (j < 0 || j >= static_cast<int>(c.panelPins.size()))
            return;
        std::swap(c.panelPins[static_cast<std::size_t>(i)], c.panelPins[static_cast<std::size_t>(j)]);
        std::swap(c.panelPinIcons[static_cast<std::size_t>(i)], c.panelPinIcons[static_cast<std::size_t>(j)]);
        c.panelTitleId = c.panelPins.front();
        m_panelIndex = 2 + j;
        saveConfig("cards panel pins order");
        m_audio.playSfx(Sfx::Navigate);
    };
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({t.tr("button.cancel", "Cancel"), []() {}, true});
    if (i > 0)
        buttons.push_back({t.tr("cards.pin_left", "Move left"), [move]() { move(-1); }, true});
    if (i + 1 < pinCount())
        buttons.push_back({t.tr("cards.pin_right", "Move right"), [move]() { move(1); }, true});
    buttons.push_back({t.tr("cards.panel_unpin2", "Remove from the shortcuts"), [this, i]() {
        auto& c = m_core.config().cards;
        c.panelPinIcons.resize(c.panelPins.size());
        if (i < static_cast<int>(c.panelPins.size())) {
            m_pinIcons.erase(c.panelPins[static_cast<std::size_t>(i)]);
            m_pinJobs.erase(c.panelPins[static_cast<std::size_t>(i)]);
            c.panelPins.erase(c.panelPins.begin() + i);
            c.panelPinIcons.erase(c.panelPinIcons.begin() + i);
        }
        c.panelTitleId = c.panelPins.empty() ? 0 : c.panelPins.front();
        m_panelIndex = pinCount() > 0 ? std::min(m_panelIndex, 1 + pinCount()) : 1;
        saveConfig("cards panel pins");
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(nxui::I18n::instance().tr("cards.panel_unpinned", "Removed from the shortcuts"));
    }, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(pinTitle(i), t.tr("cards.pin_options_body", "Shortcut next to Play"), std::move(buttons), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::notifyBuzz() {
    if (m_core.config().rumbleNotify && !m_lock.isLocked())
        m_rumble.notify(m_time);
    playNoticeSound(m_time + 2.2f);
}

bool CardsHomeActivity::atLastGame() const {
#ifdef SWITCHU_MENU
    // Something open (a game, an app, the TV, a ROM): "there" is its card,
    // on whichever page it lives (OmniLaunch-Mod).
    if (const std::uint64_t rid = runningCardId(); rid != 0)
        return !m_topZone && !m_panelZone && m_selected >= 0 && m_selected < m_catalog.count() &&
               m_catalog.at(m_selected).app.titleId == rid;
#endif
    // Nothing open: "there" is the first card of the page you are on (the
    // last one used there).
    return !m_libraryOpen && m_selected == 0 && !m_topZone && !m_panelZone;
}

void CardsHomeActivity::goToLastGame() {
#ifdef SWITCHU_MENU
    if (const std::uint64_t rid = runningCardId(); rid != 0) {
        // HOME goes to the card of what is open, on its own page; pressed
        // again there, it goes back into that game.
        const auto& cards = m_core.config().cards;
        int idx = m_catalog.indexOf(rid);
        if (idx < 0) {
            std::vector<int> where;
            if (const int mp = cards.movedPage(rid); mp >= 0) where.push_back(mp);
            if (rid == pages::systemId(pages::SystemTile::LiveTv) || cards.isMedia(rid))
                where.push_back(AppConfig::CardsPrefs::kMedia);
            if (retro::isRomId(rid)) {
                const int rp = retro::pageOfRomPath(retro::romPathOf(rid));
                if (rp >= 0) where.push_back(rp);
            }
            if (pages::isHomebrewId(rid)) {
                const int pp = retro::portPage(m_core.launcher().runningHomebrew());
                if (pp >= 0) where.push_back(pp);
                const std::string runningPath = m_core.launcher().runningHomebrew();
                const std::string& romsBase = m_core.config().romsBasePath;
                if (pages::isThreeDsPath(runningPath, romsBase))
                    where.push_back(AppConfig::CardsPrefs::k3ds);
                else if (pages::isPsVitaPath(runningPath, romsBase) ||
                         pages::isPsVitaName(std::filesystem::path(runningPath).stem().string()))
                    where.push_back(AppConfig::CardsPrefs::kPsVita);
                where.push_back(AppConfig::CardsPrefs::kHomebrew);
            }
            if (!pages::isHomebrewId(rid) && !retro::isRomId(rid))
                for (const auto& app : m_catalog.all())
                    if (app.titleId == rid && pages::isPsVitaTitle(rid, app.title, app.englishTitle)) {
                        where.push_back(AppConfig::CardsPrefs::kPsVita);
                        break;
                    }
            where.push_back(pages::isForwarderId(rid) && !pages::isHomebrewId(rid) ? AppConfig::CardsPrefs::kHomebrew
                                                                                     : AppConfig::CardsPrefs::kGames);
            for (int p : where) {
                if (cards.pageHidden(p)) continue;
                if (m_libraryOpen) closeLibrary();
                if (p != m_page) goToPage(p, -1);
                idx = findCard(rid);
                if (idx >= 0) break;
            }
        }
        m_topZone = false;
        m_panelZone = false;
        if (idx >= 0) {
            if (m_selected != idx) {
                m_selected = idx;
                m_detailChangedAt = m_time;
            }
        } else {
            m_deferredPageFocus = rid; // its page is still filling in
        }
        m_audio.playSfx(Sfx::Navigate);
        m_waitRelease = true;
        return;
    }
#endif
    // Nothing open: the first card of this page (OmniLaunch-Mod: the page
    // stays; before, HOME always went back to the Games page).
    if (m_libraryOpen)
        closeLibrary();
    m_topZone = false;
    m_panelZone = false;
    if (m_catalog.count() > 0 && m_selected != 0) {
        m_selected = 0;
        m_detailChangedAt = m_time;
    }
    m_audio.playSfx(Sfx::Navigate);
    m_waitRelease = true;
}

// A game card just went in (OmniLaunch-Mod): HOME shows it at once.
void CardsHomeActivity::focusInsertedGameCard() {
    if (!m_gameCardFocus || m_lock.isLocked() || m_launching || m_leaving || m_catalog.loading())
        return;
    if (overlayActive() || m_sheet.isOpen() || m_musicSheet.isOpen() || m_newsSheet.isOpen() || m_moving)
        return;
    const std::uint64_t id = m_gameCardFocus;
    m_gameCardFocus = 0;
    if (m_receiveOpen)
        closeReceive();
    if (m_libraryOpen)
        closeLibrary();
    if (m_page != AppConfig::CardsPrefs::kGames)
        goToPage(AppConfig::CardsPrefs::kGames, -1);
    m_topZone = false;
    m_panelZone = false;
    const int index = findCard(id); // in the library when it is not a recent one
    if (index < 0)
        return;
    m_selected = index;
    m_detailChangedAt = m_time;
    m_audio.playSfx(Sfx::ModalShow);
    DebugLog::log("[cards] game card inserted: %016llX", static_cast<unsigned long long>(id));
}

// Inserted game cards now, against the last look: a new one is focused.
void CardsHomeActivity::beginReflow(const std::vector<std::uint64_t>& before) {
    const auto after = m_catalog.pageIds();
    if (after == before || before.empty())
        return;
    m_reflowOff.clear();
    m_reflowNew.clear();
    for (std::size_t i = 0; i < after.size(); ++i) {
        const auto it = std::find(before.begin(), before.end(), after[i]);
        if (it == before.end())
            m_reflowNew.push_back(after[i]);
        else if (static_cast<std::size_t>(it - before.begin()) != i)
            m_reflowOff[after[i]] = static_cast<float>(it - before.begin()) - static_cast<float>(i);
    }
    m_reflowAt = m_time;
}

void CardsHomeActivity::queueAutoArt(std::uint64_t id) {
    if (id == 0 || std::find(m_autoArtQueue.begin(), m_autoArtQueue.end(), id) != m_autoArtQueue.end() ||
        singleArtRunningFor(id))
        return;
    // No pictures (never fetched, or deleted since): fetch them. Once per
    // menu run, so a game with nothing online is not asked for again and again.
    // Only a game with all its pictures is left alone: a cover without the
    // background behind it is fetched too.
    if ((CardsArtSources::hasHero(id) && CardsArtSources::hasCover(id)) ||
        std::find(m_autoArtTried.begin(), m_autoArtTried.end(), id) != m_autoArtTried.end())
        return;
    DebugLog::log("[cards] auto art queued for %016llX", static_cast<unsigned long long>(id));
    m_autoArtQueue.push_back(id);
}

void CardsHomeActivity::pumpAutoArt() {
    if (m_autoArtQueue.empty() || !m_core.net().online())
        return;
    if (m_singleArtFuture.valid()) // running, or its result not read yet
        return;
    const std::uint64_t id = m_autoArtQueue.front();
    m_autoArtQueue.erase(m_autoArtQueue.begin());
    for (const auto& a : m_catalog.all())
        if (a.titleId == id) {
            m_autoArtTried.push_back(id);
            DebugLog::log("[cards] auto art for game card %016llX", static_cast<unsigned long long>(id));
            downloadSingleTitleArt(id, a.title, true);
            return;
        }
}

void CardsHomeActivity::trackGameCards(bool firstLoad) {
    std::vector<std::uint64_t> now;
    for (const auto& a : m_catalog.all())
        if (a.isGameCardInserted())
            now.push_back(a.titleId);
    bool bumped = false;
    if (!firstLoad)
        for (auto id : now)
            if (std::find(m_insertedCards.begin(), m_insertedCards.end(), id) == m_insertedCards.end()) {
                m_gameCardFocus = id;
                // Put in again: its pictures may be gone since (deleted with
                // the game); allow another automatic try.
                m_autoArtTried.erase(std::remove(m_autoArtTried.begin(), m_autoArtTried.end(), id),
                                     m_autoArtTried.end());
                // Put in the slot: it takes the first place once, as if just
                // played; later games push it along like any other.
                auto& config = m_core.config();
                config.noteOpened(id, config.nextLastOpenedAt());
                bumped = true;
            }
    // Any game card with no pictures yet (put in now, or while the menu was
    // closed): fetched quietly, a small bar under its card shows it.
    for (auto id : now)
        queueAutoArt(id);
    m_insertedCards = std::move(now);
    if (bumped) {
        m_configSaveDirty = true;
        if (m_page == AppConfig::CardsPrefs::kGames && !m_libraryOpen)
            m_catalog.rebuild(m_core.config());
    }
}

void CardsHomeActivity::activatePanelPin(int i) {
    const auto& c = m_core.config().cards;
    if (i < 0 || i >= pinCount())
        return;
    std::uint64_t id = c.panelPins[static_cast<std::size_t>(i)];
    // Remember where this shortcut was used: the return comes back here,
    // even though the launch first moves to the card's own page.
    m_launchOrigin.valid = true;
    m_launchOrigin.page = m_page;
    m_launchOrigin.focusId = (m_selected >= 0 && m_selected < m_catalog.count())
        ? m_catalog.at(m_selected).app.titleId : 0;
    m_launchOrigin.panel = 2 + i;
    m_launchOriginAt = m_time;
    if (id == pages::systemId(pages::SystemTile::Browser))
        id = pages::homebrewId(home::kBrowserNro);
    // System tiles (Music, Receive files, Album...) open right here.
    if (pages::isSystemId(id)) {
        openSystemTile(id);
        return;
    }
    const std::string how = i < static_cast<int>(c.panelPinIcons.size()) ? c.panelPinIcons[static_cast<std::size_t>(i)]
                                                                          : std::string();
    const bool builtInMedia = id == pages::homebrewId(home::kBrowserNro);
    const int page = (builtInMedia || c.isMedia(id)) ? AppConfig::CardsPrefs::kMedia
                   : (pages::isHomebrewId(id) || how.rfind("hb:", 0) == 0) ? AppConfig::CardsPrefs::kHomebrew
                                                                             : AppConfig::CardsPrefs::kGames;
    if (m_page != page)
        goToPage(page, 0);
    const int index = findCard(id); // in the library when it is not a recent one
    if (index < 0) {
        showToast(nxui::I18n::instance().tr("cards.panel_missing", "Software unavailable"));
        return;
    }
    m_selected = index;
    m_scroll = static_cast<float>(index);
    activateSelected();
}

void CardsHomeActivity::drawPanel(nxui::Renderer& ren) {
    // PS5-style info area at the lower left: big logo or title, one info
    // line, then Play / Resume, the "..." button and the shortcut button.
    // No glass box: the background scrim keeps it readable over the art.
    auto& i18n = nxui::I18n::instance();
    const float x0 = layout::kInfoX;
    if (m_catalog.count() == 0) {
        const std::string msg = m_catalog.loading() ? i18n.tr("cards.loading", "Loading...")
                                                    : i18n.tr("cards.empty", "No software installed");
        m_chrome.textMid(ren, m_chrome.titleFont(), msg, x0, layout::kLogoTop + layout::kLogoMaxH * 0.5f,
                         CardsChrome::kWhite);
        drawPanelButton(ren, layout::kBtnCy);
        return;
    }
    const auto& entry = m_catalog.at(m_selected);
    const std::uint64_t id = entry.app.titleId;
    const float d = std::min(1.f, (m_time - m_detailChangedAt) / 0.25f);
    const float dx = 18.f * (1.f - d);
    const nxui::Color white = CardsChrome::kWhite.withAlpha(d);
    const nxui::Color dim{0.84f, 0.86f, 0.92f, d};

    // Logo (SteamGridDB) bottom-aligned in its box, or the title in large type.
    const bool showLogo = m_core.config().cards.titlePics;
    const float boxBottom = layout::kLogoTop + layout::kLogoMaxH;
    if (const auto* logo = showLogo ? m_art.logo(id) : nullptr) {
        const float scale = std::min(layout::kLogoMaxW / static_cast<float>(logo->width()),
                                     layout::kLogoMaxH / static_cast<float>(logo->height()));
        const float w = logo->width() * scale, h = logo->height() * scale;
        ren.drawTexture(logo, {x0 + dx, boxBottom - h, w, h}, white);
    } else {
        constexpr float kBig = 1.45f;
        auto& tf = m_chrome.titleFont();
        const auto lines = m_chrome.wrap(tf, entry.app.title, layout::kLogoMaxW / kBig, 2);
        const float lineH = tf.measure("Ag").y * kBig;
        float y = boxBottom - lineH * static_cast<float>(lines.size());
        for (const auto& ln : lines) {
            ren.drawText(ln, {x0 + dx, y}, &tf, white, kBig);
            y += lineH;
        }
    }

#ifdef SWITCHU_MENU
    const bool suspended = isRunningCard(id) ||
        (m_leavePreviewSuspendedTitleId != 0 && m_leavePreviewSuspendedTitleId == id);
#else
    const bool suspended = false;
#endif

    if (suspended) {
        // "Now playing" pill above the logo (OmniLaunch-Mod).
        auto& sf = m_chrome.smallFont();
        const std::string tag = i18n.tr("cards.now_playing", "Now playing");
        const float tw = sf.measure(tag).x;
        // A light glass capsule: noticeable, but quieter than the art.
        const nxui::Rect pill{x0 + dx, layout::kLogoTop - 40.f, tw + 46.f, 32.f};
        ren.drawRoundedRect(pill, nxui::Color(1.f, 1.f, 1.f, 0.14f * d), 16.f);
        ren.drawRoundedRectOutline(pill, nxui::Color(1.f, 1.f, 1.f, 0.22f * d), 16.f, 1.f);
        const float pulse = 0.7f + 0.3f * std::sin(m_time * 3.f);
        const nxui::Color dot = m_core.config().cards.runGlowWhite ? nxui::Color(1.f, 1.f, 1.f, 1.f) : CardsChrome::kGreen;
        ren.drawCircle({pill.x + 17.f, pill.y + 16.f}, 5.f, dot.withAlpha(pulse * d), 20);
        m_chrome.textMid(ren, sf, tag, pill.x + 30.f, pill.y + 16.f, white);
    }

    // Play time and recency, as "1h 35m    Played 54 minutes ago".
    std::string line;
    const std::uint64_t played = m_core.config().playtimeOf(id);
    if (entry.system) {
        line = i18n.tr("cards.system_tile", "Nintendo");
    } else if (entry.needsDownload) {
        line = entry.author;
    } else if (entry.isHomebrew && !suspended) {
        line = entry.author.empty() ? i18n.tr("cards.hb_kind", "Homebrew")
                                    : i18n.tr("cards.hb_by", "Homebrew by {author}");
        const auto at = line.find("{author}");
        if (at != std::string::npos)
            line.replace(at, 8, entry.author);
        if (m_hbState && !m_hbJob) {
            if (const auto* offer = hbupdate::pendingOffer(
                    *m_hbState, hbupdate::Installed{entry.homebrewPath, std::string(), entry.version})) {
                std::string up = i18n.tr("cards.hb_update_to", "Update to {version} (+)");
                const auto vp = up.find("{version}");
                if (vp != std::string::npos)
                    up.replace(vp, 9, offer->latest);
                line += "    " + up;
            }
        }
    } else if (suspended) {
        const std::string openNow = i18n.tr("cards.open_now_desc", "Open now: Resume carries on");
        line = played > 0 ? switchu::menu::playtime::format(played) + "    " + openNow : openNow;
    } else if (played > 0) {
        line = switchu::menu::playtime::format(played);
    } else {
        line = i18n.tr("cards.not_played", "Not played yet");
    }
    // The part read later from the system (last played, version) joins with
    // the same slide and fade as the rest, timed from when it arrived, so it
    // never pops in on its own path.
    std::string extra;
    if (!entry.isHomebrew && m_details.titleId == id && m_details.lastPlayed && *m_details.lastPlayed > 0) {
        const std::string ago = lastPlayedText(*m_details.lastPlayed);
        if (!ago.empty())
            extra += "    " + ago;
    }
    const std::string versionTag = entry.isHomebrew ? entry.version
        : (m_details.titleId == id ? m_details.version : std::string());
    if (!versionTag.empty())
        extra += "    v" + versionTag;
    auto& lf0 = m_chrome.labelFont();
    const std::string base = m_chrome.fit(lf0, line, layout::kLogoMaxW + 120.f);
    m_chrome.textMid(ren, lf0, base, x0 + dx, layout::kInfoLineY, dim);
    if (!extra.empty()) {
        const bool late = !entry.isHomebrew && m_detailsAt > m_detailChangedAt;
        const float e = late ? std::min(1.f, (m_time - m_detailsAt) / 0.25f) : d;
        const float ex = 18.f * (1.f - e);
        const float bw = lf0.measure(base).x;
        const std::string tail = m_chrome.fit(lf0, extra, std::max(0.f, layout::kLogoMaxW + 120.f - bw));
        m_chrome.textMid(ren, lf0, tail, x0 + dx + bw + ex, layout::kInfoLineY,
                         nxui::Color(0.84f, 0.86f, 0.92f, std::min(d, e)));
    }

    // Play / Resume: a white pill with dark text.
    const nxui::Rect button = layout::kPlay;
    const float cy = layout::kBtnCy;
    const bool playFocus = m_panelZone && m_panelIndex == 0;
    const bool dotsFocus = m_panelZone && m_panelIndex == 1;
    // The button stays put while browsing (no fade on every focus change);
    // only its words change when the action does. (OmniLaunch-Mod)
    ren.drawRoundedRect(button, {1.f, 1.f, 1.f, playFocus ? 1.f : 0.88f}, button.height * 0.5f);
    if (playFocus) {
        const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
        ren.drawRoundedRectOutline(button.expanded(5.f), CardsChrome::accent(pulse), button.height * 0.5f + 5.f, 3.f);
    }
    const std::string label = suspended ? i18n.tr("cards.resume", "Resume")
        : entry.needsDownload ? i18n.tr("cards.download", "Download")
        : (entry.isHomebrew || entry.system) ? i18n.tr("cards.open", "Open")
                                              : i18n.tr("cards.play", "Play");
    auto& lf = m_chrome.labelFont();
    const float lw = lf.measure(label).x;
    const float cx = button.x + button.width * 0.5f;
    const nxui::Color ink{0.10f, 0.11f, 0.15f, 1.f};
    const float triX = cx - (lw + 24.f) * 0.5f;
    ren.drawTriangle({triX, cy - 8.f}, {triX, cy + 8.f}, {triX + 13.f, cy}, ink);
    m_chrome.textMid(ren, lf, label, triX + 24.f, cy, ink);
    {
        // "Options" (OmniLaunch-Mod): a glass pill that says what it opens,
        // with a small list icon (the game's + menu).
        const nxui::Rect ob = layout::kOptBtn;
        ren.drawRoundedRect(ob, {0.f, 0.f, 0.f, 0.30f}, ob.height * 0.5f);
        ren.drawRoundedRect(ob, {1.f, 1.f, 1.f, dotsFocus ? 0.26f : 0.12f}, ob.height * 0.5f);
        if (dotsFocus) {
            const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
            ren.drawRoundedRectOutline(ob.expanded(5.f), CardsChrome::accent(pulse), ob.height * 0.5f + 5.f, 3.f);
        }
        // Icon: three lines with a dot each (a menu of options).
        const float ix = ob.x + 30.f;
        for (int k = 0; k < 3; ++k) {
            const float ly = cy - 9.f + 9.f * static_cast<float>(k);
            ren.drawCircle({ix - 7.f, ly}, 2.4f, CardsChrome::kWhite, 12);
            ren.drawRoundedRect({ix - 2.f, ly - 1.5f, 14.f, 3.f}, CardsChrome::kWhite, 1.5f);
        }
        const std::string optLabel = i18n.tr("cards.options_btn", "Options");
        m_chrome.textMarquee(ren, lf, optLabel, ob.x + 52.f, cy, ob.width - 66.f, CardsChrome::kWhite);
    }
    m_chrome.glassCircle(ren, layout::kGearCx, cy, layout::kBtnD, m_panelZone && m_panelIndex == 2, "gear", 36.f, m_time);
    m_chrome.glassCircle(ren, layout::kPowerCx, cy, layout::kBtnD, m_panelZone && m_panelIndex == 3, "power", 34.f, m_time);
    if (suspended) {
        const std::string hint = i18n.tr("cards.hint_close", "X  Close software");
        const float hx = layout::kPowerCx + layout::kBtnD * 0.5f + 22.f;
        m_chrome.textMid(ren, m_chrome.smallFont(), hint, hx, cy, dim);
    }
}

void CardsHomeActivity::drawLaunch(nxui::Renderer& ren) {
    const nxui::Rect screen{0.f, 0.f, 1280.f, 720.f};
    const int style = m_core.config().cardsLaunchStyle;
    if (m_launching && !m_leaving) {
        // Between the animation and the hand-off (OmniLaunch-Mod): keep the
        // game's art on screen, as it ended, until the system takes over.
        // The art has faded to black by now: the game comes in from black.
        ren.drawRect(screen, nxui::Color(0.f, 0.f, 0.f, 1.f));
        return;
    }
    if (!m_leaving)
        return;
    const float t = std::clamp(m_leaveT, 0.f, 1.f);

    if (m_leaveIsResume || style != 1) {
        // PS5-style launch / resume (OmniLaunch-Mod): the game's art rises over
        // the menu and slowly pushes in, and stays there for the hand-off.
        // Just the art: no logo or title on top of it.
        const bool resume = m_leaveIsResume;
        const float artIn = nxui::Easing::outQuad(std::clamp((t - 0.03f) / (resume ? 0.45f : 0.35f), 0.f, 1.f));
        const float push = nxui::Easing::inOutCubic(t);
        ren.drawRect(screen, nxui::Color(0.02f, 0.03f, 0.06f, artIn));
        if (const auto* bg = m_art.background(m_leaveTitleId)) {
            // As it is on the HOME (the owner's framing, the darkening, the
            // drift), then the push: it no longer jumps when a game starts.
            float frame[3];
            const bool framed = framedArtFrame(m_leaveTitleId, frame) > 0.f;
            // It starts as dark as on the HOME and brightens to the full art
            // as it pushes in, as the PS5 does.
            const float lift = nxui::Easing::inOutCubic(std::clamp(t / 0.5f, 0.f, 1.f));
            const int hazeNow = static_cast<int>(std::lround(static_cast<float>(m_core.config().cards.haze) * (1.f - lift)));
            CardsChrome::drawFramedArt(ren, bg, m_art.backgroundBlur(m_leaveTitleId), artIn, framed ? frame : nullptr,
                                       m_time, hazeNow, m_core.config().cards.bgMotion, 1.f + 0.06f * push);
        }
        // At the end the art melts into black, so the game (or its logo)
        // comes in softly instead of replacing the art at once.
        const float melt = nxui::Easing::inOutCubic(std::clamp((t - 0.72f) / 0.28f, 0.f, 1.f));
        if (melt > 0.f) {
            ren.drawRect(screen, nxui::Color(0.f, 0.f, 0.f, melt));
        }
        return;
    }

    // Style 1: Card Zoom ("Salto do cartão")
    const float lift = nxui::Easing::outQuad(std::min(1.f, t / 0.22f));
    const float open = nxui::Easing::inOutCubic(std::clamp((t - 0.12f) / 0.68f, 0.f, 1.f));
    nxui::Rect from;
    float chosen = 1.f;
    if (!layout::cardRect(m_leaveIndex, m_scroll, from, chosen))
        from = {layout::kRowX, layout::kRowTop, layout::kTileB, layout::kTileB};
    from.y -= 14.f * lift;
    from.x -= 7.f * lift;
    from.width += 14.f * lift;
    from.height += 14.f * lift;
    const nxui::Rect rect = lerpRect(from, screen, open);
    const float radius = layout::kCardRadius * (1.f - open);
    if (open < 0.95f) {
        ren.drawRoundedRect({rect.x - 8.f, rect.y + 12.f, rect.width + 16.f, rect.height + 16.f},
                            nxui::Color(0.f, 0.f, 0.f, 0.35f * (1.f - open)), radius + 8.f);
    }
    const nxui::Texture* cover = m_art.cover(m_leaveTitleId);
    if (cover && cover->valid()) {
        CardsChrome::drawCover(ren, cover, rect, radius, CardsChrome::kWhite);
    } else if (m_leaveIndex >= 0 && m_leaveIndex < m_catalog.count()) {
        drawCard(ren, m_leaveIndex, rect, 1.f);
    }
    const float black = nxui::Easing::inQuad(std::clamp((t - 0.72f) / 0.28f, 0.f, 1.f));
    if (black > 0.f)
        ren.drawRect(screen, nxui::Color(0.f, 0.f, 0.f, black));
}

// PS5-style page tabs at the top left (ZL / ZR switch pages). With the retro
// system pages the row can be longer than its room: it then scrolls so the
// current page stays in view, cut softly at both ends (OmniLaunch-Mod).
void CardsHomeActivity::drawHintChips(nxui::Renderer& ren, const std::string& /*pageLabel*/) {
    auto& lf = m_chrome.labelFont();
    const float y = layout::kTopY;
    const float gs = 0.95f;
    const std::string zl = ui::glyph::button(nxui::Button::ZL);
    const std::string zr = ui::glyph::button(nxui::Button::ZR);
    const float gh = m_fontIcons.measure(zl).y * gs;
    float x = layout::kTabsX;
    ren.drawText(zl, {x, y - gh * 0.5f}, &m_fontIcons, CardsChrome::kWhite.withAlpha(0.8f), gs);
    x += m_fontIcons.measure(zl).x * gs + 14.f;
    const auto shown = pages::shown(m_core.config().cards);
    std::vector<std::string> labels;
    std::vector<float> widths;
    float total = 0.f, curStart = 0.f, curW = 0.f;
    for (int page : shown) {
        labels.push_back(retro::pageName(page));
        widths.push_back(lf.measure(labels.back()).x);
        if (page == m_page) { curStart = total; curW = widths.back(); }
        total += widths.back() + 26.f;
    }
    total -= 26.f;
    const float room = 560.f;
    const float zrW = m_fontIcons.measure(zr).x * gs;
    // Scroll: keep the current tab inside the room, cut off at the ends.
    float want = 0.f;
    if (total > room)
        want = std::clamp(curStart + curW * 0.5f - room * 0.5f, 0.f, total - room);
    if (m_tabScroll < 0.f) m_tabScroll = want;
    m_tabScroll += (want - m_tabScroll) * 0.2f;
    const float visible = std::min(total, room);
    ren.pushClipRect({x - 2.f, y - 26.f, visible + 4.f, 52.f});
    float tx = x - (total > room ? m_tabScroll : 0.f);
    for (std::size_t k = 0; k < shown.size(); ++k) {
        const bool cur = shown[k] == m_page;
        m_chrome.textMid(ren, lf, labels[k], tx, y, cur ? CardsChrome::kWhite : CardsChrome::kWhite.withAlpha(0.50f));
        if (cur)
            ren.drawRoundedRect({tx, y + 16.f, widths[k], 3.f}, CardsChrome::kWhite, 1.5f);
        tx += widths[k] + 26.f;
    }
    ren.popClipRect();
    x += visible + 14.f;
    ren.drawText(zr, {x, y - gh * 0.5f}, &m_fontIcons, CardsChrome::kWhite.withAlpha(0.8f), gs);
    // The status islands (top right) stop short of the tabs.
    m_chrome.setIslandsLeftLimit(x + zrW + 28.f);
}

// The HOME background (OmniLaunch-Mod): a stack of layers, each a title's
// art or the default background, bottom to top. A new one is laid on top
// at 0 and fades in; once it covers the screen the ones under it go. So the
// screen is always fully covered by what was there plus what comes: moving
// on before a fade ends never shows the default background through, and
// going to a title with no art fades the default background in on top, the
// same way and at the same speed as one art to another.
float CardsHomeActivity::framedArtFrame(std::uint64_t id, float out[3]) const {
    if (m_framing && m_frameId == id) {
        std::copy(m_frame, m_frame + 3, out);
        return 1.f;
    }
    return m_core.config().cards.artFrame(id, out[0], out[1], out[2]) ? 1.f : 0.f;
}

void CardsHomeActivity::drawHomeBackground(nxui::Renderer& ren) {
    const auto& cfg = m_core.config();
    const bool motion = m_framing ? false : cfg.cards.bgMotion;
    const float dt = std::clamp(m_time - m_bgLayerClock, 0.f, 0.1f);
    m_bgLayerClock = m_time;
    if (m_wallTex && m_wallTex->valid()) {
        // One picture for everything (Settings > Background picture).
        m_bgLayers.clear();
        CardsChrome::drawDefaultBackground(ren, m_time, motion);
        CardsChrome::drawFramedArt(ren, m_wallTex.get(), nullptr, 1.f, nullptr, m_time, cfg.cards.haze, motion);
        CardsChrome::drawBackgroundScrims(ren);
        return;
    }
    // What should be on top now.
    const auto& plainTitles = cfg.cards.plainBackgroundTitles;
    const bool plain = std::find(plainTitles.begin(), plainTitles.end(), m_bgId) != plainTitles.end();
    const nxui::Texture* art = !plain && m_bgId ? m_art.background(m_bgId) : nullptr;
    const bool sysPlain = pages::isSystemId(m_bgId) && !tileHasArt(m_bgId);
    bool wantPlain = false, decided = true;
    const bool splash = leaveSplashActive();
    if (!art && !m_bgId && splash) {
        decided = false; // back from a game: the list is still loading under the picture
    } else if (art) {
        wantPlain = false;
    } else if (!m_bgId || plain || sysPlain || m_art.backgroundSettled(m_bgId)) {
        wantPlain = true; // no art for it
    } else if (m_time - m_bgChangedAt > 1.2f) {
        wantPlain = true; // still not here: do not hold the old one forever
    } else {
        decided = false;   // decoding: keep what is shown
    }
    if (art && leaveSplashActive())
        m_splashBgId = m_bgId;
    if (decided) {
        const bool topMatches = !m_bgLayers.empty() && m_bgLayers.back().plain == wantPlain &&
                                (wantPlain || m_bgLayers.back().id == m_bgId);
        if (!topMatches) {
            // A new layer from 0 on top of what shows now, even for a title
            // that is still under it (going back): the screen never jumps.
            BgLayer layer{wantPlain ? 0 : m_bgId, wantPlain, 0.f};
            if (splash || (m_bgLayers.empty() && !wantPlain && m_bgId == m_splashBgId))
                layer.t = 1.f; // already up under the return splash: no second fade
            if (m_bgLayers.empty() && wantPlain)
                layer.t = 1.f; // nothing was shown: the default background is simply there
            m_bgLayers.push_back(layer);
            while (m_bgLayers.size() > 4)
                m_bgLayers.erase(m_bgLayers.begin());
        }
    }
    if (!m_bgLayers.empty()) {
        auto& top = m_bgLayers.back();
        top.t = std::min(1.f, top.t + dt / 0.7f);
        if (top.t >= 1.f && m_bgLayers.size() > 1)
            m_bgLayers.erase(m_bgLayers.begin(), m_bgLayers.end() - 1);
    }
    // Keep the art of every layer loaded while it is on screen.
    std::vector<std::uint64_t> pins;
    for (const auto& l : m_bgLayers)
        if (!l.plain) pins.push_back(l.id);
    m_art.setPinnedBackgrounds(pins);

    auto ease = [](float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); };
    // The bottom layer is drawn over the default background when it is not
    // complete itself (the very first fade).
    const bool baseCovered = !m_bgLayers.empty() && ease(m_bgLayers.front().t) >= 0.999f;
    if (!baseCovered)
        CardsChrome::drawDefaultBackground(ren, m_time, motion);
    for (const auto& l : m_bgLayers) {
        const float a = ease(l.t);
        if (a <= 0.001f) continue;
        const nxui::Texture* tex = l.plain ? nullptr : m_art.background(l.id);
        if (!tex) {
            CardsChrome::drawDefaultBackground(ren, m_time, motion, a);
            continue;
        }
        float frame[3];
        const bool framed = framedArtFrame(l.id, frame) > 0.f;
        CardsChrome::drawFramedArt(ren, tex, m_art.backgroundBlur(l.id), a, framed ? frame : nullptr, m_time,
                                   cfg.cards.haze, motion);
    }
    CardsChrome::drawBackgroundScrims(ren);
    // For the code that still asks what was on screen.
    m_lastBgAlpha = (!m_bgLayers.empty() && !m_bgLayers.back().plain && m_bgLayers.back().id == m_bgId)
        ? ease(m_bgLayers.back().t) : 0.f;
    m_lastPrevAlpha = 0.f;
}

void CardsHomeActivity::onRender(nxui::Renderer& ren) {
    m_lastRenderedTouchPageIds = m_catalog.pageIds();
    samplePerfFrame();
    drawHomeBackground(ren);
    if (m_framing) {
        // Only the picture and the controls while it is being placed.
        drawFramingHint(ren);
        return;
    }

    if (m_core.config().waveEnabled) {
        if (m_waveVis > 0.f)
            CardsChrome::drawWave(ren, m_wave, m_wavePeak, AudioManager::kBands,
                                  static_cast<float>(m_core.config().waveHeight), waveColor(),
                                  m_core.config().waveStyle, m_waveVis);
    }
    if (!m_libraryOpen) {
        m_chrome.drawTopBar(ren, m_status, static_cast<TopButton>(m_topIndex), m_topZone, m_time);
    }
    auto& tr = nxui::I18n::instance();
    const std::string pageLabel = retro::pageName(m_page);

    // Reflow (OmniLaunch-Mod): a card that changed place glides from its old
    // spot; a new one rises and grows in.
    const float reflowT = std::clamp((m_time - m_reflowAt) / 0.42f, 0.f, 1.f);
    const float reflowK = 1.f - nxui::Easing::outCubic(reflowT);
    auto applyReflow = [&](int i, nxui::Rect& r) {
        if (reflowK <= 0.f || i < 0 || i >= m_catalog.count())
            return;
        const std::uint64_t id = m_catalog.at(i).app.titleId;
        auto it = m_reflowOff.find(id);
        if (it != m_reflowOff.end())
            r.x += it->second * layout::kCardPitch * reflowK;
        if (std::find(m_reflowNew.begin(), m_reflowNew.end(), id) != m_reflowNew.end()) {
            const float s = 1.f - 0.25f * reflowK;
            const float cx = r.x + r.width * 0.5f, cy = r.y + r.height * 0.5f;
            r.width *= s;
            r.height *= s;
            r.x = cx - r.width * 0.5f;
            r.y = cy - r.height * 0.5f + 40.f * reflowK;
        }
    };
    // Neighbours first, focused card last so its outline sits on top.
    const bool zoomLeaving = m_leaving && m_core.config().cardsLaunchStyle == 1;
    // Page change (E1): the new row slides in from the side it came from.
    // OmniLaunch-Mod: each card follows the focused one a moment later, so
    // the row glides in as a wave instead of jumping as a block.
    auto pageSlide = [&](int i) {
        (void)i; // the whole row together: smooth, no cascade
        if (m_pageIn >= 1.f) return 0.f;
        return (1.f - nxui::Easing::outCubic(m_pageIn)) * 140.f * static_cast<float>(m_pageDir);
    };
    const float slide = pageSlide(m_selected);
    // After an unlock the row rises into place while the lock screen lifts
    // away (OmniLaunch-Mod), instead of simply being there underneath.
    const float unlockT = std::clamp((m_time - m_unlockEnterAt) / 0.7f, 0.f, 1.f);
    const float unlockRise = (1.f - nxui::Easing::outCubic(unlockT)) * 70.f;
    for (int i = 0; i < m_catalog.count() && !m_libraryOpen; ++i) {
        if (i == m_selected)
            continue;
        if (zoomLeaving && i == m_leaveIndex)
            continue;
        nxui::Rect r;
        float chosen = 0.f;
        if (layout::cardRect(i, m_scroll, r, chosen)) {
            r.x += pageSlide(i);
            applyReflow(i, r);
            // Neighbours trail the focused card a little.
            r.y += unlockRise * (1.f + 0.12f * std::min(4.f, std::abs(static_cast<float>(i - m_selected))));
            if (!libraryReturnRect(i, r))
                continue;
            drawCard(ren, i, r, chosen);
        }
    }
    if (m_libraryOpen) {
        drawLibrary(ren);
    } else if (m_selected >= 0 && m_selected < m_catalog.count()) {
        if (!(zoomLeaving && m_selected == m_leaveIndex)) {
            nxui::Rect r;
            float chosen = 0.f;
            if (layout::cardRect(m_selected, m_scroll, r, chosen)) {
                r.x += slide;
                applyReflow(m_selected, r);
                r.y += unlockRise;
                if (m_moving)
                    r.y += 10.f; // the carried card drops below the row (C-IN-5)
                if (libraryReturnRect(m_selected, r))
                    drawCard(ren, m_selected, r, chosen);
                if (m_moving)
                    ren.drawRoundedRectOutline({r.x - 6.f, r.y - 6.f, r.width + 12.f, r.height + 12.f},
                                               CardsChrome::accent(0.95f), layout::kCardRadius + 6.f, 4.f);
            }
        }
    }
    if (!m_libraryOpen) {
        if (!m_moving)
            drawHintChips(ren, pageLabel);
        drawPanel(ren);
    }
    drawReceive(ren);
    drawLaunch(ren);

    drawMoveHint(ren);
    drawDots(ren);
    drawPower(ren);
    drawCardOptions(ren);
    drawInstallDialog(ren);
    m_sheet.render(ren, m_chrome);
    m_musicSheet.render(ren, m_chrome, m_core.audioServices());
    drawShare(ren);
    m_newsSheet.render(ren, m_chrome, m_time);
    if (m_quick && m_quick->isActive())
        m_quick->render(ren);
    if (m_picker && m_picker->isActive())
        m_picker->render(ren);
    if (m_padTest && m_padTest->isActive())
        m_padTest->render(ren);
    if (m_text && m_text->isActive())
        m_text->render(ren);
    if (m_profiles && m_profiles->isActive())
        m_profiles->render(ren);
    if (m_userSelect && m_userSelect->isActive())
        m_userSelect->render(ren);
    if (m_deleteProgress && m_deleteProgress->isActive())
        m_deleteProgress->render(ren);
    if (m_fetchProgress && m_fetchProgress->isActive())
        m_fetchProgress->render(ren);
    drawMiniPlayer(ren); // on top of sheets and the library
    if (m_musicIdleT > 0.f)
        drawMusicScreen(ren);
    drawToast(ren); // notices drop from the top, over everything
    // D2 switch: fade to black on the way out, from black on the way in.
    float black = m_fadeIn;
    if (m_switchFade >= 0.f)
        black = std::max(black, std::min(1.f, m_switchFade / kSwitchFadeOut));
    if (black > 0.f)
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, black});
#ifdef SWITCHU_MENU
    if (m_fastReturnStartupTick != 0) {
        const auto elapsedMs = static_cast<unsigned long>(
            armTicksToNs(armGetSystemTick() - m_fastReturnStartupTick) /
            1'000'000ULL);
        DebugLog::log("[first-frame] fast HOME return rendered in %lums (cards)", elapsedMs);
        m_fastReturnStartupTick = 0;
        m_fastReturn = false;
    }
#endif
    if (leaveSplashActive() && m_leaveSplashTex.valid()) {
        const float alpha = (m_leaveSplashPhase == LeaveSplashPhase::Hold)
            ? 1.f
            : m_leaveSplashFade;
        const float e = nxui::Easing::outCubic(m_returnAnimT);
        const float scale = kReturnStartScale - (kReturnStartScale - 1.f) * e;
        ren.drawTexture(&m_leaveSplashTex, {640.f * (1.f - scale), 360.f * (1.f - scale), 1280.f * scale,
                                            720.f * scale},
                        nxui::Color::white().withAlpha(alpha));
        if (e < 1.f)
            ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.f, 0.f, 0.f, kReturnStartDim * (1.f - e) * alpha));
    }
    m_lock.render(ren);
#ifdef SWITCHU_MENU
    if (m_wakeTick != 0 && m_lock.isLocked() && !m_lock.hidesScene()) {
        DebugLog::log("[wake] lock screen drawn %llu ms after the wake notice",
                      static_cast<unsigned long long>(armTicksToNs(armGetSystemTick() - m_wakeTick) / 1'000'000ULL));
        m_wakeTick = 0;
    }
#endif
    drawChargeAnim(ren);
}

// USB to a computer (OmniLaunch-Mod). A computer's USB port shows up as a
// low-power charger (no USB-PD). With "Ask", the SD card is only shared after
// the owner allows it; the answer lasts until the cable is unplugged (two
// marker files, since the menu restarts on every return to HOME).
void CardsHomeActivity::handleUsbHost(int chargerType) {
#ifdef SWITCHU_MENU
    static constexpr const char* kAllowed = "sdmc:/config/OmniLaunch/.usb_allowed";
    static constexpr const char* kDeclined = "sdmc:/config/OmniLaunch/.usb_declined";
    auto exists = [](const char* p) { std::error_code ec; return std::filesystem::exists(p, ec); };
    auto mark = [](const char* p) { if (FILE* f = std::fopen(p, "wb")) std::fclose(f); };
    auto unmark = [](const char* p) { std::error_code ec; std::filesystem::remove(p, ec); };
    const int mode = m_core.config().usbMode;
    // Battery reports come often: with nothing new about the cable, no SD work.
    const bool sameCable = chargerType == m_lastChargerType;
    m_lastChargerType = chargerType;
    if (sameCable && (chargerType == 0 || m_usbPrompted || switchu::usb::mtpRunning()))
        return;
    if (chargerType == 0) {
        unmark(kAllowed);
        unmark(kDeclined);
        m_usbPrompted = false;
        if (mode == 0 && switchu::usb::mtpRunning())
            switchu::usb::mtpStop();
        return;
    }
    const bool computerLike = chargerType == 2 || chargerType == 3;
    if (mode != 0 || !computerLike || m_usbPrompted)
        return;
    if (exists(kAllowed)) {
        if (!switchu::usb::mtpRunning())
            switchu::usb::mtpStart();
        return;
    }
    if (exists(kDeclined) || !m_userSelect)
        return;
    m_usbPrompted = true;
    // Asked once the HOME is settled (art in, no return splash, nothing else
    // open): asked at once, right after a return, the dialog's glass caught
    // the bare default background behind it.
    m_usbPromptPending = true;
#else
    (void)chargerType;
#endif
}

void CardsHomeActivity::pollUsbPrompt() {
#ifdef SWITCHU_MENU
    static constexpr const char* kAllowed = "sdmc:/config/OmniLaunch/.usb_allowed";
    static constexpr const char* kDeclined = "sdmc:/config/OmniLaunch/.usb_declined";
    if (!m_usbPromptPending || !m_userSelect)
        return;
    if (m_lastChargerType == 0) { // unplugged meanwhile
        m_usbPromptPending = false;
        return;
    }
    if (m_usbWaitSince < 0.f)
        m_usbWaitSince = m_time;
    const bool artSettled = m_lastBgAlpha >= 0.99f || m_bgId == 0 || m_time - m_usbWaitSince > 2.5f;
    if (m_time < 1.0f || leaveSplashActive() || m_lock.isLocked() || overlayActive() || m_launching ||
        m_leaving || !artSettled || m_time - m_usbWaitSince < 0.35f)
        return;
    m_usbPromptPending = false;
    m_usbWaitSince = -1.f;
    auto mark = [](const char* p) { if (FILE* f = std::fopen(p, "wb")) std::fclose(f); };
    auto& t = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(
        t.tr("cards.usb_prompt_title", "Connected to a computer?"),
        t.tr("cards.usb_prompt_body",
             "Allow the computer to open the SD card? It shows up as a drive while the cable is connected."),
        {{t.tr("cards.usb_only_charge", "Only charge"), [mark]() { mark(kDeclined); }, true},
         {t.tr("cards.usb_allow", "Allow access"), [this, mark]() {
              mark(kAllowed);
              switchu::usb::mtpStart();
              showToast(nxui::I18n::instance().tr("cards.usb_allowed", "The SD card is open on the computer"));
          }, true}},
        0, {});
    focusManager().setFocus(m_userSelect.get());
#endif
}

// A system tile (Music, Receive files...) with a background picture of the
// owner's (OmniLaunch-Mod). Cached: one file check per tile.
bool CardsHomeActivity::tileHasArt(std::uint64_t id) const {
    auto it = m_tileArt.find(id);
    if (it != m_tileArt.end())
        return it->second;
    const bool has = !CardsArt::heroPath(id).empty();
    m_tileArt[id] = has;
    return has;
}

nxui::Color CardsHomeActivity::waveColor() const {
    const auto& c = m_core.config();
    const float a = c.waveOpacity / 100.f;
    switch (c.waveColor) {
    case 1: return {1.f, 1.f, 1.f, a};
    case 2: return {0.35f, 0.92f, 0.55f, a};
    case 3: return {0.30f, 0.62f, 1.f, a};
    case 4: return {1.f, 0.42f, 0.70f, a};
    case 5: return {1.f, 0.80f, 0.30f, a};
    default: return CardsChrome::accent(a);
    }
}

void CardsHomeActivity::loadDefaultBackground() {
    m_defaultBgTex.reset();
    CardsChrome::setDefaultPicture(nullptr);
    const std::string& path = m_core.config().defaultBgPicture;
    if (path.empty())
        return;
    nxui::DecodedImage img = nxui::Texture::decodeFile(path, 1920);
    auto tex = std::make_unique<nxui::Texture>();
    if (img.valid() && tex->loadFromDecoded(app().gpu(), app().renderer(), img)) {
        m_defaultBgTex = std::move(tex);
        CardsChrome::setDefaultPicture(m_defaultBgTex.get());
    }
}

// The game that is open (suspended), for the lock screen art; 0 if none.
std::uint64_t CardsHomeActivity::lockArtId() const {
#ifdef SWITCHU_MENU
    if (!m_core.launcher().runningHomebrew().empty())
        return 0; // a homebrew's host title has no art of its own
    const std::uint64_t id = m_core.launcher().suspendedTitleId();
    return id && !pages::isSystemId(id) ? id : 0;
#else
    return 0;
#endif
}

// Notices (OmniLaunch-Mod): a black island drops from the top centre, grows
// to fit its text (one or two lines), and draws back up when it is done.
void CardsHomeActivity::drawToast(nxui::Renderer& ren) {
    const float out = m_toastUntil + 0.38f;
    if (m_toast.empty() || m_time > out) {
        m_toastW = 0.f;
        return;
    }
    auto& f = m_chrome.labelFont();
    const bool hasIcon = !m_toastIcon.empty();
    const auto lines = m_chrome.wrap(f, m_toast, 720.f, 2);
    float textW = 0.f;
    for (const auto& l : lines) textW = std::max(textW, f.measure(l).x);
    const float lineH = 28.f;
    const float fullW = std::clamp(textW + 56.f + (hasIcon ? 34.f : 0.f), 180.f, 900.f);
    const float fullH = 28.f + lineH * static_cast<float>(std::max<std::size_t>(1, lines.size()));
    // A changed text: the island reshapes to it.
    const float ch = std::clamp((m_time - m_toastChangedAt) / 0.35f, 0.f, 1.f);
    const float w = m_toastFromW > 0.f && ch < 1.f ? m_toastFromW + (fullW - m_toastFromW) * nxui::Easing::outBack(ch) : fullW;
    m_toastW = w;
    // It drops in as a small pill and opens; at the end it closes and goes
    // back up. The text is inside it: shown as the island opens, never on
    // its own path.
    const float tin = std::clamp((m_time - m_toastAt) / 0.45f, 0.f, 1.f);
    const float tout = std::clamp((m_time - m_toastUntil) / 0.38f, 0.f, 1.f);
    const float drop = nxui::Easing::outCubic(std::min(1.f, tin * 1.6f)) * (1.f - nxui::Easing::inCubic(std::clamp(tout * 1.6f - 0.6f, 0.f, 1.f)));
    const float open = nxui::Easing::outBack(std::clamp(tin * 1.4f - 0.3f, 0.f, 1.f)) * (1.f - nxui::Easing::outCubic(std::min(1.f, tout * 1.6f)));
    // Bounce when asked again.
    const float bt = m_time - m_toastBumpAt;
    const float bump = bt >= 0.f && bt < 0.5f ? std::sin(bt / 0.5f * 3.14159f * 2.f) * (1.f - bt / 0.5f) : 0.f;
    const float pillW = 110.f, pillH = 34.f;
    const float cw = pillW + (w - pillW) * open + 26.f * bump;
    const float chh = pillH + (fullH - pillH) * std::clamp(open, 0.f, 1.f) + 6.f * bump;
    const nxui::Rect box{640.f - cw * 0.5f, -chh - 8.f + (chh + 8.f + 12.f) * drop, cw, chh};
    if (box.bottom() <= 0.f)
        return;
    const float rad = std::min(chh, 46.f) * 0.5f;
    ren.drawRoundedRect({box.x, box.y + 6.f, box.width, box.height}, {0.f, 0.f, 0.f, 0.30f}, rad);
    ren.drawRoundedRect(box, {0.f, 0.f, 0.f, 0.97f}, rad);
    const float ta = std::clamp((open - 0.5f) / 0.5f, 0.f, 1.f);
    if (ta <= 0.f)
        return;
    // Laid out for the open island, clipped by the island as it is.
    const float fx = 640.f - fullW * 0.5f;
    const float fy = box.y + (chh - fullH) * 0.5f;
    ren.pushClipRect(box.shrunk(4.f));
    float x = fx + 28.f;
    if (hasIcon) {
        const float iy = fy + fullH * 0.5f;
        if (m_toastIcon == "bolt") {
            const nxui::Color g = CardsChrome::chargeColor().withAlpha(ta);
            if (battery_icon::g_bolt && battery_icon::g_bolt->valid())
                ren.drawTexture(battery_icon::g_bolt, {std::round(x + 1.f), std::round(iy - 12.f), 16.f, 24.f}, g);
        } else {
            m_chrome.icon(ren, m_toastIcon.c_str(), x + 10.f, iy, 22.f, CardsChrome::kWhite.withAlpha(ta));
        }
        x += 34.f;
    }
    float y = fy + 14.f + lineH * 0.5f;
    for (const auto& l : lines) {
        const float lw = f.measure(l).x;
        const float lx = x + std::max(0.f, (fx + fullW - 28.f - x - lw) * 0.5f);
        m_chrome.textMid(ren, f, l, lx, y, CardsChrome::kWhite.withAlpha(ta));
        y += lineH;
    }
    ren.popClipRect();
}

void CardsHomeActivity::drawChargeAnim(nxui::Renderer& ren) {
    // OmniLaunch-Mod: the charger animation: light rings grow out of the
    // battery's edges and a soft glow; the notice comes down from the top.
    const float t = m_time - m_chargeAnimAt;
    constexpr float kTotal = 2.6f;
    if (t < 0.f || t > kTotal || m_status.batteryPercent < 0)
        return;
    const nxui::Color green = CardsChrome::chargeColor(); // soft green or white (setting)
    // On the lock screen the animation plays on the lock's own battery (it
    // is bigger and sits elsewhere); with the screen off, not at all.
    const bool onLock = m_lock.isLocked();
    if (onLock && m_lock.hidesScene())
        return;
    const nxui::Rect body = onLock ? m_lock.batteryRect() : m_chrome.batteryRect();
    const bool hasBody = body.width > 0.f;
    const nxui::Vec2 c{body.x + body.width * 0.5f, body.y + body.height * 0.5f};
    const float out = std::min(1.f, (kTotal - t) / 0.45f);

    if (hasBody) {
    // 1) Ripples: three rounded rings grow out of the battery and fade.
    for (int k = 0; k < 3; ++k) {
        const float rt = (t - 0.12f * static_cast<float>(k) - 0.05f) / 1.1f;
        if (rt <= 0.f || rt >= 1.f)
            continue;
        const float e = nxui::Easing::outCubic(rt);
        const float grow = 6.f + 30.f * e;
        const nxui::Rect ring{body.x - grow, body.y - grow * 0.62f, body.width + grow * 2.f, body.height + grow * 1.24f};
        ren.drawRoundedRectOutline(ring, green.withAlpha(0.55f * (1.f - rt)), ring.height * 0.5f, 2.f - rt);
    }
    // Soft glow behind the battery while it fills.
    const float glow = std::min(1.f, t / 0.25f) * out;
    for (int i = 0; i < 4; ++i)
        ren.drawRoundedRect({body.x - 6.f - i * 4.f, body.y - 4.f - i * 3.f, body.width + 12.f + i * 8.f,
                             body.height + 8.f + i * 6.f},
                            green.withAlpha(0.05f * glow), 14.f + i * 3.f);

    // 3) Bolt pop, on the battery itself.
    const float pop = std::clamp(t / 0.35f, 0.f, 1.f);
    const float ps = 1.f + 0.6f * std::sin(pop * 3.14159f);
    if (pop < 1.f) {
        const float bx = c.x, by = c.y;
        ren.drawCircle({bx, by}, 11.f * ps, green.withAlpha(0.25f * (1.f - pop)), 24);
    }

    }

}
} // namespace cards
