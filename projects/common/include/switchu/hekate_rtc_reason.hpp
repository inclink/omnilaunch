#pragma once
// The "reboot reason" Hekate reads from the power chip's clock (max77620-rtc.h
// there): reason in 4 bits, entry number in 4, "from bootloader/ini" in 1.
namespace switchu::hekate_rtc {

inline constexpr unsigned kReasonMenu = 2;
inline constexpr int kMaxEntry = 15;
/// Start entry `number` (1..15) of bootloader/ini, this once.
inline constexpr unsigned reasonForListEntry(int number) {
    return 1u | (static_cast<unsigned>(number) & 15u) << 4 | 1u << 8;
}

} // namespace switchu::hekate_rtc
