// The state the daemon's files share, defined once.
#include "daemon_state.hpp"

namespace switchu::daemon::core {

bool g_timeReady = false;
bool g_psmReady = false;
// Set once a power sequence has been handed to the system. The daemon keeps
// running until it is killed, so without this the main loop carries on writing
// — flushIfStale alone puts the log on the card every couple of seconds — while
// the console is shutting down underneath it.
std::atomic<bool> g_powerSequenceStarted{false};
std::atomic<bool> g_eventRefreshPending{false};
std::atomic<bool> g_batteryRefreshPending{true};
int  g_eventPollCountdown  = 0;
int  g_eventPollsRemaining = 0;
int  g_menuRelaunchCooldown = 0;
int  g_menuFastExitCount = 0;
uint64_t g_diagLastSleepTick = 0;

// Start-up crash-loop guard (switchu/boot_guard.hpp). g_guard mirrors
// config/OmniLaunch/boot_guard.state; g_guardRun tracks the menu process that
// is running now. Both are touched only from the main loop thread.
switchu::boot_guard::State g_guard{};
switchu::boot_guard::Run   g_guardRun{};
bool     g_guardNoticeSent = false;
s32      g_lastRecordCount = 0;
uint64_t g_lastRecordTids[1024] = {};
int g_appCatalogRefreshDelay = 0;
// Menu-ready watchdog. Armed when HOME starts the menu over a suspended
// application; cleared by MenuReady. 2026-11-06: HOME 2.6 s into a game's boot
// started the menu applet (holder start ok, ChangeIntoForeground) but the menu
// process never ran, and every later HOME was forwarded to that dead menu until
// a forced power-off. A menu that has not reported ready by the deadline is
// closed and the suspended game is given back the screen.
uint64_t g_menuReadyWatchTick = 0;
uint32_t g_menuReadyWatchSerial = 0;

// Sleeping with a game in front (OmniLaunch-Mod). The menu is opened first,
// black behind its lock screen, and the console sleeps once it has drawn: the
// wake finds it alive, instead of showing the game's last picture while the
// whole menu starts. See requestSleep().
uint64_t g_sleepPendingTick = 0;      // 0 = no sleep waiting for the menu
uint64_t g_sleepMenuDrawnTick = 0;    // its first frame, 0 = not yet
bool g_asleep = false;                // sleep asked for, no wake seen yet
std::atomic<bool> g_controlCacheRefreshPending{false};
std::atomic<int> g_controlCacheRefreshDelay{0};

std::vector<Action> g_actionQueue;
bool g_foregroundAppletActive = false;
bool g_pendingForegroundAppletHome = false;

} // namespace switchu::daemon::core
