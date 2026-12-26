#pragma once
// OmniLaunch-Mod: finding Wi-Fi networks and connecting to one. The work runs
// on a worker, one thing at a time; the screen asks for a copy of how it goes.
//
// A password is only in memory, never in the log. A new network that does not
// connect is not left saved, and a saved one gets its old password back: the
// console keeps trying what is saved, so a bad password would stay for good.

#include <switch.h>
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
};

enum class Busy { No, Searching, Connecting, Removing };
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
};

/// What a search brought (0x34 bytes each): one per name, the closest.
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
    void cancel();
    Snapshot now() const;

private:
    struct Shared;
    bool start(Busy what, std::function<void(Shared&, const std::function<bool()>&)> work);
    Run m_run;
    std::shared_ptr<Shared> m_shared;
};

} // namespace wifi
