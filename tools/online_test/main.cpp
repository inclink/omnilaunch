// The real core/OnlineRooms.cpp on the PC. "check": the list, names and what
// goes to RetroArch. "host" / "join": writes the settings and prints the
// options, for the two real RetroArch of test.sh.
#include "core/OnlineRooms.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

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
    } else {
        return 2;
    }
    put(argv[2], s.settings);
    std::printf("%s\n", s.args.c_str());
    return 0;
}
