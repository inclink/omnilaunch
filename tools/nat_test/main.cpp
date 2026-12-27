// NatProbe against STUN servers made here, each on its own loopback address, behind an invented router.
#include "core/NatProbe.hpp"
#include <arpa/inet.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
enum Router { Full, Cone, Symmetric, Mute };
static std::atomic<bool> g_end{false}; static std::atomic<int> g_router{Full};
static int door(const char* ip, int port) { const int f = socket(AF_INET, SOCK_DGRAM, 0); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port); inet_pton(AF_INET, ip, &a.sin_addr); if (bind(f, (sockaddr*)&a, sizeof a)) { perror("bind"); std::exit(1); } return f; }
static void put(unsigned char* b, int& n, int type, unsigned ip, unsigned short port) { const unsigned char h[8] = {(unsigned char)(type >> 8), (unsigned char)type, 0, 8, 0, 1}; std::memcpy(b + n, h, 6); std::memcpy(b + n + 6, &port, 2); std::memcpy(b + n + 8, &ip, 4); n += 12; }
static void serve(int f, int elsewhere, int k) { while (!g_end) { pollfd p{f, POLLIN, 0}; if (poll(&p, 1, 50) <= 0) continue; unsigned char q[600], b[200]{}; sockaddr_in c{}; socklen_t l = sizeof c; const auto n = recvfrom(f, q, sizeof q, 0, (sockaddr*)&c, &l); const int r = g_router; if (n < 20 || r == Mute) continue;
        const bool change = n >= 28 && q[27] == 6; if (change && (elsewhere < 0 || r != Full)) continue; // the router lets nobody else in
        b[0] = b[1] = 1; std::memcpy(b + 4, q + 4, 16); int m = 20; const unsigned cookie = htonl(0x2112A442); unsigned pub; inet_pton(AF_INET, "203.0.113.9", &pub); const unsigned short port = htons(40000 + (r == Symmetric ? k : 0));
        b[m] = 0x80; b[m + 1] = 0x22; b[m + 3] = 5; m += 12; put(b, m, 0x0020, pub ^ cookie, port ^ htons(0x2112)); if (elsewhere >= 0) { unsigned o; inet_pton(AF_INET, "127.0.0.9", &o); put(b, m, 0x802C, o, htons(3999)); } b[3] = m - 20; sendto(change ? elsewhere : f, b, m, 0, (sockaddr*)&c, l); } }
int main() { std::vector<std::thread> t; const int away = door("127.0.0.9", 3999); t.emplace_back(serve, door("127.0.0.2", 3478), -1, 1); t.emplace_back(serve, door("127.0.0.3", 3478), -1, 2); t.emplace_back(serve, door("127.0.0.4", 3478), away, 3);
    const std::vector<nat::Server> all = {{"127.0.0.2", 3478}, {"127.0.0.3", 3478}, {"127.0.0.4", 3478}}; int bad = 0; const auto no = [] { return false; };
    const auto check = [&](const char* what, nat::Kind want, const std::vector<nat::Server>& s, unsigned local = 0) { const auto r = nat::probe(s, local, no); const bool ok = r.kind == want; bad += !ok; std::printf("%s %s %s\n", ok ? "ok" : "!!", what, r.address.c_str()); };
    using K = nat::Kind; g_router = Full; check("full cone: A", K::Open, all); g_router = Cone; check("restricted: B", K::Moderate, all); g_router = Symmetric; check("symmetric: D", K::Strict, all); g_router = Mute; check("nothing comes back: F", K::Blocked, all);
    g_router = Cone; check("no helper: B", K::Moderate, {all[0], all[1]}); check("only one: not known", K::Unknown, {all[0]}); unsigned pub; inet_pton(AF_INET, "203.0.113.9", &pub); check("no router: A", K::Open, all, pub);
    g_end = true; for (auto& x : t) x.join(); std::printf(bad ? "%d wrong\n" : "all good\n", bad); return bad; }
