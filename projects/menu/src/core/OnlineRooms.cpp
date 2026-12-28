#include "core/OnlineRooms.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace online {

namespace {

constexpr Core kCores[] = {
    {"fbneo", "FinalBurn Neo"},
    {"snes9x", "Snes9x"},
    {"fceumm", "FCEUmm"},
    {"snes9x2010", "Snes9x 2010"},
    {"pcsx_rearmed", "PCSX-ReARMed"},
    {"genesis_plus_gx", "Genesis Plus GX"},
    {"picodrive", "PicoDrive"},
};

// Lower case, letters and digits only.
std::string plain(const std::string& s) {
    std::string out;
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (u >= 0x80) out += c;
        else if (std::isalnum(u)) out += static_cast<char>(std::tolower(u));
    }
    return out;
}

// "roms/snes/Super Mario Kart (USA).sfc" -> "supermariokart"
std::string gameKey(std::string s, bool path) {
    if (path) {
        if (const auto at = s.find_last_of('/'); at != std::string::npos) s.erase(0, at + 1);
        if (const auto at = s.find_last_of('.'); at != std::string::npos && at > 0) s.erase(at);
    }
    std::string out;
    int depth = 0;
    for (const char c : s) {
        if (c == '(' || c == '[') ++depth;
        else if ((c == ')' || c == ']') && depth > 0) --depth;
        else if (depth == 0) out += c;
    }
    const std::string key = plain(out);
    return key.empty() ? plain(s) : key;
}

// What the list says ends up in RetroArch's command line: only what an
// address, or a session, is made of.
bool only(const std::string& s, const char* extra, std::size_t most) {
    return !s.empty() && s.size() <= most && s.front() != '-' &&
           std::all_of(s.begin(), s.end(), [extra](char c) {
               return (static_cast<unsigned char>(c) < 0x80 && std::isalnum(static_cast<unsigned char>(c))) ||
                      (c != '\0' && std::strchr(extra, c));
           });
}

// One line to show: no control characters, cut between letters.
std::string shown(const std::string& s, std::size_t most) {
    std::string out;
    for (const char c : s)
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) out += c;
    if (out.size() > most) {
        std::size_t n = most;
        while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) --n;
        out.resize(n);
    }
    return out;
}

std::string setting(const char* key, const std::string& value) {
    std::string v;
    for (const char c : value)
        if (c != '"' && c != '\\') v += c;
    return std::string(key) + " = \"" + v + "\"\n";
}

std::string common(const std::string& name) {
    // Nothing of an online game stays: not in the state the ROM opens with
    // the next time, nor in RetroArch's own settings (the code, the name).
    // Rewind and run-ahead cannot be used with someone else. The bypass:
    // without its .info file on the card, RetroArch takes any emulator as not
    // able to play online; the ones that are not were left out in kCores.
    return "savestate_auto_save = \"false\"\nsavestate_auto_load = \"false\"\nconfig_save_on_exit = \"false\"\n"
           "rewind_enable = \"false\"\nrun_ahead_enabled = \"false\"\nnetplay_start_as_spectator = \"false\"\n"
           "core_info_savestate_bypass = \"true\"\n" +
           setting("netplay_nickname", shown(name, 31));
}

} // namespace

const Core* coreOf(const std::string& corePath) {
    std::string file = corePath.substr(corePath.find_last_of('/') + 1);
    if (const auto at = file.find("_libretro"); at != std::string::npos) file.erase(at);
    for (const auto& c : kCores)
        if (file == c.file) return &c;
    return nullptr;
}

const Core* coreNamed(const std::string& roomCore) {
    const std::string name = plain(roomCore);
    for (const auto& c : kCores)
        if (name == plain(c.name)) return &c;
    return nullptr;
}

std::vector<Room> parse(const std::string& text, bool& ok) {
    std::vector<Room> out;
    const auto list = nlohmann::json::parse(text, nullptr, false);
    ok = list.is_array();
    if (!ok) return out;
    for (const auto& item : list) {
        if (!item.is_object()) continue;
        const auto at = item.find("fields");
        if (at == item.end() || !at->is_object()) continue;
        const auto& f = *at;
        const auto str = [&f](const char* k) {
            const auto it = f.find(k);
            return it != f.end() && it->is_string() ? it->template get<std::string>() : std::string();
        };
        const auto num = [&f](const char* k) {
            const auto it = f.find(k);
            return it != f.end() && it->is_number_integer() ? it->template get<long long>() : 0LL;
        };
        const auto yes = [&f](const char* k, bool without) {
            const auto it = f.find(k);
            return it != f.end() && it->is_boolean() ? it->template get<bool>() : without;
        };
        Room r;
        const bool relay = num("host_method") == 3; // NETPLAY_HOST_METHOD_MITM
        if (!yes("is_retroarch", true) || (!relay && !yes("connectable", true))) continue;
        r.address = str(relay ? "mitm_ip" : "ip");
        const long long port = num(relay ? "mitm_port" : "port");
        if (!only(r.address, ".:-", 128) || port < 1 || port > 65535) continue;
        r.port = static_cast<int>(port);
        if (relay) {
            r.session = str("mitm_session");
            if (!only(r.session, "+/=", 64)) continue;
        }
        r.host = shown(str("username"), 32);
        r.game = str("game_name");
        r.core = shown(str("core_name"), 40);
        r.password = yes("has_password", false);
        r.players = static_cast<int>(std::clamp<long long>(num("player_count"), 0, 32));
        out.push_back(std::move(r));
        if (out.size() >= 2000) break;
    }
    return out;
}

// struct ad_packet of RetroArch (netplay_frontend.c, the same in 1.17 to 1.22
// and in the nightlies): four numbers, big end first, and texts of fixed length.
bool parseNearby(const void* data, std::size_t size, const std::string& from, Room& out) {
    constexpr std::size_t kNick = 16, kCore = 80, kContent = 176, kAll = 688;
    const auto* p = static_cast<const unsigned char*>(data);
    if (!p || size != kAll || std::memcmp(p, "RANS", 4) != 0 || !only(from, ".", 15)) return false;
    const auto number = [p](std::size_t at) {
        return static_cast<std::uint32_t>(p[at]) << 24 | static_cast<std::uint32_t>(p[at + 1]) << 16 |
               static_cast<std::uint32_t>(p[at + 2]) << 8 | p[at + 3];
    };
    const auto text = [p](std::size_t at, std::size_t most) {
        std::size_t n = 0;
        while (n < most && p[at + n]) ++n;
        return std::string(reinterpret_cast<const char*>(p + at), n);
    };
    const std::uint32_t port = number(8);
    if (port < 1 || port > 65535) return false;
    out = {};
    out.address = from;
    out.port = static_cast<int>(port);
    out.password = (number(12) & 1u) != 0;
    out.host = shown(text(kNick, 32), 32);
    out.core = shown(text(kCore, 32), 40);
    out.game = text(kContent, 256);
    out.nearby = true;
    return true;
}

bool sameGame(const std::string& romPath, const std::string& roomGame) {
    const std::string mine = gameKey(romPath, true);
    return !mine.empty() && mine == gameKey(roomGame, false);
}

std::vector<Room> roomsFor(const std::vector<Room>& all, const std::string& romPath, const std::vector<const char*>& cores) {
    std::vector<Room> out;
    for (const auto& r : all) {
        const Core* c = coreNamed(r.core);
        if (!c || !sameGame(romPath, r.game)) continue;
        if (std::none_of(cores.begin(), cores.end(), [c](const char* f) { return std::strcmp(f, c->file) == 0; })) continue;
        out.push_back(r);
        if (out.size() >= 20) break;
    }
    return out;
}

Start host(const std::string& core, const std::string& name, const std::string& code, bool nearby) {
    Start s;
    s.core = core;
    s.args = "--host";
    // Through a relay: it works whatever router each one has. New York is the
    // nearest one to Mexico.
    s.settings = common(name) +
                 (nearby ? "netplay_public_announce = \"false\"\nnetplay_use_mitm_server = \"false\"\n"
                           "netplay_nat_traversal = \"false\"\nnetplay_ip_port = \"55435\"\n"
                         : "netplay_public_announce = \"true\"\nnetplay_use_mitm_server = \"true\"\n"
                           "netplay_mitm_server = \"nyc\"\n") +
                 setting("netplay_password", code) + setting("netplay_spectate_password", "");
    return s;
}

Start join(const std::string& core, const std::string& name, const Room& room) {
    Start s;
    s.core = core;
    // The guest plays on the host's saved game, so its own is neither read
    // nor written.
    s.args = "--connect " + room.address + " --port " + std::to_string(room.port) +
             (room.session.empty() ? std::string() : " --mitm-session " + room.session) + " --sram-mode noload-nosave";
    s.settings = common(name);
    return s;
}

bool coreIsNew(const std::string& corePath) {
    std::FILE* f = std::fopen(corePath.c_str(), "rb");
    if (!f) return false;
    // The mark hbmenu looks at for its own warning: "LNY2" and a revision,
    // 0x34 into the module header (libnx, switch_crt0.s).
    std::uint32_t start[2] = {}, mark[2] = {};
    if (std::fread(start, sizeof(start), 1, f) != 1 || start[1] > 0x7fffff00u ||
        std::fseek(f, static_cast<long>(start[1]) + 0x34, SEEK_SET) != 0 || std::fread(mark, sizeof(mark), 1, f) != 1 ||
        mark[0] != 0x32594E4Cu || mark[1] < 1) {
        std::fclose(f);
        return false;
    }
    std::rewind(f);
    static constexpr char kOption[] = "mitm-session"; // the option join() uses
    constexpr std::size_t kKeep = sizeof(kOption) - 2;
    std::string buf;
    std::string piece(256 * 1024, '\0');
    bool found = false;
    while (!found) {
        const std::size_t n = std::fread(piece.data(), 1, piece.size(), f);
        if (n == 0) break;
        buf.append(piece.data(), n);
        found = buf.find(kOption) != std::string::npos;
        if (buf.size() > kKeep) buf.erase(0, buf.size() - kKeep);
    }
    std::fclose(f);
    return found;
}

} // namespace online
