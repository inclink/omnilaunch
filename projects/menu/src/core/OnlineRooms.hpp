#pragma once
// Playing a ROM online (version 2.4) with RetroArch's own netplay: which
// emulators can, the public list of rooms, and what RetroArch is told when it
// opens. No libnx here: tools/online_test runs all of it on the PC.

#include <cstddef>
#include <string>
#include <vector>

namespace online {

/// The list RetroArch itself reads and announces its rooms in.
inline constexpr const char* kListUrl = "http://lobby.libretro.com/list";

/// An emulator that can: its save states are exact (`savestate_features` is
/// "deterministic" in libretro-core-info). With the others the two consoles
/// drift apart, so they are left out.
struct Core {
    const char* file; // "snes9x"
    const char* name; // as a room says it: "Snes9x"
};
/// The one a file name belongs to, or null.
const Core* coreOf(const std::string& corePath);
/// The one a room was made with, or null.
const Core* coreNamed(const std::string& roomCore);

struct Room {
    std::string host;     // who made it
    std::string game;     // the name of its file, no extension
    std::string core;     // "Snes9x"
    std::string address;
    int port = 0;
    std::string session;  // of the relay; empty: straight to the host
    bool password = false;
    int players = 0;
    bool nearby = false;  // answered on this Wi-Fi
    bool operator==(const Room&) const = default;
};
/// Every room that could be joined. `ok` false: that was not a list.
std::vector<Room> parse(const std::string& json, bool& ok);
/// Rooms on the same Wi-Fi (version 2.5): what is asked to everyone there, at
/// this port, and what a RetroArch with a room open answers.
inline constexpr int kNearbyPort = 55435;
inline constexpr unsigned char kNearbyAsk[4] = {'R', 'A', 'N', 'Q'};
/// `from`: the address it came from. False: not an answer, or not usable.
bool parseNearby(const void* data, std::size_t size, const std::string& from, Room& out);
/// The same game, whatever region tag either file has.
bool sameGame(const std::string& romPath, const std::string& roomGame);
/// The rooms of one ROM whose emulator belongs to `cores` (files).
std::vector<Room> roomsFor(const std::vector<Room>& all, const std::string& romPath, const std::vector<const char*>& cores);

struct Start {
    std::string core;     // the .nro
    std::string args;     // for the loader (retroarch_online.txt)
    std::string settings; // RetroArch settings of this start (retroarch_resume.cfg)
};
/// Settings of a host. `code` empty: anyone can come in. `nearby`: only for
/// this Wi-Fi, without the internet.
Start host(const std::string& core, const std::string& name, const std::string& code, bool nearby = false);
Start join(const std::string& core, const std::string& name, const Room& room);

/// False: it would close by itself or not find the room. Two reasons: built
/// before libnx 4.10 (since firmware 21, or Atmosphere 1.10, the console
/// writes where those kept the data of each thread, and the first thread that
/// ends, one of the network, takes the program with it; the stable 1.22.2 is
/// one of them), or older than RetroArch 1.17, without the option join() uses.
/// Reads the whole file: not on the main thread.
bool coreIsNew(const std::string& corePath);

} // namespace online
