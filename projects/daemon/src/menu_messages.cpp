// Talking with the menu and the system: notices, the HOME button, battery,
// applet messages and the commands the menu sends.
#include "daemon_state.hpp"

namespace switchu::daemon::core {

// Diagnostic monotonic ticks, daemon lifetime only; zero means not observed.
static uint64_t g_diagLastWakeTick = 0;
static uint32_t g_diagWakeCount = 0;
static uint32_t g_menuReadySerial = 0;       // last menu start that reported ready
static smi::MenuClosingArgs g_lastMenuClosingTrace{};
static uint64_t g_lastMenuClosingReceiveTick = 0;
static uint8_t g_lastBatteryPercent = 0xFF;
static PsmChargerType g_lastChargerType = (PsmChargerType)0xFF;


static uint64_t tickDeltaUs(uint64_t start, uint64_t end) {
    if (start == 0 || end == 0 || end < start)
        return 0;
    return armTicksToNs(end - start) / 1'000ULL;
}

smi::SystemStatus buildSystemStatus(
    smi::MenuTransitionReason reason,
    uint64_t originTick) {
    smi::SystemStatus st{};
    st.suspended_app_id = daemon::app::suspendedTitleId();
    st.app_running = daemon::app::isRunning();
    st.transition_origin_tick = originTick;
    st.transition_reason = reason;
    if (g_guard.stage == switchu::boot_guard::Stage::Safe) {
        st.boot_flags |= smi::kStatusFlagSafeMode;
        // Only a menu launch consumes the notice (a status query does not), and it
        // is repeated until a safe-mode run has proven healthy, so a menu that dies
        // before showing it does not swallow the explanation.
        if (!g_guardNoticeSent && reason != smi::MenuTransitionReason::Unknown)
            st.boot_flags |= smi::kStatusFlagSafeModeNotice;
    }
    return st;
}

void pushNotification(smi::MenuMessage msg,
                      uint64_t app_id,
                      uint32_t payload) {
    if (!daemon::menu_la::isActive()) return;
    smi::DaemonNotification notif{};
    notif.magic   = smi::kNotifyMagic;
    notif.msg     = msg;
    notif.app_id  = app_id;
    notif.payload = payload;
    AppletStorage st;
    if (R_SUCCEEDED(appletCreateStorage(&st, sizeof(notif)))) {
        Result rc = appletStorageWrite(&st, 0, &notif, sizeof(notif));
        if (R_SUCCEEDED(rc)) {
            switchu::FileLog::log("[notify] push msg=%u", (unsigned)msg);
            daemon::menu_la::pushStorage(&st);
        } else {
            appletStorageClose(&st);
            switchu::FileLog::log("[notify] write FAIL: 0x%X msg=%u", rc, (unsigned)msg);
        }
    } else {
        switchu::FileLog::log("[notify] push FAIL (alloc) msg=%u", (unsigned)msg);
    }
}

bool queryBatteryStatus(uint8_t& percent, PsmChargerType& chargerType) {
    if (!g_psmReady)
        return false;

    u32 charge = 100;
    Result chargeRc = psmGetBatteryChargePercentage(&charge);
    if (R_FAILED(chargeRc)) {
        switchu::FileLog::log("[battery] psmGetBatteryChargePercentage FAIL: 0x%X", chargeRc);
        return false;
    }

    PsmChargerType ct = PsmChargerType_Unconnected;
    Result chargerRc = psmGetChargerType(&ct);
    if (R_FAILED(chargerRc)) {
        switchu::FileLog::log("[battery] psmGetChargerType FAIL: 0x%X", chargerRc);
        ct = PsmChargerType_Unconnected;
    }

    if (charge > 100)
        charge = 100;
    percent = static_cast<uint8_t>(charge);
    chargerType = ct;
    return true;
}

void pushBatteryStatusNotification(bool force) {
    if (!daemon::menu_la::isActive())
        return;

    uint8_t percent = 0;
    PsmChargerType chargerType = PsmChargerType_Unconnected;
    if (!queryBatteryStatus(percent, chargerType))
        return;

    if (!force && percent == g_lastBatteryPercent && chargerType == g_lastChargerType)
        return;

    g_lastBatteryPercent = percent;
    g_lastChargerType = chargerType;

    const uint32_t payload = smi::makeBatteryPayload(percent, static_cast<uint32_t>(chargerType));
    switchu::FileLog::log("[battery] notify percent=%u charger=%u",
                          (unsigned)percent,
                          (unsigned)chargerType);
    pushNotification(smi::MenuMessage::BatteryStatusChanged, 0, payload);
}

static void logHomeState(const char* source, const char* stage) {
    switchu::FileLog::log("[%s] HOME %s: appRunning=%d appFg=%d suspended=0x%016lX menuHolder=%d menuActive=%d fgApplet=%d",
                          source, stage,
                          daemon::app::isRunning() ? 1 : 0,
                          daemon::app::hasForeground() ? 1 : 0,
                          daemon::app::suspendedTitleId(),
                          daemon::menu_la::hasHolder() ? 1 : 0,
                          daemon::menu_la::isActive() ? 1 : 0,
                          g_foregroundAppletActive ? 1 : 0);
}

bool takeForegroundFromRunningApp(const char* source) {
    if (!daemon::app::isRunning() || !daemon::app::hasForeground())
        return true;

    Result unlockRc = appletUnlockForeground();
    switchu::FileLog::log("[%s] UnlockForeground rc=0x%X", source, unlockRc);
    Result fgRc = appletRequestToGetForeground();
    switchu::FileLog::log("[%s] RequestToGetForeground rc=0x%X", source, fgRc);
    if (R_FAILED(fgRc))
        return false;

    daemon::app::onHomeSuspend();
    return true;
}

static void openMenuFromHome(const char* source) {
    const uint64_t homeTick = armGetSystemTick();
    const auto elapsedMs = [homeTick](uint64_t previous) -> long long {
        if (previous == 0 || homeTick < previous)
            return -1;
        return static_cast<long long>(armTicksToNs(homeTick - previous) / 1000000ULL);
    };
    switchu::FileLog::log("[diag-home] tick=%llu freq=%llu since_wake_ms=%lld since_sleep_request_ms=%lld wake_count=%u running=%d foreground=%d suspended=0x%016lX guard_stage=%u guard_fast=%u guard_safe_fast=%u",
                          (unsigned long long)homeTick, (unsigned long long)armGetSystemTickFreq(),
                          elapsedMs(g_diagLastWakeTick), elapsedMs(g_diagLastSleepTick), g_diagWakeCount,
                          daemon::app::isRunning() ? 1 : 0, daemon::app::hasForeground() ? 1 : 0,
                          daemon::app::suspendedTitleId(), static_cast<unsigned>(g_guard.stage),
                          g_guard.fastExits, g_guard.safeFastExits);
    logHomeState(source, "request");
    cancelViewPolling("home");

    if (daemon::app::isRunning() && daemon::app::hasForeground() && homebrewClosesOnHome()) {
        // OmniLaunch-Mod: a suspended RetroArch keeps the console busy and the
        // menu could not start before the watchdog gave up (10 s). HOME asks it
        // to close instead: it saves the game on the way out (auto save state,
        // passed by the loader) and the menu opens once it has exited; opening
        // the ROM again continues from there.
        switchu::FileLog::log("[%s] HOME in a homebrew: asking it to close", source);
        const Result rc = daemon::app::beginTerminate();
        if (R_SUCCEEDED(rc))
            return;
        switchu::FileLog::log("[%s] homebrew close request failed rc=0x%X; suspending instead", source, rc);
    }
    if (daemon::app::isRunning() && daemon::app::hasForeground()) {
        if (!takeForegroundFromRunningApp(source)) {
            switchu::FileLog::log("[%s] HOME aborted: foreground request failed", source);
            return;
        }
        // Forwarders and homebrew run as applications stay suspended like games.
        // The menu-ready watchdog resumes the suspended application if HOME
        // cannot initialize; it does not close a title without player consent.
        const auto status = buildSystemStatus(smi::MenuTransitionReason::HomeRequest,
                                              homeTick);
        switchu::FileLog::log("[%s] HOME launching MainMenu status.running=%d suspended=0x%016lX",
                              source, status.app_running ? 1 : 0, status.suspended_app_id);
        Result menuRc = daemon::menu_la::launch(smi::MenuStartMode::MainMenu, status);
        switchu::FileLog::log("[%s] HOME MainMenu launch rc=0x%X", source, menuRc);
        if (R_SUCCEEDED(menuRc)) {
            g_appCatalogRefreshDelay = 200;
            g_menuReadyWatchSerial = daemon::menu_la::startSerial();
            g_menuReadyWatchTick = armGetSystemTick();
        }
        logHomeState(source, "after");
        return;
    }

    if (daemon::menu_la::isActive()) {
        switchu::FileLog::log("[%s] HOME forwarding HomeRequest to active menu", source);
        pushNotification(smi::MenuMessage::HomeRequest);
    } else if (g_foregroundAppletActive) {
        switchu::FileLog::log("[%s] HOME requested while foreground applet active", source);
        g_pendingForegroundAppletHome = true;
    } else {
        switchu::FileLog::log("[%s] HOME no app/menu active; launching MainMenu", source);
        Result menuRc = daemon::menu_la::launch(
            smi::MenuStartMode::MainMenu,
            buildSystemStatus(smi::MenuTransitionReason::HomeRequest, homeTick));
        switchu::FileLog::log("[%s] HOME MainMenu launch rc=0x%X", source, menuRc);
        if (R_SUCCEEDED(menuRc))
            g_appCatalogRefreshDelay = 80;
    }
}

void handleGeneralChannel() {
    AppletStorage st;
    if (R_FAILED(appletPopFromGeneralChannel(&st))) return;

    struct SamsHeader {
        u32 magic;
        u32 version;
        u32 msg;
        u32 reserved;
    } hdr = {};

    s64 sz = 0;
    appletStorageGetSize(&st, &sz);
    if (sz > 0)
        appletStorageRead(&st, 0, &hdr, (size_t)sz < sizeof(hdr) ? (size_t)sz : sizeof(hdr));
    appletStorageClose(&st);

    if (hdr.magic != 0x534D4153) return;

    switchu::FileLog::log("[sams] msg=%u", hdr.msg);
    switch (hdr.msg) {
        case 2:
        switchu::FileLog::log("[sams] -> Home");
        openMenuFromHome("sams");
        break;
        case 3:
        // Ronda 80: Prisma's overlay also passes on what the HOME may get by
        // itself (the power button with the menu in front, heat, battery):
        // the second request of the same press finds the sleep under way.
        if (g_asleep && armTicksToNs(armGetSystemTick() - g_diagLastSleepTick) < 5'000'000'000ULL) {
            switchu::FileLog::log("[sams] -> Sleep: already going to sleep");
            break;
        }
        switchu::FileLog::log("[sams] -> Sleep");
        // With a game in front the power button arrives here, not as an
        // applet message (console log 2026-12-16): same road as the others.
        requestSleep("sams-sleep");
        break;
        case 5:
        switchu::FileLog::log("[sams] -> Shutdown");
        startPowerSequence("sams-shutdown", smi::SystemMessage::Shutdown);
        break;
        case 6:
        switchu::FileLog::log("[sams] -> Reboot");
        startPowerSequence("sams-reboot", smi::SystemMessage::Reboot);
        break;
    }
}

void handleAppletMessages() {
    u32 msg = 0;
    Result rc = appletGetMessage(&msg);
    if (R_FAILED(rc))
        return;

    switchu::FileLog::log("[ae] msg=%u", msg);
    switch (msg) {
        case 1:
        switchu::FileLog::log("[ae] -> ChangeIntoForeground");
        break;

        case 2:
        // AppletMessage_ChangeIntoBackground: another foreground participant is
        // taking over. The menu no longer stays alive in a hidden suspended
        // state, so there is no extra holder to clean up here.
        switchu::FileLog::log("[ae] -> ChangeIntoBackground");
        break;

        case 20:
        if (g_sleepPendingTick != 0)
            break; // about to sleep: HOME has nothing to do
        if (g_asleep) {
            // HOME was the button that woke the console, and its message came
            // before the wake one: the lock screen goes first, not the HOME.
            g_asleep = false;
            if (daemon::app::isRunning() && !daemon::menu_la::isActive()) {
                if (wakesToGame())
                    break; // the wake message, right behind, resumes the game
                if (openMenuForWakeLock())
                    break;
            }
        }
        openMenuFromHome("ae");
        break;

        case 30:
        case 31: {
            // OperationModeChanged / PerformanceModeChanged — dock or undock.
            // Nothing acted on these before, and an undock while the menu was
            // up has been observed to wedge the whole console. The framebuffer
            // is a fixed 1280x720 in both modes so there is no swapchain to
            // rebuild here; this records the mode and confirms whether the
            // daemon loop is still alive on the other side of the transition.
            const u8 opMode   = appletGetOperationMode();
            const u32 perfMode = appletGetPerformanceMode();
            switchu::FileLog::log("[ae] -> %s mode: operation=%u performance=%u menuActive=%d appRunning=%d",
                                  msg == 30 ? "OperationModeChanged" : "PerformanceModeChanged",
                                  (unsigned)opMode, (unsigned)perfMode,
                                  daemon::menu_la::isActive() ? 1 : 0,
                                  daemon::app::isRunning() ? 1 : 0);
            // The apm configuration the dock change produced (docked units
            // have reset to RCM while idle on the dock; this says which
            // profile was live).
            logPerformanceConfiguration(msg == 30 ? "operation-mode" : "performance-mode");
            // Flush immediately: if the console wedges right after this, the
            // buffered tail would never reach the SD card.
            switchu::FileLog::flush();
            break;
        }

        case 22:
        case 27:
        case 28:
        case 29:
        case 32: {
            const char* source =
                msg == 22 ? "ae-power-button-short" :
                msg == 27 ? "ae-high-temperature" :
                msg == 28 ? "ae-low-battery" :
                msg == 29 ? "ae-auto-power-down" :
                            "ae-cec-standby";
            // Ronda 80: the same press may also come from Prisma's overlay.
            if (g_asleep && armTicksToNs(armGetSystemTick() - g_diagLastSleepTick) < 5'000'000'000ULL) {
                switchu::FileLog::log("[ae] -> Sleep source=%s: already going to sleep", source);
                break;
            }
            switchu::FileLog::log("[ae] -> Sleep source=%s msg=%u", source, msg);
            // Heat and an empty battery do not wait for anything.
            if (msg == 27 || msg == 28)
                startSleepSequence(source);
            else
                requestSleep(source);
            break;
        }

        case 26:
        g_sleepPendingTick = 0;
        g_asleep = false;
        g_diagLastWakeTick = armGetSystemTick();
        ++g_diagWakeCount;
        switchu::FileLog::log("[diag-wake] tick=%llu count=%u running=%d foreground=%d suspended=0x%016lX",
                              (unsigned long long)g_diagLastWakeTick, g_diagWakeCount,
                              daemon::app::isRunning() ? 1 : 0, daemon::app::hasForeground() ? 1 : 0,
                              daemon::app::suspendedTitleId());
        switchu::FileLog::log("[ae] -> Wakeup");
        g_batteryRefreshPending.store(true);
        if (daemon::app::isRunning() && !daemon::menu_la::isActive()) {
            // OmniLaunch-Mod: show the HOME lock screen first (as the stock
            // HOME menu does); unlocking it resumes the title. Plain resume
            // is the fallback when the menu cannot be opened.
            if (wakesToGame() || !openMenuForWakeLock()) {
                Result rc = daemon::app::resume();
                if (R_FAILED(rc)) {
                    switchu::FileLog::log("[ae] wake resume FAIL: 0x%X", rc);
                    appletRequestToGetForeground();
                }
            }
        } else {
            appletRequestToGetForeground();
        }
        if (daemon::menu_la::isActive()) {
            pushNotification(smi::MenuMessage::WakeUp);
            const bool ready = daemon::menu_la::startSerial() == g_menuReadySerial;
            switchu::FileLog::log("[wake] menu %s", ready ? "already open" : "still starting");
            if (!ready && g_menuReadyWatchTick == 0) {
                // It slept while starting: watch it again from here.
                g_menuReadyWatchSerial = daemon::menu_la::startSerial();
                g_menuReadyWatchTick = armGetSystemTick();
            }
        } else if (!daemon::app::isRunning()) {
            daemon::menu_la::launch(
                smi::MenuStartMode::MainMenu,
                buildSystemStatus(smi::MenuTransitionReason::WakeRecovery,
                                  armGetSystemTick()));
        }
        break;
    }
}

static void logMenuReadyTrace(const smi::MenuReadyArgs& ready, uint64_t receiveTick) {
    const auto& launch = daemon::menu_la::launchTrace();
    if (launch.menuReadyReceiveTick != 0) {
        // Second MenuReady of this menu process: a live frontend switch. The
        // launch timings above it belong to the start of the process.
        daemon::menu_la::markSwitchCreateStart(ready.activity_create_start_tick);
        switchu::FileLog::log(
            "[trace-switch-ready] oncreate_us=%llu ready_ipc_us=%llu catalog=%u",
            (unsigned long long)tickDeltaUs(ready.activity_create_start_tick, ready.activity_create_end_tick),
            (unsigned long long)tickDeltaUs(ready.command_send_tick, receiveTick),
            ready.catalog_count);
        return;
    }
    daemon::menu_la::markMenuReady(receiveTick);
    switchu::FileLog::log(
        "[trace-return-ready] reason=%u origin_to_holder_us=%llu prepare_us=%llu registration_us=%llu create_us=%llu holder_start_us=%llu holder_to_main_us=%llu ready_ipc_us=%llu origin_to_ready_us=%llu cores=%u/%u catalog=%u",
        static_cast<unsigned>(launch.reason),
        (unsigned long long)tickDeltaUs(launch.originTick, launch.holderStartEndTick),
        (unsigned long long)tickDeltaUs(launch.prepareStartTick, launch.holderStartCallTick),
        (unsigned long long)tickDeltaUs(launch.registrationStartTick, launch.registrationEndTick),
        (unsigned long long)tickDeltaUs(launch.createStartTick, launch.createEndTick),
        (unsigned long long)tickDeltaUs(launch.holderStartCallTick, launch.holderStartEndTick),
        (unsigned long long)tickDeltaUs(launch.holderStartEndTick, ready.menu_main_tick),
        (unsigned long long)tickDeltaUs(ready.command_send_tick, receiveTick),
        (unsigned long long)tickDeltaUs(launch.originTick, receiveTick),
        ready.menu_main_core,
        ready.activity_core,
        ready.catalog_count);
    switchu::FileLog::log(
        "[trace-return-init] reason=%u main_to_init_us=%llu gpu_us=%llu renderer_us=%llu blank_us=%llu oncreate_us=%llu",
        static_cast<unsigned>(launch.reason),
        (unsigned long long)tickDeltaUs(ready.menu_main_tick, ready.initialize_start_tick),
        (unsigned long long)tickDeltaUs(ready.initialize_start_tick, ready.gpu_ready_tick),
        (unsigned long long)tickDeltaUs(ready.gpu_ready_tick, ready.renderer_ready_tick),
        (unsigned long long)tickDeltaUs(ready.renderer_ready_tick, ready.blank_frame_tick),
        (unsigned long long)tickDeltaUs(ready.activity_create_start_tick, ready.activity_create_end_tick));
}

static void logMenuFirstFrameTrace(const smi::MenuFirstFrameArgs& first,
                                   uint64_t receiveTick) {
    const auto& launch = daemon::menu_la::launchTrace();
    if (launch.firstFrameTick != 0) {
        switchu::FileLog::log(
            "[trace-switch-frame] create_to_frame_us=%llu frame_ipc_us=%llu image_kib=%llu catalog=%u",
            (unsigned long long)(launch.switchCreateStartTick
                                     ? tickDeltaUs(launch.switchCreateStartTick, first.first_frame_tick) : 0),
            (unsigned long long)tickDeltaUs(first.first_frame_tick, receiveTick),
            (unsigned long long)(first.image_memory_bytes / 1024ULL),
            first.catalog_count);
        return;
    }
    daemon::menu_la::markFirstFrame(first.first_frame_tick ? first.first_frame_tick : receiveTick);
    switchu::FileLog::log(
        "[trace-return-frame] reason=%u origin_to_frame_us=%llu ready_to_frame_us=%llu input_to_frame_us=%llu frame_ipc_us=%llu image_kib=%llu core=%u catalog=%u",
        static_cast<unsigned>(launch.reason),
        (unsigned long long)tickDeltaUs(launch.originTick, first.first_frame_tick),
        (unsigned long long)tickDeltaUs(launch.menuReadyReceiveTick, first.first_frame_tick),
        (unsigned long long)tickDeltaUs(first.first_input_tick, first.first_frame_tick),
        (unsigned long long)tickDeltaUs(first.first_frame_tick, receiveTick),
        (unsigned long long)(first.image_memory_bytes / 1024ULL),
        first.core,
        first.catalog_count);
}

static void logMenuExitTrace(uint64_t holderFinishedTick) {
    const auto& closing = g_lastMenuClosingTrace;
    switchu::FileLog::log(
        "[trace-menu-exit] shutdown_to_drain_us=%llu gpu_drain_us=%llu destroy_to_cancel_us=%llu cancel_to_workers_us=%llu workers_to_state_us=%llu state_to_http_us=%llu http_to_bt_us=%llu bt_to_closecmd_us=%llu closecmd_ipc_us=%llu closecmd_to_holder_us=%llu core=%u",
        (unsigned long long)tickDeltaUs(closing.shutdown_start_tick, closing.gpu_drain_end_tick),
        (unsigned long long)tickDeltaUs(closing.gpu_drain_start_tick, closing.gpu_drain_end_tick),
        (unsigned long long)tickDeltaUs(closing.on_destroy_start_tick, closing.http_cancel_done_tick),
        (unsigned long long)tickDeltaUs(closing.http_cancel_done_tick, closing.worker_drain_done_tick),
        (unsigned long long)tickDeltaUs(closing.worker_drain_done_tick, closing.state_persist_done_tick),
        (unsigned long long)tickDeltaUs(closing.state_persist_done_tick, closing.http_shutdown_done_tick),
        (unsigned long long)tickDeltaUs(closing.http_shutdown_done_tick, closing.bluetooth_done_tick),
        (unsigned long long)tickDeltaUs(closing.bluetooth_done_tick, closing.command_send_tick),
        (unsigned long long)tickDeltaUs(closing.command_send_tick, g_lastMenuClosingReceiveTick),
        (unsigned long long)tickDeltaUs(closing.command_send_tick, holderFinishedTick),
        closing.core);
}

void logApplicationLaunchTrace(const Action& action,
                               const daemon::app::LaunchTiming& timing,
                               uint64_t holderFinishedTick) {
    const auto& trace = action.transition;
    const auto& preflight = timing.preflight;
    switchu::FileLog::log(
        "[trace-preflight] title=0x%016lX activation_to_send_us=%llu ipc_us=%llu work_us=%llu touch_us=%llu saves_us=%llu lead_us=%llu tail_us=%llu end_to_action_us=%llu attempted=%d complete=%d cache_hit=%d reject=%u core=%u",
        action.title_id,
        (unsigned long long)tickDeltaUs(trace.activation_tick, trace.preflight_send_tick),
        (unsigned long long)tickDeltaUs(preflight.requestSendTick, preflight.commandReceiveTick),
        (unsigned long long)tickDeltaUs(preflight.workStartTick, preflight.workEndTick),
        (unsigned long long)tickDeltaUs(preflight.touchStartTick, preflight.touchEndTick),
        (unsigned long long)tickDeltaUs(preflight.saveStartTick, preflight.saveEndTick),
        (unsigned long long)tickDeltaUs(preflight.workEndTick, trace.command_send_tick),
        (unsigned long long)tickDeltaUs(trace.command_send_tick, preflight.workEndTick),
        (unsigned long long)tickDeltaUs(preflight.workEndTick, timing.actionStartTick),
        preflight.attempted ? 1 : 0,
        preflight.complete ? 1 : 0,
        preflight.cacheHit ? 1 : 0,
        static_cast<unsigned>(preflight.rejectReason),
        preflight.core);
    switchu::FileLog::log(
        "[trace-launch] title=0x%016lX activation_to_user_us=%llu user_to_animation_us=%llu recency_total_us=%llu animation_to_commit_us=%llu activation_to_command_us=%llu command_ipc_us=%llu command_to_holder_us=%llu holder_to_action_us=%llu command_to_foreground_us=%llu activation_to_foreground_us=%llu core=%u",
        action.title_id,
        (unsigned long long)tickDeltaUs(trace.activation_tick, trace.user_selected_tick),
        (unsigned long long)tickDeltaUs(trace.user_selected_tick, trace.animation_complete_tick),
        (unsigned long long)tickDeltaUs(trace.recency_submit_tick, trace.recency_commit_complete_tick),
        (unsigned long long)tickDeltaUs(trace.animation_complete_tick, trace.recency_commit_complete_tick),
        (unsigned long long)tickDeltaUs(trace.activation_tick, trace.command_send_tick),
        (unsigned long long)tickDeltaUs(trace.command_send_tick, action.commandReceivedTick),
        (unsigned long long)tickDeltaUs(trace.command_send_tick, holderFinishedTick),
        (unsigned long long)tickDeltaUs(holderFinishedTick, timing.actionStartTick),
        (unsigned long long)tickDeltaUs(trace.command_send_tick, timing.foregroundEndTick),
        (unsigned long long)tickDeltaUs(trace.activation_tick, timing.foregroundEndTick),
        timing.core);
    switchu::FileLog::log(
        "[trace-launch-phases] title=0x%016lX previous_close_us=%llu touch_us=%llu saves_us=%llu create_us=%llu launch_parameter_us=%llu start_us=%llu foreground_us=%llu",
        action.title_id,
        (unsigned long long)tickDeltaUs(timing.previousExitRequestTick, timing.previousJoinedTick),
        (unsigned long long)tickDeltaUs(timing.touchStartTick, timing.touchEndTick),
        (unsigned long long)tickDeltaUs(timing.saveStartTick, timing.saveEndTick),
        (unsigned long long)tickDeltaUs(timing.createStartTick, timing.createEndTick),
        (unsigned long long)tickDeltaUs(timing.createEndTick, timing.startStartTick),
        (unsigned long long)tickDeltaUs(timing.startStartTick, timing.startEndTick),
        (unsigned long long)tickDeltaUs(timing.foregroundStartTick, timing.foregroundEndTick));
    switchu::FileLog::log(
        "[trace-save] title=0x%016lX account_us=%llu device_us=%llu temporary_us=%llu cache_us=%llu bcat_us=%llu total_us=%llu",
        action.title_id,
        (unsigned long long)armTicksToNs(timing.accountSaveTicks) / 1'000ULL,
        (unsigned long long)armTicksToNs(timing.deviceSaveTicks) / 1'000ULL,
        (unsigned long long)armTicksToNs(timing.temporarySaveTicks) / 1'000ULL,
        (unsigned long long)armTicksToNs(timing.cacheSaveTicks) / 1'000ULL,
        (unsigned long long)armTicksToNs(timing.bcatSaveTicks) / 1'000ULL,
        (unsigned long long)tickDeltaUs(timing.saveStartTick, timing.saveEndTick));
    switchu::FileLog::log(
        "[trace-save-state] title=0x%016lX account=%s account_open_rc=0x%X account_create_rc=0x%X device=%s device_open_rc=0x%X device_create_rc=0x%X temporary=%s temporary_open_rc=0x%X temporary_create_rc=0x%X cache=%s cache_open_rc=0x%X cache_create_rc=0x%X bcat=%s bcat_open_rc=0x%X bcat_create_rc=0x%X",
        action.title_id,
        daemon::app::saveEnsureOutcomeName(timing.accountSaveEnsure.outcome),
        timing.accountSaveEnsure.openRc, timing.accountSaveEnsure.createRc,
        daemon::app::saveEnsureOutcomeName(timing.deviceSaveEnsure.outcome),
        timing.deviceSaveEnsure.openRc, timing.deviceSaveEnsure.createRc,
        daemon::app::saveEnsureOutcomeName(timing.temporarySaveEnsure.outcome),
        timing.temporarySaveEnsure.openRc, timing.temporarySaveEnsure.createRc,
        daemon::app::saveEnsureOutcomeName(timing.cacheSaveEnsure.outcome),
        timing.cacheSaveEnsure.openRc, timing.cacheSaveEnsure.createRc,
        daemon::app::saveEnsureOutcomeName(timing.bcatSaveEnsure.outcome),
        timing.bcatSaveEnsure.openRc, timing.bcatSaveEnsure.createRc);
    logMenuExitTrace(holderFinishedTick);
}

void logApplicationResumeTrace(const Action& action,
                               const daemon::app::ResumeTiming& timing,
                               uint64_t holderFinishedTick) {
    const auto& trace = action.transition;
    switchu::FileLog::log(
        "[trace-resume] title=0x%016lX activation_to_animation_us=%llu activation_to_command_us=%llu command_ipc_us=%llu command_to_holder_us=%llu holder_to_action_us=%llu unlock_us=%llu unlock_rc=0x%X foreground_us=%llu activation_to_foreground_us=%llu core=%u",
        action.title_id,
        (unsigned long long)tickDeltaUs(trace.activation_tick, trace.animation_complete_tick),
        (unsigned long long)tickDeltaUs(trace.activation_tick, trace.command_send_tick),
        (unsigned long long)tickDeltaUs(trace.command_send_tick, action.commandReceivedTick),
        (unsigned long long)tickDeltaUs(trace.command_send_tick, holderFinishedTick),
        (unsigned long long)tickDeltaUs(holderFinishedTick, timing.actionStartTick),
        (unsigned long long)tickDeltaUs(timing.unlockStartTick, timing.unlockEndTick),
        timing.unlockResult,
        (unsigned long long)tickDeltaUs(timing.foregroundStartTick, timing.foregroundEndTick),
        (unsigned long long)tickDeltaUs(trace.activation_tick, timing.foregroundEndTick),
        timing.core);
    logMenuExitTrace(holderFinishedTick);
}

void processMenuStorage(AppletStorage& st) {
    smi::StorageReader reader(st);
    if (!reader.valid()) return;

    auto msg = reader.systemMessage();
    const uint64_t commandReceiveTick = armGetSystemTick();
    switchu::FileLog::log("[smi] command=%u", (u32)msg);

    switch (msg) {
    case smi::SystemMessage::PrepareApplication: {
        const auto args = reader.pop<smi::PrepareAppArgs>();
        AccountUid uid{};
        std::memcpy(&uid, args.user_uid, sizeof(uid));
        switchu::daemon::mem::snapshot("prepare-app");
        daemon::app::prepare(args.title_id, uid, args.request_send_tick,
                             commandReceiveTick);
        break;
    }

    case smi::SystemMessage::LaunchApplication:
#ifdef SWITCHU_PREFLIGHT_EDGE_TEST
    case smi::SystemMessage::DiagnosticLaunchFailure:
#endif
    {
        auto args = reader.pop<smi::LaunchAppArgs>();
        Action action{};
        action.type = ActionType::LaunchApplication;
        action.title_id = args.title_id;
        std::memcpy(&action.uid, args.user_uid, sizeof(action.uid));
        action.transition = args.trace;
        action.commandReceivedTick = commandReceiveTick;
#ifdef SWITCHU_PREFLIGHT_EDGE_TEST
        action.injectLaunchFailure =
            msg == smi::SystemMessage::DiagnosticLaunchFailure;
#endif
        g_lastMenuClosingTrace = {};
        g_lastMenuClosingReceiveTick = 0;
        g_actionQueue.push_back(action);
#ifdef SWITCHU_PREFLIGHT_EDGE_TEST
        if (action.injectLaunchFailure) {
            switchu::FileLog::log(
                "[diagnostic-preflight-edge] queued synthetic create failure title=0x%016lX (actions=%zu)",
                args.title_id, g_actionQueue.size());
            break;
        }
#endif
        switchu::FileLog::log("[smi] queued launch 0x%016lX (actions=%zu)", args.title_id, g_actionQueue.size());
        break;
    }

    case smi::SystemMessage::ResumeApplication:
#ifdef SWITCHU_RESUME_FAILURE_TEST
    case smi::SystemMessage::DiagnosticResumeFailure:
#endif
    {
        auto args = reader.pop<smi::ResumeAppArgs>();
        Action action{};
        action.type = ActionType::ResumeApplication;
        action.title_id = daemon::app::suspendedTitleId();
        action.transition = args.trace;
        action.commandReceivedTick = commandReceiveTick;
#ifdef SWITCHU_RESUME_FAILURE_TEST
        action.injectResumeForegroundFailure =
            msg == smi::SystemMessage::DiagnosticResumeFailure;
#endif
        g_lastMenuClosingTrace = {};
        g_lastMenuClosingReceiveTick = 0;
        g_actionQueue.push_back(action);
#ifdef SWITCHU_RESUME_FAILURE_TEST
        if (action.injectResumeForegroundFailure) {
            switchu::FileLog::log(
                "[diagnostic-resume] queued synthetic foreground failure title=0x%016lX (actions=%zu)",
                action.title_id, g_actionQueue.size());
            break;
        }
#endif
        switchu::FileLog::log("[smi] queued resume (actions=%zu)", g_actionQueue.size());
        break;
    }

    case smi::SystemMessage::TerminateApplication: {
        const bool hadRunningApplication = daemon::app::isRunning();
        const Result result = daemon::app::beginTerminate();
        if (R_FAILED(result)) {
            switchu::FileLog::log("[smi] begin terminate FAIL: 0x%X", result);
        } else if (!hadRunningApplication) {
            pushNotification(smi::MenuMessage::ApplicationExited);
        }
        break;
    }
#ifdef SWITCHU_TERMINATION_QUEUE_TEST
    case smi::SystemMessage::DiagnosticTerminateHold: {
        switchu::FileLog::log("[diagnostic] command terminate sleep-wake");
        const Result result = daemon::app::beginTerminate(
            daemon::app::TerminateDiagnosticMode::HoldForSleepWake);
        if (R_FAILED(result))
            switchu::FileLog::log("[diagnostic] begin sleep-wake terminate FAIL: 0x%X", result);
        break;
    }

    case smi::SystemMessage::DiagnosticTerminateForce: {
        switchu::FileLog::log("[diagnostic] command terminate force-at-deadline");
        const Result result = daemon::app::beginTerminate(
            daemon::app::TerminateDiagnosticMode::ForceAtDeadline);
        if (R_FAILED(result))
            switchu::FileLog::log("[diagnostic] begin forced terminate FAIL: 0x%X", result);
        break;
    }
#endif

    case smi::SystemMessage::LaunchAlbum:
        {
            Action action{};
            action.type = ActionType::OpenAlbum;
            g_actionQueue.push_back(action);
        }
        switchu::FileLog::log("[smi] queued album launch (actions=%zu)", g_actionQueue.size());
        break;

    case smi::SystemMessage::LaunchMiiEditor:
        {
            Action action{};
            action.type = ActionType::OpenMiiEditor;
            g_actionQueue.push_back(action);
        }
        switchu::FileLog::log("[smi] queued Mii Editor launch (actions=%zu)", g_actionQueue.size());
        break;

    case smi::SystemMessage::LaunchUserCreator:
        {
            Action action{};
            action.type = ActionType::OpenUserCreator;
            g_actionQueue.push_back(action);
        }
        switchu::FileLog::log("[smi] queued user creator launch (actions=%zu)", g_actionQueue.size());
        break;

    case smi::SystemMessage::RotateLogs:
        // open() closes the current file, renames it to daemon-<timestamp>.log
        // and starts a fresh one. The renamed copy is held by nobody, so it can
        // be read over MTP with the console still running.
        switchu::FileLog::log("[smi] rotating log on request");
        switchu::FileLog::flush();
        switchu::FileLog::open("daemon");
        fsdevCommitDevice("sdmc");
        switchu::FileLog::log("[smi] log rotated");
        break;

    case smi::SystemMessage::LaunchNetConnect:
        {
            Action action{};
            action.type = ActionType::OpenNetConnect;
            g_actionQueue.push_back(action);
        }
        switchu::FileLog::log("[smi] queued NetConnect launch (actions=%zu)", g_actionQueue.size());
        break;

    case smi::SystemMessage::LaunchUserPage: {
        auto args = reader.pop<smi::UserArgs>();
        Action action{};
        action.type = ActionType::OpenUserPage;
        std::memcpy(&action.uid, args.user_uid, sizeof(action.uid));
        g_actionQueue.push_back(action);
        switchu::FileLog::log("[smi] queued User Page launch (actions=%zu)", g_actionQueue.size());
        break;
    }

    case smi::SystemMessage::LaunchControllers:
        {
            Action action{};
            action.type = ActionType::OpenControllers;
            g_actionQueue.push_back(action);
        }
        switchu::FileLog::log("[smi] queued Controller launch (actions=%zu)", g_actionQueue.size());
        break;

    case smi::SystemMessage::LaunchControllerRemapping:
        {
            Action action{};
            action.type = ActionType::OpenControllerRemapping;
            g_actionQueue.push_back(action);
        }
        switchu::FileLog::log("[smi] queued controller remapping (actions=%zu)",
                              g_actionQueue.size());
        break;

    case smi::SystemMessage::LaunchHomebrewApp: {
        auto args = reader.pop<smi::LaunchHomebrewArgs>();
        Action action{};
        action.type = ActionType::LaunchHomebrewApp;
        action.title_id = args.host_title_id;
        action.uid = args.uid;
        action.commandReceivedTick = commandReceiveTick;
        g_actionQueue.push_back(action);
        switchu::FileLog::log("[smi] queued Homebrew App launch (host=0x%016llX, actions=%zu)",
                              (unsigned long long)action.title_id, g_actionQueue.size());
        break;
    }

    case smi::SystemMessage::EnterSleep:
        startSleepSequence("smi-sleep");
        break;

    case smi::SystemMessage::Shutdown:
        startPowerSequence("smi-shutdown", smi::SystemMessage::Shutdown);
        break;

    case smi::SystemMessage::Reboot:
        startPowerSequence("smi-reboot", smi::SystemMessage::Reboot);
        break;

    case smi::SystemMessage::RequestSelfUninstall:
        if (reader.remaining() != 0) {
            switchu::FileLog::log("[uninstall] rejected request with unexpected payload=%zu",
                                  reader.remaining());
            break;
        }
        // The menu wrote and committed the marker before sending this command.
        // Never alter the override while this qlaunch replacement is executing;
        // reboot so the boot-time apply path can do it before a menu is opened.
        switchu::FileLog::log("[uninstall] staged request accepted; rebooting");
        startPowerSequence("smi-self-uninstall", smi::SystemMessage::Reboot);
        break;

    case smi::SystemMessage::LeaveSafeMode:
        if (reader.remaining() != 0) {
            switchu::FileLog::log("[guard] rejected LeaveSafeMode with unexpected payload=%zu",
                                  reader.remaining());
            break;
        }
        // The player's explicit choice. Reboot into a normal start so every
        // component (theme loaders, audio) comes up from the saved config.
        g_guard = switchu::boot_guard::onLeaveSafeMode();
        guardPersist("leave-safe-mode");
        switchu::FileLog::log("[guard] player left safe mode; rebooting into a normal start");
        startPowerSequence("smi-leave-safe-mode", smi::SystemMessage::Reboot);
        break;
    case smi::SystemMessage::RequestForeground:
        appletRequestToGetForeground();
        break;

    case smi::SystemMessage::SetManualDateTime: {
        const auto args = reader.pop<smi::ManualDateTimeArgs>();
        const Result rc = setManualDateTime(args);
        switchu::FileLog::log("[settings-time] manual date/time rc=0x%X", rc);
        pushNotification(smi::MenuMessage::TimeSettingApplied,
                         static_cast<uint64_t>(smi::TimeSettingKind::ManualDateTime),
                         static_cast<uint32_t>(rc));
        break;
    }

    case smi::SystemMessage::SetInternetTimeSync: {
        const auto args = reader.pop<smi::InternetTimeSyncArgs>();
        const Result rc = setInternetTimeSync(args.enabled != 0);
        switchu::FileLog::log(
            "[settings-time] Internet synchronization enabled=%d rc=0x%X",
            args.enabled ? 1 : 0, rc);
        pushNotification(smi::MenuMessage::TimeSettingApplied,
                         static_cast<uint64_t>(smi::TimeSettingKind::InternetSync),
                         static_cast<uint32_t>(rc));
        break;
    }

    case smi::SystemMessage::SetPosixTime: {
        const auto args = reader.pop<smi::SetPosixTimeArgs>();
        const Result rc = applySystemTime(args.timestamp, args.is_internet_sync != 0);
        switchu::FileLog::log(
            "[settings-time] SetPosixTime posix=%llu internet=%d rc=0x%X",
            (unsigned long long)args.timestamp, args.is_internet_sync ? 1 : 0, rc);
        pushNotification(smi::MenuMessage::TimeSettingApplied,
                         static_cast<uint64_t>(smi::TimeSettingKind::NetworkTime),
                         static_cast<uint32_t>(rc));
        break;
    }

    case smi::SystemMessage::GetAppList: {
        break;
    }

    case smi::SystemMessage::RefreshCatalog: {
        // Only what the catalogue is missing. Reading control data costs about
        // 0.9 s per title -- measured over 547 reads on a 117-title console,
        // median 899 ms -- so clearing the cache first made this take about six
        // minutes, during which the grid sits on loading spinners. Picking up a
        // newly installed title, which is what this is normally used for, needs
        // none of that work. RebuildControlCache below is the one that forgets.
        switchu::FileLog::log("[control-cache] refresh on request (%d titles tracked)",
                              (int)g_lastRecordCount);
        bool catalogChanged = false;
        rebuildAppCatalog("refresh-request", &catalogChanged);
        if (daemon::menu_la::isActive())
            pushNotification(smi::MenuMessage::AppRecordsChanged);
        break;
    }

    case smi::SystemMessage::RebuildControlCache: {
        // The cache is wrong rather than incomplete: a shortcut that reused an
        // id, or a title whose name could not be read when it was first seen.
        // The player is the one who can see that, so they ask for it.
        for (s32 i = 0; i < g_lastRecordCount && i < kMaxTrackedApplicationRecords; ++i) {
            if (g_lastRecordTids[i] != 0)
                switchu::control_cache::forget(g_lastRecordTids[i]);
        }
        switchu::FileLog::log("[control-cache] cleared on request (%d titles)",
                              (int)g_lastRecordCount);
        bool rebuiltChanged = false;
        rebuildAppCatalog("rebuild-request", &rebuiltChanged);
        if (daemon::menu_la::isActive())
            pushNotification(smi::MenuMessage::AppRecordsChanged);
        break;
    }

    case smi::SystemMessage::GetSystemStatus: {
        auto status = buildSystemStatus();
        smi::StorageWriter writer((Result)0);
        writer.push(status);
        AppletStorage respSt;
        Result respRc = writer.createStorage(respSt);
        if (R_SUCCEEDED(respRc))
            daemon::menu_la::pushStorage(&respSt);
        else
            switchu::FileLog::log("[smi] GetSystemStatus response create FAIL: 0x%X", respRc);
        return;
    }

    case smi::SystemMessage::MenuReady: {
        const auto args = reader.pop<smi::MenuReadyArgs>();
        switchu::FileLog::log("[smi] menu ready");
        g_menuReadySerial = daemon::menu_la::startSerial();
        g_menuReadyWatchTick = 0;
        g_menuReadyWatchSerial = 0;
        logMenuReadyTrace(args, commandReceiveTick);
        restoreNormalPerformance("menu-ready");
        logPerformanceConfiguration("menu-ready");
        // MenuReady only says the activity object exists. The observed crash
        // loop reached it every time and died ~3 s after the first frame, so
        // clearing the guard here let every crash slip past it. Health is
        // decided in guardPoll(): first frame submitted and still alive
        // kHealthyAfterFirstFrameMs later.
        g_batteryRefreshPending.store(true);
        break;
    }

    case smi::SystemMessage::MenuClosing:
        g_lastMenuClosingTrace = reader.pop<smi::MenuClosingArgs>();
        g_lastMenuClosingReceiveTick = commandReceiveTick;
        g_guardRun.onClosing();
        daemon::menu_la::setClosingSeenAtExit(true);
        switchu::FileLog::log("[smi] menu closing");
        break;

    case smi::SystemMessage::MenuFirstFrame: {
        const auto args = reader.pop<smi::MenuFirstFrameArgs>();
        logMenuFirstFrameTrace(args, commandReceiveTick);
        g_guardRun.onFirstFrame(guardNowMs());
        if (g_sleepPendingTick != 0)
            g_sleepMenuDrawnTick = armGetSystemTick();
        break;
    }

    }

    // Commands are one-way. Their sender observes only whether its outgoing
    // storage was accepted; launch completion and state changes arrive through
    // MenuMessage notifications. Do not allocate and enqueue an unread reply.
}

void handleMenuCommand() {
    if (!daemon::menu_la::isActive()) return;

    AppletStorage st;
    if (R_FAILED(daemon::menu_la::popStorage(&st))) return;

    processMenuStorage(st);
}

} // namespace switchu::daemon::core
