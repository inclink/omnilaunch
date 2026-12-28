#include "Link.hpp"
#include "X25519.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace share {

using plat::Hmac;

namespace {
void put32(std::uint8_t* p, std::uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i)); }
std::uint32_t get32(const std::uint8_t* p) {
    return p[0] | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

// version, id, name, then 32 bytes: the first message of either kind.
constexpr std::size_t kFirstSize = 1 + kIdSize + kNameSize + 32;
void packFirst(std::uint8_t* p, const Identity& me, const std::uint8_t* data) {
    p[0] = kVersion;
    std::memcpy(p + 1, me.id, kIdSize);
    std::memcpy(p + 1 + kIdSize, me.name, kNameSize);
    std::memcpy(p + 1 + kIdSize + kNameSize, data, 32);
}
void unpackFirst(const std::uint8_t* p, First& f) {
    f.version = p[0];
    std::memcpy(f.peer.id, p + 1, kIdSize);
    std::memcpy(f.peer.name, p + 1 + kIdSize, kNameSize);
    f.peer.name[kNameSize - 1] = 0;
    for (char& c : f.peer.name)   // it goes to a text file and the screen
        if (static_cast<unsigned char>(c) < 0x20) { if (c) c = ' '; }
    std::memcpy(f.data, p + 1 + kIdSize + kNameSize, 32);
}

// The lasting key: the exchange plus everything both sides said. False when
// the other key was a degenerate one.
bool pairKey(std::uint8_t* out, const std::uint8_t* secret, const std::uint8_t* theirPub,
             const std::uint8_t* joinFirst, const std::uint8_t* hostFirst) {
    constexpr const char* use = "prisma-meet-1";
    std::uint8_t shared[32], zero[32] = {};
    x25519::multiply(shared, secret, theirPub);
    if (plat::sameBytes(shared, zero, 32))
        return false;
    Hmac h(shared, sizeof(shared));
    h.add(use, std::strlen(use));
    h.add(joinFirst, kFirstSize);
    h.add(hostFirst, kFirstSize);
    h.get(out);
    return true;
}

void sessionTag(std::uint8_t* out, const std::uint8_t* key, const char* tag, const std::uint8_t* idC,
                const std::uint8_t* idS, const std::uint8_t* nonceC, const std::uint8_t* nonceS) {
    Hmac h(key, kKeySize);
    h.add(tag, std::strlen(tag));
    h.add(idC, kIdSize);
    h.add(idS, kIdSize);
    h.add(nonceC, 32);
    h.add(nonceS, 32);
    h.get(out);
}

Outcome refusedWhy(bool refused, std::uint8_t reason) {
    if (!refused) return Outcome::Network;
    return reason >= 1 && reason <= static_cast<std::uint8_t>(Outcome::Unpaired) ? static_cast<Outcome>(reason)
                                                                                : Outcome::Refused;
}
} // namespace

const char* outcomeName(Outcome o) {
    switch (o) {
    case Outcome::Ok: return "ok";
    case Outcome::Network: return "network";
    case Outcome::BadCode: return "badcode";
    case Outcome::Version: return "version";
    case Outcome::Refused: return "refused";
    case Outcome::Unpaired: return "unpaired";
    }
    return "network";
}

// ── Socket ──────────────────────────────────────────────────────────────────
Socket::Socket(int fd) : m_fd(fd) { prepare(); }

void Socket::take(int fd) {
    close();
    m_fd = fd;
    prepare();
}

void Socket::prepare() {
    if (m_fd < 0) return;
    ::fcntl(m_fd, F_SETFL, ::fcntl(m_fd, F_GETFL, 0) | O_NONBLOCK);
    const int one = 1;
    ::setsockopt(m_fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
}

void Socket::close() {
    if (m_fd >= 0) ::close(m_fd);
    m_fd = -1;
}

bool Socket::connect(std::uint32_t ip, std::uint16_t port, int waitMs) {
    close();
    m_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (m_fd < 0) return false;
    prepare();
    // The one that calls sends the big part; what comes back is short.
    ::setsockopt(m_fd, SOL_SOCKET, SO_RCVBUF, &kSmallBuffer, sizeof(kSmallBuffer));
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    to.sin_addr.s_addr = ip;
    if (::connect(m_fd, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0) return true;
    if (errno == EINPROGRESS) {
        pollfd p{m_fd, POLLOUT, 0};
        int err = 0;
        socklen_t n = sizeof(err);
        if (::poll(&p, 1, waitMs) == 1 && ::getsockopt(m_fd, SOL_SOCKET, SO_ERROR, &err, &n) == 0 && err == 0)
            return true;
    }
    close();
    return false;
}

bool Socket::readable(int ms) {
    if (m_fd < 0) return false;
    pollfd p{m_fd, POLLIN, 0};
    return ::poll(&p, 1, ms) == 1;
}

bool Socket::sendAll(const void* data, std::size_t n) {
    auto* p = static_cast<const std::uint8_t*>(data);
    int full = 0;
    while (n > 0) {
        if (m_fd < 0) return false;
        const ssize_t r = ::send(m_fd, p, n, MSG_NOSIGNAL);
        if (r > 0) { p += r; n -= static_cast<std::size_t>(r); continue; }
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            pollfd w{m_fd, POLLOUT, 0};
            if (::poll(&w, 1, timeoutMs) == 1) continue;
        }
        if (r < 0 && errno == ENOBUFS && full < timeoutMs) { // the console's own network is full: a moment
            plat::sleepMs(5);
            full += 5;
            continue;
        }
        close();
        return false;
    }
    return true;
}

bool Socket::recvAll(void* data, std::size_t n) {
    auto* p = static_cast<std::uint8_t*>(data);
    while (n > 0) {
        if (m_fd < 0) return false;
        const ssize_t r = ::recv(m_fd, p, n, 0);
        if (r > 0) { p += r; n -= static_cast<std::size_t>(r); continue; }
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            pollfd w{m_fd, POLLIN, 0};
            if (::poll(&w, 1, timeoutMs) == 1) continue;
        }
        close();
        return false;
    }
    return true;
}

bool Socket::send(Msg type, const void* p, std::size_t n) {
    std::uint8_t b[256];
    if (n > sizeof(b) - 5) return false;
    put32(b, static_cast<std::uint32_t>(n));
    b[4] = type;
    if (n) std::memcpy(b + 5, p, n);
    return sendAll(b, n + 5);
}

bool Socket::expect(Msg type, void* p, std::size_t n, bool* refused, std::uint8_t* reason) {
    std::uint8_t head[5];
    if (!recvAll(head, sizeof(head))) return false;
    const std::uint32_t len = get32(head);
    if (head[4] == Refuse && len == 1) {
        std::uint8_t why = 0;
        if (recvAll(&why, 1) && refused) {
            *refused = true;
            if (reason) *reason = why;
        }
        return false;
    }
    return head[4] == type && len == n && recvAll(p, n);
}

void Socket::secure(const std::uint8_t* sendKey, const std::uint8_t* recvKey) {
    std::memcpy(m_sendKey, sendKey, kKeySize);
    std::memcpy(m_recvKey, recvKey, kKeySize);
    m_sendSeq = m_recvSeq = 0;
}

namespace {
void frameMac(std::uint8_t* out, const std::uint8_t* key, std::uint64_t seq, const std::uint8_t* head,
              const void* p, std::size_t n) {
    std::uint8_t s[8];
    put32(s, static_cast<std::uint32_t>(seq));
    put32(s + 4, static_cast<std::uint32_t>(seq >> 32));
    Hmac h(key, kKeySize);
    h.add(s, sizeof(s));
    h.add(head, 5);
    if (n) h.add(p, n);
    h.get(out);
}
} // namespace

bool Socket::sendSecure(Msg type, const void* p, std::size_t n) {
    if (n > kMaxBlock) return false;
    std::uint8_t head[5], mac[kMacSize];
    put32(head, static_cast<std::uint32_t>(n));
    head[4] = type;
    frameMac(mac, m_sendKey, m_sendSeq++, head, p, n);
    return sendAll(head, sizeof(head)) && (n == 0 || sendAll(p, n)) && sendAll(mac, sizeof(mac));
}

bool Socket::recvSecure(Msg& type, void* p, std::size_t cap, std::size_t& n) {
    std::uint8_t head[5], mac[kMacSize], want[kMacSize];
    if (!recvAll(head, sizeof(head))) return false;
    n = get32(head);
    if (n > cap || !recvAll(p, n) || !recvAll(mac, sizeof(mac))) { close(); return false; }
    frameMac(want, m_recvKey, m_recvSeq++, head, p, n);
    if (!plat::sameBytes(mac, want, kMacSize)) { close(); return false; }
    type = static_cast<Msg>(head[4]);
    return true;
}

// ── The first message ───────────────────────────────────────────────────────
void refuse(Socket& s, Outcome why) {
    const std::uint8_t b = static_cast<std::uint8_t>(why);
    s.send(Refuse, &b, 1);
}

bool acceptFirst(Socket& s, First& out) {
    std::uint8_t head[5], b[kFirstSize];
    if (!s.recvAll(head, sizeof(head)) || get32(head) != kFirstSize || (head[4] != Session && head[4] != Meet) ||
        !s.recvAll(b, sizeof(b)))
        return false;
    out.type = static_cast<Msg>(head[4]);
    unpackFirst(b, out);
    if (out.version != kVersion) {
        refuse(s, Outcome::Version);
        return false;
    }
    return true;
}

// ── Meeting ─────────────────────────────────────────────────────────────────
Outcome meetJoin(Socket& s, const Identity& me, const std::uint8_t* wanted, Pairing& out) {
    std::uint8_t secret[32], pub[32], mine[kFirstSize], theirs[kFirstSize];
    plat::random(secret, sizeof(secret));
    x25519::publicKey(pub, secret);
    packFirst(mine, me, pub);
    bool refused = false;
    std::uint8_t why = 0;
    if (!s.send(Meet, mine, sizeof(mine)) || !s.expect(Meet, theirs, sizeof(theirs), &refused, &why))
        return refusedWhy(refused, why);
    First host;
    unpackFirst(theirs, host);
    if (host.version != kVersion) return Outcome::Version;
    if (std::memcmp(host.peer.id, wanted, kIdSize) != 0) return Outcome::Refused; // another one has that address now
    Pairing p;
    if (!pairKey(p.key, secret, host.data, mine, theirs)) return Outcome::Refused;
    p.peer = host.peer;
    p.valid = true;
    out = p;
    return Outcome::Ok;
}

Outcome meetHost(Socket& s, const First& join, const Identity& me, Pairing& out) {
    std::uint8_t secret[32], pub[32], mine[kFirstSize], theirs[kFirstSize];
    plat::random(secret, sizeof(secret));
    x25519::publicKey(pub, secret);
    packFirst(mine, me, pub);
    packFirst(theirs, join.peer, join.data);
    Pairing p;
    if (!pairKey(p.key, secret, join.data, theirs, mine)) {
        refuse(s, Outcome::Refused);
        return Outcome::Refused;
    }
    if (!s.send(Meet, mine, sizeof(mine))) return Outcome::Network;
    p.peer = join.peer;
    p.valid = true;
    out = p;
    return Outcome::Ok;
}

// ── Session between consoles that know each other ───────────────────────────
Outcome sessionOpen(Socket& s, const Identity& me, const Pairing& pair) {
    std::uint8_t nonce[32], first[kFirstSize], answer[64], tag[32], up[32], down[32];
    plat::random(nonce, sizeof(nonce));
    packFirst(first, me, nonce);
    bool refused = false;
    std::uint8_t why = 0;
    if (!s.send(Session, first, sizeof(first)) || !s.expect(Session, answer, sizeof(answer), &refused, &why))
        return refusedWhy(refused, why);
    const std::uint8_t* other = answer;
    sessionTag(tag, pair.key, "server", me.id, pair.peer.id, nonce, other);
    if (!plat::sameBytes(tag, answer + 32, 32)) return Outcome::Unpaired;
    sessionTag(tag, pair.key, "client", me.id, pair.peer.id, nonce, other);
    if (!s.send(Auth, tag, 32)) return Outcome::Network;
    sessionTag(up, pair.key, "up", me.id, pair.peer.id, nonce, other);
    sessionTag(down, pair.key, "down", me.id, pair.peer.id, nonce, other);
    s.secure(up, down);
    return Outcome::Ok;
}

Outcome sessionAccept(Socket& s, const First& first, const Identity& me, const Pairing& pair) {
    if (!pair.valid || !plat::sameBytes(first.peer.id, pair.peer.id, kIdSize)) {
        refuse(s, Outcome::Unpaired);
        return Outcome::Unpaired;
    }
    std::uint8_t answer[64], tag[32], got[32], up[32], down[32];
    plat::random(answer, 32);
    sessionTag(answer + 32, pair.key, "server", pair.peer.id, me.id, first.data, answer);
    if (!s.send(Session, answer, sizeof(answer)) || !s.expect(Auth, got, 32)) return Outcome::Network;
    sessionTag(tag, pair.key, "client", pair.peer.id, me.id, first.data, answer);
    if (!plat::sameBytes(tag, got, 32)) return Outcome::Unpaired;
    sessionTag(up, pair.key, "up", pair.peer.id, me.id, first.data, answer);
    sessionTag(down, pair.key, "down", pair.peer.id, me.id, first.data, answer);
    s.secure(down, up);
    return Outcome::Ok;
}

} // namespace share
