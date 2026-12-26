// The daemon: services, the event thread, the main loop and main(). The rest is
// split by subject; daemon_state.hpp lists what those files share.
#include "battery_care.hpp"
#include "daemon_state.hpp"

using namespace switchu;
using namespace switchu::daemon::core;

static bool g_setsysReady = false;
static bool g_setReady = false;
static bool g_nsReady = false;
static bool g_ldrShellReady = false;
static bool g_accountReady = false;
static bool g_nssuReady = false;
static bool g_avmReady = false;
static bool g_lblReady = false;
static bool g_hidReady = false;
static std::atomic<bool> g_running{true};
static UEvent g_mainWakeEvent{};
static UEvent g_controlCacheWakeEvent{};
static Event g_generalChannelEvent{};
static bool g_generalChannelEventReady = false;
static std::atomic<bool> g_eventGcMountFailure{false};
static std::atomic<Result> g_eventGcMountRc{0};
static bool g_initialEventSkipped = false;
// mainLoop sleeps 10 ms. Querying application views opens enough NS state to
// make the menu visibly stutter, so this must never become a 200 ms loop after
// a game exits or crashes.
constexpr int kViewPollIntervalTicks = 200; // 2 seconds
constexpr int kViewPollAttempts      = 6;   // observe settling without a storm
static std::atomic<bool> g_appCatalogRefreshPending{false};
// The catalogue changed while the menu was not on screen, so nobody could be
// told. Installing a game from a homebrew is exactly that: the installer is
// in front, the notification was raised and dropped, and the shortcut only
// appeared once something restarted the menu -- reported as "the first two
// games never showed up, then the third made all three appear at once".
static std::atomic<bool> g_catalogChangedWhileAway{false};
static int g_batteryPollCountdown = 0;


// libnx reads the clock exactly once, in __libnx_init_time(), and derives every
// later timestamp from the tick counter since then. The default __appInit calls
// it; this daemon has its own and never did, so the sample stayed at zero and
// every line it ever logged was dated 1970 plus the console's uptime -- which
// also went into the names of its archived logs. Not declared in any libnx
// header, so it is declared here.
extern "C" void __libnx_init_time(void);

#ifndef SWITCHU_VERSION
#define SWITCHU_VERSION "unknown"
#endif

extern "C" {
    u32 __nx_applet_type = AppletType_SystemApplet;
    u32 __nx_fs_num_sessions = 3;

    // time:s, the clock a system process is meant to use. Left at the default,
    // timeInitialize() opens time:u -- the application one -- and every clock
    // read from this process failed, so gettimeofday fell back to the tick
    // counter: the whole daemon log, and the names of its archived copies,
    // carried 1970 dates for as long as the console stayed up. The menu has
    // always set this (to time:a) and has always had real timestamps.
    TimeServiceType __nx_time_service_type = TimeServiceType_System;

    // Two megabytes, the smallest size the kernel accepts. This is newlib's own
    // heap, and almost nothing uses it: libstratosphere defines malloc, free and
    // the rest, so every allocation in this process comes out of g_amsHeap
    // (ecs.cpp). The "[mem]" log lines put its high-water mark at 4 KB. It was
    // eight, taken from the System pool, which had 7 MB free on firmware 22.5.
    size_t __nx_heap_size = 0x200000;
}

// The controller applet is handed the npad configuration of whoever launches
// it, and this daemon never published one: it asked hid for a style set it had
// never set. qlaunch publishes the standard set and the sideways hold type, so
// that a lone Joy-Con can be registered horizontally and used as a player of
// its own; this does the same.
static void setupNpad() {
    static const HidNpadIdType npadIds[] = {
        HidNpadIdType_No1, HidNpadIdType_No2, HidNpadIdType_No3,
        HidNpadIdType_No4, HidNpadIdType_No5, HidNpadIdType_No6,
        HidNpadIdType_No7, HidNpadIdType_No8, HidNpadIdType_Handheld,
    };
    hidInitializeNpad();
    hidSetSupportedNpadIdType(npadIds, sizeof(npadIds) / sizeof(npadIds[0]));
    hidSetSupportedNpadStyleSet(HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadSystemExt);
    hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);
}

extern "C" void __appInit(void) {
    Result rc;

    svcOutputDebugString("[SwitchU-daemon] __appInit start", 34);
    daemon::initializeExternalContentAllocator();

    rc = smInitialize();
    if (R_FAILED(rc)) {
        svcOutputDebugString("[SwitchU-daemon] smInitialize FAIL", 35);
        diagAbortWithResult(MAKERESULT(Module_Libnx, 500));
    }

    rc = fsInitialize();
    if (R_FAILED(rc)) {
        svcOutputDebugString("[SwitchU-daemon] fsInitialize FAIL", 35);
        diagAbortWithResult(MAKERESULT(Module_Libnx, 501));
    }

    rc = appletInitialize();
    if (R_FAILED(rc)) {
        svcOutputDebugString("[SwitchU-daemon] appletInitialize FAIL", 39);
        diagAbortWithResult(MAKERESULT(Module_Libnx, 502));
    }
    svcOutputDebugString("[SwitchU-daemon] appletInitialize OK", 37);

    // No timeInitialize(): it holds 6 of the time service's few sessions for
    // the daemon's whole life, which the menu and homebrew then lacked
    // (switchu/time_budget.hpp, from HomeNX 8d0fd8b). time() only needs the
    // boot time; setting the clock opens what it needs for that call.
    g_timeReady = switchu::timebudget::refreshBootTime(/*force=*/true);
    if (!g_timeReady)
        svcOutputDebugString("[SwitchU-daemon] time not available yet", 39);

    rc = setsysInitialize();
    g_setsysReady = R_SUCCEEDED(rc);
    if (R_FAILED(rc))
        svcOutputDebugString("[SwitchU-daemon] setsysInitialize FAIL", 39);

    rc = setInitialize();
    g_setReady = R_SUCCEEDED(rc);
    if (R_FAILED(rc))
        svcOutputDebugString("[SwitchU-daemon] setInitialize FAIL", 36);

    if (g_setsysReady) {
        SetSysFirmwareVersion fw = {};
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw)))
            hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro) | BIT(31));
    }

    rc = nsInitialize();
    if (R_FAILED(rc)) {
        svcOutputDebugString("[SwitchU-daemon] nsInitialize FAIL", 35);
        diagAbortWithResult(rc);
    }
    g_nsReady = true;

    rc = ldrShellInitialize();
    if (R_FAILED(rc)) {
        svcOutputDebugString("[SwitchU-daemon] ldrShellInitialize FAIL", 41);
        diagAbortWithResult(rc);
    }
    g_ldrShellReady = true;

    rc = accountInitialize(AccountServiceType_System);
    if (R_FAILED(rc)) {
        svcOutputDebugString("[SwitchU-daemon] accountInitialize FAIL", 40);
        diagAbortWithResult(rc);
    }
    g_accountReady = true;

    rc = nssuInitialize();
    g_nssuReady = R_SUCCEEDED(rc);
    if (R_FAILED(rc))
        svcOutputDebugString("[SwitchU-daemon] nssuInitialize FAIL", 37);

    rc = avmInitialize();
    g_avmReady = R_SUCCEEDED(rc);
    if (R_FAILED(rc))
        svcOutputDebugString("[SwitchU-daemon] avmInitialize FAIL", 36);

    rc = psmInitialize();
    g_psmReady = R_SUCCEEDED(rc);
    if (R_FAILED(rc))
        svcOutputDebugString("[SwitchU-daemon] psmInitialize FAIL", 36);

    rc = lblInitialize();
    g_lblReady = R_SUCCEEDED(rc);
    if (R_FAILED(rc))
        svcOutputDebugString("[SwitchU-daemon] lblInitialize FAIL", 36);

    rc = hidInitialize();
    g_hidReady = R_SUCCEEDED(rc);
    if (R_FAILED(rc))
        svcOutputDebugString("[SwitchU-daemon] hidInitialize FAIL", 36);
    else
        setupNpad();

    rc = fsdevMountSdmc();
    if (R_FAILED(rc)) {
        svcOutputDebugString("[SwitchU-daemon] fsdevMountSdmc FAIL", 37);
        svcSleepThread(100'000'000ULL);
        rc = fsdevMountSdmc();
    }

    // Seamless migration from legacy SwitchU to OmniLaunch directories. Files
    // that could not be moved, or that differ from an existing OmniLaunch file,
    // stay in the legacy folder (switchu/legacy_migration.hpp).
    {
        switchu::legacy::migrateDirectory("sdmc:/config/SwitchU", "sdmc:/config/OmniLaunch");
        switchu::legacy::migrateDirectory("sdmc:/switch/SwitchU", "sdmc:/switch/OmniLaunch");
        switchu::legacy::removeLegacyManager("sdmc:/switch/SwitchU-Manager", "SwitchU-Manager.nro",
                                             "sdmc:/switch/OmniLaunch-Manager/OmniLaunch-Manager.nro");
    }
    switchu::FileLog::open("daemon");
    // Which build this is, in the log of the process itself. The menu prints
    // its own version on the About tab, and for a long time that was the only
    // version anybody could read -- while an update left these two out of step
    // for a whole session, the log gave no way to notice.
    switchu::FileLog::log("[daemon] version %s", SWITCHU_VERSION);
    switchu::FileLog::log("[daemon] __appInit complete (sd mount: 0x%X)", rc);
    switchu::FileLog::log("[daemon] services time=%d setsys=%d set=%d ns=%d ldr=%d account=%d nssu=%d avm=%d psm=%d lbl=%d hid=%d",
                          g_timeReady ? 1 : 0,
                          g_setsysReady ? 1 : 0,
                          g_setReady ? 1 : 0,
                          g_nsReady ? 1 : 0,
                          g_ldrShellReady ? 1 : 0,
                          g_accountReady ? 1 : 0,
                          g_nssuReady ? 1 : 0,
                          g_avmReady ? 1 : 0,
                          g_psmReady ? 1 : 0,
                          g_lblReady ? 1 : 0,
                          g_hidReady ? 1 : 0);

    svcOutputDebugString("[SwitchU-daemon] __appInit done", 31);
}

extern "C" void __appExit(void) {
    switchu::FileLog::log("[daemon] __appExit");
    switchu::FileLog::close();

    if (g_hidReady) hidExit();
    if (g_lblReady) lblExit();
    if (g_psmReady) psmExit();
    if (g_avmReady) avmExit();
    if (g_nssuReady) nssuExit();
    if (g_accountReady) accountExit();
    if (g_ldrShellReady) ldrShellExit();
    if (g_nsReady) nsExit();
    if (g_setReady) setExit();
    if (g_setsysReady) setsysExit();

    appletExit();
    fsdevUnmountAll();
    fsExit();
    smExit();
}

static bool mainLoopNeedsFastTick() {
    if (g_powerSequenceStarted.load())
        return false;
    return g_sleepPendingTick != 0
        || g_eventPollsRemaining > 0
        || g_appCatalogRefreshPending.load()
        || g_controlCacheRefreshPending.load()
        || g_menuRelaunchCooldown > 0
        || !g_actionQueue.empty();
}

static void waitForMainWork() {
    Waiter waiters[3]{};
    s32 waiterCount = 0;

    if (Event* messageEvent = appletGetMessageEvent())
        waiters[waiterCount++] = waiterForEvent(messageEvent);
    if (g_generalChannelEventReady)
        waiters[waiterCount++] = waiterForEvent(&g_generalChannelEvent);

    waiters[waiterCount++] = waiterForUEvent(&g_mainWakeEvent);

    if (waiterCount == 0) {
        svcSleepThread(1'000'000'000ULL);
        return;
    }

    s32 signalledIndex = -1;
    const u64 timeout = mainLoopNeedsFastTick()
        ? 10'000'000ULL
        : 1'000'000'000ULL;
    static Result s_lastWaitFailure = 0;
    static uint32_t s_waitFailureRepeatCount = 0;
    const Result rc = waitObjects(&signalledIndex, waiters, waiterCount, timeout);
    if (R_FAILED(rc) && rc != KERNELRESULT(TimedOut)) {
        if (rc == s_lastWaitFailure) {
            ++s_waitFailureRepeatCount;
        } else {
            s_lastWaitFailure = rc;
            s_waitFailureRepeatCount = 1;
        }
        if (s_waitFailureRepeatCount <= 3 || (s_waitFailureRepeatCount % 120) == 0) {
            switchu::FileLog::log("[main] waitObjects FAIL: 0x%X count=%u waiters=%d",
                                  rc,
                                  (unsigned)s_waitFailureRepeatCount,
                                  (int)waiterCount);
        }
        // Applet holder or applet-manager events can be rejected by waitObjects
        // while foreground ownership is changing. The next main-loop tick polls
        // all holders and channels again, so keep a conservative backoff instead
        // of turning an invalid waiter into a hot loop.
        svcSleepThread(100'000'000ULL);
    } else {
        s_lastWaitFailure = 0;
        s_waitFailureRepeatCount = 0;
    }
    return;
}

static void routeFinishedApplication(const char* source) {
    switchu::FileLog::log("[main] app exited source=%s", source);
    daemon::notifier::stop("app exit");
    retryHomebrewHost(std::strcmp(source, "natural") == 0);
    releaseHomebrewHost();
    restoreNormalPerformance("app-exit");
    if (daemon::menu_la::isActive()) {
        pushNotification(smi::MenuMessage::ApplicationExited);
    } else if (!g_actionQueue.empty()) {
        // A close-then-launch handoff already has an authoritative destination.
        // Starting a cold menu here would put a new holder in front of that
        // action and waste an entire construction/destruction cycle.
        switchu::FileLog::log("[main] menu relaunch skipped: queued actions=%zu",
                              g_actionQueue.size());
    } else {
        daemon::menu_la::launch(
            smi::MenuStartMode::MainMenu,
            buildSystemStatus(smi::MenuTransitionReason::ApplicationFinished,
                              daemon::app::lastFinishedTick()));
    }
}

// A USB drive's games come and go one record at a time, each when it is ready.
// The list waits until the last one is in (with its name and icon), so HOME
// gets them all at once and can move them together.
static std::atomic<uint64_t> g_recordEventMs{0};

static bool usbGamesSettling() {
    static constexpr uint64_t kQuietMs = 900, kRecheckMs = 250, kMostMs = 8000;
    static uint64_t s_since = 0, s_seen = 0, s_checked = 0;
    static bool s_usb = false;
    static int s_missing = 0;
    if (!g_appCatalogRefreshPending.load()) {
        s_since = 0;
        return false;
    }
    const uint64_t now = armTicksToNs(armGetSystemTick()) / 1'000'000ULL;
    const uint64_t event = g_recordEventMs.load();
    if (s_since == 0) {
        s_since = now;
        s_seen = 0;
        s_usb = false;
    }
    const bool quiet = now >= event + kQuietMs;
    if (event != s_seen || (s_usb && quiet && s_missing > 0 && now >= s_checked + kRecheckMs)) {
        s_seen = event;
        s_checked = now;
        s_usb = usbTitlesMoving(s_missing) || s_usb;
    }
    if (s_usb && now < s_since + kMostMs && (!quiet || s_missing > 0))
        return true;
    if (s_usb)
        switchu::FileLog::log("[usb] games settled after %lu ms, %d without a name",
                              static_cast<unsigned long>(now - s_since), s_missing);
    s_since = 0;
    return false;
}

// Ronda 81: is the overlay applet (010000000000100C) running? Build 123 drew
// nothing and left no log, so the daemon looks at 10 s, 30 s and 2 min.
static void checkOverlayProcess() {
    static const u64 start = armGetSystemTick();
    static int step = 0;
    static const u64 at[3] = {10, 30, 120};
    if (step >= 3)
        return;
    if (armTicksToNs(armGetSystemTick() - start) / 1'000'000'000ULL < at[step])
        return;
    ++step;
    u64 pid = 0;
    Result rc = pmdmntInitialize();
    if (R_SUCCEEDED(rc)) {
        rc = pmdmntGetProcessId(&pid, 0x010000000000100CULL);
        pmdmntExit();
    }
    FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc");
    bool placed = false;
    if (sd) {
        FsDirEntryType type;
        placed = R_SUCCEEDED(fsFsGetEntryType(sd, "/atmosphere/contents/010000000000100C/exefs/main", &type));
    }
    switchu::FileLog::log("[overlay] %llu s: process %s (rc=0x%X pid=%llu), Prisma's files %s",
                          (unsigned long long)at[step - 1], R_SUCCEEDED(rc) ? "running" : "NOT running", rc,
                          (unsigned long long)pid, placed ? "in place" : "not in place");
}

// Ronda 82: what is in front, for the overlay's menu of holding HOME (over a
// game it only shows what does not leave the game). Written when it has been
// the same for 0.3 s and differs from what the file says.
static void publishFront() {
    static char s_written[40] = {}, s_seen[40] = {};
    static u64 s_since = 0;
    char now[40];
    if (switchu::daemon::menu_la::isActive())
        std::snprintf(now, sizeof(now), "home");
    else if (switchu::daemon::app::isRunning() && switchu::daemon::app::hasForeground())
        std::snprintf(now, sizeof(now), "game %016llX", (unsigned long long)switchu::daemon::app::suspendedTitleId());
    else
        std::snprintf(now, sizeof(now), "other");
    const u64 tick = armGetSystemTick();
    if (std::strcmp(now, s_seen) != 0) {
        std::snprintf(s_seen, sizeof(s_seen), "%s", now);
        s_since = tick;
        return;
    }
    if (std::strcmp(now, s_written) == 0 || armTicksToNs(tick - s_since) < 300'000'000ULL)
        return;
    std::snprintf(s_written, sizeof(s_written), "%s", now); // once, even if the card refuses
    std::FILE* f = std::fopen("sdmc:/config/OmniLaunch/front.txt", "w");
    if (f) {
        std::fprintf(f, "%s\n", now);
        std::fclose(f);
    }
    switchu::FileLog::log("[front] %s (file %d)", now, f ? 1 : 0);
}

static void mainLoop() {
    checkOverlayProcess();
    publishFront();
    handleGeneralChannel();
    handleAppletMessages();
    // The holder can start and send its first command in the same iteration.
    // Initialize the run for its serial before processing any such message.
    guardPoll();
    handleMenuCommand();
    sleepPendingTick();
    switchu::daemon::config_backup::setGameForegroundPaused(shouldDeferViewPolling());

    bool didWork = false;

    if (g_eventRefreshPending.load() && shouldDeferViewPolling()) {
        g_eventPollCountdown = kViewPollIntervalTicks;
        g_eventPollsRemaining = 1;
    } else if (g_eventRefreshPending.exchange(false)) {
        if (!g_initialEventSkipped) {
            g_initialEventSkipped = true;
            g_appCatalogRefreshPending.store(false);
            switchu::FileLog::log("[views] skipping initial catch-up event");
        } else {
            switchu::FileLog::log("[views] app record event — starting poll");
            g_eventPollCountdown  = kViewPollIntervalTicks;
            g_eventPollsRemaining = kViewPollAttempts;
        }
    }

    if (!shouldDeferViewPolling() && g_appCatalogRefreshDelay <= 0 && usbGamesSettling()) {
        // The poll below would tell the menu about part of them.
        g_eventPollCountdown = kViewPollIntervalTicks;
    } else if (g_appCatalogRefreshPending.load() && !shouldDeferViewPolling() &&
        g_appCatalogRefreshDelay > 0) {
        --g_appCatalogRefreshDelay;
    } else if (g_appCatalogRefreshPending.load() && !shouldDeferViewPolling()) {
        g_appCatalogRefreshPending.store(false);
        bool catalogChanged = false;
        if (rebuildAppCatalog("record-event", &catalogChanged)) {
            if (catalogChanged) {
                if (daemon::menu_la::isActive())
                    pushNotification(smi::MenuMessage::AppRecordsChanged);
                else
                    g_catalogChangedWhileAway.store(true);
            }
            didWork = true;
        }
    }
    if (g_controlCacheRefreshPending.load() && g_controlCacheRefreshDelay.load() > 0) {
        --g_controlCacheRefreshDelay;
    } else if (g_controlCacheRefreshPending.exchange(false)) {
        // No rebuild here. Rewriting the catalog once per cached title turned
        // one write at boot into dozens, each with its own directory churn.
        // The menu falls back to reading the .meta directly for any title the
        // catalog still names in hex, so this costs a file open per unnamed
        // title on the next load and nothing after the catalog is rebuilt for
        // another reason.
        if (daemon::menu_la::isActive())
            pushNotification(smi::MenuMessage::AppRecordsChanged);
        else
            g_catalogChangedWhileAway.store(true);
        didWork = true;
    }

    // Deliver what was missed. The menu cannot ask for this itself: from its
    // side a stale grid and a current one look identical, which is why it sat
    // there showing games that had been deleted.
    if (g_catalogChangedWhileAway.load() && daemon::menu_la::isActive()) {
        g_catalogChangedWhileAway.store(false);
        switchu::FileLog::log("[event] catalog changed while the menu was away, telling it now");
        pushNotification(smi::MenuMessage::AppRecordsChanged);
        didWork = true;
    }
    if (g_eventPollsRemaining > 0 && shouldDeferViewPolling()) {
        g_eventPollCountdown = kViewPollIntervalTicks;
    } else if (g_eventPollsRemaining > 0 && --g_eventPollCountdown == 0) {
        bool needFullReload = sendViewFlagsUpdates();
        if (needFullReload) {
            if (daemon::menu_la::isActive())
                pushNotification(smi::MenuMessage::AppRecordsChanged);
            g_eventPollsRemaining = 0;
        } else {
            --g_eventPollsRemaining;
            if (g_eventPollsRemaining > 0)
                g_eventPollCountdown = kViewPollIntervalTicks;
        }
    }
    if (g_eventGcMountFailure.exchange(false)) {
        if (daemon::menu_la::isActive()) {
            pushNotification(smi::MenuMessage::GameCardMountFailure, 0,
                             (uint32_t)g_eventGcMountRc.load());
        }
    }
    // Keep the request until a menu is actually there to receive it: consuming
    // it earlier left a freshly started menu showing 0 % with no charge icon.
    if (g_batteryRefreshPending.load() && daemon::menu_la::isActive()) {
        g_batteryRefreshPending.store(false);
        pushBatteryStatusNotification(true);
        g_batteryPollCountdown = 50;
    } else if (daemon::menu_la::isActive()) {
        if (g_batteryPollCountdown > 0)
            --g_batteryPollCountdown;
        if (g_batteryPollCountdown <= 0) {
            pushBatteryStatusNotification(false);
            g_batteryPollCountdown = 50;
        }
    }

    if (g_menuRelaunchCooldown > 0)
        --g_menuRelaunchCooldown;

    // In-game notifier: only while a game is in front (not on HOME, an applet,
    // or during a power sequence).
    daemon::notifier::reconcile(!g_powerSequenceStarted.load() && daemon::app::isRunning() &&
                                daemon::app::hasForeground() && !daemon::menu_la::isActive() &&
                                !g_foregroundAppletActive);
    // The link with the other console: only while the menu asked for it.
    if (!g_powerSequenceStarted.load())
        daemon::share::reconcile(g_asleep, daemon::app::hasForeground(),
                                 daemon::app::isRunning() ? daemon::app::suspendedTitleId() : 0);

    guardPoll();
    guardTestTick();
    menuReadyWatchTick();

    if (daemon::menu_la::checkFinished(processMenuStorage)) {
        g_menuReadyWatchTick = 0;
        g_menuReadyWatchSerial = 0;
        switchu::FileLog::log("[main] menu exited (reason=%d)",
            (int)daemon::menu_la::exitReason());
        if (guardOnMenuExit())
            ++g_menuFastExitCount;
        if (g_menuFastExitCount >= 3 && g_menuRelaunchCooldown < 500) {
            g_menuRelaunchCooldown = 500;
            switchu::FileLog::log("[main] menu fast-exit guard active count=%d cooldown=%d",
                                  g_menuFastExitCount, g_menuRelaunchCooldown);
        }
        didWork = true;
    }
    guardHealthTick();

    if (daemon::app::pollTerminate()) {
        routeFinishedApplication("terminate");
        didWork = true;
    }

    didWork |= consumeOneAction();

    if (daemon::app::checkFinished()) {
        routeFinishedApplication("natural");
        didWork = true;
    }

    // Recovery: relaunch the menu when nothing else owns the screen.
    //
    // The original condition required !isRunning(), which prevented recovery
    // when a game was still suspended (running without foreground). If the
    // menu died unexpectedly above a suspended game the user was stuck in
    // the game with no way to reach HOME. Allow relaunch when the only
    // running application has no foreground (it is suspended), because a
    // new menu can coexist with a suspended title exactly as HOME does.
    const bool appBlocksRelaunch = daemon::app::isRunning()
                                && daemon::app::hasForeground();
    if (!didWork && g_menuRelaunchCooldown <= 0 && g_actionQueue.empty() &&
        !appBlocksRelaunch && !daemon::menu_la::hasHolder() &&
        !g_foregroundAppletActive) {
        if (daemon::app::isRunning()) {
            switchu::FileLog::log("[main] menu died above suspended app 0x%016lX; relaunching menu",
                                  daemon::app::suspendedTitleId());
        } else {
            switchu::FileLog::log("[main] no app/menu active; relaunching menu");
        }
        const Result idleRc = daemon::menu_la::launch(
            smi::MenuStartMode::MainMenu,
            buildSystemStatus(
                daemon::app::isRunning()
                    ? smi::MenuTransitionReason::HomeRequest
                    : smi::MenuTransitionReason::IdleRecovery,
                armGetSystemTick()));
        if (R_FAILED(idleRc))
            guardOnLaunchFailure(idleRc);
    }
}


static Thread g_eventThread = {};
static std::atomic<bool> g_eventRunning{false};

static void eventManagerThreadFunc(void* arg) {
    (void)arg;
    switchu::FileLog::log("[event] thread alive");

    Event recordEvent = {};
    Result rc = nsGetApplicationRecordUpdateSystemEvent(&recordEvent);
    if (R_FAILED(rc)) {
        switchu::FileLog::log("[event] nsGetApplicationRecordUpdateSystemEvent FAIL: 0x%X", rc);
        return;
    }
    switchu::FileLog::log("[event] registered ApplicationRecordUpdateSystemEvent");

    Event gcMountFailEvent = {};
    bool hasGcEvent = false;
    if (hosversionAtLeast(3, 0, 0)) {
        rc = nsGetGameCardMountFailureEvent(&gcMountFailEvent);
        if (R_SUCCEEDED(rc)) {
            hasGcEvent = true;
            switchu::FileLog::log("[event] registered GameCardMountFailureEvent");
        } else {
            switchu::FileLog::log("[event] nsGetGameCardMountFailureEvent FAIL: 0x%X", rc);
        }
    } else {
        switchu::FileLog::log("[event] GameCardMountFailureEvent not supported on this firmware");
    }

    PsmSession psmSession{};
    bool hasPsmEvent = false;
    if (g_psmReady) {
        rc = psmBindStateChangeEvent(&psmSession, true, true, true);
        if (R_SUCCEEDED(rc)) {
            hasPsmEvent = true;
            switchu::FileLog::log("[event] registered PSM state change event");
        } else {
            switchu::FileLog::log("[event] psmBindStateChangeEvent FAIL: 0x%X", rc);
        }
    } else {
        switchu::FileLog::log("[event] PSM unavailable; battery events disabled");
    }

    while (g_eventRunning.load()) {
        daemon::battery_care::tick();
        s32 evIdx = -1;
        Result waitRc;
        if (hasGcEvent && hasPsmEvent) {
            waitRc = waitMulti(&evIdx, 1'000'000'000ULL,
                waiterForEvent(&recordEvent),
                waiterForEvent(&gcMountFailEvent),
                waiterForEvent(&psmSession.StateChangeEvent));
        } else if (hasGcEvent) {
            waitRc = waitMulti(&evIdx, 1'000'000'000ULL,
                waiterForEvent(&recordEvent),
                waiterForEvent(&gcMountFailEvent));
        } else if (hasPsmEvent) {
            waitRc = waitMulti(&evIdx, 1'000'000'000ULL,
                waiterForEvent(&recordEvent),
                waiterForEvent(&psmSession.StateChangeEvent));
        } else {
            waitRc = waitMulti(&evIdx, 1'000'000'000ULL,
                waiterForEvent(&recordEvent));
        }

        if (waitRc == KERNELRESULT(TimedOut)) continue;
        if (R_FAILED(waitRc)) continue;

        if (evIdx == 0) {
            eventClear(&recordEvent);
            switchu::FileLog::log("[event] ApplicationRecordUpdateSystemEvent fired");

            g_recordEventMs.store(armTicksToNs(armGetSystemTick()) / 1'000'000ULL);
            g_appCatalogRefreshPending.store(true);
            g_eventRefreshPending.store(true);
            ueventSignal(&g_mainWakeEvent);
        } else if (evIdx == 1 && hasGcEvent) {
            eventClear(&gcMountFailEvent);

            Result failRc = switchu::ns::getLastGameCardMountFailure();
            switchu::FileLog::log("[event] GameCardMountFailure rc=0x%X", failRc);

            g_eventGcMountRc.store(failRc);
            g_eventGcMountFailure.store(true);
        } else if ((hasGcEvent && hasPsmEvent && evIdx == 2) ||
                   (!hasGcEvent && hasPsmEvent && evIdx == 1)) {
            eventClear(&psmSession.StateChangeEvent);
            switchu::FileLog::log("[event] PSM state change fired");
            g_batteryRefreshPending.store(true);
        }

        svcSleepThread(100'000ULL);
    }

    eventClose(&recordEvent);
    if (hasGcEvent) eventClose(&gcMountFailEvent);
    if (hasPsmEvent) psmUnbindStateChangeEvent(&psmSession);
    switchu::FileLog::log("[event] thread exiting");
}

static Result startEventManager() {
    g_eventRunning.store(true);
    Result rc = threadCreate(&g_eventThread, eventManagerThreadFunc, nullptr,
                             nullptr, 0x4000, 0x2C, 3);
    if (R_FAILED(rc)) {
        switchu::FileLog::log("[event] threadCreate FAIL: 0x%X", rc);
        return rc;
    }
    rc = threadStart(&g_eventThread);
    if (R_FAILED(rc)) {
        switchu::FileLog::log("[event] threadStart FAIL: 0x%X", rc);
        threadClose(&g_eventThread);
        return rc;
    }
    switchu::FileLog::log("[event] thread started");
    return 0;
}

static void stopEventManager() {
    g_eventRunning.store(false);
    threadWaitForExit(&g_eventThread);
    threadClose(&g_eventThread);
    switchu::FileLog::log("[event] thread stopped");
}

int main(int argc, char* argv[]) {
    const uint64_t daemonMainTick = armGetSystemTick();
    switchu::FileLog::log("[daemon] main() entry");

    ueventCreate(&g_mainWakeEvent, true);
    ueventCreate(&g_controlCacheWakeEvent, true);
    Result generalEventRc = appletGetPopFromGeneralChannelEvent(&g_generalChannelEvent);
    g_generalChannelEventReady = R_SUCCEEDED(generalEventRc);
    if (R_FAILED(generalEventRc))
        switchu::FileLog::log("[daemon] general channel event unavailable: 0x%X", generalEventRc);

    appletLoadAndApplyIdlePolicySettings();

    // Repair a launcher update that was interrupted by a power cut before any
    // other disk work runs. If the previous files could not be restored
    // completely, fail closed: do not apply over them and do not launch the menu.
    if (!switchu::daemon::update::recoverInterruptedUpdate()) {
        switchu::FileLog::log("[main] could not recover interrupted update; waiting for operator");
        while (true)
            svcSleepThread(100'000'000ULL);
    }

    // Apply removal before the catalogue workers or an external menu start. A
    // request that cannot be applied blocks staged updates so they cannot
    // restore its qlaunch override behind the player's back.
    const auto uninstallResult = switchu::daemon::self_uninstall::applyStagedRequest();
    if (uninstallResult == switchu::daemon::self_uninstall::StagedRequestResult::Applied) {
        switchu::FileLog::flush();
        switchu::daemon::cart_install::letGoForPower();
        switchu::commitSdCard("power");
        requestPowerStateChange("self-uninstall applied", true);
        while (true)
            svcSleepThread(100'000'000ULL);
        return 0;
    }
    const bool uninstallPending =
        uninstallResult == switchu::daemon::self_uninstall::StagedRequestResult::Pending;
    if (uninstallPending)
        switchu::FileLog::log("[uninstall] pending request blocks update apply");

    // Before the menu exists, so nothing it would replace is open. Never apply
    // an archive while an uninstall marker remains unresolved.
    //
    // And then reboot, rather than carry on into the menu. The payload holds
    // both halves of the launcher, and only one of them can be picked up here:
    // the menu is launched from the card after this runs, so it is the new one,
    // while this daemon was loaded by Atmosphère before any of it happened and
    // stays the old one until the console comes up again. That ran a menu
    // against a daemon one release behind for a whole session -- every
    // daemon-side fix in an update looked as though it had not shipped, and a
    // command the two disagreed about had nothing to catch it. The staging is
    // already cleared and committed by now, so this boots straight through.
    if (!uninstallPending && switchu::daemon::update::applyStagedUpdate()) {
        switchu::daemon::mem::snapshot("update");
        switchu::FileLog::log("[update] applied; rebooting so the new daemon runs");
        switchu::FileLog::flush();
        switchu::daemon::cart_install::letGoForPower();
        switchu::commitSdCard("power");
        requestPowerStateChange("update applied", true);
        while (true)
            svcSleepThread(100'000'000ULL);
        return 0;
    }

    // Before the menu reads its configuration: check if config exists and is valid JSON.
    // If missing/empty/malformed, restore synchronously from verified backup.
    // If config exists and is valid, fast path skips synchronous tree scanning (< 1ms), deferring routine backup.
    const auto preflight = switchu::daemon::config_backup::preflightAndRestoreIfNeeded();
    if (preflight.status == switchu::daemon::config_backup::PreflightStatus::NormalValid) {
        switchu::FileLog::log("[backup] preflight: config present and valid (in %llu us)",
                              static_cast<unsigned long long>(preflight.elapsedUs));
    } else if (preflight.status == switchu::daemon::config_backup::PreflightStatus::CleanInstall) {
        switchu::FileLog::log("[backup] preflight: clean installation (no config or backup)");
    } else if (preflight.status == switchu::daemon::config_backup::PreflightStatus::RestoredSuccessfully) {
        switchu::FileLog::log("[backup] preflight: restored configuration from backup (%u copied in %llu us)",
                              preflight.copied, static_cast<unsigned long long>(preflight.elapsedUs));
    } else if (preflight.restorationFailed) {
        switchu::FileLog::log("[backup] preflight: recovery failed; forcing safe mode");
    }

    rebuildAppCatalog("boot");

    Result rc = startControlCacheWorker();
    if (R_FAILED(rc))
        switchu::FileLog::log("[daemon] control cache worker failed: 0x%X (non-fatal)", rc);

    rc = startEventManager();
    if (R_FAILED(rc))
        switchu::FileLog::log("[daemon] event manager failed: 0x%X (non-fatal)", rc);

    // OmniLaunch-Mod: game card installs, in the background.
    switchu::daemon::cart_install::start();

    {
        using namespace switchu::boot_guard;
        g_guard = switchu::daemon::guard_store::load();
        Verdict bootVerdict = Verdict::Relaunch;
        const bool hadMarker = g_guard.inFlight;
        const bool stockPending = g_guard.stage == Stage::Stock;
        g_guard = onDaemonBoot(g_guard, &bootVerdict);
        if (preflight.restorationFailed) {
            g_guard.stage = Stage::Safe;
            guardPersist("restore-failed");
        }
        switchu::FileLog::log("[guard] boot: stage=%s fast=%u safe_fast=%u previous-run-unfinished=%d",
                              stageName(g_guard.stage), g_guard.fastExits,
                              g_guard.safeFastExits, hadMarker ? 1 : 0);
        if (hadMarker)
            guardPersist("boot-unfinished-run");
        if (stockPending || bootVerdict == Verdict::FallBackToStock)
            guardFallBackToStock(stockPending ? "stock fallback was pending"
                                              : "previous runs failed in safe mode");
    }
    switchu::FileLog::log("[daemon] launching menu...");    rc = daemon::menu_la::launch(
        smi::MenuStartMode::StartupBoot,
        buildSystemStatus(smi::MenuTransitionReason::StartupBoot, daemonMainTick));
    if (R_FAILED(rc))
        switchu::FileLog::log("[daemon] menu launch failed: 0x%X", rc);

    // Start-up ran unbuffered so a hang leaves a trace. From here every line
    // was a write plus an SD commit on this thread, the one that serves HOME
    // and the menu's commands, while the menu loads from the same card; the
    // loop's flushIfStale() writes the buffer instead. Crash, power and wedge
    // paths keep their explicit flush().
    switchu::FileLog::log("[daemon] main loop running, log buffering enabled");
    switchu::FileLog::setImmediate(false);

    while (g_running.load()) {
        if (g_powerSequenceStarted.load()) {
            // Idle until the system kills us. No filesystem access from here
            // on: the card is the thing being corrupted, and every write
            // issued during a shutdown is a chance to be interrupted midway.
            svcSleepThread(50'000'000ULL);
            continue;
        }
        ensureWallClock();
        mainLoop();
        switchu::daemon::cart_install::setGameInFront(
            switchu::daemon::app::hasForeground(),
            switchu::daemon::app::isRunning() ? switchu::daemon::app::suspendedTitleId() : 0);
        // The daemon never closes its log, so drain the write buffer on a timer.
        switchu::FileLog::flushIfStale();
        svcSleepThread(10'000'000ULL);
    }

    stopEventManager();
    stopControlCacheWorker();
    switchu::daemon::config_backup::stopDeferredBackup();
    daemon::menu_la::terminate();
    daemon::app::cleanup();
    switchu::FileLog::log("[daemon] shutdown complete");
    return 0;
}
