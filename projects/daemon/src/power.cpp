// Power, sleep and wake: shutting down, sleeping behind the menu, and the
// clock speeds put back when a title ends.
#include "battery_care.hpp"
#include "daemon_state.hpp"

namespace switchu::daemon::core {

static const char* g_sleepPendingSource = "";
// Never keep the owner waiting for longer than this.
static constexpr uint64_t kSleepMenuTimeoutMs = 3'500;
// After the first frame: the lock's picture gets decoded while still awake.
static constexpr uint64_t kSleepMenuSettleMs = 250;


// The performance configuration apm is applying right now, which is what the
// GPU clock follows. appletGetPerformanceMode() only says docked or handheld;
// a CPU boost left on shows up here and nowhere else, as one of the four
// 0x92220009..0x9222000C configurations that run the GPU at 76.8 MHz against
// the 307.2 MHz of a normal handheld session.
static bool isBoostPerformanceConfiguration(u32 config) {
    return config >= 0x92220009 && config <= 0x9222000C;
}

static Result readPerformanceConfiguration(Service& apmSys, u32& out) {
    // apm:sys GetCurrentPerformanceConfiguration
    return serviceDispatchOut(&apmSys, 7, out);
}

void logPerformanceConfiguration(const char* stage) {
    if (hosversionBefore(7, 0, 0))
        return;

    ScopedService apmSys;
    Result rc = smGetService(&apmSys.value, "apm:sys");
    u32 config = 0;
    if (R_SUCCEEDED(rc))
        rc = readPerformanceConfiguration(apmSys.value, config);
    switchu::FileLog::log(
        "[perf-config] %s config=0x%08X boost=%d operation=%u performance=%u rc=0x%X",
        stage, config, isBoostPerformanceConfiguration(config) ? 1 : 0,
        (unsigned)appletGetOperationMode(), (unsigned)appletGetPerformanceMode(), rc);
}

// The menu came back from a long DBI session drawing at a third of its
// speed, the shape of a CPU boost that outlived the title that asked for it.
// Reset the boost mode on application exit and log the apm configuration
// before and after, and again whenever the menu reports ready.
void restoreNormalPerformance(const char* source) {
    if (hosversionBefore(7, 0, 0))
        return;

    ScopedService apmSys;
    const Result openRc = smGetService(&apmSys.value, "apm:sys");
    if (R_FAILED(openRc)) {
        switchu::FileLog::log("[perf-config] %s open apm:sys FAIL: 0x%X", source, openRc);
        return;
    }

    u32 before = 0;
    const Result beforeRc = readPerformanceConfiguration(apmSys.value, before);
    if (R_FAILED(beforeRc) || isBoostPerformanceConfiguration(before)) {
        // apm:sys SetCpuBoostMode (cmd 6)
        const u32 mode = ApmCpuBoostMode_Normal;
        const Result setRc = serviceDispatchIn(&apmSys.value, 6, mode);
        // No RequestPerformanceMode (cmd 0) here. The performance mode belongs
        // to the dock state; forcing Normal left a docked console on the
        // handheld configuration until the next undock.
        // apm:sys LoadAndApplySettings (cmd 5)
        const Result loadRc = serviceDispatch(&apmSys.value, 5);
        u32 after = 0;
        const Result afterRc = readPerformanceConfiguration(apmSys.value, after);
        switchu::FileLog::log(
            "[perf-config] %s boost reset before=0x%08X(boost=%d rc=0x%X) set=0x%X load=0x%X after=0x%08X(boost=%d rc=0x%X)",
            source, before, isBoostPerformanceConfiguration(before) ? 1 : 0, beforeRc,
            setRc, loadRc, after, isBoostPerformanceConfiguration(after) ? 1 : 0, afterRc);
        if (R_SUCCEEDED(afterRc))
            before = after;
    }

    // OmniLaunch-Mod: a homebrew that sets the clocks itself (an emulator's
    // overclock or underclock, through pcv/clkrst) leaves them there when it
    // ends: apm never hears of it, so its configuration still reads normal
    // while the GPU sits at 76.8 MHz and the menu drops frames. Put CPU, GPU
    // and memory back to what the current apm configuration asks for.
    struct Rates { u32 config, cpu, gpu, mem; };
    static const Rates kTable[] = {
        {0x00010000, 1020000000, 384000000, 1600000000}, {0x00010001, 1020000000, 768000000, 1600000000},
        {0x00010002, 1224000000, 691200000, 1600000000}, {0x00020000, 1020000000, 230400000, 1600000000},
        {0x00020001, 1020000000, 307200000, 1600000000}, {0x00020002, 1224000000, 230400000, 1600000000},
        {0x00020003, 1020000000, 307200000, 1331200000}, {0x00020004, 1020000000, 384000000, 1331200000},
        {0x00020005, 1020000000, 307200000, 1065600000}, {0x00020006, 1020000000, 384000000, 1065600000},
        {0x92220007, 1020000000, 460800000, 1600000000}, {0x92220008, 1020000000, 460800000, 1331200000},
    };
    const bool docked = appletGetOperationMode() == AppletOperationMode_Console;
    Rates want{0, 1020000000, docked ? 768000000u : 307200000u, docked ? 1600000000u : 1331200000u};
    for (const auto& r : kTable)
        if (r.config == before) {
            want = r;
            break;
        }
    if (R_SUCCEEDED(clkrstInitialize())) {
        auto fix = [&](PcvModuleId module, u32 hz, const char* name) {
            ClkrstSession session{};
            if (R_FAILED(clkrstOpenSession(&session, module, 3)))
                return;
            u32 cur = 0;
            clkrstGetClockRate(&session, &cur);
            // Within 1 MHz is the same step.
            if (cur + 1000000u < hz || cur > hz + 1000000u) {
                const Result rc = clkrstSetClockRate(&session, hz);
                u32 now = 0;
                clkrstGetClockRate(&session, &now);
                switchu::FileLog::log("[perf-clkrst] %s %s %u -> %u MHz (want %u, config 0x%08X rc=0x%X)", source, name,
                                      cur / 1000000u, now / 1000000u, hz / 1000000u, before, rc);
            }
            clkrstCloseSession(&session);
        };
        fix(PcvModuleId_CpuBus, want.cpu, "CPU");
        fix(PcvModuleId_GPU, want.gpu, "GPU");
        fix(PcvModuleId_EMC, want.mem, "MEM");
        clkrstExit();
    }
}

// Reboot and shutdown go through the Power State Manager rather than the
// applet path.
//
// appletStartRebootSequence asks the system applet to orchestrate an orderly
// shutdown — and this daemon *is* the system applet, standing in for qlaunch.
// It is asking itself to perform a coordination step it never implements, so
// nothing tells the filesystem service to flush and unmount. That matches the
// symptom exactly: corruption roughly one reboot in three or four, depending
// on whether anything happened to be dirty, and a card that comes back needing
// its firmware files replaced rather than being wholly unreadable.
//
// spsm is what the Reboot-to-Payload homebrew uses, and the user rebooted with
// it repeatedly — including after changing settings — with no corruption at
// all. spsmShutdown drives the real power-down path, which includes telling FS
// to commit and unmount before power drops.
//
// Falls back to the applet call if spsm cannot be reached, so a failure here
// leaves the previous behaviour rather than a console that will not turn off.
void requestPowerStateChange(const char* source, bool reboot) {
    Result rc = spsmInitialize();
    if (R_SUCCEEDED(rc)) {
        rc = spsmShutdown(reboot);
        spsmExit();
        if (R_SUCCEEDED(rc))
            return;
    }

    svcOutputDebugString("[SwitchU-daemon] spsm power path failed, using applet", 52);
    (void)source;
    if (reboot)
        appletStartRebootSequence();
    else
        appletStartShutdownSequence();
}

// Sleep is not a power-down and must not use the shutdown teardown below.
// The process keeps running, the filesystem stays mounted, and the daemon has
// to be alive on the other side to handle the wake. Routing sleep through
// startPowerSequence set g_powerSequenceStarted, which parks the main loop for
// good: the console woke to a daemon that had stopped reading applet messages
// and menu commands, so the wake notification never reached the menu and every
// power action in the menu did nothing from then on.
void startSleepSequence(const char* source) {
    g_sleepPendingTick = 0;
    g_asleep = true;
    g_diagLastSleepTick = armGetSystemTick();
    switchu::FileLog::log("[diag-sleep] request_tick=%llu source=%s",
                          (unsigned long long)g_diagLastSleepTick, source ? source : "?");
    uint8_t batteryPercent = 0xFF;
    PsmChargerType chargerType = (PsmChargerType)0xFF;
    const bool batteryValid = queryBatteryStatus(batteryPercent, chargerType);
    switchu::FileLog::log(
        "[power] sleep requested source=%s battery_valid=%d percent=%u charger=%u "
        "appRunning=%d appFg=%d menuActive=%d",
        source, batteryValid ? 1 : 0, (unsigned)batteryPercent,
        (unsigned)chargerType, daemon::app::isRunning() ? 1 : 0,
        daemon::app::hasForeground() ? 1 : 0,
        daemon::menu_la::isActive() ? 1 : 0);
    if (daemon::menu_la::isActive())
        pushNotification(smi::MenuMessage::SleepSequence);
    daemon::battery_care::giveBack("sleep"); // asleep nobody would resume it
    // The drive loses its power asleep: nothing may be half written on it.
    daemon::cart_install::letGoForSleep();
    // The in-game notifier holds sockets and may be writing a toast.
    daemon::notifier::stop("sleep");
    if (!daemon::share::busy()) // it waits asleep and goes on afterwards
        daemon::share::stop("sleep");
    // Time asleep is not time the menu failed to start.
    g_menuReadyWatchTick = 0;
    g_menuReadyWatchSerial = 0;

    // Preserve the final reason and state even if sleep ends in a forced power
    // loss. fflush must precede the device commit or the newest log data remains
    // only in the process buffer.
    switchu::FileLog::flush();
    switchu::commitSdCard("sleep");
    appletStartSleepSequence(true);
}

void startPowerSequence(const char* source, smi::SystemMessage action) {
    if (action == smi::SystemMessage::EnterSleep) {
        // Defensive: no caller should reach the teardown with a sleep.
        startSleepSequence(source);
        return;
    }
    cancelViewPolling(source);
    takeForegroundFromRunningApp(source);
    // Powering off or rebooting within seconds of a menu start is not a start-up
    // failure; clear the marker now, while writes are still allowed. This is
    // committed by the power sequence just below.
    if (switchu::boot_guard::onCleanExit(g_guard))
        guardPersist("power-action");
    g_powerSequenceStarted.store(true);
    daemon::battery_care::giveBack("power");

    // The corruption is intermittent — roughly one reboot in three or four —
    // which rules out anything deterministic and points at a race: the reboot
    // catching a write in flight. Every "this is fixed" in this investigation,
    // including ones confirmed over several reboots, was within the odds of
    // simply not losing that race.
    //
    // The control cache worker is a background thread that writes a .meta and
    // a .jpg per title, on its own schedule, with nothing coordinating it with
    // shutdown. Stop it and join before handing power off, so no write can be
    // half-finished when the console goes down. The menu quiesces its own
    // writer before it sends the request.
    //
    stopControlCacheWorker();
    switchu::daemon::config_backup::stopDeferredBackup();
    daemon::notifier::stop("power");
    daemon::share::stop("power");
    // A game left open may be one of the drive's: it closes first. From the
    // menu's power options it already has, and the drive is already out.
    if (daemon::app::isRunning()) {
        daemon::app::beginTerminateWithin(4'000'000'000ULL);
        for (int i = 0; i < 60 && daemon::app::isRunning(); ++i) {
            daemon::app::pollTerminate();
            svcSleepThread(100'000'000ULL);
        }
    }
    daemon::cart_install::letGoForPower();

    // And then commit, which this deliberately did not do before.
    //
    // The reasoning against it was that an interrupted commit leaves worse FAT
    // state than none. That is true of a commit racing the power cut -- but
    // this one runs before spsm is asked for anything, synchronously, with the
    // cache worker already stopped and joined. Nothing can interrupt it,
    // because power has not been requested yet.
    //
    // Not committing is not the safe option: it is the option that guarantees
    // the metadata stays dirty. The menu commits its own writes before sending
    // the request, and that was not enough -- the daemon holds a separate fsdev
    // handle, and everything it wrote (its log, the control cache, the app
    // lists) is still outstanding at this point. A reboot from the menu came
    // back to hekate unable to find nyx with "card committed for power action"
    // sitting in the menu log, because the process that committed was not the
    // process with the dirty writes.
    switchu::FileLog::log("[power] sequence started source=%s action=%d", source, static_cast<int>(action));
    switchu::FileLog::flush();
    if (!switchu::commitSdCard("power sequence")) {
        switchu::FileLog::log("[power] SD commit failed; power action canceled");
        switchu::FileLog::flush();
        g_powerSequenceStarted.store(false);
        daemon::cart_install::powerCanceled();
        return;
    }

    switch (action) {
        case smi::SystemMessage::Shutdown:
            requestPowerStateChange(source, false);
            break;
        case smi::SystemMessage::Reboot:
            requestPowerStateChange(source, true);
            break;
        default:
            break;
    }

    // The accepted sequence completes asynchronously. Never return to normal
    // daemon work or relaunch the menu while Horizon is tearing the system down.
    while (true)
        svcSleepThread(100'000'000ULL);
}

// Wake with a title running (OmniLaunch-Mod): open the menu in front of the
// suspended title with the WakeLock reason, so it shows the lock screen and
// resumes the title once unlocked. Same steps as HOME from a running title.
bool openMenuForWakeLock(bool beforeSleep) {
    const uint64_t tick = armGetSystemTick();
    if (daemon::app::hasForeground()) {
        if (!takeForegroundFromRunningApp("wake-lock"))
            return false;
    } else {
        Result fgRc = appletRequestToGetForeground();
        switchu::FileLog::log("[wake-lock] RequestToGetForeground rc=0x%X", fgRc);
    }
    const auto status = buildSystemStatus(
        beforeSleep ? smi::MenuTransitionReason::SleepLock : smi::MenuTransitionReason::WakeLock, tick);
    Result menuRc = daemon::menu_la::launch(smi::MenuStartMode::MainMenu, status);
    switchu::FileLog::log("[wake-lock] MainMenu launch rc=0x%X suspended=0x%016lX", menuRc,
                          status.suspended_app_id);
    if (R_FAILED(menuRc))
        return false;
    g_appCatalogRefreshDelay = 200;
    g_menuReadyWatchSerial = daemon::menu_la::startSerial();
    g_menuReadyWatchTick = armGetSystemTick();
    return true;
}

// The owner chose to wake straight into the game (Settings > Lock screen).
bool wakesToGame() {
    FILE* f = std::fopen(smi::kWakeToGameFlag, "rb");
    if (!f)
        return false;
    std::fclose(f);
    return true;
}

// Sleep asked for by the power button, the idle timer or the TV. Over a game
// the menu goes first; mainLoop's sleepPendingTick() finishes it.
void requestSleep(const char* source) {
    if (g_sleepPendingTick != 0)
        return; // already on its way
    // A homebrew (RetroArch above all) starves a menu opened over it, and an
    // applet owns the screen: those sleep at once, as before.
    const bool menuFirst = daemon::app::isRunning() && daemon::app::hasForeground() &&
                           !daemon::menu_la::hasHolder() && !g_foregroundAppletActive &&
                           !homebrewHostRunning() && !wakesToGame();
    if (menuFirst) {
        g_sleepMenuDrawnTick = 0;
        if (openMenuForWakeLock(true)) {
            g_sleepPendingTick = armGetSystemTick();
            g_sleepPendingSource = source;
            switchu::FileLog::log("[sleep] menu opened first; source=%s", source);
            return;
        }
        switchu::FileLog::log("[sleep] menu could not open first; sleeping now");
    }
    startSleepSequence(source);
}

void sleepPendingTick() {
    if (g_sleepPendingTick == 0)
        return;
    const uint64_t now = armGetSystemTick();
    const auto msSince = [now](uint64_t tick) { return armTicksToNs(now - tick) / 1'000'000ULL; };
    const bool drawn = g_sleepMenuDrawnTick != 0 && msSince(g_sleepMenuDrawnTick) >= kSleepMenuSettleMs;
    const bool gone = !daemon::menu_la::hasHolder();
    const uint64_t waited = msSince(g_sleepPendingTick);
    if (!drawn && !gone && waited < kSleepMenuTimeoutMs)
        return;
    switchu::FileLog::log("[sleep] sleeping after %llu ms (menu drawn=%d gone=%d)",
                          (unsigned long long)waited, g_sleepMenuDrawnTick != 0 ? 1 : 0, gone ? 1 : 0);
    startSleepSequence(g_sleepPendingSource);
}

} // namespace switchu::daemon::core
