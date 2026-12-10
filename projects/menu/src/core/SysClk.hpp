#pragma once
// OmniLaunch-Mod: a small client for sys-clk (retronx-team/sys-clk), the
// clock-control sysmodule. The menu only asks it for "overrides": fixed CPU
// and GPU clocks that apply to everything (games included) until changed or
// the console restarts. Nothing here raises clocks past Nintendo's own
// official maximums (CPU 1785 MHz, GPU 921.6 MHz).

#include <cstdint>
#include <string>

namespace sysclk {

/// 0 Automatic (no override: sys-clk profiles / the system decide),
/// 1 Battery saver, 2 Balanced, 3 Maximum (official limits).
constexpr int kPresetCount = 4;

/// True when the sys-clk service answers (installed and running).
bool available();
/// Applies a preset. False when sys-clk is missing or refuses.
bool applyPreset(int preset);
/// CPU / GPU of a preset, in MHz (0 = automatic).
void presetMhz(int preset, int& cpu, int& gpu);

} // namespace sysclk
