#pragma once
// OmniLaunch-Mod: finding Wi-Fi networks and connecting to one. The work runs
// on a worker, one thing at a time; the screen asks for a copy of how it goes.
//
// A password is only in memory, never in the log. A new network that does not
// connect is not left saved, and a saved one gets its old password back: the
// console keeps trying what is saved, so a bad password would stay for good.

#include <switch.h>
#include "core/NatProbe.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace wifi {

struct Network {
    std::string ssid;       ///< as the router sends it
    std::string name;       ///< the same, safe to draw
    int rssi = -100;
    int bars = 0;           ///< 0..3
    std::uint8_t auth = 0, cipher = 0;
    bool locked = false;    ///< asks for a password
    bool supported = false;
    bool saved = false;
    bool current = false;
    Uuid id{};              ///< if saved
    int channel = 0;        ///< of the closest one; 0: not known
    bool on24 = false, on5 = false; ///< the bands it was seen on
};

using Ip = std::array<std::uint8_t, 4>;

/// How a saved network is used (3.1): what Nintendo's screen calls "change settings".
struct Settings {
    bool joins = true;      ///< the console connects to it by itself
    bool autoIp = true;
    Ip ip{}, mask{255, 255, 255, 0}, gateway{};
    bool autoDns = true;
    Ip dns1{}, dns2{};
    bool proxy = false;
    std::string server;
    int port = 8080;
    bool login = false;     ///< the proxy asks for a user
    std::string user, password;
    int mtu = 1400;
    bool operator==(const Settings&) const = default;
};
bool readIp(const std::string& text, Ip& out);
std::string ipText(const Ip& ip);
bool validMask(const Ip& mask);
/// What is wrong with them, or nothing.
enum class Wrong { No, Ip, Mask, Gateway, Dns, Server };
Wrong check(const Settings& s);

/// The network in use (3.1).
struct Details {
    int id = 0;             ///< changes with each reading
    bool known = false;
    std::string ssid;
    int rssi = 0, channel = 0;  ///< 0: not known
    Ip ip{}, mask{}, gateway{}, dns1{}, dns2{};
    bool autoIp = true, autoDns = true, proxy = false;
    int mtu = 0;
    std::string mac;
    bool online = false;
    bool measuring = false;     ///< the NAT, which takes some seconds
    nat::Result nat;
};

enum class Busy { No, Searching, Connecting, Removing, Reading };
enum class Failure { None, Password, Portal, NoInternet, TimeOut, Save, Other };

struct Snapshot {
    Busy busy = Busy::No;
    bool radio = true;
    bool searched = false;          ///< at least one search has ended
    bool searchFailed = false;
    std::vector<Network> networks;  ///< in use, saved, and then by signal
    int listId = 0;                 ///< changes with the list
    int endedId = 0;                ///< changes when a connection ends
    int removedId = 0;              ///< changes when one is no longer saved
    Failure failure = Failure::None;
    std::string failedCode;         ///< "2110-2003"
    bool cancelled = false;
    Details details;                ///< of the network in use (inspect)
    int settingsId = 0;             ///< changes when settings were read
    bool settingsOk = false;
    Settings settings;
};

/// What a search brought (0x34 bytes each): one per name, the closest.
/// The same router's network on the other band, where it has a name of its own
/// ("Casa" and "Casa_5G", "Totalplay-2.4G-1a" and "Totalplay-5G-1a"): its place
/// in the list, or -1. The console has no way to ask for a band: it is this, or
/// it chooses by itself (4.2).
int otherBand(const std::vector<Network>& all, const Network& n, bool five);
std::vector<Network> readSeen(const std::uint8_t* data, std::size_t size, int count);
/// 8 to 63 characters, or the 64 of the key itself.
bool validPassword(const std::string& p);
/// How the console writes the password of a saved network.
enum class KeyForm { Unknown, Counted, Text };
KeyForm keyForm(const std::uint8_t (&key)[0x41]);
Failure failureOf(Result rc);
std::string codeOf(Result rc);

class Control {
public:
    using Run = std::function<bool(std::function<void()>)>; ///< hands work to a worker
    explicit Control(Run run);
    ~Control();                     ///< stops what is going on; it does not wait

    bool search(bool turnOn = false);
    /// `password` empty: the saved one, or none if the network is open.
    bool connect(const Network& n, const std::string& password);
    /// No longer saved: the console does not join it by itself (2.8).
    bool remove(const Network& n);
    /// How a saved network is set (Snapshot::settings).
    bool read(const Network& n);
    /// Saves how it is set and, if it is the one in use, connects again with it.
    bool configure(const Network& n, const Settings& s);
    /// The addresses, the signal and the NAT of the network in use, beside
    /// whatever else is going on.
    bool inspect();
    void cancel();
    Snapshot now() const;

private:
    struct Shared;
    bool start(Busy what, std::function<void(Shared&, const std::function<bool()>&)> work);
    Run m_run;
    std::shared_ptr<Shared> m_shared;
};

} // namespace wifi
