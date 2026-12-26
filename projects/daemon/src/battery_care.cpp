#include "battery_care.hpp"
#include "daemon_state.hpp"
#include <switchu/battery_limit.hpp>
#include <switchu/file_log.hpp>
#include <atomic>
#include <mutex>
#include <switch.h>

namespace switchu::daemon::battery_care {
using core::g_psmReady;
namespace {
constexpr std::uint64_t kEveryNs = 15'000'000'000ULL, kSettleNs = 10'000'000'000ULL;
std::mutex g_mutex;
switchu::battery::Limiter g_limiter;
std::uint64_t g_lookedAt = 0, g_givenAt = 0;
int g_failures = 0;

// IPsmServer: 2 EnableBatteryCharging, 3 DisableBatteryCharging,
// 4 IsBatteryChargingEnabled. Nothing else of the charger is touched.
Result setCharging(bool on) { return serviceDispatch(psmGetServiceSession(), on ? 2 : 3); }
Result chargingOn(bool& on) {
    u8 out = 1;
    const Result rc = serviceDispatchOut(psmGetServiceSession(), 4, out);
    on = (out & 1) != 0;
    return rc;
}
} // namespace

void tick() {
    if (!g_psmReady || g_failures >= 5)
        return;
    std::lock_guard<std::mutex> guard(g_mutex);
    const std::uint64_t now = armGetSystemTick();
    if (g_lookedAt != 0 && armTicksToNs(now - g_lookedAt) < kEveryNs)
        return;
    if (g_givenAt != 0 && armTicksToNs(now - g_givenAt) < kSettleNs)
        return; // on its way to sleep
    g_lookedAt = now;
    const int limit = switchu::battery::readLimit();
    u32 percent = 0;
    PsmChargerType charger = PsmChargerType_Unconnected;
    bool on = true;
    Result rc = psmGetBatteryChargePercentage(&percent);
    if (R_SUCCEEDED(rc)) rc = psmGetChargerType(&charger);
    if (R_SUCCEEDED(rc)) rc = chargingOn(on);
    if (R_FAILED(rc)) {
        ++g_failures;
        switchu::FileLog::log("[charge] cannot be read: 0x%X", rc);
        return;
    }
    const auto act = g_limiter.decide(static_cast<int>(percent), limit, charger != PsmChargerType_Unconnected, on);
    if (act == switchu::battery::Act::None) {
        g_failures = 0;
        return;
    }
    rc = setCharging(act == switchu::battery::Act::Resume);
    g_failures = R_FAILED(rc) ? g_failures + 1 : 0;
    switchu::FileLog::log("[charge] %s at %u%% limit=%d charger=%d rc=0x%X",
                          act == switchu::battery::Act::Stop ? "stopped" : "resumed", percent, limit, static_cast<int>(charger), rc);
}

void giveBack(const char* why) {
    if (!g_psmReady)
        return;
    std::lock_guard<std::mutex> guard(g_mutex);
    g_givenAt = armGetSystemTick();
    bool on = true;
    if (R_FAILED(chargingOn(on)) || on)
        return;
    g_limiter.held = false;
    const Result rc = setCharging(true);
    switchu::FileLog::log("[charge] resumed (%s) rc=0x%X", why, rc);
}

} // namespace switchu::daemon::battery_care
