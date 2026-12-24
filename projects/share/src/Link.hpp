#pragma once
// "My other Switch" (Ronda E): the private link between the owner's two
// consoles. Plain TCP on the local network; every message after pairing
// carries a MAC, so only the paired console can talk and nothing can be
// changed on the way.
//
// Pairing: an X25519 exchange, confirmed with the 6-digit code one bit at a
// time, each side committing to its bit before seeing the other's (as the
// Bluetooth passkey pairing does). The code never crosses the network, and a
// device in the middle gets one blind guess before the code is replaced.
//
// Meeting (Ronda 85): the same exchange without a code, for a console that has
// Receive on. It says nothing about who the other one is: a console met this
// way may only offer something, its owner is always asked, and only a yes makes
// it the known one.
#include "Platform.hpp"

#include <string>

namespace share {

constexpr std::uint16_t kPort = 53318;         // next to LocalSend's 53317
constexpr const char* kGroup = "224.0.0.167";  // LocalSend's group: known to cross his router
constexpr std::uint8_t kVersion = 6;          // 2: also sends games and files (Transfer.hpp). 3: Meet, without a code. 4: the picture of the game. 5: its art, name and tab; an update or DLC alone. 6: several at once
constexpr std::size_t kIdSize = 16, kKeySize = 32, kMacSize = 32, kNameSize = 32;
constexpr std::size_t kMaxBlock = 256 * 1024;
constexpr int kSmallBuffer = 32 * 1024;       // of the way with only short messages

struct Identity {
    std::uint8_t id[kIdSize] = {};
    char name[kNameSize] = {};   // UTF-8, always ends in 0
};
struct Pairing {
    bool valid = false;
    Identity peer;
    std::uint8_t key[kKeySize] = {};
};

enum class Outcome { Ok, Network, BadCode, Version, Refused, Unpaired };
const char* outcomeName(Outcome o);

enum Msg : std::uint8_t {
    Hello = 1, Commit, Open, Confirm, Refuse, Meet,
    Session = 10, Auth,
    SpeedData = 20, SpeedEnd, SpeedResult, SpeedStart,
    // Sending something (Transfer.hpp). The first message of a session says
    // what it is for: SpeedStart, OfferPart or Resume.
    OfferPart = 30, OfferEnd, Answer, Want, Data, Idle, Stop, Finished, Resume,
};

/// One TCP connection. Never blocks longer than its timeout.
class Socket {
public:
    Socket() = default;
    explicit Socket(int fd);
    ~Socket() { close(); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    bool connect(std::uint32_t ip, std::uint16_t port, int timeoutMs);
    /// Takes over a connection just accepted, instead of the one it had.
    void take(int fd);
    void close();
    bool ok() const { return m_fd >= 0; }
    /// Something to read (or the other side closed) within `ms`.
    bool readable(int ms);
    bool sendAll(const void* p, std::size_t n);
    bool recvAll(void* p, std::size_t n);

    bool send(Msg type, const void* p, std::size_t n);
    /// A message of exactly `n` bytes of `type`. `refused` is set when the
    /// other side said no (its reason in `reason`).
    bool expect(Msg type, void* p, std::size_t n, bool* refused = nullptr, std::uint8_t* reason = nullptr);

    // After a session is agreed: messages with a MAC and a running number.
    void secure(const std::uint8_t* sendKey, const std::uint8_t* recvKey);
    bool sendSecure(Msg type, const void* p, std::size_t n);
    /// Into a buffer of `cap` bytes. False on a closed, altered or too long message.
    bool recvSecure(Msg& type, void* p, std::size_t cap, std::size_t& n);

    int timeoutMs = 8000;

private:
    void prepare();
    int m_fd = -1;
    std::uint8_t m_sendKey[kKeySize] = {}, m_recvKey[kKeySize] = {};
    std::uint64_t m_sendSeq = 0, m_recvSeq = 0;
};

/// A new 6-digit code (000000-999999).
std::uint32_t newCode();

/// The console that types the code. Connects nothing: `s` is connected.
Outcome pairJoin(Socket& s, const Identity& me, std::uint32_t code, Pairing& out);
/// The console that shows it, after the first message's type was read by
/// acceptFirst(). `save` runs before the other side is told it worked.
struct First {
    Msg type = Refuse;
    std::uint8_t version = 0;
    Identity peer;
    std::uint8_t data[32] = {};   // public key (Hello) or nonce (Session)
};
bool acceptFirst(Socket& s, First& out);
void refuse(Socket& s, Outcome why);
Outcome pairHost(Socket& s, const First& first, const Identity& me, std::uint32_t code, Pairing& out,
                 bool (*save)(const Pairing&));

/// Without a code. Both end with the same key; the session that follows on the
/// same connection proves it. `out` is not to be saved before the owner's yes.
Outcome meetJoin(Socket& s, const Identity& me, const std::uint8_t* wanted, Pairing& out);
Outcome meetHost(Socket& s, const First& first, const Identity& me, Pairing& out);

Outcome sessionOpen(Socket& s, const Identity& me, const Pairing& pair);
Outcome sessionAccept(Socket& s, const First& first, const Identity& me, const Pairing& pair);

/// Sends for `durationMs` and returns bytes per second as the other side
/// received them, 0 on failure. `buf` is kMaxBlock bytes.
std::uint64_t speedSend(Socket& s, std::uint8_t* buf, int durationMs, void (*tick)(std::uint64_t bps));
bool speedReceive(Socket& s, std::uint8_t* buf, void (*tick)(std::uint64_t bps), std::uint64_t& bps);

} // namespace share
