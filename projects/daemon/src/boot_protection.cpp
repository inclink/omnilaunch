// Start-up crash-loop guard and the menu-ready watchdog.
#include "daemon_state.hpp"

namespace switchu::daemon::core {

static uint32_t g_guardSeenSerial = 0;
static constexpr uint64_t kMenuReadyTimeoutMs = 10'000;

uint64_t guardNowMs() {
    return armTicksToNs(armGetSystemTick()) / 1000000ULL;
}
void guardPersist(const char* why) {
    if (!switchu::daemon::guard_store::save(g_guard))
        switchu::FileLog::log("[guard] state save FAIL (%s); counters stay in memory", why);
}

// ---- Start-up crash-loop guard -------------------------------------------------
// Runs once per main-loop iteration. See switchu/boot_guard.hpp for the policy
// and the evidence behind its thresholds.
#ifdef SWITCHU_BOOT_GUARD_TEST
// Forces every menu start to look like a start-up crash: the daemon terminates
// the menu kBootGuardTestKillAfterMs after launch, without letting it send
// MenuClosing. Test builds only; never present in a release.
constexpr uint64_t kBootGuardTestKillAfterMs = 2500;
static uint64_t g_guardTestStartMs = 0;
#endif

// Called when the daemon, not the menu, decides the menu is not coming back.
// Disables the override (reversible rename, nothing deleted) and reboots so
// Atmosphere starts the stock qlaunch.
//
// If the override cannot be disabled the daemon must NOT stop: it is the only
// UI the console has. It keeps retrying safe mode on a long cooldown instead,
// which bounds the loop to one attempt per kGuardRetryTicks rather than ending
// the console with a blank screen.
constexpr int kGuardRetryTicks = 3000;   // 30 s at the 10 ms main-loop tick
void guardFallBackToStock(const char* why) {
    using namespace switchu::boot_guard;
    // A suspended title may contain unsaved work. Do not disable the override,
    // restore files, or reboot merely because HOME recovery was exhausted.
    // Resume the same title and leave the guard in Safe for the next request.
    if (daemon::app::isRunning() && daemon::app::suspendedTitleId() != 0) {
        const uint64_t titleId = daemon::app::suspendedTitleId();
        g_guard.stage = Stage::Safe;
        g_guard.inFlight = false;
        g_guard.safeFastExits = kSafeExitsBeforeStock - 1;
        guardPersist("suspended-app-preserved");
        Action action{};
        action.type = ActionType::ResumeApplication;
        action.title_id = titleId;
        action.commandReceivedTick = armGetSystemTick();
        g_actionQueue.push_back(action);
        g_menuRelaunchCooldown = kGuardRetryTicks;
        switchu::FileLog::log("[guard] %s: preserving and resuming suspended app 0x%016lX", why, titleId);
        return;
    }
    // If this failure follows a launcher update, the previous version is the
    // right recovery, not stock qlaunch: put its files back and reboot into it.
    // The backup is consumed, so a second failure falls through to stock.
    if (switchu::daemon::update::backupPending()) {
        switchu::FileLog::log("[guard] %s: an update backup exists; rolling the update back first", why);
        switchu::daemon::config_backup::stopDeferredBackup();
        const bool restored = switchu::daemon::update::rollbackUpdate();
        g_guard = State{};
        guardPersist("update-rollback");
        if (restored) {
            startPowerSequence("guard-update-rollback", smi::SystemMessage::Reboot);
            switchu::FileLog::log("[guard] reboot request failed after rollback");
            g_menuRelaunchCooldown = kGuardRetryTicks;
            return;
        }
        switchu::FileLog::log("[guard] rollback incomplete; continuing to stock fallback");
    }
    switchu::FileLog::log("[guard] %s: handing the console back to stock qlaunch", why);
    g_guard.stage = Stage::Stock;
    g_guard.inFlight = false;
    guardPersist("stock-fallback");
    if (switchu::daemon::guard_store::disableOverride()) {
        g_guard = afterStockFallback();
        guardPersist("after-stock-fallback");
        // The same sequence every other reboot uses: it stops and joins the
        // control-cache writer and commits the card before asking for power, which
        // a bare requestPowerStateChange() would skip. It only returns on failure.
        startPowerSequence("guard-stock-fallback", smi::SystemMessage::Reboot);
        switchu::FileLog::log("[guard] reboot request failed; staying in safe mode");
    } else {
        switchu::FileLog::log("[guard] override could not be disabled; retrying safe mode slowly");
        g_guard = State{};
        g_guard.stage = Stage::Safe;
        g_guard.safeFastExits = kSafeExitsBeforeStock - 1;
        guardPersist("stock-fallback-failed");
    }
    g_menuRelaunchCooldown = kGuardRetryTicks;
}
void guardPoll() {
    using namespace switchu::boot_guard;

    // A new menu process started since the last look.
    const uint32_t serial = daemon::menu_la::startSerial();
    if (serial != g_guardSeenSerial) {
        g_guardSeenSerial = serial;
        g_guardRun.begin();
        if (onLaunch(g_guard))
            guardPersist("launch");
#ifdef SWITCHU_BOOT_GUARD_TEST
        g_guardTestStartMs = guardNowMs();
#endif
    }

}

// Called when a menu process has ended. Returns true for a start-up failure.
bool guardOnMenuExit() {
    using namespace switchu::boot_guard;
    if (daemon::menu_la::closingSeenAtExit())
        g_guardRun.onClosing();
    if (g_guardRun.endIsStartupFailure()) {
        const Verdict v = onStartupFailure(g_guard);
        g_guardRun.end();
        switchu::FileLog::log("[guard] start-up failure: stage=%s fast=%u safe_fast=%u",
                              stageName(g_guard.stage), g_guard.fastExits,
                              g_guard.safeFastExits);
        guardPersist("failure");
        if (v == Verdict::FallBackToStock)
            guardFallBackToStock("menu keeps failing in safe mode");
        return true;
    }
    {
        if (g_guardRun.active)
            switchu::FileLog::log("[guard] menu exit not counted (%s)",
                                  g_guardRun.healthy ? "healthy run" : "closed cleanly");
        g_guardRun.end();
        if (onCleanExit(g_guard))
            guardPersist("clean-exit");
    }
    return false;
}

// A launch that never produced a process (create/start failed) is a start-up
// failure too. Without this the idle path retried every 10 ms forever.
void guardOnLaunchFailure(Result rc) {
    using namespace switchu::boot_guard;
    const Verdict v = onStartupFailure(g_guard);
    switchu::FileLog::log("[guard] launch failed rc=0x%X: stage=%s fast=%u safe_fast=%u",
                          rc, stageName(g_guard.stage), g_guard.fastExits, g_guard.safeFastExits);
    guardPersist("launch-failure");
    if (v == Verdict::FallBackToStock)
        guardFallBackToStock("menu cannot be launched in safe mode");
    else
        g_menuRelaunchCooldown = 500;
}
// Health is judged only after the finished check in the same iteration: a menu
// that died on the 10 s boundary must be counted as a failure, not pardoned.
void guardHealthTick() {
    using namespace switchu::boot_guard;
    if (g_guardRun.healthyDue(guardNowMs())) {
        g_guardRun.markHealthy();
        if (onHealthy(g_guard)) {
            switchu::FileLog::log("[guard] menu healthy; counters cleared (stage=%s)",
                                  stageName(g_guard.stage));
            guardPersist("healthy");
        }
        if (g_guard.stage == Stage::Normal) {
            // A healthy menu on a freshly applied update means the update works.
            if (switchu::daemon::update::backupPending()) {
                switchu::daemon::update::acceptUpdate();
            }
            switchu::daemon::config_backup::scheduleDeferredBackup();
        }
        if (g_guard.stage == Stage::Safe)
            g_guardNoticeSent = true;
        g_menuFastExitCount = 0;
        g_menuRelaunchCooldown = 0;
    }

}

#ifdef SWITCHU_BOOT_GUARD_TEST
void guardTestTick() {
    std::error_code ec;
    const bool crashInSafeMode = std::filesystem::exists("sdmc:/config/OmniLaunch/test_crash_safe.flag", ec);
    const bool shouldCrash = (g_guard.stage == switchu::boot_guard::Stage::Normal) ||
                             (crashInSafeMode && g_guard.stage == switchu::boot_guard::Stage::Safe);
    if (shouldCrash &&
        g_guardRun.active && !g_guardRun.healthy &&
        guardNowMs() - g_guardTestStartMs >= kBootGuardTestKillAfterMs &&
        daemon::menu_la::hasHolder()) {
        switchu::FileLog::log("[guard-test] forcing a start-up crash (terminate without MenuClosing, stage=%s)",
                              switchu::boot_guard::stageName(g_guard.stage));
        daemon::menu_la::terminate();
        switchu::FileLog::log("[main] menu exited (guard-test)");
        if (guardOnMenuExit())
            ++g_menuFastExitCount;
    }
}
#else
void guardTestTick() {}
#endif

// See g_menuReadyWatchTick. Not a start-up failure for the boot guard: the menu
// did not crash, the system never ran it, and counting it would push a console
// under memory pressure into safe mode.
void menuReadyWatchTick() {
    if (g_menuReadyWatchTick == 0)
        return;
    if (!daemon::menu_la::hasHolder() || daemon::menu_la::startSerial() != g_menuReadyWatchSerial) {
        g_menuReadyWatchTick = 0;
        g_menuReadyWatchSerial = 0;
        return;
    }
    const uint64_t waitedMs = armTicksToNs(armGetSystemTick() - g_menuReadyWatchTick) / 1'000'000ULL;
    if (waitedMs < kMenuReadyTimeoutMs)
        return;
    g_menuReadyWatchTick = 0;
    g_menuReadyWatchSerial = 0;
    switchu::FileLog::log("[watchdog] menu not ready %llu ms after HOME; closing it (app running=%d suspended=0x%016lX)",
                          (unsigned long long)waitedMs, daemon::app::isRunning() ? 1 : 0,
                          daemon::app::suspendedTitleId());
    switchu::FileLog::flush();
    g_guardRun.onClosing();
    daemon::menu_la::terminate(2'000'000'000ULL);
    const uint64_t suspendedId = daemon::app::suspendedTitleId();
    // Never infer permission to close a suspended title from its ID. Forwarders
    // can contain user work too; return it to the foreground on watchdog expiry.
    if (daemon::app::isRunning() && suspendedId != 0) {
        Action action{};
        action.type = ActionType::ResumeApplication;
        action.title_id = suspendedId;
        action.commandReceivedTick = armGetSystemTick();
        g_actionQueue.push_back(action);
        switchu::FileLog::log("[watchdog] queued resume of the suspended application");
    }
}

} // namespace switchu::daemon::core
