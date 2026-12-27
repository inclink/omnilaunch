#pragma once
// How the router lets other consoles in (3.1), measured with public STUN
// servers: the same question from one door to two of them, and an answer from
// a place nobody asked. The letters are the console's own (A, B, D, F), but it
// is Prisma's measure, not Nintendo's. No cookies, nothing of the owner goes
// out: a STUN question is empty. Blocking (some seconds): workers only.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace nat {

enum class Kind {
    Unknown,  ///< could not be measured
    Open,     ///< A: anyone may answer
    Moderate, ///< B: only who was asked first; what most homes have
    Strict,   ///< D: another door for each one; many games cannot join
    Blocked,  ///< F: nothing comes back
};

struct Server { std::string host; std::uint16_t port; };
struct Result {
    Kind kind = Kind::Unknown;
    std::string address; ///< the one the internet sees
};

const std::vector<Server>& servers();
/// `localIp`: this console's, in network order. Sockets must be up.
Result probe(const std::vector<Server>& list, std::uint32_t localIp, const std::function<bool()>& stop);

} // namespace nat
