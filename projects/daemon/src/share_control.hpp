#pragma once
// Starts and stops "My other Switch" (OmniLaunch-Mod, projects/share), the
// system module that links the owner's two consoles. Like the notifier, it is
// apart so no network code runs in the daemon, and a fault there ends that
// process only.
//
// The menu asks for it with config/OmniLaunch/share/start; the module removes
// that file once it runs, and leaves by itself when told to or left alone. It
// never runs with a game in front, asleep or while powering off.

#include <switch.h>
#include <switchu/file_log.hpp>

#include <cstdio>
#include <sys/stat.h>

namespace switchu::daemon::share {

inline constexpr u64 kProgramId = 0x0100000000001E01ULL;
inline constexpr const char* kStart = "sdmc:/config/OmniLaunch/share/start";
inline constexpr const char* kStatus = "sdmc:/config/OmniLaunch/share/status.txt";

namespace detail {
inline bool g_pmUp = false;
inline bool g_running = false;
inline int g_failures = 0;
inline u64 g_nextCheck = 0;

inline bool processAlive() {
    if (!g_pmUp) g_pmUp = R_SUCCEEDED(pmshellInitialize());
    u64 pid = 0;
    return g_pmUp && R_SUCCEEDED(pmshellGetProcessId(&pid, kProgramId)) && pid != 0;
}
} // namespace detail

/// Ends it if it runs, waiting up to 200 ms so its files are closed.
inline void stop(const char* why) {
    using namespace detail;
    if (!g_running) return;
    g_running = false;
    if (processAlive()) {
        const Result rc = pmshellTerminateProgram(kProgramId);
        for (int i = 0; i < 40 && processAlive(); ++i) svcSleepThread(5'000'000ULL);
        switchu::FileLog::log("[share] stop (%s) rc=0x%X", why, rc);
    }
    std::remove(kStatus); // the menu must not read an old state
}

/// Main loop. Looks once a second; reads one file name from the card then.
inline void reconcile(bool allowed) {
    using namespace detail;
    if (!allowed) {
        stop("game, sleep or power");
        return;
    }
    const u64 now = armGetSystemTick();
    if (now < g_nextCheck) return;
    g_nextCheck = now + armNsToTicks(1'000'000'000ULL);
    if (g_running) {
        if (processAlive()) return;
        g_running = false;
        std::remove(kStatus);
        switchu::FileLog::log("[share] ended");
    }
    struct stat st{};
    if (stat(kStart, &st) != 0) {
        g_failures = 0;
        return;
    }
    if (g_failures >= 3) {
        std::remove(kStart);
        return;
    }
    if (processAlive()) {
        g_running = true;
        return;
    }
    const NcmProgramLocation loc{kProgramId, NcmStorageId_None, {}};
    u64 pid = 0;
    const Result rc = pmshellLaunchProgram(0, &loc, &pid);
    switchu::FileLog::log("[share] start rc=0x%X pid=%llu", rc, static_cast<unsigned long long>(pid));
    if (R_SUCCEEDED(rc))
        g_running = true;
    else
        ++g_failures;
}

} // namespace switchu::daemon::share
