#pragma once

#include <vector>
#include <cstring>
#include <string>
#include <switch.h>

namespace bluetooth {

void Initialize();
void Finalize();

bool IsAvailable();
bool IsRadioEnabled();
Result SetRadioEnabled(bool enabled);

std::vector<BtmAudioDevice> ListPairedAudioDevices();
bool HasPairedChanges();

BtmAudioDevice GetConnectedAudioDevice();
bool HasConnectedChanges();

std::vector<BtmAudioDevice> ListDiscoveredAudioDevices();
bool HasDiscoveredChanges();

Result ConnectAudioDevice(const BtmAudioDevice& device);
Result DisconnectAudioDevice(const BtmAudioDevice& device);
Result UnpairAudioDevice(const BtmAudioDevice& device);
std::string DeviceName(const BtmAudioDevice& device);

/// Looks for audio devices for half a minute. The console ends each of its own
/// searches after some seconds, so it is started again until the time is over;
/// what was found stays in the list. `Failed` is read once per start.
void StartDiscovery();
void StopDiscovery();
bool IsDiscovering();
bool DiscoveryFailed();

/// Looking for new controllers (the sync button). btm calls can block, so it
/// runs on the worker; `Failed` is read once per start.
void StartGamepadPairing();
void StopGamepadPairing();
/// Starts it again if the console ended it by itself while still wanted.
void KeepGamepadPairing();
bool GamepadPairingFailed();

inline bool AddressesEqual(const BtdrvAddress& a, const BtdrvAddress& b) {
    return memcmp(&a, &b, sizeof(BtdrvAddress)) == 0;
}

inline bool IsDeviceValid(const BtmAudioDevice& device) {
    static constexpr BtdrvAddress kInvalid = {0, 0, 0, 0, 0, 0};
    return memcmp(&device.addr, &kInvalid, sizeof(BtdrvAddress)) != 0;
}

}
