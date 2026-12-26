// CardsHomeActivity: start-up, the per-frame update, input and the selection.
// The rest of the class lives by subject in CardsHome*.cpp and CardsSettings*.cpp.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "localsend/LocalSendServer.hpp"
#include "usb/Mtp.hpp"
#include "core/SysClk.hpp"
#include "core/NsService.hpp"
#include "bluetooth/BluetoothManager.hpp"
#include "cards/CardsPages.hpp"
#include "video/VideoPlayer.hpp"
#include "core/DebugLog.hpp"
#include "core/FrameProbe.hpp"
#include "core/PlayTime.hpp"
#include "home/HomeCore.hpp"
#include "cards/CardsLayout.hpp"
#include "widgets/BatteryIcon.hpp"
#include "home/HomeFrontend.hpp"
#include "themeshop/ThemeHttp.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/ProgressDialog.hpp"
#include "launcher/HekateReboot.hpp"
#ifdef SWITCHU_MENU
#include "smi_commands.hpp"
#endif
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
constexpr float kRepeatDelay = 0.35f;
constexpr float kRepeatRate = 0.09f;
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
    layout::g_view = static_cast<layout::View>(m_core.config().cards.rowView);
    m_lock.setPs5Fonts(&m_fontClock, &m_fontLockText);
    m_lock.setBattery({layout::kPillRight - battery_icon::kNub - battery_icon::kWidth, layout::kTopY}, &m_chrome.pillFont());
    m_lock.setTheme(&m_lockTheme);
    m_lock.setUse12HourClock(m_core.config().clockUse12Hour);
    // OmniLaunch-Mod: PS5-style lock screen on wake (no password): the focused
    // or running game's art, a large clock, battery and "now playing".
    m_lock.setBackdrop([this](nxui::Renderer& r, float alpha) {
        // The default background first, then the art fading in over it once
        // decoded (it never pops in after a wake). (OmniLaunch-Mod)
        CardsChrome::drawDefaultBackground(r, driftTime(), m_core.config().cards.bgMotion, alpha);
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
                CardsChrome::drawFramedArt(r, bg, m_art.backgroundBlur(id), alpha * in, framed ? frame : nullptr, driftTime(),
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
        if (m_text && m_text->isActive())
            m_text->hide(false);
        if (m_picker && m_picker->isActive())
            m_picker->hide();
        if (m_padTest && m_padTest->isActive())
            m_padTest->hide();
        endPads();
        m_remap.reset();
        closeWifi();
        closeScreen();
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
            m_sheet.enterPage();
            return;
        }
        m_subSheetTitle.clear();
        m_btAudioSheet = false;
        if (m_sheetBack.run && m_sheet.title() == m_sheetBack.title) {
            const auto run = std::move(m_sheetBack.run);
            m_sheetBack = {};
            run();
        }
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
    syncOverlay(); // Ronda 80: a newer overlay after an update (background)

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
    closeWifi(); // a connection half done is undone by its worker, before the wait
    closeScreen();
    // Stop our decodes and wait for our pool work before the Core loader is
    // handed to the next frontend.
    if (m_detailsPending)
        m_detailsPending.reset();
    if (m_netCheck.valid())
        m_netCheck.wait(); // the scope closed above cancels the request
    waitOnlinePlay();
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
    m_text.reset();
    m_padTest.reset();
    endPads();
    m_remap.reset();
    closeWifi();
    m_wifi.reset();
    closeScreen();
    m_screen.reset();
#ifdef SWITCHU_MENU
    m_storage.reset();
    m_activity.reset();
    m_recv = {};
#endif
    m_updates.reset();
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
    // Nothing new, but the days were never read (2.7): one title brings them.
    if (ids.empty() && config.playDays.empty() && !m_playDaysAsked)
        ids.push_back(m_catalog.all().front().titleId);
    m_playDaysAsked = true;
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
    m_calm += std::min(dt, 1.f / 30.f);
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
    const float scrollBeforePoll = m_scroll;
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
        trackUsbGames(!m_gameCardsSeen, idsBeforePoll, scrollBeforePoll);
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
    if (m_refreshQueued && m_time >= m_usbBusyUntil && !m_moving && !m_sheet.isOpen() && !m_musicSheet.isOpen() && !m_newsSheet.isOpen() &&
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
    if (!poweringOut()) { // it has the drive and its files to itself
        pollCartInstall();
        pollTransfer();
#ifdef SWITCHU_MENU
        pollReport();
#endif
        pollEjectUsb();
        pollFormatUsb();
        watchUsbDrive();
        pollUsbModule();
    }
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
            !homebrewStaysOpen(hbRunning) && // games tabs, TV players and apps marked "keep open"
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
    pollOnlinePlay(dt);
    switchu::menu::frame_probe::mark("svc-netcheck");
    pollArtJobs();
    switchu::menu::frame_probe::mark("svc-artjobs");
    pollHomebrewUpdates();
    pollClock();
    pollSystemUpdate();
    tickSystemUpdateReboot();
    tickPowerOut();
    switchu::menu::frame_probe::mark("svc-hbupdates");
    switchu::menu::frame_probe::mark("svc-selfupdate");
    pollBrowserDownload();
    switchu::menu::frame_probe::mark("svc-browser");
    pollNetState();
    switchu::menu::frame_probe::mark("cards-services");
    updateLock(dt);
    pollUsbPrompt();
    updateLibraryOut();
    warmSettings();
    focusInsertedGameCard();
    if (m_cartLandAt >= 0.f && m_calm >= m_cartLandAt) {
        m_cartLandAt = -1.f;
        if (!m_lock.isLocked() && !m_launching && !m_leaving) playCartSound(true);
    }
    startUsbArrival();
    m_rumble.update(m_time);
    CardsChrome::setChargeColorChoice(m_core.config().batteryChargeColor);
    battery_icon::g_showNumber = m_core.config().batteryNumber;
    m_lock.setChargeColor(CardsChrome::chargeColor());
    switchu::menu::frame_probe::mark("cards-lock");
    m_sheet.update(dt);
    m_musicSheet.update(dt, m_core.audioServices());
    m_newsSheet.update(dt, app().gpu(), app().renderer(), m_core.threadPool(), m_chrome, m_time);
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
    updatePads(dt);
    updateRemap(dt);
    watchPadArrivals();
    pumpOverlayAsk();
    updateWifi(dt);
    updateScreen(dt);
#ifdef SWITCHU_MENU
    updateStorage();
    updateActivity();
#endif
    updateUpdates(dt);
    pumpWallpaper();
    pumpSongInfo();
    pumpBluetoothAudioSheet();
    switchu::menu::frame_probe::mark("cards-overlays");
    if (m_pageIn < 1.f)
        m_pageIn = std::min(1.f, m_pageIn + std::min(dt, 1.f / 30.f) / 0.50f); // OmniLaunch-Mod: a softer page change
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
            startPowerOut(true, [this]() {
                std::string error;
                if (hekate::prepareMenuReboot(error)) {
                    m_core.launcher().reboot();
                    return;
                }
                endPowerOut();
                auto& t = nxui::I18n::instance();
                m_audio.playSfx(Sfx::ModalShow);
                m_userSelect->show(t.tr("power.hekate_failed_title", "Cannot restart to Hekate"), error,
                                   {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
                focusManager().setFocus(m_userSelect.get());
            });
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
                              !m_newsSheet.isOpen() && !m_shareOpen && !m_moving && !m_libraryOpen &&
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
                        m_rowGhosts.clear();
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
                    m_rowGhosts.clear();
                }
            }
        }
        if (m_switchFade >= 0.f || m_leaving || m_musicIdle || wokeMusic || poweringOut()) {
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
        } else if (wifiOpen()) {
            handleWifiInput(app().input());
        } else if (screenOpen()) {
            handleScreenInput(app().input());
#ifdef SWITCHU_MENU
        } else if (activityOpen()) {
            handleActivityInput(app().input());
        } else if (storageOpen()) {
            handleStorageInput(app().input());
        } else if (m_send.open) {
            handleSendPanelInput(app().input());
        } else if (m_recv.open) {
            handleReceivePanelInput(app().input());
#endif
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
                const bool left = !m_sheet.isOpen() || m_sheet.isClosing();
                if (back && left && m_cardOptReturn.valid)
                    reopenCardOptions();
                else if (!m_sheet.isOpen() && !(m_picker && m_picker->isActive()))
                    m_cardOptReturn.valid = false; // left for good (not to a picker)
                if (!m_sheet.isOpen())
                    m_sheetBack = {};
            } else if (m_shareOpen) {
                handleShareInput();
            } else if (m_musicSheet.isOpen()) {
                m_musicSheet.handleInput(app().input(), m_core.audioServices(), m_core.config());
            } else if (m_newsSheet.isOpen()) {
                m_newsSheet.handleInput(app().input(), dt, m_chrome, m_audio);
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
        // With the tab's sound the art stays, just before it melts into black.
        constexpr float kHoldAt = 0.70f;
        if (m_leaveHold > 0.f && m_leaveT >= kHoldAt) {
            m_leaveHold -= dt;
            const auto& in = app().input();
            if (m_leaveHold <= 0.f || in.isDown(nxui::Button::A) || in.isDown(nxui::Button::B) || in.touchDown()) {
                m_leaveHold = 0.f;
                m_audio.fadeOutStart(static_cast<int>(m_leaveDur * (1.f - kHoldAt) * 1000.f));
            }
        } else {
            m_leaveT += dt / m_leaveDur;
        }
        if (!m_returnSettled && m_leaveT >= (!m_leaveIsResume && m_core.config().cardsLaunchStyle == 1 ? 0.82f : 0.55f))
            settleReturnView();
        const float vol = wantedMusicVolume() * std::max(0.f, 1.f - m_leaveT / (m_leaveSound ? 0.5f : 1.f));
        m_audio.setVolume(vol);
        if (m_leaveT >= 1.f) {
            m_leaveT = 1.f;
            m_leaving = false;
            m_launching = true;
            m_launchElapsed = 0.f;
            m_core.audioServices().saveUserSession();
            if (!m_returnSettled)
                settleReturnView();
            saveReturnState();
#ifdef SWITCHU_MENU
            if (!m_leaveHomebrewPath.empty()) {
                const std::string hbPath = m_leaveHomebrewPath;
                m_leaveHomebrewPath.clear();
                // Remembered before the hand-off (the menu ends with it).
                if (m_leaveTitleId != 0)
                    saveConfigNow("last used homebrew"); // noted in settleReturnView
                const std::string romPath = m_leaveRomPath;
                m_leaveRomPath.clear();
                {
                    // The daemon closes this homebrew on HOME unless it is
                    // marked "keep open" (+ on its card). OmniLaunch-Mod.
                    const bool keep = homebrewStaysOpen(hbPath); // also by its tab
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
    watchStartSound();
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
        // The mini player takes the finger; nothing behind reacts (Ronda 79:
        // its buttons answer, and only a tap outside it closes it).
        return handleMiniPlayerTouch();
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
    c.interactive = m_pageIn >= 0.7f; // it is all but there
    if (canCloseChosen())
        c.closeHit = m_closeHit;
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
    if (in.isDown(B::Plus)) {
        openCardOptions();
        return;
    }
    if (m_topZone) {
        constexpr int kTopCount = static_cast<int>(TopButton::Count);
        const bool l = in.isDown(B::DLeft) || (in.isDown(B::LStickL) || in.isDown(B::RStickL));
        const bool r = in.isDown(B::DRight) || (in.isDown(B::LStickR) || in.isDown(B::RStickR));
        // Only User, Power and Settings are shown (OmniLaunch-Mod).
        const bool miniPlayer = !m_status.localSong.empty() && !m_status.localPaused; // it leaves while paused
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
        // Play, Options, Settings, Power (OmniLaunch-Mod) and, with it open, Close.
        const bool empty = m_catalog.count() == 0;
        const int last = canCloseChosen() ? 4 : 3;
        if (m_panelIndex > last)
            m_panelIndex = 0; // it closed
        if (empty && m_panelIndex < 2)
            m_panelIndex = 2; // no card: only Settings and Power
        const bool l = in.isDown(B::DLeft) || (in.isDown(B::LStickL) || in.isDown(B::RStickL));
        const bool r = in.isDown(B::DRight) || (in.isDown(B::LStickR) || in.isDown(B::RStickR));
        if (l && m_panelIndex > (empty ? 2 : 0)) { --m_panelIndex; m_audio.playSfx(Sfx::Navigate); }
        if (r && m_panelIndex < last) {
            ++m_panelIndex;
            m_audio.playSfx(Sfx::Navigate);
        } else if (r && layout::isList() && !empty) { // the list is at their right
            m_panelZone = false;
            m_audio.playSfx(Sfx::Navigate);
            return;
        }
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
    const bool list = layout::isList(); // it goes up and down, and the buttons are at its left
    if (list ? in.isDown(B::DLeft) || in.isDown(B::LStickL) || in.isDown(B::RStickL)
             : in.isDown(B::DDown) || in.isDown(B::LStickD) || in.isDown(B::RStickD)) {
        m_panelZone = true;
        m_panelIndex = m_catalog.count() > 0 ? 0 : 2;
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    if (!list && (in.isDown(B::DUp) || in.isDown(B::LStickU) || in.isDown(B::RStickU))) {
        // Up never leaves the row (OmniLaunch-Mod): the top bar is reached by
        // touch only (the song island), so a stick nudged up while scrolling
        // no longer jumps there. L + R opens the player.
        return;
    }
    const auto held = [&in](B a, B b, B c) { return in.isHeld(a) || in.isHeld(b) || in.isHeld(c); };
    const bool left = list ? held(B::DUp, B::LStickU, B::RStickU) : held(B::DLeft, B::LStickL, B::RStickL);
    const bool right = list ? held(B::DDown, B::LStickD, B::RStickD) : held(B::DRight, B::LStickR, B::RStickR);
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
    DebugLog::log("[cards] game card inserted: %016llX", static_cast<unsigned long long>(id));
}

// Inserted game cards now, against the last look: a new one is focused.
void CardsHomeActivity::beginReflow(const std::vector<std::uint64_t>& before) {
    const auto after = m_catalog.pageIds();
    if (after == before || before.empty())
        return;
    m_reflowOff.clear();
    m_reflowNew.clear();
    m_reflowShift = 0.f;
    m_reflowGrow = 0;
    for (std::size_t i = 0; i < after.size(); ++i) {
        const auto it = std::find(before.begin(), before.end(), after[i]);
        if (it == before.end())
            m_reflowNew.push_back(after[i]);
        else if (static_cast<std::size_t>(it - before.begin()) != i)
            m_reflowOff[after[i]] = static_cast<float>(it - before.begin()) - static_cast<float>(i);
    }
    m_reflowAt = m_time;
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
                m_cardSeats[id] = CardSeat{false, 0.f, -10.f}; // also the first time it is seen: it comes in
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
    // Taken out: one sound, also for a card with several games. Not when the
    // copy of that card just ended, which changes its record.
    const bool out = !firstLoad && std::any_of(m_insertedCards.begin(), m_insertedCards.end(), [&now](std::uint64_t id) {
        return std::find(now.begin(), now.end(), id) == now.end();
    });
    if (out || m_gameCardFocus)
        for (const auto& a : m_catalog.all())
            if (a.isGameCard())
                DebugLog::log("[cards] game card %016llX flags=%08X in=%d opens=%d", static_cast<unsigned long long>(a.titleId),
                              a.viewFlags, a.isGameCardInserted(), a.canLaunch());
    const bool pulled = out && !cartInstallActive() && m_time - m_cartInstalledAt > 15.f;
    if (pulled) // it pops out of its tile, with the sound (2.9)
        for (auto id : m_insertedCards)
            if (std::find(now.begin(), now.end(), id) == now.end())
                m_cardSeats.try_emplace(id, CardSeat{true, 1.f, -10.f}).first->second.outAt = m_calm;
    if (pulled && m_time - m_usbLeftSoundAt > 3.f &&
        !m_lock.isLocked() && !m_launching && !m_leaving) {
        m_usbLeftSoundAt = m_time;
        playCartSound(false);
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

} // namespace cards
