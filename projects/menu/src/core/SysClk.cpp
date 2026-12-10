#include "core/SysClk.hpp"
#include "core/DebugLog.hpp"

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace sysclk {
namespace {

// sys-clk IPC (common/include/sysclk/ipc.h): service "sys:clk",
// command 0 GetApiVersion, 8 SetOverride { module, hz }.
constexpr int kCmdGetApiVersion = 0;
constexpr int kCmdSetOverride = 8;
enum Module : std::uint32_t { kCpu = 0, kGpu = 1 };

struct Preset { std::uint32_t cpuHz, gpuHz; };
constexpr Preset kPresets[kPresetCount] = {
    {0, 0},                      // automatic
    {1020000000u, 307200000u},   // battery saver
    {1224000000u, 614400000u},   // balanced
    {1785000000u, 921600000u},   // maximum (official limits)
};

#ifdef __SWITCH__
bool openService(Service& srv) {
    return R_SUCCEEDED(smGetService(&srv, "sys:clk"));
}
#endif

} // namespace

void presetMhz(int preset, int& cpu, int& gpu) {
    if (preset < 0 || preset >= kPresetCount) preset = 0;
    cpu = static_cast<int>(kPresets[preset].cpuHz / 1000000u);
    gpu = static_cast<int>(kPresets[preset].gpuHz / 1000000u);
}

bool available() {
#ifdef __SWITCH__
    Service srv{};
    if (!openService(srv))
        return false;
    std::uint32_t version = 0;
    const Result rc = serviceDispatchOut(&srv, kCmdGetApiVersion, version);
    serviceClose(&srv);
    return R_SUCCEEDED(rc) && version > 0;
#else
    return false;
#endif
}

bool applyPreset(int preset) {
#ifdef __SWITCH__
    if (preset < 0 || preset >= kPresetCount)
        return false;
    Service srv{};
    if (!openService(srv)) {
        DebugLog::log("[sysclk] service not available");
        return false;
    }
    struct { std::uint32_t module; std::uint32_t hz; } args{};
    args.module = kCpu;
    args.hz = kPresets[preset].cpuHz;
    Result rc = serviceDispatchIn(&srv, kCmdSetOverride, args);
    if (R_SUCCEEDED(rc)) {
        args.module = kGpu;
        args.hz = kPresets[preset].gpuHz;
        rc = serviceDispatchIn(&srv, kCmdSetOverride, args);
    }
    serviceClose(&srv);
    DebugLog::log("[sysclk] preset %d -> 0x%x", preset, rc);
    return R_SUCCEEDED(rc);
#else
    (void)preset;
    return false;
#endif
}

} // namespace sysclk
