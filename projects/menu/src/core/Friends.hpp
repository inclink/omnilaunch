#pragma once
// Friends (version 2.5). There is no server: a friend is seen when the room
// they made shows up in the list RetroArch keeps, or on this Wi-Fi. Each person
// has a code of 8, "K7Q2-M8XD". The first 4 go after their name in the room, so
// that whoever has the whole code knows it is them; from the whole code comes
// the number that opens their rooms. No libnx: tools/online_test runs it.

#include <cstdint>
#include <string>
#include <vector>

namespace online {
struct Room;

struct Friend {
    std::string code; // 8, no dash
    std::string name; // as the owner calls them
    bool operator==(const Friend&) const = default;
};

/// A new code out of 40 random bits.
std::string makeCode(std::uint64_t random);
/// What someone typed, as it is kept; "" if it is not a code.
std::string readCode(const std::string& typed);
/// "K7Q2-M8XD".
std::string showCode(const std::string& code);
/// The number their rooms ask for: always the same.
std::string roomCode(const std::string& code);
/// "Martín" -> "Martín #K7Q2", within the 31 bytes a room keeps.
std::string roomName(const std::string& name, const std::string& code);
/// And back. `tag`: the 4, if it has them.
std::string plainName(const std::string& host, std::string* tag = nullptr);
/// Whose room this is, or null.
const Friend* friendOf(const std::vector<Friend>& all, const Room& room);

/// Kept in the settings: "K7Q2M8XD Martín".
std::string pack(const Friend& f);
bool unpack(const std::string& s, Friend& out);

} // namespace online
