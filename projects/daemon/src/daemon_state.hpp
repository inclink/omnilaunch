#pragma once
// State and functions shared by the daemon's own files (it was all one
// main.cpp). Every variable is declared here and defined once, in
// daemon_state.cpp, where its comment is. main.cpp keeps main() and mainLoop().
//
// The headers below hold state too (which game is open, the menu's holder):
// it must stay `inline`, never `static`, or each file would get its own copy.

#include <switch.h>
#include <switch/applets/friends_la.h>
#include <cstdlib>
#include <switchu/smi_protocol.hpp>
#include <switchu/smi_helpers.hpp>
#include <switchu/control_cache.hpp>
#include <switchu/ns_ext.hpp>
#include <switchu/file_log.hpp>
#include <switchu/time_budget.hpp>
#include <switchu/sd_commit.hpp>
#include <switchu/legacy_migration.hpp>
#include "app_manager.hpp"
#include "ecs.hpp"
#include "update_apply.hpp"
#include "config_backup.hpp"
#include "cart_install.hpp"
#include "self_uninstall.hpp"
#include "boot_guard_store.hpp"
#include <switchu/boot_guard.hpp>
#include "menu_launcher.hpp"
#include "mem_probe.hpp"
#include "library_applet_runner.hpp"
#include "system_action_queue.hpp"
#include "notifier_control.hpp"
#include "share_control.hpp"
#include <ctime>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <mutex>
#include <vector>
#include <string>
#include <utility>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace switchu::daemon::core {

enum class ActionType : uint32_t {
    LaunchApplication,
    ResumeApplication,
    OpenAlbum,
    OpenMiiEditor,
    OpenControllers,
    OpenControllerRemapping,
    OpenNetConnect,
    OpenUserPage,
    OpenUserCreator,
    LaunchHomebrewApp,
};

struct Action {
    ActionType type;
    uint64_t title_id = 0;
    AccountUid uid = {};
    smi::LaunchTransitionTrace transition{};
    uint64_t commandReceivedTick = 0;
    bool homebrewRetry = false; // the same launch again, in another game
#ifdef SWITCHU_PREFLIGHT_EDGE_TEST
    bool injectLaunchFailure = false;
#endif
#ifdef SWITCHU_RESUME_FAILURE_TEST
    bool injectResumeForegroundFailure = false;
#endif
};

struct ScopedService {
    Service value{};

    ScopedService() = default;
    ScopedService(const ScopedService&) = delete;
    ScopedService& operator=(const ScopedService&) = delete;

    ~ScopedService() {
        serviceClose(&value);
    }
};

inline constexpr s32 kMaxTrackedApplicationRecords = 1024;

extern bool g_timeReady;
extern bool g_psmReady;
extern std::atomic<bool> g_powerSequenceStarted;
extern std::atomic<bool> g_eventRefreshPending;
extern std::atomic<bool> g_batteryRefreshPending;
extern int g_eventPollCountdown;
extern int g_eventPollsRemaining;
extern int g_menuRelaunchCooldown;
extern int g_menuFastExitCount;
extern uint64_t g_diagLastSleepTick;
extern switchu::boot_guard::State g_guard;
extern switchu::boot_guard::Run g_guardRun;
extern bool g_guardNoticeSent;
extern s32 g_lastRecordCount;
extern uint64_t g_lastRecordTids[1024];
extern int g_appCatalogRefreshDelay;
extern uint64_t g_menuReadyWatchTick;
extern uint32_t g_menuReadyWatchSerial;
extern uint64_t g_sleepPendingTick;
extern uint64_t g_sleepMenuDrawnTick;
extern bool g_asleep;
extern std::atomic<bool> g_controlCacheRefreshPending;
extern std::atomic<int> g_controlCacheRefreshDelay;
extern std::vector<Action> g_actionQueue;
extern bool g_foregroundAppletActive;
extern bool g_pendingForegroundAppletHome;

// power.cpp
void logPerformanceConfiguration(const char* stage);
void restoreNormalPerformance(const char* source);
void requestPowerStateChange(const char* source, bool reboot);
void startSleepSequence(const char* source);
void startPowerSequence(const char* source, smi::SystemMessage action);
bool openMenuForWakeLock(bool beforeSleep = false);
bool wakesToGame();
void requestSleep(const char* source);
void sleepPendingTick();

// clock.cpp
Result setInternetTimeSync(bool enabled);
Result applySystemTime(u64 targetTimestamp, bool isInternetSync);
Result setManualDateTime(const smi::ManualDateTimeArgs& args);
void ensureWallClock();

// app_catalog.cpp
bool shouldDeferViewPolling();
bool listApplicationRecords(std::vector<switchu::ns::ExtApplicationRecord>& records,
                            const char* tag);
bool queryApplicationViews(const std::vector<switchu::ns::ExtApplicationRecord>& records,
                           std::vector<switchu::ns::ExtApplicationView>& views,
                           const char* tag);
// The games of a USB drive that came or went since the last rebuild; the names
// and icons still missing are asked for. `missing`: how many of those there are.
bool usbTitlesMoving(int& missing);
bool rebuildAppCatalog(const char* reason, bool* outChanged = nullptr);
void cancelViewPolling(const char* reason);
bool sendViewFlagsUpdates();
Result startControlCacheWorker();
void stopControlCacheWorker();
// Name and icon of a title read again from its content, now (any thread).
// False when it could not be read; `keepOld`: what was kept of it then stays.
bool refreshControlData(uint64_t titleId, bool keepOld = false);

// menu_messages.cpp
smi::SystemStatus buildSystemStatus(
    smi::MenuTransitionReason reason = smi::MenuTransitionReason::Unknown,
    uint64_t originTick = 0);
void pushNotification(smi::MenuMessage msg,
                      uint64_t app_id = 0,
                      uint32_t payload = 0);
bool queryBatteryStatus(uint8_t& percent, PsmChargerType& chargerType);
void pushBatteryStatusNotification(bool force);
bool takeForegroundFromRunningApp(const char* source);
void handleGeneralChannel();
void handleAppletMessages();
void logApplicationLaunchTrace(const Action& action,
                               const daemon::app::LaunchTiming& timing,
                               uint64_t holderFinishedTick);
void logApplicationResumeTrace(const Action& action,
                               const daemon::app::ResumeTiming& timing,
                               uint64_t holderFinishedTick);
void processMenuStorage(AppletStorage& st);
void handleMenuCommand();

// launch_actions.cpp
bool homebrewClosesOnHome();
bool homebrewHostRunning();
void releaseHomebrewHost();
bool retryHomebrewHost(bool byItself); // before releasing it
bool consumeOneAction();

// boot_protection.cpp
uint64_t guardNowMs();
void guardPersist(const char* why);
void guardFallBackToStock(const char* why);
void guardPoll();
bool guardOnMenuExit();
void guardOnLaunchFailure(Result rc);
void guardHealthTick();
void guardTestTick();
void menuReadyWatchTick();

} // namespace switchu::daemon::core
