// Sending files between two real ends on this PC (tools/share_test.sh): whole,
// with the connection cut many times, paused on each side, cancelled, with a
// disk error, and offers that are not right.
#include "Files.hpp"
#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <sys/socket.h>
using namespace share;
namespace fs = std::filesystem;
static std::uint8_t ba[kMaxBlock], bb[kMaxBlock];
struct J : Journal { int n = 0; void note(const std::string&) override { ++n; } };
struct E : Env {
    std::atomic<bool> stop{false}, hold{false}, peer{false}; std::atomic<std::uint64_t> done{0}; bool sawPeer = false;
    void tick() override {} bool cancelled() override { return stop; } bool paused() override { return hold; }
    void peerPaused(bool on) override { peer = on; sawPeer |= on; } void progress(std::uint64_t d) override { done = d; }
};
struct Bad : Source { Reason read(std::uint32_t, std::uint64_t, std::uint8_t*, std::size_t) override { return "read"; } };
static int lst; static std::uint32_t ip; static std::uint16_t port;
static const std::uint8_t K1[32] = {1}, K2[32] = {2};
static std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void fill(const fs::path& p, std::size_t n, unsigned seed) {
    fs::create_directories(p.parent_path()); std::string s(n, 0); for (auto& c : s) { seed = seed * 1103515245 + 12345; c = char(seed >> 16); }
    std::ofstream(p, std::ios::binary) << s;
}
int main() {
    const fs::path base = fs::temp_directory_path() / "prisma-transfer"; fs::remove_all(base);
    const std::string A = (base / "a/").string(), B = (base / "b/").string(); fs::create_directories(A); fs::create_directories(B);
    lst = socket(AF_INET, SOCK_STREAM, 0); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = ip = inet_addr("127.0.0.1");
    bind(lst, (sockaddr*)&a, sizeof a); listen(lst, 4); socklen_t L = sizeof a; getsockname(lst, (sockaddr*)&a, &L); port = ntohs(a.sin_port);
    for (auto p : {"roms/snes/Zelda (USA).sfc", "roms/x/a.bin", "switch/app/app.nro", "switch/app.nro", "Nintendo 3DS/j.nro"}) assert(safePath(p));
    for (auto p : {"roms/../atmosphere/x", "/roms/a.bin", "roms//a", "atmosphere/package3", "switch/prod.keys", "switch/OmniLaunch/x", "SWITCH/omnilaunch/bin/a",
                   "roms/a\\b.c", "roms/.a", "roms/a.", "sdmc:/roms/a", "switch/.packages/x", "roms/", "bootloader/x.ini"}) assert(!safePath(p));
    const std::vector<std::string> names = {"roms/ps1/grande.bin", "roms/ps1/grande.cue", "switch/app/app.nro", "switch/app/vacio.txt", "roms/ps1/igual.bin"};
    fill(A + names[0], 90'456'789, 1); fill(A + names[1], 120, 2); fill(A + names[2], 700'000, 3); fill(A + names[3], 0, 4); fill(A + names[4], 300'000, 5);
    fill(B + names[4], 300'000, 5); fill(B + names[2], 700'000, 9); // one the same, one different of the same size
    // The manifest, whole and damaged.
    FileSource src(A); Manifest m; assert(!src.build(names, ba, m)); m.name = "Prueba"; plat::random(m.job, 16);
    std::vector<std::uint8_t> raw; assert(pack(m, raw)); Manifest back; assert(unpack(raw.data(), raw.size(), back) && back.bytes() == m.bytes() && back.name == "Prueba");
    for (std::size_t i = 0; i < raw.size(); ++i) { Manifest x; assert(!unpack(raw.data(), i, x)); }
    unsigned seed = 7; for (int i = 0; i < 20000; ++i) { auto r = raw; for (int k = 0; k < 3; ++k) { seed = seed * 1103515245 + 12345; r[(seed >> 8) % r.size()] ^= std::uint8_t(seed >> 20); } Manifest x; unpack(r.data(), r.size(), x); }
    { Manifest e = m; e.streams[0].path = "atmosphere/package3"; pack(e, raw); assert(!unpack(raw.data(), raw.size(), e)); }
    puts("manifest ok");
    auto link = [&](Socket& c, std::unique_ptr<Socket>& r) { std::thread t([&] { r = std::make_unique<Socket>(::accept(lst, 0, 0)); }); assert(c.connect(ip, port, 2000)); t.join(); c.secure(K1, K2); r->secure(K2, K1); };
    // cuts: how many times the connection drops; hold: 1 the sender waits, 2 the receiver.
    auto run = [&](const char* what, int cuts, int hold, int cancel, Source& from) {
        for (auto i : {0, 1, 3}) fs::remove(B + names[i]);
        fill(B + names[2], 700'000, 9);
        J j; auto sink = std::make_unique<FileSink>(B, j); Place at; E es, er; Said ss, sr; End hs = End::Lost, hr = End::Lost; Manifest got;
        for (int round = 0; hs == End::Lost || hr == End::Lost; ++round) {
            Socket c; std::unique_ptr<Socket> r; link(c, r);
            std::atomic<bool> over{false};
            std::thread rx([&] {
                if (round == 0) {
                    Msg ty; std::size_t n; assert(r->recvSecure(ty, bb, kMaxBlock, n) && ty == OfferPart && readOffer(*r, bb, n, got));
                    std::uint64_t miss; unsigned rep; sink->look(got, bb, miss, rep); assert(rep == 1 && miss == m.bytes() - 300'000);
                    sendIdle(*r, false); assert(sendAnswer(*r, nullptr));
                }
                hr = receive(*r, er, *sink, got, at, bb, sr);
                if (hr == End::Done) { assert(!sink->finish()); assert(sendFinished(*r)); }
                if (hr == End::Lost) r->close();
            });
            std::thread helper([&] {
                const auto start = es.done.load();
                while (!over && es.done.load() < start + 3'000'000) plat::sleepMs(1);
                if (over) return;
                if (round < cuts) ::shutdown(*reinterpret_cast<int*>(reinterpret_cast<char*>(&c) + sizeof(int)), SHUT_RDWR);
                if (hold) { (hold == 1 ? es : er).hold = true; plat::sleepMs(2500); (hold == 1 ? es : er).hold = false; }
                if (cancel) { if (hold == 0) (cancel == 1 ? es : er).stop = true; }
            });
            if (round == 0) { assert(sendOffer(c, m, ba)); assert(waitAnswer(c, es, ss) == End::Done); }
            hs = serve(c, es, from, m, ba, ss);
            if (hs == End::Lost) c.close();
            rx.join(); over = true; helper.join();
            assert(round <= cuts);
        }
        printf("%s: sender %d %s, receiver %d %s\n", what, int(hs), ss.text, int(hr), sr.text);
        const bool good = hs == End::Done && hr == End::Done;
        sink.reset();
        if (good) for (auto& n : names) assert(slurp(A + n) == slurp(B + n));
        else { assert(!fs::exists(B + names[0])); assert(slurp(B + names[2]) != slurp(A + names[2])); }
        for (auto& e : fs::recursive_directory_iterator(B)) assert(e.path().string().find(".prisma") == std::string::npos);
        if (hold) assert((hold == 1 ? er : es).sawPeer);
        return std::tuple(hs, hr, std::string(ss.text), std::string(sr.text));
    };
    auto ok = [](auto& r) { return std::get<0>(r) == End::Done && std::get<1>(r) == End::Done; };
    auto r = run("whole", 0, 0, 0, src); assert(ok(r));
    r = run("cut 5 times", 5, 0, 0, src); assert(ok(r));
    r = run("sender waits", 0, 1, 0, src); assert(ok(r));
    r = run("receiver waits", 0, 2, 0, src); assert(ok(r));
    r = run("sender cancels", 0, 0, 1, src); assert(std::get<0>(r) == End::Cancelled && std::get<3>(r) == "cancel");
    r = run("receiver cancels", 0, 0, 2, src); assert(std::get<1>(r) == End::Cancelled && std::get<2>(r) == "cancel");
    Bad bad; r = run("read error", 0, 0, 0, bad); assert(std::get<3>(r) == "read");
    // The menu's pictures: only those of its card, never over the owner's, and
    // one that changed on the way is left out without stopping the rest.
    {
        constexpr std::uint64_t T = 0xFD0000000000ABCDull; const std::string C = "config/OmniLaunch/", H = "FD0000000000ABCD";
        const std::string cover = C + "covers/" + H + ".jpg", dir = C + "steamgriddb/" + H + "/";
        assert(artPath(cover, T) && artPath(dir + "hero.img", T) && !artPath(cover, T + 1) && !artPath(C + "config.json", T) && !artPath(dir + "../x", T) && !artPath(cover, 0));
        fill(A + "roms/arcade/mslug.zip", 500'000, 11); fill(A + "otro/portada.png", 300'000, 12); fill(A + dir + "hero.img", 900'000, 13); fill(A + dir + "logo.img", 40'000, 14); fill(A + dir + "metadata.json", 90, 15);
        auto send = [&](bool game, bool changed) {
            FileSource from(A); Manifest m; m.title = T; plat::random(m.job, 16);
            struct G : Source { Reason read(std::uint32_t, std::uint64_t, std::uint8_t* b, std::size_t n) override { std::memset(b, 7, n); return nullptr; } } g;
            struct GS : Sink { std::uint64_t n = 0; Reason open(std::uint32_t, bool&) override { return nullptr; } Reason write(std::uint32_t, std::uint64_t, const std::uint8_t* b, std::size_t k) override { assert(b[0] == 7); n += k; return nullptr; } Reason close(std::uint32_t) override { return nullptr; } } gs;
            if (game) { m.type = JobType::Game; Stream s; s.size = 3'000'000; m.streams.push_back(s); MetaItem i; i.blob = {1}; i.streams = {0}; m.metas.push_back(i); }
            else assert(!from.build({"roms/arcade/mslug.zip"}, ba, m));
            m.page = 7; m.named = true;
            from.addPictures({{cover, "otro/portada.png"}, {dir + "hero.img", dir + "hero.img"}, {dir + "logo.img", dir + "logo.img"}, {dir + "metadata.json", dir + "metadata.json"}, {C + "config.json", "otro/portada.png"}, {dir + "icon.img", "no/esta"}}, ba, m);
            assert(m.pictures == 4 && m.firstPicture() == 1);
            { std::vector<std::uint8_t> r; Manifest e = m; pack(e, r); assert(unpack(r.data(), r.size(), e) && e.pictures == 4 && e.page == 7 && e.named); e.title++; pack(e, r); assert(!unpack(r.data(), r.size(), e)); e = m; e.pictures = 5; pack(e, r); assert(!unpack(r.data(), r.size(), e)); }
            if (changed) fill(A + dir + "logo.img", 100, 99);
            Socket c; std::unique_ptr<Socket> r; link(c, r); J j; FileSink sink(B, j); Place at; E es, er; Said ss, sr; Manifest got; unsigned rep = 9;
            std::thread rx([&] {
                Msg ty; std::size_t n; assert(r->recvSecure(ty, bb, kMaxBlock, n) && readOffer(*r, bb, n, got)); std::uint64_t miss; sink.look(got, bb, miss, rep); assert(sendAnswer(*r, nullptr));
                struct Two : Sink { Sink &a, &b; std::uint32_t f; Two(Sink& x, Sink& y, std::uint32_t k) : a(x), b(y), f(k) {} Sink& at(std::uint32_t s) { return s < f ? a : b; } Reason open(std::uint32_t s, bool& k) override { return at(s).open(s, k); } Reason write(std::uint32_t s, std::uint64_t o, const std::uint8_t* p, std::size_t k) override { return at(s).write(s, o, p, k); } Reason close(std::uint32_t s) override { return at(s).close(s); } } two(gs, sink, game ? 1 : 0);
                assert(receive(*r, er, two, got, at, bb, sr) == End::Done); assert(!sink.finish()); sendFinished(*r); });
            struct TwoS : Source { Source &a, &b; std::uint32_t f; TwoS(Source& x, Source& y, std::uint32_t k) : a(x), b(y), f(k) {} Reason read(std::uint32_t s, std::uint64_t o, std::uint8_t* p, std::size_t k) override { return (s < f ? a : b).read(s, o, p, k); } } two(g, from, game ? 1 : 0);
            assert(sendOffer(c, m, ba) && waitAnswer(c, es, ss) == End::Done && serve(c, es, two, m, ba, ss) == End::Done); rx.join();
            assert(rep == 0 && (!game || gs.n == 3'000'000));
        };
        send(false, false); assert(slurp(B + "roms/arcade/mslug.zip") == slurp(A + "roms/arcade/mslug.zip")); assert(slurp(B + cover) == slurp(A + "otro/portada.png")); for (auto n : {"hero.img", "logo.img", "metadata.json"}) assert(slurp(B + dir + n) == slurp(A + dir + n));
        fill(B + cover, 10, 1); fs::remove_all(B + dir); const auto mine = slurp(B + cover);
        send(true, true); assert(slurp(B + cover) == mine && slurp(B + dir + "hero.img") == slurp(A + dir + "hero.img") && !fs::exists(B + dir + "logo.img"));
        for (auto& e : fs::recursive_directory_iterator(B)) assert(e.path().string().find(".prisma") == std::string::npos);
        puts("pictures ok");
    }
    fs::remove_all(base); puts("TRANSFER OK");
}
