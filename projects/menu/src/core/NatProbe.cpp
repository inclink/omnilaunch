#include "core/NatProbe.hpp"
#include "core/DebugLog.hpp"

#ifdef __SWITCH__
#include <switch.h>
#else
#include <sys/random.h>
#endif
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <algorithm>
#include <cstring>

namespace nat {

namespace {

constexpr std::uint32_t kCookie = 0x2112A442u;
constexpr int kTries = 3, kWaitMs = 600;

struct Address {
    std::uint32_t ip = 0; // network order
    std::uint16_t port = 0;
    bool operator==(const Address&) const = default;
};
struct Answer { bool ok = false; Address mapped, other, from; };

std::uint16_t be16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] << 8 | p[1]); }

/// Asks `to` from `fd`. `elsewhere`: it should answer from its other address and port.
Answer ask(int fd, const Address& to, bool elsewhere, const std::function<bool()>& stop) {
    std::uint8_t q[28]{};
    q[1] = 0x01; // Binding request
    q[3] = elsewhere ? 8 : 0;
    const std::uint32_t cookie = htonl(kCookie);
    std::memcpy(q + 4, &cookie, 4);
#ifdef __SWITCH__
    randomGet(q + 8, 12);
#else
    if (getrandom(q + 8, 12, 0) != 12) return {};
#endif
    if (elsewhere) { // CHANGE-REQUEST: address and port
        q[21] = 0x03;
        q[23] = 4;
        q[27] = 0x06;
    }
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = to.ip;
    a.sin_port = to.port;
    for (int i = 0; i < kTries && !stop(); ++i) {
        ::sendto(fd, q, elsewhere ? 28u : 20u, 0, reinterpret_cast<sockaddr*>(&a), sizeof(a));
        for (int ms = 0; ms < kWaitMs && !stop(); ms += 100) {
            pollfd p{fd, POLLIN, 0};
            if (::poll(&p, 1, 100) <= 0) continue;
            std::uint8_t b[600];
            sockaddr_in f{};
            socklen_t len = sizeof(f);
            const ssize_t n = ::recvfrom(fd, b, sizeof(b), 0, reinterpret_cast<sockaddr*>(&f), &len);
            if (n < 20 || b[0] != 0x01 || b[1] != 0x01 || std::memcmp(b + 4, q + 4, 16) != 0) continue; // not the answer to this one
            Answer r;
            r.from = {f.sin_addr.s_addr, f.sin_port};
            const std::size_t end = std::min<std::size_t>(static_cast<std::size_t>(n), 20u + be16(b + 2));
            for (std::size_t at = 20; at + 4 <= end;) {
                const std::uint16_t type = be16(b + at), size = be16(b + at + 2);
                const std::uint8_t* v = b + at + 4;
                if (at + 4 + size > end) break;
                if (size >= 8 && v[1] == 1) { // IPv4
                    Address x;
                    std::memcpy(&x.port, v + 2, 2);
                    std::memcpy(&x.ip, v + 4, 4);
                    if (type == 0x0020 || type == 0x8020) { // XOR-MAPPED-ADDRESS
                        x.port ^= htons(static_cast<std::uint16_t>(kCookie >> 16));
                        x.ip ^= cookie;
                        r.mapped = x;
                        r.ok = true;
                    } else if (type == 0x0001 && !r.ok) { // MAPPED-ADDRESS
                        r.mapped = x;
                        r.ok = true;
                    } else if (type == 0x802C || type == 0x0005) { // OTHER-ADDRESS / CHANGED-ADDRESS
                        r.other = x;
                    }
                }
                at += 4u + ((size + 3u) & ~3u);
            }
            if (r.ok) return r;
        }
    }
    return {};
}

bool find(const Server& s, Address& out) {
    addrinfo hints{}, *list = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (::getaddrinfo(s.host.c_str(), nullptr, &hints, &list) != 0 || !list) return false;
    out.ip = reinterpret_cast<sockaddr_in*>(list->ai_addr)->sin_addr.s_addr;
    out.port = htons(s.port);
    ::freeaddrinfo(list);
    return out.ip != 0;
}

std::string text(std::uint32_t ip) {
    in_addr a{};
    a.s_addr = ip;
    return inet_ntoa(a);
}

} // namespace

const std::vector<Server>& servers() {
    // The last one also answers from another place, which tells A from B.
    static const std::vector<Server> list = {{"stun.l.google.com", 19302},
                                             {"stun.cloudflare.com", 3478},
                                             {"stun1.l.google.com", 19302},
                                             {"stunserver2025.stunprotocol.org", 3478}};
    return list;
}

Result probe(const std::vector<Server>& list, std::uint32_t localIp, const std::function<bool()>& stop) {
    Result out;
    const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return out;
    sockaddr_in me{};
    me.sin_family = AF_INET;
    ::bind(fd, reinterpret_cast<sockaddr*>(&me), sizeof(me));
    int found = 0, answered = 0;
    bool same = true, second = false;
    Address first, firstServer, helper;
    for (const auto& s : list) {
        if (stop() || (second && !same)) break;
        Address to;
        if (!find(s, to) || (found > 0 && to.ip == firstServer.ip)) continue;
        ++found;
        const Answer a = ask(fd, to, false, stop);
        if (!a.ok) continue;
        if (answered++ == 0) {
            first = a.mapped;
            firstServer = to;
        } else {
            second = true;
            same = same && a.mapped == first;
        }
        if (a.other.ip != 0 && a.other.ip != to.ip) helper = to;
    }
    if (answered > 0) {
        out.address = text(first.ip);
        if (first.ip == localIp) out.kind = Kind::Open; // no router in between
        else if (!same) out.kind = Kind::Strict;
        else if (second) out.kind = helper.ip != 0 && !stop() && ask(fd, helper, true, stop).ok ? Kind::Open : Kind::Moderate;
    } else if (found > 0 && !stop()) {
        out.kind = Kind::Blocked;
    }
    ::close(fd);
    // Not the address: the log may travel in a report.
    DebugLog::log("[nat] %d servers, %d answered, same door %d, other place %d: %d", found, answered, same ? 1 : 0,
                  helper.ip != 0 ? 1 : 0, static_cast<int>(out.kind));
    return out;
}

} // namespace nat
