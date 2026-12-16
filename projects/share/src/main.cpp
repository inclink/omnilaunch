// "My other Switch" (OmniLaunch-Mod, Ronda E): the system module that links
// the owner's two consoles. The daemon starts it when the menu asks
// (share_control.hpp). This build pairs them and measures the Wi-Fi between
// them; sending games comes on top of the same link.
//
// Files in sdmc:/config/OmniLaunch/share/:
//   start        asks the daemon to run this module; removed once it runs
//   command.txt  from the menu: show | hide | join <code> | speed | forget | quit
//   status.txt   to the menu: one "key=value" per line, rewritten on a change
//   id.bin       this console's random id
//   pair.bin     the other console and the key shared with it
//   log.txt      what happened, never a code or a key
#include "Link.hpp"

#include <switch.h>

#include <arpa/inet.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

extern "C" {
u32 __nx_applet_type = AppletType_None;
u32 __nx_fs_num_sessions = 1;

// Sockets take about 2.3 MB of it.
constexpr size_t kHeapSize = 0x380000;
alignas(0x1000) static char g_heap[kHeapSize];

void __libnx_initheap(void) {
    extern char* fake_heap_start;
    extern char* fake_heap_end;
    fake_heap_start = g_heap;
    fake_heap_end = g_heap + kHeapSize;
}
void __appInit(void) {
    if (R_FAILED(smInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_SM));
    // A module with its own start-up sets the system version itself: several
    // libnx calls choose their command by it.
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fw{};
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw)))
            hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro));
        setsysExit();
    }
    if (R_FAILED(fsInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_FS));
    fsdevMountSdmc();
}
void __appExit(void) {
    fsdevUnmountAll();
    fsExit();
    smExit();
}
}

#ifndef IP_ADD_MEMBERSHIP
#define IP_ADD_MEMBERSHIP 12
#endif

namespace {
using namespace share;

#define SHARE_DIR "sdmc:/config/OmniLaunch/share"
constexpr const char* kStart = SHARE_DIR "/start";
constexpr const char* kCommand = SHARE_DIR "/command.txt";
constexpr const char* kStatus = SHARE_DIR "/status.txt";
constexpr const char* kIdFile = SHARE_DIR "/id.bin";
constexpr const char* kPairFile = SHARE_DIR "/pair.bin";
constexpr const char* kLog = SHARE_DIR "/log.txt";
constexpr char kPairMagic[4] = {'P', 'R', 'M', '1'};

constexpr std::uint64_t kIdleExitMs = 10 * 60 * 1000;
constexpr std::uint64_t kCodeLifeMs = 5 * 60 * 1000;
constexpr int kSpeedMs = 8000;

alignas(0x1000) std::uint8_t g_block[kMaxBlock];

Identity g_me;
Pairing g_pair;
std::uint32_t g_ip = 0;
int g_listen = -1, g_udp = -1;

// What the menu shows.
const char* g_state = "ready"; // nonet ready showing joining pairing speed
const char* g_error = "";      // the last action's, until the next one
const char* g_last = "";       // what that action was: pair speed forget
bool g_rewrite = false;        // the menu opened again and wants the status
std::uint32_t g_code = 0;
bool g_showing = false;
std::uint64_t g_codeSince = 0;
std::uint64_t g_bps = 0;
unsigned g_serial = 0;         // one more on each action that ended

struct Seen {
    std::uint8_t id[kIdSize];
    std::uint32_t ip;
    bool showing;
    std::uint64_t at;
};
Seen g_seen[8] = {};

void logLine(const char* fmt, ...) {
    FILE* f = std::fopen(kLog, "a");
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    std::fprintf(f, "[%llu] ", static_cast<unsigned long long>(plat::nowMs()));
    std::vfprintf(f, fmt, ap);
    std::fputc('\n', f);
    va_end(ap);
    std::fclose(f);
}

// Whole or not at all: written apart, then renamed.
bool writeFile(const char* path, const void* p, std::size_t n) {
    char tmp[128];
    std::snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE* f = std::fopen(tmp, "wb");
    if (!f) return false;
    const bool ok = std::fwrite(p, 1, n, f) == n;
    if (std::fclose(f) != 0 || !ok) return false;
    std::remove(path);
    return std::rename(tmp, path) == 0;
}
bool readFile(const char* path, void* p, std::size_t n) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    const bool ok = std::fread(p, 1, n, f) == n;
    std::fclose(f);
    return ok;
}

const Seen* peerOnline() {
    if (!g_pair.valid) return nullptr;
    const std::uint64_t now = plat::nowMs();
    for (const auto& s : g_seen)
        if (s.ip && now - s.at < 8000 && std::memcmp(s.id, g_pair.peer.id, kIdSize) == 0) return &s;
    return nullptr;
}

void writeStatus() {
    static char last[512];
    char now[512], code[8] = "";
    if (g_showing) std::snprintf(code, sizeof(code), "%06u", static_cast<unsigned>(g_code));
    const int n = std::snprintf(now, sizeof(now),
                                "state=%s\ncode=%s\npeer=%s\nonline=%d\nkbps=%llu\nerror=%s\nlast=%s\nserial=%u\n", g_state, code,
                                g_pair.valid ? g_pair.peer.name : "", peerOnline() ? 1 : 0,
                                static_cast<unsigned long long>(g_bps / 1000), g_error, g_last, g_serial);
    if (n <= 0 || (!g_rewrite && std::strcmp(now, last) == 0)) return;
    if (writeFile(kStatus, now, std::strlen(now))) {
        std::memcpy(last, now, std::strlen(now) + 1);
        g_rewrite = false;
    }
}
void setState(const char* s) {
    g_state = s;
    writeStatus();
}
void speedTick(std::uint64_t bps) {
    g_bps = bps;
    writeStatus();
}

void finish(const char* last, const char* what, Outcome o) {
    g_last = last;
    g_error = o == Outcome::Ok ? "" : outcomeName(o);
    ++g_serial;
    logLine("%s %s: %s", last, what, outcomeName(o));
    setState(g_showing ? "showing" : "ready");
}

// ── Who we are and who we know ──────────────────────────────────────────────
void loadIdentity() {
    if (!readFile(kIdFile, g_me.id, kIdSize)) {
        plat::random(g_me.id, kIdSize);
        writeFile(kIdFile, g_me.id, kIdSize);
    }
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysDeviceNickName nick{};
        if (R_SUCCEEDED(setsysGetDeviceNickname(&nick))) {
            std::size_t n = 0;
            while (n < kNameSize - 1 && nick.nickname[n]) ++n;
            // Not in the middle of a letter.
            if (n == kNameSize - 1)
                while (n > 0 && (static_cast<unsigned char>(nick.nickname[n]) & 0xC0) == 0x80) --n;
            std::memcpy(g_me.name, nick.nickname, n);
        }
        setsysExit();
    }
    if (!g_me.name[0]) std::strcpy(g_me.name, "Nintendo Switch");
}

constexpr std::size_t kPairSize = 4 + kIdSize + kNameSize + kKeySize;
void loadPair() {
    std::uint8_t b[kPairSize];
    g_pair = {};
    if (!readFile(kPairFile, b, sizeof(b)) || std::memcmp(b, kPairMagic, 4) != 0) return;
    std::memcpy(g_pair.peer.id, b + 4, kIdSize);
    std::memcpy(g_pair.peer.name, b + 4 + kIdSize, kNameSize);
    g_pair.peer.name[kNameSize - 1] = 0;
    std::memcpy(g_pair.key, b + 4 + kIdSize + kNameSize, kKeySize);
    g_pair.valid = true;
}
bool savePair(const Pairing& p) {
    std::uint8_t b[kPairSize];
    std::memcpy(b, kPairMagic, 4);
    std::memcpy(b + 4, p.peer.id, kIdSize);
    std::memcpy(b + 4 + kIdSize, p.peer.name, kNameSize);
    std::memcpy(b + 4 + kIdSize + kNameSize, p.key, kKeySize);
    const bool ok = writeFile(kPairFile, b, sizeof(b));
    fsdevCommitDevice("sdmc");
    return ok;
}

// ── Network ─────────────────────────────────────────────────────────────────
void closeNet() {
    if (g_listen >= 0) ::close(g_listen);
    if (g_udp >= 0) ::close(g_udp);
    g_listen = g_udp = -1;
    std::memset(g_seen, 0, sizeof(g_seen));
}

bool openNet() {
    const int one = 1;
    sockaddr_in any{};
    any.sin_family = AF_INET;
    any.sin_port = htons(kPort);
    any.sin_addr.s_addr = htonl(INADDR_ANY);
    g_listen = ::socket(AF_INET, SOCK_STREAM, 0);
    g_udp = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (g_listen >= 0 && g_udp >= 0) {
        // A caller that leaves between poll and accept must not block us.
        ::fcntl(g_listen, F_SETFL, ::fcntl(g_listen, F_GETFL, 0) | O_NONBLOCK);
        ::setsockopt(g_listen, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        ::setsockopt(g_udp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        ::setsockopt(g_udp, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one));
        if (::bind(g_listen, reinterpret_cast<sockaddr*>(&any), sizeof(any)) == 0 && ::listen(g_listen, 2) == 0 &&
            ::bind(g_udp, reinterpret_cast<sockaddr*>(&any), sizeof(any)) == 0) {
            // newlib has no ip_mreq here (see LocalSendServer.cpp).
            struct { in_addr group, interface; } join{};
            join.group.s_addr = inet_addr(kGroup);
            join.interface.s_addr = g_ip;
            if (::setsockopt(g_udp, IPPROTO_IP, IP_ADD_MEMBERSHIP, &join, sizeof(join)) < 0)
                logLine("multicast join failed; broadcast only");
            return true;
        }
    }
    closeNet();
    return false;
}

void checkNet() {
    static std::uint64_t next = 0;
    const std::uint64_t now = plat::nowMs();
    if (now < next) return;
    next = now + 3000;
    u32 ip = 0;
    if (R_FAILED(nifmGetCurrentIpAddress(&ip))) ip = 0;
    if (ip == g_ip && (ip == 0 || g_listen >= 0)) return;
    closeNet();
    g_ip = ip;
    const bool up = ip != 0 && openNet();
    static int said = -1;
    const int state = ip == 0 ? 0 : up ? 1 : 2;
    if (state != said) logLine("network %s", state == 0 ? "down" : up ? "up" : "up, but the port could not be opened");
    said = state;
    setState(!up ? "nonet" : g_showing ? "showing" : "ready");
}

// "PRISMA1 <id in hex> <showing a code: 0/1>"
void announce() {
    static std::uint64_t next = 0;
    const std::uint64_t now = plat::nowMs();
    if (now < next || g_udp < 0) return;
    next = now + 1500;
    char msg[64] = "PRISMA1 ";
    for (std::size_t i = 0; i < kIdSize; ++i) std::snprintf(msg + 8 + i * 2, 3, "%02x", g_me.id[i]);
    std::snprintf(msg + 8 + kIdSize * 2, 4, " %d", g_showing ? 1 : 0);
    for (const std::uint32_t to : {static_cast<std::uint32_t>(inet_addr(kGroup)), static_cast<std::uint32_t>(INADDR_BROADCAST)}) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(kPort);
        a.sin_addr.s_addr = to;
        ::sendto(g_udp, msg, std::strlen(msg), 0, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    }
}

void hear() {
    char msg[64];
    sockaddr_in from{};
    socklen_t fl = sizeof(from);
    const ssize_t n = ::recvfrom(g_udp, msg, sizeof(msg) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fl);
    if (n != 8 + static_cast<ssize_t>(kIdSize) * 2 + 2 || std::memcmp(msg, "PRISMA1 ", 8) != 0) return;
    std::uint8_t id[kIdSize];
    auto nibble = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (std::size_t i = 0; i < kIdSize; ++i) {
        const int a = nibble(msg[8 + i * 2]), b = nibble(msg[9 + i * 2]);
        if (a < 0 || b < 0) return;
        id[i] = static_cast<std::uint8_t>(a * 16 + b);
    }
    if (std::memcmp(id, g_me.id, kIdSize) == 0) return; // ourselves
    Seen* slot = &g_seen[0];
    for (auto& s : g_seen) {
        if (s.ip && std::memcmp(s.id, id, kIdSize) == 0) { slot = &s; break; }
        if (s.at < slot->at) slot = &s;
    }
    std::memcpy(slot->id, id, kIdSize);
    slot->ip = from.sin_addr.s_addr;
    slot->showing = msg[n - 1] == '1';
    slot->at = plat::nowMs();
}

// Both network sockets, for up to `ms`. True when a connection waits.
bool listenFor(int ms) {
    if (g_udp < 0) {
        svcSleepThread(static_cast<s64>(ms) * 1'000'000);
        return false;
    }
    pollfd p[2] = {{g_udp, POLLIN, 0}, {g_listen, POLLIN, 0}};
    if (::poll(p, 2, ms) <= 0) return false;
    if (p[0].revents & POLLIN) hear();
    if ((p[0].revents | p[1].revents) & (POLLERR | POLLNVAL)) { // gone with the network
        closeNet();
        return false;
    }
    return (p[1].revents & POLLIN) != 0;
}

// ── Actions ─────────────────────────────────────────────────────────────────
void showCode(bool on) {
    g_showing = on;
    if (on) {
        g_code = newCode();
        g_codeSince = plat::nowMs();
    }
}

void incoming() {
    Socket s(::accept(g_listen, nullptr, nullptr));
    if (!s.ok()) return;
    s.timeoutMs = 3000; // a stranger that says nothing does not hold us long
    First first;
    if (!acceptFirst(s, first)) return;
    s.timeoutMs = 8000;
    if (first.type == Hello) {
        if (!g_showing) {
            refuse(s, Outcome::Refused);
            return;
        }
        setState("pairing");
        Pairing p;
        const Outcome o = pairHost(s, first, g_me, g_code, p, savePair);
        if (o == Outcome::Ok) {
            g_pair = p;
            showCode(false);
        } else if (o != Outcome::Version) {
            showCode(true); // one try per code
        }
        finish("pair", "shown", o);
        return;
    }
    const Outcome o = sessionAccept(s, first, g_me, g_pair);
    if (o != Outcome::Ok) {
        logLine("session refused: %s", outcomeName(o));
        return;
    }
    g_bps = 0;
    setState("speed");
    std::uint64_t bps = 0;
    const bool ok = speedReceive(s, g_block, speedTick, bps);
    g_bps = ok ? bps : 0;
    logLine("speed in: %llu KB/s", static_cast<unsigned long long>(g_bps / 1000));
    finish("speed", "received", ok ? Outcome::Ok : Outcome::Network);
}

void join(std::uint32_t code) {
    showCode(false);
    setState("joining");
    // The other console may have just started to show its code.
    const std::uint64_t until = plat::nowMs() + 12'000;
    Outcome o = Outcome::Network;
    while (plat::nowMs() < until) {
        checkNet();
        announce();
        listenFor(200);
        const std::uint64_t now = plat::nowMs();
        const Seen* to = nullptr;
        for (const auto& s : g_seen)
            if (s.ip && s.showing && now - s.at < 5000) { to = &s; break; }
        if (!to) continue;
        setState("pairing");
        Socket s;
        Pairing p;
        if (s.connect(to->ip, kPort, 4000)) {
            o = pairJoin(s, g_me, code, p);
            if (o == Outcome::Ok) {
                if (savePair(p)) g_pair = p;
                else o = Outcome::Refused;
            }
        }
        break;
    }
    finish("pair", "typed", o);
}

void speed() {
    g_bps = 0;
    if (!g_pair.valid) { finish("speed", "sent", Outcome::Unpaired); return; }
    setState("speed");
    const std::uint64_t until = plat::nowMs() + 6000;
    while (!peerOnline() && plat::nowMs() < until) {
        announce();
        listenFor(200);
    }
    const Seen* to = peerOnline();
    Socket s;
    Outcome o = Outcome::Network;
    if (to && s.connect(to->ip, kPort, 4000)) {
        o = sessionOpen(s, g_me, g_pair);
        if (o == Outcome::Ok) {
            g_bps = speedSend(s, g_block, kSpeedMs, speedTick);
            if (g_bps == 0) o = Outcome::Network;
            logLine("speed out: %llu KB/s", static_cast<unsigned long long>(g_bps / 1000));
        }
    }
    finish("speed", "sent", o);
}

// False when it is time to leave.
bool command() {
    static std::uint64_t lastAsked = plat::nowMs();
    struct stat st{};
    if (stat(kStart, &st) == 0) {
        std::remove(kStart);
        g_rewrite = true;
        lastAsked = plat::nowMs();
    }
    FILE* f = std::fopen(kCommand, "r");
    if (!f) return plat::nowMs() - lastAsked < kIdleExitMs;
    char verb[16] = {}, arg[16] = {};
    const int n = std::fscanf(f, "%15s %15s", verb, arg);
    std::fclose(f);
    std::remove(kCommand);
    lastAsked = plat::nowMs();
    if (n < 1) return true;
    const auto is = [&](const char* v) { return std::strcmp(verb, v) == 0; };
    g_error = "";
    if (is("quit")) return false;
    if (is("show") || is("hide")) {
        showCode(is("show"));
        setState(g_listen < 0 ? "nonet" : g_showing ? "showing" : "ready");
    } else if (is("forget")) {
        std::remove(kPairFile);
        g_pair = {};
        finish("forget", "here", Outcome::Ok);
    } else if (g_listen < 0) {
        finish(is("speed") ? "speed" : "pair", "asked", Outcome::Network);
        setState("nonet");
    } else if (is("join") && n == 2 && std::strlen(arg) == 6 && std::strspn(arg, "0123456789") == 6) {
        join(static_cast<std::uint32_t>(std::strtoul(arg, nullptr, 10)));
    } else if (is("speed")) {
        speed();
    }
    return true;
}

} // namespace

int main(int, char**) {
    mkdir("sdmc:/config", 0777);
    mkdir("sdmc:/config/OmniLaunch", 0777);
    mkdir(SHARE_DIR, 0777);
    struct stat st{};
    if (stat(kLog, &st) == 0 && st.st_size > 64 * 1024) std::remove(kLog);
    std::remove(kStart);

    const Result nifmRc = nifmInitialize(NifmServiceType_User);
    SocketInitConfig cfg = *socketGetDefaultInitConfig();
    cfg.num_bsd_sessions = 1;
    cfg.tcp_tx_buf_size = 0x10000;
    cfg.tcp_rx_buf_size = 0x10000;
    cfg.tcp_tx_buf_max_size = 0x40000;
    cfg.tcp_rx_buf_max_size = 0x40000;
    cfg.udp_tx_buf_size = 0x2400;
    cfg.udp_rx_buf_size = 0xA500;
    cfg.sb_efficiency = 4;
    const Result sockRc = R_SUCCEEDED(nifmRc) ? socketInitialize(&cfg) : nifmRc;
    logLine("start: network rc=0x%X", sockRc);
    if (R_SUCCEEDED(sockRc)) {
        loadIdentity();
        loadPair();
        while (command()) {
            checkNet();
            announce();
            if (g_showing && plat::nowMs() - g_codeSince > kCodeLifeMs) showCode(true);
            if (listenFor(250)) incoming();
            writeStatus();
        }
        closeNet();
        socketExit();
    } else {
        std::remove(kStatus);
    }
    if (R_SUCCEEDED(nifmRc)) nifmExit();
    std::remove(kStatus);
    logLine("end");
    fsdevCommitDevice("sdmc");
    return 0;
}
