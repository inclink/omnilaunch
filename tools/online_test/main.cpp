// The real core/OnlineRooms.cpp on the PC. "check": the list, names and what
// goes to RetroArch. "host" / "join": writes the settings and prints the
// options, for the two real RetroArch of test.sh.
#include "core/FileNames.hpp"
#include "core/Friends.hpp"
#include "core/OnlineRooms.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>

static int g_bad = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); ++g_bad; } } while (0)

static std::string file(const char* p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static void put(const char* p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }

// The start of a homebrew file, 0x80 bytes: its header at 0x40, with or
// without the mark of libnx 4.10.
static std::string nro(int revision) {
    std::string s(0x80, '\0');
    s[4] = 0x40;
    s.replace(0x40, 4, "MOD0");
    if (revision) { s.replace(0x74, 4, "LNY2"); s[0x78] = static_cast<char>(revision); }
    return s;
}

// Rooms on this Wi-Fi and friends (2.5).
static void checkFriends() {
    using namespace online;
    std::string p(688, '\0');
    const auto text = [&p](std::size_t at, const std::string& s) { p.replace(at, s.size(), s); };
    text(0, "RANS"); text(8, std::string("\0\0\xD8\x8B", 4)); text(12, std::string("\0\0\0\2", 4));
    text(16, "Sala #K7Q2"); text(80, "Snes9x"); text(176, "Super Mario Kart (USA)");
    Room r;
    CHECK(parseNearby(p.data(), p.size(), "192.168.1.7", r) && r.nearby && !r.password && r.port == 55435 && r.core == "Snes9x");
    CHECK(join("x", "Yo", r).args == "--connect 192.168.1.7 --port 55435 --sram-mode noload-nosave");
    CHECK(roomsFor({r}, "sdmc:/roms/snes/Super Mario Kart (Europe).sfc", {"snes9x"}).size() == 1);
    p[15] = 3;
    CHECK(parseNearby(p.data(), p.size(), "192.168.1.7", r) && r.password);
    CHECK(!parseNearby(p.data(), p.size() - 1, "192.168.1.7", r) && !parseNearby(p.data(), p.size(), "a b", r) && !parseNearby(nullptr, 0, "1.1.1.1", r));
    p[3] = 'Q';
    CHECK(!parseNearby(p.data(), p.size(), "192.168.1.7", r));
    p = std::string(688, 'x'); // texts with no end
    text(0, "RANS"); text(8, std::string("\0\0\xD8\x8B", 4));
    CHECK(parseNearby(p.data(), p.size(), "192.168.1.7", r) && r.game.size() == 256 && r.host.size() == 32);
    const auto h = host("x", "Yo", "", true);
    CHECK(h.args == "--host" && h.settings.find("mitm_server = \"false\"") != std::string::npos && h.settings.find("announce = \"false\"") != std::string::npos);

    CHECK(readCode("k7q2-m8xd") == "K7Q2M8XD" && readCode(" K7Q2 M8XD ") == "K7Q2M8XD" && showCode("K7Q2M8XD") == "K7Q2-M8XD");
    CHECK(readCode("K7Q2-M8X").empty() && readCode("K7Q2-M8X0").empty() && readCode("K7Q2-M8XDA").empty() && readCode("").empty() && readCode("ñ7Q2-M8XD").empty());
    CHECK(readCode(makeCode(0)) == makeCode(0) && readCode(makeCode(~0ull)) == makeCode(~0ull) && makeCode(1) != makeCode(1ull << 39));
    CHECK(roomCode("K7Q2M8XD").size() == 4 && roomCode("K7Q2M8XD") != roomCode("K7Q2M8XE"));
    std::set<std::string> numbers;
    for (std::uint64_t i = 0; i < 2000; ++i) numbers.insert(roomCode(makeCode(i * 0x9E3779B97F4Aull)));
    CHECK(numbers.size() > 1700);
    std::string tag;
    CHECK(roomName("Martín", "K7Q2M8XD") == "Martín #K7Q2" && plainName("Martín #K7Q2", &tag) == "Martín" && tag == "K7Q2");
    CHECK(plainName("Martín", &tag) == "Martín" && tag.empty() && plainName("#K7Q2") == "#K7Q2" && plainName("Bob #k7q2") == "Bob #k7q2");
    const std::string longest = roomName("áááááááááááááááááááá", "K7Q2M8XD");
    CHECK(longest.size() <= 31 && plainName(longest, &tag) == "áááááááááááá" && tag == "K7Q2");
    CHECK(host("x", longest, "").settings.find(longest) != std::string::npos);
    const std::vector<Friend> all{{"ABCDEFGH", "Ana"}, {"K7Q2M8XD", "Luis"}};
    r = {}; r.host = "Otro nombre #K7Q2";
    CHECK(friendOf(all, r) == &all[1]);
    r.host = "Luis"; CHECK(!friendOf(all, r));
    Friend f;
    CHECK(unpack(pack(all[1]), f) && f == all[1] && !unpack("", f) && !unpack("K7Q2M8XD", f) && !unpack("K7Q2M8X! Luis", f));
}

// Names that lost a letter (2.5).
static void checkNames() {
    const std::set<std::string> card{"/r/Super Mario World (Español).smc", "/r/Pokémon_Edición.gba", "/r/Dr_Mario.sfc", "/r/a_b_ñ.sfc",
                                     "/r/n\xCC\x83u.sfc"};
    int asked = 0;
    const auto there = [&](const std::string& p) { ++asked; return card.count(p) != 0; };
    CHECK(names::recover("/r/Super Mario World (Espa_ol).smc", there) == "/r/Super Mario World (Español).smc");
    CHECK(names::recover("/r/Pok_mon_Edici_n.gba", there) == "/r/Pokémon_Edición.gba");
    CHECK(names::recover("/r/a_b__.sfc", there) == "/r/a_b_ñ.sfc" && names::recover("/r/a_b_.sfc", there).empty());
    CHECK(names::recover("/r/a_b__", there).empty());
    CHECK(names::recover("/_r_/none.sfc", there).empty() && names::recover("/r/______.sfc", there).empty());
    CHECK(names::recover("/r/n_u.sfc", there) == "/r/n\xCC\x83u.sfc");
    asked = 0;
    CHECK(names::recover("/r/____.sfc", there).empty() && asked < 2000);
    { // 3.4: by the short name. A card that lists "ñ" as "_" and opens neither.
        struct F { std::string real, brief; std::int64_t size; };
        std::vector<F> card = {{"Donkey Kong Country 3 Español.sfc", "DONKEY~1.SFC", 4}, {"Donkey Kong Country (USA).sfc", "DONKEY~2.SFC", 4},
                               {"Donkey Kong Country 2 Español.sfc", "DONKEY~3.SFC", 4}, {"Super Metroid [SNES] Español.smc", "SUPERM~1.SMC", 3},
                               {"a_b.smc", "A_B.SMC", 3}, {"Zelda Español.smc", "", 1}};
        const auto shown = [](std::string s) { for (std::size_t at; (at = s.find("ñ")) != std::string::npos;) s.replace(at, 2, "_"); return s; };
        const auto find = [&](const std::string& n) { return std::find_if(card.begin(), card.end(), [&](const F& f) { return (f.real == n && f.real.find("ñ") == std::string::npos) || (!f.brief.empty() && f.brief == n); }); };
        const auto list = [&] { std::vector<names::Listed> l; for (const auto& f : card) l.push_back({shown(f.real), f.size}); return l; };
        const auto size = [&](const std::string& n) { const auto it = find(n); return it == card.end() ? std::int64_t(-1) : it->size; };
        const auto rename = [&](const std::string& a, const std::string& b) { const auto it = find(a); if (it == card.end() || find(b) != card.end()) return false; it->real = b; it->brief = "NEW~1"; return true; };
        CHECK(names::shortName("Super Metroid [SNES] Espa_ol.smc", 1) == "SUPERM~1.SMC" && names::shortName("Mario vs. Donkey Kong.nds", 2) == "MARIOV~2.NDS");
        CHECK(names::mend(list, size, rename) == 3);
        CHECK(card[0].real == "Donkey Kong Country 3 Espa_ol.sfc" && card[1].real == "Donkey Kong Country (USA).sfc" && card[2].real == "Donkey Kong Country 2 Espa_ol.sfc");
        CHECK(card[3].real == "Super Metroid [SNES] Espa_ol.smc" && card[4].real == "a_b.smc" && card[5].real == "Zelda Español.smc");
        CHECK(names::mend(list, size, rename) == 0);
    }
}

static int check() {
    using namespace online;
    CHECK(coreOf("sdmc:/retroarch/cores/snes9x_libretro_libnx.nro") && !coreOf("sdmc:/retroarch/cores/mupen64plus_next_libretro_libnx.nro"));
    CHECK(std::string(coreOf("sdmc:/retroarch/cores/snes9x2010_libretro_libnx.nro")->file) == "snes9x2010");
    CHECK(!coreOf("") && !coreNamed("") && !coreNamed("MAME 2003-Plus"));
    CHECK(std::string(coreNamed("FinalBurn Neo")->file) == "fbneo" && std::string(coreNamed("PCSX-ReARMed")->file) == "pcsx_rearmed");
    CHECK(sameGame("sdmc:/roms/snes/Super Mario Kart (USA).sfc", "Super Mario Kart (Europe) [!]"));
    CHECK(sameGame("sdmc:/roms/arcade/kof98.zip", "kof98") && !sameGame("sdmc:/roms/arcade/kof98.zip", "kof97"));
    CHECK(!sameGame("sdmc:/roms/snes/Contra III.sfc", "Contra") && !sameGame("sdmc:/roms/snes/a.sfc", ""));
    CHECK(sameGame("sdmc:/roms/snes/(1).sfc", "(1)") && !sameGame("sdmc:/roms/snes/(1).sfc", "(2)"));

    bool ok = true;
    for (const char* t : {"", "<html>", "{}", "[1,null,{\"fields\":3},{\"fields\":{}}]", "[{\"fields\":{\"ip\":7,\"port\":\"x\"}}]"}) {
        CHECK(parse(t, ok).empty());
    }
    CHECK(ok);
    CHECK(parse("[]", ok).empty() && ok);
    CHECK(parse("nope", ok).empty() && !ok);
    const auto room = [](const std::string& more) {
        return "[{\"id\":1,\"fields\":{\"username\":\"Sala\",\"game_name\":\"kof98\",\"core_name\":\"FinalBurn Neo\",\"ip\":\"1.2.3.4\",\"port\":55435,"
               "\"has_password\":true,\"player_count\":1," + more + "}}]";
    };
    const std::string relay = "\"host_method\":3,\"mitm_ip\":\"relay.example\",\"mitm_port\":55436,\"mitm_session\":\"AbC+/12345678901\"";
    auto r = parse(room(relay), ok);
    CHECK(r.size() == 1 && r[0].address == "relay.example" && r[0].port == 55436 && r[0].password && r[0].host == "Sala");
    CHECK(join("x", "Yo", r[0]).args == "--connect relay.example --port 55436 --mitm-session AbC+/12345678901 --sram-mode noload-nosave");
    r = parse(room("\"host_method\":1,\"connectable\":true"), ok);
    CHECK(r.size() == 1 && r[0].session.empty() && r[0].address == "1.2.3.4");
    CHECK(join("x", "Yo", r[0]).args == "--connect 1.2.3.4 --port 55435 --sram-mode noload-nosave");
    CHECK(parse(room("\"host_method\":1,\"connectable\":false"), ok).empty());
    // Nothing from the list gets into the command line as an option.
    for (const char* bad : {"a --config x", "-x", "a\\\"b", "", "a\\nb"}) {
        CHECK(parse(room("\"host_method\":3,\"mitm_port\":1,\"mitm_session\":\"abc\",\"mitm_ip\":\"" + std::string(bad) + "\""), ok).empty());
        CHECK(parse(room("\"host_method\":3,\"mitm_port\":1,\"mitm_ip\":\"abc\",\"mitm_session\":\"" + std::string(bad) + "\""), ok).empty());
    }
    CHECK(parse(room("\"host_method\":3,\"mitm_port\":70000,\"mitm_ip\":\"abc\",\"mitm_session\":\"abc\""), ok).empty());
    const auto all = parse(room(relay), ok);
    CHECK(roomsFor(all, "sdmc:/roms/arcade/kof98.zip", {"fbneo"}).size() == 1);
    CHECK(roomsFor(all, "sdmc:/roms/snes/kof98.zip", {"snes9x"}).empty());
    // The name and the code stay inside their quotes.
    const auto h = host("x", "Ma\"r\\t\n\xC3\xAD" "n", "0042");
    CHECK(h.settings.find("netplay_nickname = \"Mart\xC3\xADn\"\n") != std::string::npos);
    CHECK(h.settings.find("netplay_password = \"0042\"\n") != std::string::npos && h.args == "--host");
    CHECK(h.settings.find("savestate_auto_save = \"false\"") != std::string::npos);
    // The option, cut by the edge of a piece read.
    for (int at : {0, 262144 - 128 - 5, 262144 - 128, 524288 - 128 - 11}) {
        const std::string rest = std::string(static_cast<std::size_t>(at), 'x') + "mitm-session" + std::string(100, 'y');
        put("/tmp/online_core", nro(1) + rest);
        CHECK(coreIsNew("/tmp/online_core"));
        put("/tmp/online_core", nro(0) + rest); // the stable 1.22.2: it has the option, and closes
        CHECK(!coreIsNew("/tmp/online_core"));
    }
    put("/tmp/online_core", "abc");
    CHECK(!coreIsNew("/tmp/online_core"));
    put("/tmp/online_core", nro(1) + std::string(600000, 'm') + "mitm-sessio");
    CHECK(!coreIsNew("/tmp/online_core") && !coreIsNew("/tmp/no_such_file"));
    checkFriends();
    checkNames();
    std::printf(g_bad ? "%d failed\n" : "rooms: all good\n", g_bad);
    return g_bad ? 1 : 0;
}

int main(int argc, char** argv) {
    const std::string what = argc > 1 ? argv[1] : "check";
    if (what == "check") return check();
    online::Start s;
    if (what == "host" && argc == 5) {
        s = online::host("", argv[3], argv[4]);
    } else if (what == "join" && argc == 6) { // settings, name, list, rom
        bool ok = false;
        const auto rooms = online::roomsFor(online::parse(file(argv[4]), ok), argv[5], {"genesis_plus_gx", "picodrive"});
        if (!ok || rooms.empty()) { std::fprintf(stderr, "no room in the list\n"); return 1; }
        s = online::join("", argv[3], rooms[0]);
    } else if (what == "hostnear" && argc == 4) {
        s = online::host("", argv[3], "", true);
    } else if (what == "joinnear" && argc == 6) { // settings, name, the answer, its address
        const std::string answer = file(argv[4]);
        online::Room r;
        if (!online::parseNearby(answer.data(), answer.size(), argv[5], r)) { std::fprintf(stderr, "not an answer\n"); return 1; }
        std::fprintf(stderr, "[%s] [%s] [%s] code %d\n", online::plainName(r.host).c_str(), r.core.c_str(), r.game.c_str(), r.password);
        s = online::join("", argv[3], r);
    } else {
        return 2;
    }
    put(argv[2], s.settings);
    std::printf("%s\n", s.args.c_str());
    return 0;
}
