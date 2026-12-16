// The console clock: manual date, internet time, and the daemon's own.
#include "daemon_state.hpp"

namespace switchu::daemon::core {

static Result openTimeAdminService(ScopedService& out) {
    const Result rc = smGetService(&out.value, "time:a");
    switchu::FileLog::log(
        "[settings-time] daemon open time:a rc=0x%X", rc);
    return rc;
}

static Result setLiveAutomaticCorrection(bool enabled) {
    ScopedService admin;
    Result rc = openTimeAdminService(admin);
    if (R_SUCCEEDED(rc)) {
        const u8 flag = enabled ? 1 : 0;
        rc = serviceDispatchIn(&admin.value, 101, flag);
    }

    switchu::FileLog::log(
        "[settings-time] daemon live automaticCorrection enabled=%d rc=0x%X",
        enabled ? 1 : 0, rc);
    return rc;
}

Result setInternetTimeSync(bool enabled) {
    const Result setsysRc =
        setsysSetUserSystemClockAutomaticCorrectionEnabled(enabled);
    const Result liveRc = R_SUCCEEDED(setsysRc)
        ? setLiveAutomaticCorrection(enabled)
        : setsysRc;

    bool confirmed = !enabled;
    const Result confirmRc =
        setsysIsUserSystemClockAutomaticCorrectionEnabled(&confirmed);
    Result result = 0;
    if (R_FAILED(setsysRc)) {
        result = setsysRc;
    } else if (R_FAILED(liveRc)) {
        result = liveRc;
    } else if (R_FAILED(confirmRc)) {
        result = confirmRc;
    } else if (confirmed != enabled) {
        result = MAKERESULT(Module_Libnx, 908);
    }

    switchu::FileLog::log(
        "[settings-time] daemon internetTimeSync enabled=%d setsys=0x%X live=0x%X confirm=0x%X state=%d result=0x%X",
        enabled ? 1 : 0, setsysRc, liveRc, confirmRc,
        confirmed ? 1 : 0, result);
    return result;
}

static Result setClockByService(const char* srvName, u32 getClockCmd, u64 timestamp) {
    ScopedService srv;
    Result rc = smGetService(&srv.value, srvName);
    if (R_FAILED(rc)) {
        switchu::FileLog::log("[settings-time] smGetService(%s) failed: 0x%X", srvName, rc);
        return rc;
    }
    ScopedService clock;
    rc = serviceDispatch(&srv.value, getClockCmd,
        .out_num_objects = 1,
        .out_objects = &clock.value,
    );
    if (R_FAILED(rc)) {
        switchu::FileLog::log("[settings-time] %s cmd %u failed: 0x%X", srvName, getClockCmd, rc);
        return rc;
    }
    rc = serviceDispatchIn(&clock.value, 1, timestamp);
    switchu::FileLog::log("[settings-time] %s cmd %u SetCurrentTime(%llu) rc=0x%X",
        srvName, getClockCmd, (unsigned long long)timestamp, rc);
    return rc;
}

Result applySystemTime(u64 targetTimestamp, bool isInternetSync) {
    switchu::timebudget::FullScope timeScope; // clocks for this call only
    // 1. Set NetworkSystemClock using time:s cmd 1 (GetStandardNetworkSystemClock)
    const Result netRc = setClockByService("time:s", 1, targetTimestamp);

    // 2. Set LocalSystemClock using time:a cmd 4 (GetStandardLocalSystemClock)
    const Result localRc = setClockByService("time:a", 4, targetTimestamp);

    // 3. Set UserSystemClock using time:a cmd 0 (GetStandardUserSystemClock)
    const Result userRc = setClockByService("time:a", 0, targetTimestamp);

    // 4. Update persistent automatic correction setting in setsys and live in time:a
    const Result setsysRc = setsysSetUserSystemClockAutomaticCorrectionEnabled(isInternetSync);
    const Result liveRc = setLiveAutomaticCorrection(isInternetSync);

    u64 actual = 0;
    Result readRc = timeGetCurrentTime(TimeType_UserSystemClock, &actual);

    switchu::FileLog::log(
        "[settings-time] applySystemTime posix=%llu internet=%d net=0x%X local=0x%X user=0x%X setsys=0x%X live=0x%X actual=%llu readRc=0x%X",
        (unsigned long long)targetTimestamp, isInternetSync ? 1 : 0,
        netRc, localRc, userRc, setsysRc, liveRc,
        (unsigned long long)actual, readRc);
    // time() counts from the boot time libnx read: read it again.
    switchu::timebudget::refreshBootTime(/*force=*/true);

    if (R_FAILED(localRc) && R_FAILED(userRc) && R_FAILED(netRc)) {
        return localRc != 0 ? localRc : (userRc != 0 ? userRc : netRc);
    }
    // The menu now reports this result to the player, so success has to mean
    // the clock the home screen shows reads the new time, not merely that one
    // of the three clocks accepted it. A couple of minutes of slack covers the
    // time spent getting here.
    constexpr u64 kClockSlackSeconds = 120;
    if (R_SUCCEEDED(readRc)) {
        const u64 drift = actual > targetTimestamp ? actual - targetTimestamp
                                                   : targetTimestamp - actual;
        if (drift > kClockSlackSeconds)
            return MAKERESULT(Module_Libnx, 909);
    }
    return 0;
}

Result setManualDateTime(const smi::ManualDateTimeArgs& args) {
    switchu::timebudget::FullScope timeScope; // time zone rule for the conversion
    TimeCalendarTime calendar{};
    calendar.year = static_cast<u16>(args.year);
    calendar.month = static_cast<u8>(args.month);
    calendar.day = static_cast<u8>(args.day);
    calendar.hour = static_cast<u8>(args.hour);
    calendar.minute = static_cast<u8>(args.minute);
    calendar.second = 0;

    u64 timestamps[2]{};
    s32 timestampCount = 0;
    Result rc = timeToPosixTimeWithMyRule(&calendar, timestamps, 2, &timestampCount);
    switchu::FileLog::log(
        "[settings-time] daemon convert %04u-%02u-%02u %02u:%02u rc=0x%X count=%d posix=%llu",
        args.year, args.month, args.day, args.hour, args.minute,
        rc, timestampCount,
        (unsigned long long)(timestampCount > 0 ? timestamps[0] : 0));
    if (R_SUCCEEDED(rc) && timestampCount <= 0)
        rc = MAKERESULT(Module_Libnx, 902);
    if (R_FAILED(rc))
        return rc;

    return applySystemTime(timestamps[0], /*isInternetSync=*/false);
}

// The system clock is not necessarily set when a sysmodule starts at boot, and
// libnx only samples it once. One failed sample would date the whole session
// from 1970, so the sample is retried from the main loop until it looks like a
// real date -- after which this costs one comparison per iteration.
static bool g_wallClockReady = false;
void ensureWallClock() {
    if (g_wallClockReady)
        return;
    // Rate-limited inside: at most one attempt every 2 s.
    if (!switchu::timebudget::refreshBootTime())
        return;
    g_timeReady = true;
    const std::time_t now = std::time(nullptr);
    std::tm calendar{};
    if (::localtime_r(&now, &calendar) && calendar.tm_year + 1900 >= 2020) {
        g_wallClockReady = true;
        switchu::FileLog::log("[daemon] wall clock available");
    }
}

} // namespace switchu::daemon::core
