#pragma once
// A radio that does what the test says.
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
using Result = std::uint32_t;
#define R_FAILED(x) ((x) != 0)
struct BtdrvAddress { std::uint8_t address[6]; };
struct BtmAudioDevice { BtdrvAddress addr; char name[0xF9]; };
namespace bluetooth {
inline bool ready = true, radio = false, looking = false, failed = false; inline int starts = 0, stops = 0;
inline std::vector<BtmAudioDevice> paired, near; inline BtmAudioDevice connected{}, asked{};
inline bool IsAvailable() { return ready; } inline bool IsRadioEnabled() { return radio; } inline Result SetRadioEnabled(bool on) { radio = on; return 0; }
inline auto ListPairedAudioDevices() { return paired; } inline auto ListDiscoveredAudioDevices() { return near; } inline auto GetConnectedAudioDevice() { return connected; }
inline Result ConnectAudioDevice(const BtmAudioDevice& d) { asked = d; looking = false; return 0; } inline Result DisconnectAudioDevice(const BtmAudioDevice&) { connected = {}; return 0; }
inline Result UnpairAudioDevice(const BtmAudioDevice& d) { std::erase_if(paired, [&](auto& p) { return !std::memcmp(&p.addr, &d.addr, 6); }); return 0; }
inline std::string DeviceName(const BtmAudioDevice& d) { return d.name; }
inline void StartDiscovery() { looking = true; ++starts; near.clear(); } inline void StopDiscovery() { if (looking) ++stops; looking = false; } inline bool IsDiscovering() { return looking; } inline bool DiscoveryFailed() { const bool f = failed; failed = false; return f; }
inline bool IsDeviceValid(const BtmAudioDevice& d) { static const BtdrvAddress no{}; return std::memcmp(&d.addr, &no, 6) != 0; }
}
