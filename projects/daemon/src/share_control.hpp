#pragma once
// Starts and stops the sharing between consoles (OmniLaunch-Mod, projects/share), the
// system module that sends to one nearby and receives from it. Like the notifier, it is
// apart so no network code runs in the daemon, and a fault there ends that
// process only.
//
// The menu asks for it with config/OmniLaunch/share/start; the module removes
// that file once it runs, and leaves by itself when told to or left alone. It
// does not run with a game in front, asleep or while powering off, except when
// it is sending or receiving something (the file "busy"): then it is told about
// the game (game.txt) and waits by itself, and after sleeping it goes on.

#include <switch.h>
#include <switchu/file_log.hpp>

#include <cstdio>
#include <sys/stat.h>

namespace switchu::daemon::share {

inline constexpr u64 kProgramId = 0x0100000000001E01ULL;
inline constexpr const char* kStart = "sdmc:/config/OmniLaunch/share/start";
inline constexpr const char* kBusy = "sdmc:/config/OmniLaunch/share/busy";
inline constexpr const char* kGame = "sdmc:/config/OmniLaunch/share/game.txt";
inline constexpr const char* kStatus = "sdmc:/config/OmniLaunch/share/status.txt";

/// From the menu: it stopped answering. It is ended, and starts clean next time.
inline constexpr const char* kKill = "sdmc:/config/OmniLaunch/share/kill";
inline constexpr const char* kStartError = "sdmc:/config/OmniLaunch/share/start_error.txt";

namespace detail {
inline bool g_pmUp = false;
inline bool g_running = false;
inline int g_failures = 0;
inline u64 g_nextCheck = 0;
inline int g_saidFront = -1;
inline u64 g_saidGame = 0;
inline u64 g_startedAt = 0;

// For the menu, which says it with its code.
inline void sayError(const char* what, Result rc) {
    if (std::FILE* f = std::fopen(kStartError, "w")) {
        std::fprintf(f, "%s 0x%X\n", what, rc);
        std::fclose(f);
    }
}

inline bool processAlive() {
    if (!g_pmUp) g_pmUp = R_SUCCEEDED(pmshellInitialize());
    u64 pid = 0;
    return g_pmUp && R_SUCCEEDED(pmshellGetProcessId(&pid, kProgramId)) && pid != 0;
}
} // namespace detail

/// Sending or receiving. Only asked while it runs: one file name.
inline bool busy() {
    struct stat st{};
    return detail::g_running && stat(kBusy, &st) == 0;
}

/// What the module needs to know of the games here, when it changes.
inline void sayGame(bool front, u64 open) {
    using namespace detail;
    if (g_saidFront == (front ? 1 : 0) && g_saidGame == open) return;
    if (std::FILE* f = std::fopen(kGame, "w")) {
        std::fprintf(f, "%d %016llx\n", front ? 1 : 0, static_cast<unsigned long long>(open));
        std::fclose(f);
        g_saidFront = front ? 1 : 0;
        g_saidGame = open;
    }
}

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
    std::remove(kBusy);
}

/// Main loop. Looks once a second; reads one file name from the card then.
/// `front`: a game or a program is in front of the HOME; `open`: the game that
/// is open, also behind it. `off`: asleep or on its way to turn off.
inline void reconcile(bool off, bool front, u64 open) {
    using namespace detail;
    const u64 now = armGetSystemTick();
    if (off || front) {
        if (!g_running) return;
        if (now < g_nextCheck && g_saidFront == (front ? 1 : 0)) return;
        g_nextCheck = now + armNsToTicks(1'000'000'000ULL);
        if (busy())
            sayGame(front, open);
        else
            stop("game, sleep or power");
        return;
    }
    if (g_running) sayGame(false, open);
    if (now < g_nextCheck) return;
    g_nextCheck = now + armNsToTicks(1'000'000'000ULL);
    if (g_running) {
        struct stat asked{};
        if (stat(kKill, &asked) == 0) {
            std::remove(kKill);
            stop("it does not answer");
            return;
        }
        if (processAlive()) return;
        g_running = false;
        // Halfway, or as soon as it began: it stopped, it did not end. What
        // it said by itself is kept.
        struct stat had{};
        const bool halfway = stat(kBusy, &had) == 0;
        const bool atOnce = armTicksToNs(now - g_startedAt) < 4'000'000'000ULL;
        if ((halfway || atOnce) && stat(kStartError, &had) != 0) sayError("ended", 0);
        std::remove(kStatus);
        std::remove(kBusy);
        switchu::FileLog::log("[share] ended%s", halfway ? " halfway" : atOnce ? " at once" : "");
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
    std::remove(kKill); // of an earlier one
    const NcmProgramLocation loc{kProgramId, NcmStorageId_None, {}};
    u64 pid = 0;
    const Result rc = pmshellLaunchProgram(0, &loc, &pid);
    switchu::FileLog::log("[share] start rc=0x%X pid=%llu", rc, static_cast<unsigned long long>(pid));
    if (R_SUCCEEDED(rc)) {
        g_running = true;
        g_saidFront = -1;
        g_startedAt = now;
    } else {
        ++g_failures;
        sayError("launch", rc);
    }
}

} // namespace switchu::daemon::share
