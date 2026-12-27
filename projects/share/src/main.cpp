// "My other Switch" (OmniLaunch-Mod, Ronda E): the system module that links
// the owner's two consoles. The daemon starts it when the menu asks
// (share_control.hpp). It pairs them, measures the Wi-Fi between them and
// sends games, ROMs and homebrew from one to the other (Ronda 84).
//
// Files in sdmc:/config/OmniLaunch/share/:
//   start        asks the daemon to run this module; removed once it runs
//   command.txt  from the menu: show | hide | join <code> | speed | forget |
//                quit | send (what job.txt says) | accept <storage: 5 micro SD,
//                4 memory, 0 files> | reject | cancel | to <id in hex: the
//                console chosen of the "near" ones> | parts <1 base + 2 update +
//                4 DLC: what of the game goes>
//   job.txt      what to send: "game <title id>" or "files", "title <its card's
//                id>", "name <text>" and
//                one "file <path from the card's root>" for each; also "art
//                <path there>|<path here>" for each picture, "page <tab>" and
//                "named 1"
//   game.txt     from the daemon while something is sent: "<1 a game is in
//                front> <the game that is open, 0 none>"
//   busy         here while something is sent or received: the daemon does not
//                stop the module then, for a game or to sleep
//   parts.txt    what is half received, to delete it after a cut
//   status.txt   to the menu: one "key=value" per line, rewritten on a change
//   start_error.txt  why it could not start or stopped: "<launch | network |
//                ended> <result>", for the menu (the daemon writes it too)
//   icon.jpg     the picture of the game that arrives
//   id2.bin      this console's random id, and a mark of the console it was
//                made on: files copied to another console get one of their own
//   pair.bin     the other console and the key shared with it
//   log.txt      what happened, never a code or a key
//
// Ronda 85: no pairing is needed to send. A console with Receive on (the menu's
// file ../receiving.txt) says so in its announcement; the one that sends looks
// for those, and asks which when there are several. The first time, the owner
// of the other one is always asked; a yes makes both known to each other.
#include "Files.hpp"
#include "Games.hpp"
#include "Link.hpp"
#include "Transfer.hpp"

#include <switch.h>

#include <algorithm>
#include <arpa/inet.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <netinet/in.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

extern "C" {
u32 __nx_applet_type = AppletType_None;
u32 __nx_fs_num_sessions = 1;

// Sockets take about 1.2 MB of it. Kept small: what the console leaves for
// modules is a few MB (with 4.5 MB here it did not start on one of the owner's).
constexpr size_t kHeapSize = 0x300000;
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
constexpr const char* kIdFile = SHARE_DIR "/id2.bin";
constexpr const char* kStartError = SHARE_DIR "/start_error.txt";
constexpr const char* kIcon = SHARE_DIR "/icon.jpg";
constexpr const char* kPairFile = SHARE_DIR "/pair.bin";
constexpr const char* kLog = SHARE_DIR "/log.txt";
constexpr const char* kJob = SHARE_DIR "/job.txt";
constexpr const char* kArrived = SHARE_DIR "/arrived.txt";
constexpr const char* kGame = SHARE_DIR "/game.txt";
constexpr const char* kBusy = SHARE_DIR "/busy";
constexpr const char* kParts = SHARE_DIR "/parts.txt";
constexpr const char* kReceiving = "sdmc:/config/OmniLaunch/receiving.txt";
constexpr const char* kRoot = "sdmc:/";
constexpr char kPairMagic[4] = {'P', 'R', 'M', '1'};

#ifndef SHARE_IDLE_MS // shorter in tools/share_e2e
#define SHARE_IDLE_MS (10 * 60 * 1000)
#endif
constexpr std::uint64_t kIdleExitMs = SHARE_IDLE_MS;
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

// What is being sent or received, for the menu (the rest of status.txt).
struct Job {
    const char* way = "";     // "send" or "receive", empty: nothing
    const char* phase = "";   // preparing looking choosing waiting asking copying paused lost finishing
    std::string name;
    std::string with;         // the other console's name
    bool known = false;       // it was accepted, or paired, before
    std::uint64_t title = 0, done = 0, total = 0;
    std::uint64_t need[2] = {}, room[2] = {}; // micro SD, memory (receiving)
    unsigned replaces = 0;
    Parts parts;              // of a game
    std::string path;         // of what arrives, its first file
    int page = -1;            // and what its owner had set for it there
    bool named = false;
    bool files = false, partial = false;
    Batch batch;              // of several: which one this is
    unsigned ok = 0, had = 0; // how many went, how many the other one had
    std::vector<std::pair<std::string, std::string>> missed; // why and the name
    bool active() const { return way[0] != 0; }
};
Job g_job;
char g_why[24] = "";           // why the last one ended, when not well
bool g_cancel = false;         // the menu said so
int g_answer = 0;              // the owner's: 1 yes, -1 no
int g_storage = 0;             // and where
int g_partsAsked = 0;          // the parts of the game chosen
bool g_sendAsked = false;
bool g_gameFront = false;
std::uint64_t g_gameOpen = 0;

struct Seen {
    std::uint8_t id[kIdSize];
    std::uint32_t ip;
    bool showing, open;       // a code; Receive
    bool busy;                // it is sending or receiving
    std::uint64_t at;
    char name[kNameSize];
};
Seen g_seen[8] = {};
std::uint8_t g_to[kIdSize] = {}; // the console this one sends to
std::uint32_t g_toIp = 0;      // where it was last: its announcements get lost in a busy Wi-Fi
constexpr int kNearMax = 5;    // as many as the menu's window has room for
Seen g_near[kNearMax] = {};    // to choose from
int g_nearCount = 0, g_chosen = -1;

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

const Seen* online(const std::uint8_t* id) {
    const std::uint64_t now = plat::nowMs();
    for (const auto& s : g_seen)
        if (s.ip && now - s.at < 8000 && std::memcmp(s.id, id, kIdSize) == 0) return &s;
    return nullptr;
}
const Seen* peerOnline() { return g_pair.valid ? online(g_pair.peer.id) : nullptr; }
bool isPeer(const std::uint8_t* id) { return g_pair.valid && std::memcmp(id, g_pair.peer.id, kIdSize) == 0; }

void hexId(char* out, const std::uint8_t* id) {
    for (std::size_t i = 0; i < kIdSize; ++i) std::snprintf(out + i * 2, 3, "%02x", id[i]);
}
bool readId(const char* hex, std::uint8_t* id) {
    auto nibble = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    for (std::size_t i = 0; i < kIdSize; ++i) {
        const int a = nibble(hex[i * 2]);
        const int b = a < 0 ? -1 : nibble(hex[i * 2 + 1]);
        if (b < 0) return false;
        id[i] = static_cast<std::uint8_t>(a * 16 + b);
    }
    return true;
}

void writeStatus() {
    static char last[6144], now[6144];
    char code[8] = "", near[kNearMax * 80] = "";
    if (std::strcmp(g_job.phase, "choosing") == 0)
        for (int i = 0, at = 0; i < g_nearCount; ++i) {
            char id[kIdSize * 2 + 1];
            hexId(id, g_near[i].id);
            at += std::snprintf(near + at, sizeof(near) - at, "near=%s %s\n", id, g_near[i].name);
        }
    // Of several: how it goes; and what could not go, with why.
    char more[2200] = "";
    int used = 0;
    const auto add = [&](const char* fmt, auto... v) {
        if (used >= 0 && used < static_cast<int>(sizeof(more))) used += std::snprintf(more + used, sizeof(more) - static_cast<std::size_t>(used), fmt, v...);
    };
    if (g_job.batch.several())
        add("batch=%u %u %u %u %u %u\n", g_job.batch.index + 1, g_job.batch.count, static_cast<unsigned>(g_job.batch.kind), g_job.ok, g_job.had,
            static_cast<unsigned>(g_job.missed.size()));
    for (std::size_t i = 0; i < g_job.missed.size() && i < 4; ++i)
        add("miss=%s %.200s\n", g_job.missed[i].first.c_str(), g_job.missed[i].second.c_str());
    // Alive, also when nothing else changes: the menu ends one that is not.
    if (g_job.active()) add("beat=%llu\n", static_cast<unsigned long long>(plat::nowMs() / 5000));
    if (*fault.step && !g_job.active())
        add("fault=%s %d %X %.500s\n", fault.step, fault.err, fault.rc, fault.path.c_str());
    if (g_showing) std::snprintf(code, sizeof(code), "%06u", static_cast<unsigned>(g_code));
    const int n = std::snprintf(now, sizeof(now),
                                "state=%s\ncode=%s\npeer=%s\nonline=%d\nkbps=%llu\nerror=%s\nlast=%s\nserial=%u\n"
                                "job=%s\nphase=%s\ntitle=%016llx\nname=%s\ndone=%llu\ntotal=%llu\nneed=%llu %llu\n"
                                "room=%llu %llu\nreplaces=%u\nfiles=%d\npartial=%d\nwith=%s\nknown=%d\n"
                                "parts=%llu %llu %llu %u %u %u\npage=%d\nnamed=%d\npath=%s\n%s%s", g_state, code,
                                g_pair.valid ? g_pair.peer.name : "", peerOnline() ? 1 : 0,
                                static_cast<unsigned long long>(g_bps / 1000), g_error, g_last, g_serial, g_job.way,
                                g_job.phase, static_cast<unsigned long long>(g_job.title), g_job.name.c_str(),
                                static_cast<unsigned long long>(g_job.done), static_cast<unsigned long long>(g_job.total),
                                static_cast<unsigned long long>(g_job.need[0]), static_cast<unsigned long long>(g_job.need[1]),
                                static_cast<unsigned long long>(g_job.room[0]), static_cast<unsigned long long>(g_job.room[1]),
                                g_job.replaces, g_job.files ? 1 : 0, g_job.partial ? 1 : 0, g_job.with.c_str(),
                                g_job.known ? 1 : 0, static_cast<unsigned long long>(g_job.parts.bytes[0]),
                                static_cast<unsigned long long>(g_job.parts.bytes[1]),
                                static_cast<unsigned long long>(g_job.parts.bytes[2]), g_job.parts.dlc, g_job.parts.here,
                                g_job.parts.can, g_job.page, g_job.named ? 1 : 0, g_job.path.c_str(), near, more);
    if (n <= 0 || n >= static_cast<int>(sizeof(now)) || (!g_rewrite && std::strcmp(now, last) == 0)) return;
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
    std::uint8_t mark[32] = {};
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysSerialNumber serial{};
        if (R_SUCCEEDED(setsysGetSerialNumber(&serial)) && serial.number[0])
            plat::sha256(mark, &serial, sizeof(serial)); // never the number itself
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
    std::uint8_t b[kIdSize + sizeof(mark)];
    if (readFile(kIdFile, b, sizeof(b)) && std::memcmp(b + kIdSize, mark, sizeof(mark)) == 0) {
        std::memcpy(g_me.id, b, kIdSize);
        return;
    }
    // New, or copied from another console: two with one id would not see each
    // other, and who that one knew is not known here.
    plat::random(g_me.id, kIdSize);
    std::memcpy(b, g_me.id, kIdSize);
    std::memcpy(b + kIdSize, mark, sizeof(mark));
    writeFile(kIdFile, b, sizeof(b));
    std::remove(kPairFile);
    logLine("a new identity");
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
        // Every connection holds its buffers from the same small memory. The
        // one that is called only answers: with a small one to send there is
        // room for a second connection while the first is closing.
        ::setsockopt(g_listen, SOL_SOCKET, SO_SNDBUF, &kSmallBuffer, sizeof(kSmallBuffer));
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

bool receiveOn() {
    struct stat st{};
    return stat(kReceiving, &st) == 0;
}

// "PRISMA1 <id in hex> <1 showing a code + 2 Receive is on + 4 sending or
// receiving> <name>"; before version 3, without the name.
void announce() {
    static std::uint64_t next = 0;
    const std::uint64_t now = plat::nowMs();
    if (now < next || g_udp < 0) return;
    next = now + 1500;
    const bool open = !g_job.active() && receiveOn();
    char msg[96] = "PRISMA1 ";
    hexId(msg + 8, g_me.id);
    std::snprintf(msg + 8 + kIdSize * 2, sizeof(msg) - 8 - kIdSize * 2, " %d %s", (g_showing ? 1 : 0) + (open ? 2 : 0) + (g_job.active() ? 4 : 0), g_me.name);
    for (const std::uint32_t to : {static_cast<std::uint32_t>(inet_addr(kGroup)), static_cast<std::uint32_t>(INADDR_BROADCAST)}) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(kPort);
        a.sin_addr.s_addr = to;
        ::sendto(g_udp, msg, std::strlen(msg), 0, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    }
}

void hear() {
    char msg[128];
    sockaddr_in from{};
    socklen_t fl = sizeof(from);
    const ssize_t n = ::recvfrom(g_udp, msg, sizeof(msg) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fl);
    constexpr ssize_t kPlain = 8 + static_cast<ssize_t>(kIdSize) * 2 + 2;
    if (n < kPlain || std::memcmp(msg, "PRISMA1 ", 8) != 0) return;
    msg[n] = 0;
    std::uint8_t id[kIdSize];
    const char flags = msg[kPlain - 1];
    if (!readId(msg + 8, id) || flags < '0' || flags > '7') return;
    if (std::memcmp(id, g_me.id, kIdSize) == 0) return; // ourselves
    Seen* slot = &g_seen[0];
    for (auto& s : g_seen) {
        if (s.ip && std::memcmp(s.id, id, kIdSize) == 0) { slot = &s; break; }
        if (s.at < slot->at) slot = &s;
    }
    std::memcpy(slot->id, id, kIdSize);
    slot->ip = from.sin_addr.s_addr;
    slot->showing = ((flags - '0') & 1) != 0;
    slot->open = ((flags - '0') & 2) != 0;
    slot->busy = ((flags - '0') & 4) != 0;
    std::snprintf(slot->name, sizeof(slot->name), "%s", n > kPlain + 1 ? msg + kPlain + 1 : "Nintendo Switch");
    for (char& c : slot->name) // it goes to a text file and the screen
        if (c && static_cast<unsigned char>(c) < 0x20) c = ' ';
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

bool command();

void showCode(bool on);

// ── Sending and receiving (Transfer.hpp) ────────────────────────────────────
std::uint8_t g_ended[16] = {}; // the last one received whole: its sender may not know yet
constexpr std::uint64_t kLostForMs = 10 * 60 * 1000;

class PartsFile : public Journal {
public:
    void note(const std::string& line) override {
        if (std::FILE* f = std::fopen(kParts, "a")) {
            std::fprintf(f, "%s\n", line.c_str());
            std::fclose(f);
        }
    }
};
PartsFile g_parts;

// What a cut or a restart left half received.
void cleanParts() {
    std::FILE* f = std::fopen(kParts, "r");
    if (!f) return;
    char line[600];
    int n = 0;
    while (std::fgets(line, sizeof(line), f)) {
        line[std::strcspn(line, "\r\n")] = 0;
        const std::size_t len = std::strlen(line);
        if (len > 10 && std::strncmp(line, "F ", 2) == 0 && std::strcmp(line + len - 7, ".prisma") == 0) {
            if (std::remove(line + 2) == 0) ++n;
        } else if (line[0] == 'P') {
            int storage = 0;
            char hex[33] = {};
            std::uint8_t id[16] = {};
            if (std::sscanf(line, "P %d %32s", &storage, hex) != 2 || std::strlen(hex) != 32) continue;
            for (int i = 0; i < 16; ++i) {
                unsigned v = 0;
                std::sscanf(hex + i * 2, "%2x", &v);
                id[i] = static_cast<std::uint8_t>(v);
            }
            dropPlaceholder(storage, id);
            ++n;
        }
    }
    std::fclose(f);
    std::remove(kParts);
    logLine("cleaned %d parts of an unfinished transfer", n);
}

void readGame() {
    static std::uint64_t next = 0;
    if (plat::nowMs() < next) return;
    next = plat::nowMs() + 500;
    int front = 0;
    unsigned long long open = 0;
    if (std::FILE* f = std::fopen(kGame, "r")) {
        if (std::fscanf(f, "%d %llx", &front, &open) != 2) front = 0, open = 0;
        std::fclose(f);
    }
    if (g_gameFront != (front != 0)) logLine("a game in front: %d", front);
    g_gameFront = front != 0;
    g_gameOpen = open;
}

void listenNow() {
    if (g_udp < 0) return;
    pollfd p{g_udp, POLLIN, 0};
    for (int i = 0; i < 16 && ::poll(&p, 1, 0) == 1; ++i) {
        if (p.revents & (POLLERR | POLLNVAL)) { // gone with the network
            closeNet();
            return;
        }
        hear();
    }
}

class ModuleEnv : public Env {
public:
    void tick() override {
        const std::uint64_t now = plat::nowMs();
        if (now < m_next) return;
        m_next = now + 250;
        checkNet();
        announce();
        listenNow();
        command();
        readGame();
        if (g_job.done > 0 && now - m_loggedAt > 30'000) { // where it was, if it stops
            m_loggedAt = now;
            logLine("%s: %s, %llu of %llu", g_job.way, g_job.phase, static_cast<unsigned long long>(g_job.done),
                    static_cast<unsigned long long>(g_job.total));
        }
        // Not on every step: it goes to the card that is being read.
        if (g_job.phase != m_said || now - m_saidAt >= 700) {
            m_said = g_job.phase;
            m_saidAt = now;
            writeStatus();
        }
    }
    bool cancelled() override { return g_cancel; }
    bool paused() override {
        show();
        return g_gameFront;
    }
    void peerPaused(bool on) override {
        m_peer = on;
        show();
    }
    void progress(std::uint64_t done) override {
        // Of all of them; what is not in the plan (the pictures) never sends it back.
        g_job.done = !g_job.batch.several() ? done : std::max(g_job.done, std::min(g_job.total, g_job.batch.before + done));
    }
    void reset() { m_peer = false; }

private:
    void show() { g_job.phase = g_gameFront || m_peer ? "paused" : "copying"; }
    std::uint64_t m_next = 0, m_saidAt = 0, m_loggedAt = 0;
    const char* m_said = nullptr;
    bool m_peer = false;
};
ModuleEnv g_env;

void startJob(const char* way, const char* phase) {
    g_job = {};
    g_job.way = way;
    g_job.phase = phase;
    g_cancel = false;
    g_answer = 0;
    g_chosen = -1;
    g_partsAsked = 0;
    g_why[0] = 0;
    g_env.reset();
    times = {};
    fault = {};
    showCode(false);
    if (std::FILE* f = std::fopen(kBusy, "w")) std::fclose(f);
}

void endJob(const char* why) {
    const char* way = g_job.way;
    std::snprintf(g_why, sizeof(g_why), "%s", why ? why : "");
    logLine("%s '%s' ended: %s (%llu of %llu)", way, g_job.name.c_str(), why ? why : "done",
            static_cast<unsigned long long>(g_job.done), static_cast<unsigned long long>(g_job.total));
    // The name, the title and the rest stay for the menu to say what ended.
    g_job.way = g_job.phase = "";
    g_last = way;
    g_error = g_why;
    ++g_serial;
    std::remove(kBusy);
    fsdevCommitDevice("sdmc");
    setState("ready");
}

// Which of the two is the slow one, the card or the Wi-Fi.
void logSpeed(const char* what, std::uint64_t bytes, std::uint64_t ms) {
    logLine("%s at %llu KB/s; %llu s in all, card busy %llu s, waited for the card %llu s, on the network %llu s, %u blocks", what,
            static_cast<unsigned long long>(ms ? bytes / ms : 0), static_cast<unsigned long long>(ms / 1000),
            static_cast<unsigned long long>(times.card / 1000), static_cast<unsigned long long>(times.waitCard / 1000),
            static_cast<unsigned long long>(times.waitNet / 1000), times.blocks);
}

// Which file it was, when one could not be read or written.
void logFault() {
    if (*fault.step)
        logLine("file '%s': %s, errno %d, rc 0x%X", fault.path.c_str(), fault.step, fault.err, fault.rc);
}

// Time spent looking for the other one again. Asleep does not count.
struct Lost {
    std::uint64_t spent = 0, last = plat::nowMs();
    std::uint64_t idleSince = 0;
    bool tooLong(std::uint64_t most = kLostForMs) {
        const std::uint64_t now = plat::nowMs();
        spent += std::min<std::uint64_t>(now - last, 10'000);
        last = now;
        return spent > most;
    }
    // The other one is there and says it is not sending: it gave up and could
    // not tell this one. It is not waited for.
    bool gaveUp() {
        const Seen* p = peerOnline();
        if (!p || p->busy) {
            idleSince = 0;
            return false;
        }
        if (idleSince == 0) idleSince = plat::nowMs();
        return plat::nowMs() - idleSince > 6000;
    }
};

// A session with the console g_to, looking for it for `ms` (0: once). With
// `met`, one that is not known (or forgot this one) is met without a code: it
// is valid then, and what is offered waits for its owner's yes.
Outcome reach(Socket& s, std::uint64_t ms, Pairing* met) {
    const std::uint64_t until = plat::nowMs() + ms;
    Outcome o = Outcome::Network;
    bool stranger = !isPeer(g_to);
    if (stranger && !met) return Outcome::Unpaired;
    do {
        g_env.tick();
        if (g_cancel) return Outcome::Network;
        const Seen* to = online(g_to);
        const std::uint32_t ip = to ? to->ip : stranger ? 0 : g_toIp;
        if (ip && !stranger && s.connect(ip, kPort, 4000)) {
            o = sessionOpen(s, g_me, g_pair);
            if (o == Outcome::Ok) g_toIp = ip;
            else if (!to) o = Outcome::Network; // that address may be of another one now
            if (o == Outcome::Unpaired && met) stranger = true;
            else if (o != Outcome::Network) return o;
        }
        if (ip && stranger && s.connect(ip, kPort, 4000)) {
            *met = {};
            o = meetJoin(s, g_me, g_to, *met);
            if (o == Outcome::Ok) o = sessionOpen(s, g_me, *met);
            if (o == Outcome::Ok) g_toIp = ip;
            if (o != Outcome::Network) return o;
        }
        plat::sleepMs(200);
    } while (plat::nowMs() < until);
    return o;
}

// Which console to send to. The ones with Receive on (and the known one, also
// from its "My other Switch" screen) are listed for the menu as they are heard;
// the owner says which.
const char* choose() {
    const std::uint64_t since = plat::nowMs();
    g_job.phase = "choosing";
    g_chosen = -1;
    while (g_chosen < 0) {
        const std::uint64_t now = plat::nowMs();
        g_nearCount = 0;
        for (const bool known : {true, false})
            for (const auto& s : g_seen)
                if (s.ip && now - s.at < 6000 && isPeer(s.id) == known && (s.open || known) && g_nearCount < kNearMax)
                    g_near[g_nearCount++] = s;
        g_env.tick(); // reads "to": of the list just made
        if (g_cancel || now - since > 5 * 60 * 1000) return "cancel";
        plat::sleepMs(60);
    }
    std::memcpy(g_to, g_near[g_chosen].id, kIdSize);
    g_toIp = g_near[g_chosen].ip;
    g_job.with = g_near[g_chosen].name;
    g_job.known = isPeer(g_to);
    g_job.phase = "looking";
    logLine("to '%s'%s, of %d", g_job.with.c_str(), g_job.known ? " (known)" : "", g_nearCount);
    return nullptr;
}

// What of the game goes. A game alone is not asked about.
const char* chooseParts(unsigned& mask) {
    const Parts& p = g_job.parts;
    mask = p.can;
    if (p.here == PartBase) return nullptr;
    g_job.phase = "parts";
    const std::uint64_t since = plat::nowMs();
    while ((mask = static_cast<unsigned>(g_partsAsked) & p.can) == 0) {
        g_env.tick();
        if (g_cancel || plat::nowMs() - since > 5 * 60 * 1000) return "cancel";
        plat::sleepMs(60);
    }
    g_job.phase = "preparing";
    return nullptr;
}

// A game and, after it, its pictures: each from (or to) its own place.
class BothSource : public Source {
public:
    BothSource(Source& game, Source& files, std::uint32_t first) : m_game(game), m_files(files), m_first(first) {}
    Reason read(std::uint32_t s, std::uint64_t off, std::uint8_t* buf, std::size_t n) override {
        return (s < m_first ? m_game : m_files).read(s, off, buf, n);
    }

private:
    Source &m_game, &m_files;
    std::uint32_t m_first;
};
class BothSink : public Sink {
public:
    BothSink(Sink& game, Sink& files, std::uint32_t first) : m_game(game), m_files(files), m_first(first) {}
    Reason open(std::uint32_t s, bool& skip) override { return at(s).open(s, skip); }
    Reason write(std::uint32_t s, std::uint64_t off, const std::uint8_t* buf, std::size_t n) override { return at(s).write(s, off, buf, n); }
    Reason close(std::uint32_t s) override { return at(s).close(s); }

private:
    Sink& at(std::uint32_t s) { return s < m_first ? m_game : m_files; }
    Sink &m_game, &m_files;
    std::uint32_t m_first;
};

bool isPicture(const std::vector<std::uint8_t>& p) { // JPEG or PNG
    return p.size() > 4 && ((p[0] == 0xFF && p[1] == 0xD8) || (p[0] == 0x89 && p[1] == 'P'));
}

void readPicture(const char* path, std::vector<std::uint8_t>& out) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n > 4 && n <= static_cast<long>(kMaxIcon)) {
        out.resize(static_cast<std::size_t>(n));
        if (std::fread(out.data(), 1, out.size(), f) != out.size() || !isPicture(out)) out.clear();
    }
    std::fclose(f);
}

using Art = std::vector<std::pair<std::string, std::string>>; // the path there, the one here

// The picture the daemon keeps of the game (switchu/control_cache.hpp); of a
// ROM, or without that one, the first of its own that is small enough.
void readIcon(std::uint64_t title, const Art& art, std::vector<std::uint8_t>& out) {
    char path[96];
    std::snprintf(path, sizeof(path), "sdmc:/config/OmniLaunch/control_cache/%016llX.jpg", static_cast<unsigned long long>(title));
    readPicture(path, out);
    for (std::size_t i = 0; i < art.size() && out.empty(); ++i)
        if (art[i].first.find("/covers/") != std::string::npos || art[i].first.find("/tile_icons/") != std::string::npos)
            readPicture((kRoot + art[i].second).c_str(), out);
}
// Item `want` of the job; with several, each begins with a line "item". It is
// read again for each one: a long list does not fit in this module's memory.
const char* readJob(unsigned want, std::uint64_t& title, std::vector<std::string>& files, Art& art) {
    std::FILE* f = std::fopen(kJob, "r");
    if (!f) return "job";
    char line[600];
    bool known = false;
    int at = -1;
    g_job.name.clear();
    g_job.files = g_job.named = false;
    g_job.page = -1;
    while (std::fgets(line, sizeof(line), f)) {
        line[std::strcspn(line, "\r\n")] = 0;
        if (std::strcmp(line, "item") == 0) {
            if (++at > static_cast<int>(want)) break;
            continue;
        }
        if (std::max(at, 0) != static_cast<int>(want)) continue;
        if (std::strncmp(line, "game ", 5) == 0) {
            title = std::strtoull(line + 5, nullptr, 16);
            known = title != 0;
        } else if (std::strcmp(line, "files") == 0) {
            known = g_job.files = true;
        } else if (std::strncmp(line, "title ", 6) == 0) {
            title = std::strtoull(line + 6, nullptr, 16); // of its card, for the menu here
        } else if (std::strncmp(line, "name ", 5) == 0) {
            g_job.name = line + 5;
        } else if (std::strncmp(line, "file ", 5) == 0) {
            files.emplace_back(line + 5);
        } else if (std::strncmp(line, "art ", 4) == 0) {
            if (const char* cut = std::strchr(line + 4, '|'); cut && art.size() < 16)
                art.emplace_back(std::string(line + 4, static_cast<std::size_t>(cut - line - 4)), cut + 1);
        } else if (std::strncmp(line, "page ", 5) == 0) {
            g_job.page = std::atoi(line + 5);
        } else if (std::strcmp(line, "named 1") == 0) {
            g_job.named = true;
        }
    }
    std::fclose(f);
    return known ? nullptr : "job";
}

// How many there are and the bytes of each, for the percentage.
std::vector<std::uint64_t> planJob(Kind& kind) {
    std::vector<std::uint64_t> sizes;
    unsigned games = 0, roms = 0, apps = 0;
    std::FILE* f = std::fopen(kJob, "r");
    if (!f) return sizes;
    char line[600];
    bool first = false; // the next file is the one that says what it is
    while (std::fgets(line, sizeof(line), f)) {
        line[std::strcspn(line, "\r\n")] = 0;
        if (std::strcmp(line, "item") == 0) {
            if (sizes.size() >= kMaxBatch) break;
            sizes.push_back(0);
            first = true;
        } else if (sizes.empty()) {
            break; // just one
        } else if (std::strncmp(line, "game ", 5) == 0) {
            GameSource game;
            Parts parts;
            if (!game.look(std::strtoull(line + 5, nullptr, 16), parts))
                for (int i = 0; i < 3; ++i)
                    if (parts.can & (1u << i)) sizes.back() += parts.bytes[i];
            ++games;
        } else if (std::strncmp(line, "file ", 5) == 0) {
            struct stat st{};
            if (::stat((std::string(kRoot) + (line + 5)).c_str(), &st) == 0) sizes.back() += static_cast<std::uint64_t>(st.st_size);
            if (first) ++((line[5] | 0x20) == 'r' ? roms : apps); // roms/, or switch/ and Nintendo 3DS/
            first = false;
        }
        g_env.tick();
        if (g_cancel) break;
    }
    std::fclose(f);
    kind = !roms && !apps ? Kind::Games : !games && !apps ? Kind::Roms : !games && !roms ? Kind::Apps : Kind::Mixed;
    return sizes;
}

// Tells the other console that nothing else comes ("end"), or that this ends
// here: without it, it would wait for the rest.
void sendNoMore(const char* why, std::uint64_t ms) {
    const bool was = g_cancel;
    g_cancel = false; // to be able to say it
    Socket s;
    if (reach(s, ms, nullptr) == Outcome::Ok) sendStop(s, why);
    g_cancel = g_cancel || was;
}

// One of several, once the other console said yes: a connection that fails is
// tried again, for a while. Null: it waits for the pieces (or `whole`: it has
// all of them already).
constexpr std::uint64_t kNextForMs = 3 * 60 * 1000;
const char* offerNext(Socket& s, const Manifest& m, Said& reply, End& end, bool& whole) {
    bool heard = false; // it may have the offer: asked before it is made again
    for (Lost lost;;) {
        if (g_cancel) return "cancel";
        if (lost.tooLong(kNextForMs)) return "network";
        s.close();
        const Outcome o = reach(s, 3000, nullptr);
        if (o != Outcome::Ok) {
            if (o != Outcome::Network && !g_cancel) return outcomeName(o);
            g_job.phase = "lost";
            continue;
        }
        s.timeoutMs = 15'000;
        reply = {};
        const bool again = heard;
        if (again ? !s.sendSecure(Resume, m.job, sizeof(m.job)) : !sendOffer(s, m, g_block)) {
            heard = true;
            continue;
        }
        end = waitAnswer(s, g_env, reply);
        if (end == End::Lost) {
            logLine("no answer to the offer%s", again ? ", again" : "");
            heard = true;
            plat::sleepMs(300);
            continue;
        }
        if (again && end == End::Stopped && std::strcmp(reply.text, "gone") == 0) {
            heard = false;
            continue;
        }
        if (again && end == End::Stopped && std::strcmp(reply.text, "finished") == 0) end = End::Done, whole = true;
        return nullptr;
    }
}

// The one that goes now. The console is chosen the first time only. `taken`:
// its owner already said yes to all of them.
const char* sendOne(unsigned index, bool& chosen, bool taken) {
    std::uint64_t title = 0;
    std::vector<std::string> files;
    Art art;
    if (const char* why = readJob(index, title, files, art)) return why;
    g_job.title = title;
    writeStatus();
    static char said[24];
    Manifest m;
    FileSource disk(kRoot);
    GameSource game;
    if (g_job.files) {
        if (const char* why = disk.build(files, g_block, m)) return why;
    } else {
        unsigned mask = 0;
        const char* why = game.look(title, g_job.parts);
        if (!why && g_job.batch.several()) mask = g_job.parts.can; // all of each
        else if (!why) why = chooseParts(mask);
        if (!why) why = game.build(mask, m);
        if (why) {
            logLine("game %016llx: %s rc=0x%X", static_cast<unsigned long long>(title), why, game.rc);
            return why;
        }
        logLine("parts %u of %u (%u here)", mask, g_job.parts.can, g_job.parts.here);
    }
    m.title = title;
    m.name = g_job.name;
    m.page = std::clamp(g_job.page, -1, 9999);
    m.named = g_job.named;
    disk.addPictures(art, g_block, m);
    BothSource both(game, disk, m.firstPicture());
    Source* const from = g_job.files ? static_cast<Source*>(&disk) : &both;
    readIcon(title, art, m.icon);
    plat::random(m.job, sizeof(m.job));
    m.batch = g_job.batch;
    const std::uint64_t bytes = m.bytes();
    if (!m.batch.several()) g_job.total = bytes;
    g_job.partial = g_job.partial || m.partial;
    logLine("send '%s': %u pieces (%u pictures), %llu bytes, %u tickets%s", m.name.c_str(), static_cast<unsigned>(m.streams.size()), m.pictures,
            static_cast<unsigned long long>(bytes), static_cast<unsigned>(m.tickets.size()), m.partial ? ", not all of it" : "");
    if (!chosen) {
        if (const char* why = choose()) return why;
        chosen = true;
    }
    Socket s;
    Pairing met;
    Said reply;
    End end = End::Lost;
    bool whole = false;
    if (taken) {
        if (const char* why = offerNext(s, m, reply, end, whole)) return why;
    } else {
        const Outcome o = reach(s, 15'000, &met);
        if (g_cancel) return "cancel";
        // Refused: Receive was turned off meanwhile.
        if (o != Outcome::Ok) return o == Outcome::Network || o == Outcome::Refused ? "offline" : outcomeName(o);
        s.timeoutMs = 15'000;
        if (!sendOffer(s, m, g_block)) return "network";
        g_job.phase = "waiting"; // for the owner there
        end = waitAnswer(s, g_env, reply);
        if (end == End::Lost) return "network";
    }
    if (end == End::Done) {
        if (met.valid) { // its owner said yes: known from now on
            g_pair = met;
            savePair(met);
            logLine("now known: '%s'", met.peer.name);
        }
        g_job.phase = "copying";
        const std::uint64_t started = plat::nowMs();
        while (!whole) {
            end = serve(s, g_env, *from, m, g_block, reply);
            if (end != End::Lost) break;
            // Asleep, out of reach or without Wi-Fi for a while.
            logLine("lost at %llu", static_cast<unsigned long long>(g_job.done));
            s.close();
            g_job.phase = "lost";
            for (Lost lost;;) {
                if (g_cancel || lost.tooLong()) { // the other one is waiting for this one
                    sendNoMore("cancel", 1500);
                    return g_cancel ? "cancel" : "network";
                }
                if (reach(s, 2000, nullptr) == Outcome::Ok && s.sendSecure(Resume, m.job, sizeof(m.job))) {
                    s.timeoutMs = 15'000;
                    end = waitAnswer(s, g_env, reply);
                    if (end != End::Lost) break;
                }
                s.close();
            }
            if (end == End::Stopped && std::strcmp(reply.text, "finished") == 0) end = End::Done;
            else if (end == End::Done) { g_job.phase = "copying"; continue; }
            break;
        }
        const std::uint64_t ms = plat::nowMs() - started;
        if (end == End::Done) logSpeed("sent", bytes, ms);
    }
    if (end == End::Done) {
        g_job.done = m.batch.several() ? std::min(g_job.total, std::max(g_job.done, m.batch.before + bytes)) : g_job.total;
        return nullptr;
    }
    if (end == End::Cancelled) return "cancel";
    // "cancel" of the other owner is not one of this one.
    std::snprintf(said, sizeof(said), "%s", std::strcmp(reply.text, "cancel") == 0 ? "stopped" : reply.text);
    return said;
}

// Reasons that end it all; with any other, the next one goes.
bool endsBatch(const char* why) {
    for (const char* w : {"cancel", "stopped", "rejected", "noanswer", "network", "offline", "busy", "unpaired", "version", "refused", "job"})
        if (std::strcmp(why, w) == 0) return true;
    return false;
}
void missed(const char* why) {
    logLine("'%s' was left out: %s", g_job.name.c_str(), why);
    logFault();
    g_job.missed.emplace_back(why, g_job.name);
}

// Worth another try, from its beginning.
bool worthAgain(const char* why) {
    for (const char* w : {"gone", "invalid", "write"})
        if (std::strcmp(why, w) == 0) return true;
    return false;
}

const char* sendAll() {
    bool chosen = false;
    Kind kind = Kind::Mixed;
    const std::vector<std::uint64_t> plan = planJob(kind);
    if (g_cancel) return "cancel";
    if (plan.size() <= 1) return sendOne(0, chosen, false);
    Batch& b = g_job.batch;
    plat::random(b.id, sizeof(b.id));
    b.count = static_cast<std::uint32_t>(plan.size());
    b.kind = kind;
    for (const auto n : plan) b.total += n;
    g_job.total = b.total;
    logLine("%u together, %llu bytes", b.count, static_cast<unsigned long long>(b.total));
    static char last[24];
    last[0] = 0;
    bool taken = false; // the other console is waiting for the next one
    bool leftOut = false;
    for (unsigned i = 0; i < plan.size(); ++i) {
        b.index = i;
        g_job.done = std::max(g_job.done, b.before);
        const char* why = nullptr;
        for (int tries = 0;; ++tries) {
            times = {};
            fault = {};
            why = g_cancel ? "cancel" : sendOne(i, chosen, taken);
            if (!why || tries >= 2 || !worthAgain(why)) break;
            logLine("'%s': %s, once more", g_job.name.c_str(), why);
            plat::sleepMs(1000);
        }
        if (!why) {
            ++g_job.ok;
            taken = true;
        } else if (endsBatch(why)) {
            std::snprintf(last, sizeof(last), "%s", why);
            if (taken && std::strcmp(why, "stopped") != 0) sendNoMore("cancel", std::strcmp(why, "cancel") == 0 ? 1500 : 5000);
            return last;
        } else {
            std::snprintf(last, sizeof(last), "%s", why);
            if (std::strcmp(why, "have") == 0) ++g_job.had;
            else missed(why);
        }
        leftOut = why && std::strcmp(why, "have") != 0;
        b.before += plan[i];
    }
    if (taken && leftOut) sendNoMore("end", 5000); // the last ones may not even have been offered
    if (g_job.ok > 0) return nullptr;
    return g_job.missed.empty() ? "have" : last;
}

// Several from the same sender: the owner said yes (or no) to all of them.
struct Taken {
    std::uint8_t id[16] = {};
    int answer = 0;
};
Taken g_taken;
bool sameBatch(const Batch& b) { return b.several() && std::memcmp(b.id, g_taken.id, sizeof(b.id)) == 0; }

// For the menu: what is here now, one line each.
void noteArrived() {
    if (std::FILE* f = std::fopen(kArrived, "a")) {
        std::fprintf(f, "%016llx|%d|%d|%d|%s|%s\n", static_cast<unsigned long long>(g_job.title), g_job.files ? 0 : static_cast<int>(g_job.parts.here),
                     g_job.page, g_job.named ? 1 : 0, g_job.path.c_str(), g_job.name.c_str());
        std::fclose(f);
    }
}

// The picture of the game goes to the card before the owner is asked: the notice
// and its window show it (3.2; it was written once accepted, too late for both).
void saveIcon(Manifest& m) {
    std::remove(kIcon);
    if (isPicture(m.icon))
        writeFile(kIcon, m.icon.data(), m.icon.size());
    m.icon.clear();
    m.icon.shrink_to_fit();
}

// `met`: one that is not known yet.
const char* receiveAll(Socket& s, Manifest& m, const Pairing* met) {
    g_job.with = met ? met->peer.name : g_pair.peer.name;
    g_job.known = met == nullptr;
    g_job.name = m.name;
    for (char& c : g_job.name)
        if (c == '\n' || c == '\r') c = ' ';
    g_job.title = m.title;
    g_job.files = m.type == JobType::Files;
    g_job.partial = m.partial;
    g_job.page = m.page;
    g_job.named = m.named;
    g_job.path.clear();
    g_job.parts = {};
    if (g_job.files) g_job.path = m.streams[0].path;
    else g_job.parts = partsOf(m);
    g_job.batch = m.batch;
    g_job.replaces = 0;
    for (int i = 0; i < 2; ++i) g_job.need[i] = g_job.room[i] = 0;
    const bool several = m.batch.several();
    if (sameBatch(m.batch) && g_taken.answer < 0) { // it was cancelled here between two
        sendAnswer(s, "cancel");
        return "cancel";
    }
    const bool agreed = sameBatch(m.batch) && g_taken.answer > 0;
    static Said reply;
    reply = {};
    GameSink game(g_parts);
    FileSink files(kRoot, g_parts);
    const char* why = nullptr;
    if (g_job.files) {
        files.look(m, g_block, g_job.need[0], g_job.replaces);
        FsFileSystem* card = fsdevGetDeviceFileSystem("sdmc");
        s64 room = 0;
        if (card && R_SUCCEEDED(fsFsGetFreeSpace(card, "/", &room)) && room > 0) g_job.room[0] = static_cast<std::uint64_t>(room);
        if (g_job.need[0] == 0) why = "have";
    } else {
        why = game.look(m, g_job.need, g_job.room);
        std::uint64_t pictures = 0;
        unsigned none = 0;
        files.look(m, g_block, pictures, none);
        g_job.need[1] = std::max<std::uint64_t>(g_job.need[1], 1);
    }
    const std::uint64_t bytes = m.bytes();
    if (several && !agreed && !why) { // the owner is asked for all of them
        const std::uint64_t after = m.batch.total - std::min(m.batch.total, m.batch.before + bytes);
        g_job.need[0] += after;
        g_job.need[1] += after;
    }
    constexpr std::uint64_t kSpare = 64ull << 20;
    const auto fits = [&](int i) { return g_job.room[i] >= g_job.need[i] + kSpare; };
    if (!why && !fits(0) && (g_job.files || !fits(1))) why = "space";
    if (why) {
        logLine("not taken: %s rc=0x%X", why, game.rc);
        sendAnswer(s, why);
        return why;
    }
    g_job.total = several ? m.batch.total : bytes;
    if (several) g_job.done = std::max(g_job.done, m.batch.before);
    if (agreed) g_answer = 1;
    // The owner answers in the menu. A game in front: it waits for HOME.
    const std::uint64_t since = plat::nowMs();
    std::uint64_t beat = 0;
    while (g_answer == 0) {
        g_env.tick();
        if (g_cancel) g_answer = -1;
        if (plat::nowMs() - beat > 2000) {
            beat = plat::nowMs();
            if (!sendIdle(s, false)) return "network";
        }
        if (!stillThere(s, reply)) return reply.text[0] ? "stopped" : "network";
        if (plat::nowMs() - since > 2 * 60 * 1000) {
            sendAnswer(s, "noanswer");
            return "noanswer";
        }
        plat::sleepMs(100);
    }
    const int at = g_storage == NcmStorageId_BuiltInUser ? 1 : 0;
    if (g_answer > 0 && !g_job.files && !fits(at)) {
        sendAnswer(s, "space");
        return "space";
    }
    if (g_answer < 0) {
        sendAnswer(s, "rejected");
        return "rejected";
    }
    if (met) { // saved before the other one is told
        g_pair = *met;
        savePair(*met);
        logLine("now known: '%s'", met->peer.name);
    }
    if (several) {
        std::memcpy(g_taken.id, m.batch.id, sizeof(g_taken.id));
        g_taken.answer = 1;
    }
    if (!g_job.files) game.begin(at ? NcmStorageId_BuiltInUser : NcmStorageId_SdCard);
    if (!sendAnswer(s, nullptr) && !agreed) return "network"; // of several: it comes back for it
    logLine("receive '%s' (%s), %llu bytes, %llu missing", m.name.c_str(), g_job.files ? "files" : at ? "memory" : "micro SD",
            static_cast<unsigned long long>(bytes), static_cast<unsigned long long>(g_job.need[at]));

    g_job.phase = "copying";
    BothSink both(game, files, m.firstPicture());
    Sink& to = g_job.files ? static_cast<Sink&>(files) : both;
    Place place;
    Socket again;
    Socket* link = &s;
    link->timeoutMs = 15'000;
    End end;
    const std::uint64_t started = plat::nowMs();
    while ((end = receive(*link, g_env, to, m, place, g_block, reply)) == End::Lost) {
        logLine("lost at %llu", static_cast<unsigned long long>(place.done));
        link->close();
        g_job.phase = "lost";
        bool back = false;
        for (Lost lost; !back;) {
            g_env.tick();
            if (g_cancel) return "cancel";
            if (lost.gaveUp()) return "stopped";
            if (lost.tooLong()) return "network";
            if (!listenFor(200)) continue;
            again.take(::accept(g_listen, nullptr, nullptr));
            if (!again.ok()) continue;
            again.timeoutMs = 4000;
            First first;
            Msg what{};
            std::size_t n = 0;
            if (!acceptFirst(again, first)) continue;
            if (first.type != Session) {
                refuse(again, Outcome::Refused);
                continue;
            }
            if (sessionAccept(again, first, g_me, g_pair) != Outcome::Ok || !again.recvSecure(what, g_block, kMaxBlock, n)) continue;
            back = what == Resume && n == sizeof(m.job) && std::memcmp(g_block, m.job, n) == 0 && sendAnswer(again, nullptr);
            if (back) continue;
            if (what == Stop) return "stopped"; // it does not go on
            sendAnswer(again, "busy");
            if (what == OfferPart) return "stopped"; // it gave this one up and starts another
        }
        again.timeoutMs = 15'000;
        link = &again;
        g_env.reset();
        g_job.phase = "copying";
    }
    if (end == End::Cancelled) return "cancel";
    if (end == End::Stopped) {
        logLine("stopped: %s rc=0x%X", reply.text, game.rc);
        return std::strcmp(reply.text, "cancel") == 0 ? "stopped" : reply.text;
    }
    logSpeed("received", bytes, plat::nowMs() - started);
    // The console's record of a game does not change while that game is open.
    while (!g_job.files && (g_gameFront || (g_gameOpen != 0 && g_gameOpen == m.title))) {
        g_job.phase = "paused";
        g_env.tick();
        if (g_cancel) {
            sendStop(*link, "cancel");
            return "cancel";
        }
        if (link->ok() && plat::nowMs() - beat > 2000) {
            beat = plat::nowMs();
            sendIdle(*link, true);
            stillThere(*link, reply);
        }
        plat::sleepMs(100);
    }
    g_job.phase = "finishing";
    writeStatus();
    why = g_job.files ? files.finish() : game.finish();
    if (why) {
        logLine("could not finish: %s rc=0x%X", why, game.rc);
        sendStop(*link, why);
        return why;
    }
    if (!g_job.files) (void)files.finish(); // its pictures: the game is in either way
    std::memcpy(g_ended, m.job, sizeof(g_ended));
    fsdevCommitDevice("sdmc");
    sendFinished(*link);
    g_job.done = several ? std::min(g_job.total, std::max(g_job.done, m.batch.before + bytes)) : g_job.total;
    if (several) noteArrived();
    return nullptr;
}

// After the first one of several, the rest: each comes on a connection of its
// own. Null: at least one is here.
const char* receiveRest(const char* why) {
    static char last[24];
    while (true) {
        std::remove(kParts); // the sinks have cleaned up by now
        std::snprintf(last, sizeof(last), "%s", why ? why : "");
        if (!why) {
            ++g_job.ok;
            std::erase_if(g_job.missed, [](const auto& m) { return m.second == g_job.name; }); // at the second try
        } else if (std::strcmp(why, "have") == 0) ++g_job.had;
        else if (endsBatch(why)) break;
        else missed(why);
        last[0] = g_job.ok > 0 ? 0 : last[0];
        if (g_job.batch.index + 1 >= g_job.batch.count) break;
        // The next one.
        g_job.phase = "copying";
        Socket s;
        Manifest m;
        bool here = false;
        for (Lost lost; !here;) {
            g_env.tick();
            if (g_cancel) return "cancel"; // told when it comes (offered)
            // Ending here loses nothing: if it comes back later, the yes stands.
            if (lost.gaveUp()) return "stopped";
            if (lost.tooLong(2 * 60 * 1000)) return "network";
            if (lost.spent > 5000) g_job.phase = "lost";
            if (!listenFor(200)) continue;
            s.take(::accept(g_listen, nullptr, nullptr));
            if (!s.ok()) continue;
            s.timeoutMs = 4000;
            First first;
            Msg what{};
            std::size_t n = 0;
            if (!acceptFirst(s, first)) continue;
            if (first.type != Session) {
                refuse(s, Outcome::Refused);
                continue;
            }
            if (sessionAccept(s, first, g_me, g_pair) != Outcome::Ok || !s.recvSecure(what, g_block, kMaxBlock, n)) continue;
            if (what == Stop) return n == 6 ? "stopped" : last[0] ? last : nullptr; // "cancel", or "end"
            if (what == Resume) { // it did not hear that the one before is here
                sendAnswer(s, n == sizeof(g_ended) && std::memcmp(g_block, g_ended, n) == 0 ? "finished" : "gone");
                continue;
            }
            if (what != OfferPart) continue;
            s.timeoutMs = 15'000;
            if (!readOffer(s, g_block, n, m)) {
                sendAnswer(s, "invalid");
                continue;
            }
            if (!sameBatch(m.batch)) {
                sendAnswer(s, "busy");
                return "stopped"; // it gave these up and starts another
            }
            here = true;
        }
        times = {};
        fault = {};
        g_env.reset();
        saveIcon(m);
        why = receiveAll(s, m, nullptr);
    }
    return last[0] ? last : nullptr;
}

void offered(Socket& s, std::size_t firstPart, const Pairing* met) {
    Manifest m;
    s.timeoutMs = 15'000;
    if (!readOffer(s, g_block, firstPart, m)) {
        logLine("an offer that could not be read");
        sendAnswer(s, "invalid");
        return;
    }
    saveIcon(m);
    startJob("receive", "asking");
    std::remove(kArrived);
    const char* why = receiveAll(s, m, met);
    if (why && !g_job.batch.several()) logFault();
    // Closed before the next one comes: two at a time do not fit in the memory
    // of the console's network, and the second one was refused (1.9).
    s.close();
    if (sameBatch(g_job.batch) && g_taken.answer > 0) {
        why = receiveRest(why);
        if (why && std::strcmp(why, "cancel") == 0) g_taken.answer = -1; // and not again if it insists
    }
    endJob(why);
    std::remove(kParts); // the sinks have cleaned up by now
}

void send() {
    g_sendAsked = false;
    startJob("send", "preparing");
    const char* why = sendAll();
    if (why && g_job.missed.empty()) logFault();
    std::remove(kJob);
    endJob(why);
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
    Pairing met;
    if (first.type == Meet) {
        // Only with Receive on, and only to offer something.
        if (!receiveOn()) {
            refuse(s, Outcome::Refused);
            return;
        }
        if (meetHost(s, first, g_me, met) != Outcome::Ok || !acceptFirst(s, first) || first.type != Session) return;
    }
    const Outcome o = sessionAccept(s, first, g_me, met.valid ? met : g_pair);
    if (o != Outcome::Ok) {
        logLine("session refused: %s", outcomeName(o));
        return;
    }
    Msg what{};
    std::size_t n = 0;
    if (!s.recvSecure(what, g_block, kMaxBlock, n)) return;
    if (what == OfferPart) {
        offered(s, n, met.valid ? &met : nullptr);
        return;
    }
    if (met.valid) return;
    if (what == Resume) { // of one that ended here, or before a restart
        const bool ended = n == sizeof(g_ended) && std::memcmp(g_block, g_ended, n) == 0;
        sendAnswer(s, ended ? "finished" : "gone");
        return;
    }
    if (what != SpeedStart) return;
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
    // A long transfer is not idleness: it left as soon as one of more than ten
    // minutes ended, before the menu could read how it went.
    if (g_job.active()) lastAsked = plat::nowMs();
    struct stat st{};
    if (stat(kStart, &st) == 0) {
        std::remove(kStart);
        g_rewrite = true;
        lastAsked = plat::nowMs();
    }
    FILE* f = std::fopen(kCommand, "r");
    if (!f) return plat::nowMs() - lastAsked < kIdleExitMs;
    char verb[16] = {}, arg[40] = {};
    const int n = std::fscanf(f, "%15s %39s", verb, arg);
    std::fclose(f);
    std::remove(kCommand);
    lastAsked = plat::nowMs();
    if (n < 1) return true;
    const auto is = [&](const char* v) { return std::strcmp(verb, v) == 0; };
    if (g_job.active()) { // nothing else is listened to until it ends
        if (is("cancel")) g_cancel = true;
        if (is("reject")) g_answer = -1;
        if (is("parts")) g_partsAsked = std::atoi(arg);
        if (is("accept")) {
            g_storage = std::atoi(arg);
            g_answer = 1;
        }
        std::uint8_t id[kIdSize];
        if (is("to") && std::strlen(arg) == kIdSize * 2 && readId(arg, id))
            for (int i = 0; i < g_nearCount; ++i)
                if (std::memcmp(g_near[i].id, id, kIdSize) == 0) g_chosen = i;
        return true;
    }
    if (is("cancel") || is("accept") || is("reject") || is("to") || is("parts")) return true; // it ended meanwhile
    g_error = "";
    if (is("quit")) return false;
    if (is("send")) {
        g_sendAsked = true;
        return true;
    }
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
    std::remove(kBusy);
    std::remove(kStartError);

    const Result nifmRc = nifmInitialize(NifmServiceType_User);
    SocketInitConfig cfg = *socketGetDefaultInitConfig();
    cfg.num_bsd_sessions = 1;
    // At their largest from the start (the memory is counted by the largest).
    cfg.tcp_tx_buf_size = 0x40000;
    cfg.tcp_rx_buf_size = 0x40000;
    cfg.tcp_tx_buf_max_size = 0x40000;
    cfg.tcp_rx_buf_max_size = 0x40000;
    cfg.udp_tx_buf_size = 0x2400;
    cfg.udp_rx_buf_size = 0xA500;
    cfg.sb_efficiency = 2; // one connection at a time
    const Result sockRc = R_SUCCEEDED(nifmRc) ? socketInitialize(&cfg) : nifmRc;
    logLine("start: network rc=0x%X", sockRc);
    if (R_SUCCEEDED(sockRc)) {
        loadIdentity();
        loadPair();
        cleanParts();
        while (command()) {
            if (g_sendAsked) send();
            checkNet();
            announce();
            if (g_showing && plat::nowMs() - g_codeSince > kCodeLifeMs) showCode(true);
            if (listenFor(250)) incoming();
            writeStatus();
        }
        closeNet();
        socketExit();
    } else if (std::FILE* f = std::fopen(kStartError, "w")) {
        std::fprintf(f, "network 0x%X\n", static_cast<unsigned>(sockRc));
        std::fclose(f);
    }
    if (R_SUCCEEDED(nifmRc)) nifmExit();
    std::remove(kStatus);
    logLine("end");
    fsdevCommitDevice("sdmc");
    return 0;
}
