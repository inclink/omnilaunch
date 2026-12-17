#pragma once
// OmniLaunch-Mod: the orders of the console's network service that the Wi-Fi
// screen needs and libnx does not have. Each call opens its own session: one
// that the console refuses closes its session (wifi_probe.txt, round 70).
// All of them block: workers only.

#include <switch.h>
#include <cstdint>
#include <functional>
#include <vector>

namespace wifi::nifm {

constexpr std::size_t kSeen = 0x34;  ///< one network of a search
constexpr std::size_t kKept = 0x75;  ///< one saved network, without its password

Result radioOn(bool& on);            ///< Wi-Fi on, and not in airplane mode
Result turnRadioOn();

/// Asks the console to look around; a few seconds. `stop` true: it gives up.
Result scan(const std::function<bool()>& stop);
Result seen(std::vector<std::uint8_t>& entries, int& count);
Result kept(std::vector<std::uint8_t>& entries, int& count);

Result currentProfile(NifmSfNetworkProfileData& out);
Result profile(const Uuid& id, NifmSfNetworkProfileData& out);
/// An empty id makes a new one; `id` is the one it was saved with.
Result setProfile(const NifmSfNetworkProfileData& data, Uuid& id);
Result removeProfile(const Uuid& id);

/// "Connect to this saved network". It lasts as long as the object.
class Request {
public:
    Request() = default;
    ~Request() { close(); }
    Request(const Request&) = delete;
    Request& operator=(const Request&) = delete;

    Result begin(const Uuid& id);
    Result state(u32& out);          ///< NifmRequestState
    Result result();                 ///< why it is not connected
    void cancel();
    void close();

private:
    Service m_static{}, m_general{}, m_request{};
};

} // namespace wifi::nifm
