#include "cards/RomPlace.hpp"
#include "cards/RetroSystems.hpp"
#include "core/DebugLog.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>

namespace romplace {

namespace fs = std::filesystem;

namespace {
enum { Arcade = 10, Snes = 11, Gba = 12, N64 = 13, Ps1 = 14, Psp = 15, GameCube = 17, Sega = 18, Nds = 19, Ctr = 21, Nes = 22, Gb = 23, Wii = 24, WiiU = 25 };

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string endingOf(const std::string& path) { return lower(fs::path(path).extension().string()); }

struct File {
    std::FILE* f;
    long long size = 0;
    explicit File(const std::string& p) : f(std::fopen(p.c_str(), "rb")) {
        if (f && std::fseek(f, 0, SEEK_END) == 0) size = std::ftell(f);
    }
    ~File() { if (f) std::fclose(f); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    std::string at(long long from, std::size_t n) {
        std::string out(n, '\0');
        if (!f || from < 0 || from >= size || std::fseek(f, static_cast<long>(from), SEEK_SET) != 0) return {};
        out.resize(std::fread(out.data(), 1, n, f));
        return out;
    }
};

bool has(const std::string& text, const char* what) { return text.find(what) != std::string::npos; }
std::uint32_t le32(const std::string& s, std::size_t at) {
    std::uint32_t v = 0;
    for (int i = 3; i >= 0; --i) v = v << 8 | static_cast<unsigned char>(s[at + static_cast<std::size_t>(i)]);
    return v;
}
unsigned le16(const std::string& s, std::size_t at) {
    return static_cast<unsigned char>(s[at]) | static_cast<unsigned>(static_cast<unsigned char>(s[at + 1])) << 8;
}

bool sega(File& f) { // the header of a Genesis cartridge, also interleaved (.smd: 512 more)
    return f.at(0x100, 4) == "SEGA" || f.at(0x101, 4) == "SEGA";
}

// A disc image: 2048 or 2352 bytes a sector; the 16th says of which console.
int disc(File& f) {
    for (const long long at : {0x8000LL, 0x9318LL, 0x9310LL}) {
        const std::string head = f.at(at, 0x40);
        if (head.size() < 0x28 || head.compare(1, 5, "CD001") != 0) continue;
        const std::string system = head.substr(8, 32);
        if (has(system, "PSP GAME")) return Psp;
        // PlayStation 1 and 2 say the same: a DVD, or a CD of the second with
        // its own start file. Only what is surely the first one.
        if (has(system, "PLAYSTATION")) return at != 0x8000LL && !has(f.at(0x9318LL, 60000), "BOOT2") ? Ps1 : -1;
        return -1;
    }
    return -1;
}

const std::map<std::string, int>& cartridges() { // endings of one system only
    static const std::map<std::string, int> m = {{".nds", Nds}, {".sfc", Snes}, {".smc", Snes}, {".gba", Gba}, {".z64", N64},
                                                 {".nes", Nes}, {".fds", Nes}, {".unf", Nes}, {".unif", Nes}, {".gb", Gb}, {".gbc", Gb},
                                                 {".n64", N64}, {".v64", N64}, {".gen", Sega}, {".smd", Sega}, {".sms", Sega}, {".gg", Sega}};
    return m;
}

bool arcadeSet(const std::string& path) {
    static const auto titles = retro::arcadeTitles();
    return titles.count(lower(fs::path(path).stem().string())) > 0;
}

// The names inside a .zip, from its end, without opening any.
int zip(const std::string& path) {
    File f(path);
    const long long tail = std::min<long long>(f.size, 66000);
    const std::string end = f.at(f.size - tail, static_cast<std::size_t>(tail));
    const std::size_t e = end.rfind("PK\x05\x06");
    if (e == std::string::npos || e + 22 > end.size()) return -1;
    const std::uint32_t size = le32(end, e + 12), from = le32(end, e + 16);
    if (size > 8 * 1024 * 1024) return -1;
    const std::string list = f.at(from, size);
    std::set<int> found;
    for (std::size_t at = 0; at + 46 <= list.size() && list.compare(at, 4, "PK\x01\x02") == 0;) {
        const unsigned name = le16(list, at + 28);
        if (at + 46 + name > list.size()) break;
        const std::string ext = endingOf(list.substr(at + 46, name));
        if (const auto it = cartridges().find(ext); it != cartridges().end()) found.insert(it->second);
        at += 46 + name + le16(list, at + 30) + le16(list, at + 32);
    }
    if (found.size() == 1) return *found.begin();
    return found.empty() && arcadeSet(path) ? Arcade : -1;
}

// The files a .cue or .m3u names.
std::vector<std::string> named(const std::string& path) {
    File f(path);
    if (f.size > 256 * 1024) return {};
    const std::string text = f.at(0, static_cast<std::size_t>(f.size));
    const bool cue = endingOf(path) == ".cue";
    std::vector<std::string> out;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front()))) line.erase(line.begin());
        if (cue) {
            if (lower(line.substr(0, 5)) != "file ") continue;
            const std::size_t a = line.find('"'), b = line.rfind('"');
            line = a != std::string::npos && b > a ? line.substr(a + 1, b - a - 1) : line.substr(5, line.rfind(' ') - 5);
        } else if (line.empty() || line[0] == '#') {
            continue;
        }
        const std::size_t slash = line.find_last_of("/\\");
        out.push_back(slash == std::string::npos ? line : line.substr(slash + 1));
    }
    return out;
}

bool isFile(const std::string& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}
} // namespace

int discOf(const std::string& path) {
    std::string name = lower(fs::path(path).filename().string());
    if (name.size() > 6 && name.compare(name.size() - 6, 6, ".part0") == 0) name.resize(name.size() - 6);
    const std::string ext = endingOf(name);
    if (ext == ".wua" || ext == ".wux" || ext == ".wud") return WiiU;
    static const std::set<std::string> kOne = {".iso", ".gcm", ".ciso", ".wbfs", ".rvz", ".wia", ".wad"};
    if (!kOne.count(ext)) return -1;
    File f(path);
    const std::string head = f.at(0, 0x4C);
    if (head.size() < 0x4C) return -1;
    if (ext == ".wad") return head.compare(0, 4, std::string("\0\0\0\x20", 4)) == 0 && (head.compare(4, 2, "Is") == 0 || head.compare(4, 2, "ib") == 0) ? Wii : -1; // Doom's begin another way
    if (head.compare(0, 4, "WBFS") == 0) return Wii;
    if (head.compare(0, 4, "RVZ\x01") == 0 || head.compare(0, 4, "WIA\x01") == 0)
        return head.compare(0x48, 3, std::string(3, '\0')) != 0 ? -1 : head[0x4B] == 1 ? GameCube : head[0x4B] == 2 ? Wii : -1;
    const std::string disc = head.compare(0, 4, "CISO") == 0 ? f.at(0x8000, 0x20) : head.substr(0, 0x20);
    if (disc.size() < 0x20) return -1;
    if (disc.compare(0x18, 4, "\x5D\x1C\x9E\xA3") == 0) return Wii;
    return disc.compare(0x1C, 4, "\xC2\x33\x9F\x3D") == 0 ? GameCube : -1;
}

// The layouts are those of 3dbrew. None of this is encrypted, in any dump.
std::uint64_t ctrTitle(const std::string& path) {
    const std::string ext = endingOf(path);
    if (ext != ".3ds" && ext != ".cci" && ext != ".cxi" && ext != ".cia") return 0;
    File f(path);
    const std::string head = f.at(0, 0x200);
    if (head.size() < 0x200) return 0;
    if (ext == ".cia" && le32(head, 0) == 0x2020) { // its certificates, its ticket, and the list that has the id
        const auto up = [](long long v) { return (v + 63) & ~63LL; };
        const long long list = up(0x2020) + up(le32(head, 8)) + up(le32(head, 12));
        const std::string sign = f.at(list, 4);
        static constexpr int kBody[6] = {0x240, 0x140, 0x80, 0x240, 0x140, 0x80};
        if (sign.size() < 4 || sign.compare(0, 3, std::string("\0\1\0", 3)) != 0 || static_cast<unsigned char>(sign[3]) > 5) return 0;
        const std::string id = f.at(list + kBody[static_cast<unsigned char>(sign[3])] + 0x4C, 8);
        std::uint64_t v = 0;
        for (const char c : id) v = v << 8 | static_cast<unsigned char>(c);
        return id.size() == 8 ? v : 0;
    }
    std::string program = head;
    if (head.compare(0x100, 4, "NCSD") == 0) program = f.at(static_cast<long long>(le32(head, 0x120)) * 0x200, 0x200);
    if (program.size() < 0x200 || program.compare(0x100, 4, "NCCH") != 0) return 0;
    return static_cast<std::uint64_t>(le32(program, 0x11C)) << 32 | le32(program, 0x118);
}

bool isWiiUFolder(const std::string& path) {
    std::error_code ec;
    return fs::is_regular_file(path + "/code/cos.xml", ec) && fs::is_directory(path + "/content", ec);
}

std::vector<std::string> piecesOf(const std::string& path) {
    std::vector<std::string> out{path};
    const std::string low = lower(path);
    const auto ends = [&](const char* e) { const std::size_t n = std::strlen(e); return low.size() > n && low.compare(low.size() - n, n, e) == 0; };
    const bool wbfs = ends(".wbfs");
    if (!wbfs && !ends(".part0")) return out;
    const std::string stem = path.substr(0, path.size() - 1);
    for (int n = 1; n < (wbfs ? 10 : 200) && isFile(stem + std::to_string(n)); ++n) out.push_back(stem + std::to_string(n));
    return out;
}

bool forVista(const std::string& path) {
    const std::string ext = endingOf(path);
    if (ext == ".vpk") { File f(path); return f.at(0, 4) == "PK\x03\x04"; }
    if (ext == ".pkg") { // those of the PlayStation 3 and the PSP begin the same: the id of the game tells
        File f(path);
        return f.at(0, 4) == "\x7FPKG" && f.at(0x37, 3) == "PCS";
    }
    // A licence is always this long. LocalSend may have numbered it.
    if (ext == ".rif" || (ext == ".bin" && lower(fs::path(path).stem().string()).rfind("work", 0) == 0)) { File f(path); return f.size == 512; }
    return false;
}

int pageOf(const std::string& path) {
    const std::string ext = endingOf(path);
    if (const auto it = cartridges().find(ext); it != cartridges().end()) return it->second;
    if (const int d = discOf(path); d >= 0) return d;
    if (const auto kind = ctrTitle(path) >> 32; kind == 0x00040000 || kind == 0x00040002 || kind == 0x0004000E || kind == 0x0004008C) return Ctr;
    if (ext == ".zip") return zip(path);
    if (ext == ".7z") return arcadeSet(path) ? Arcade : -1;
    if (ext == ".md") { // a text, more often than not
        File f(path);
        return sega(f) ? Sega : -1;
    }
    if (ext == ".cso") { File f(path); return f.at(0, 4) == "CISO" ? Psp : -1; }
    if (ext == ".pbp") { // a PSP game, or a PlayStation one made for it
        File f(path);
        const std::string head = f.at(0, 0x28);
        if (head.size() < 0x28 || head.compare(0, 4, std::string("\0PBP", 4)) != 0) return -1;
        const std::string data = f.at(le32(head, 0x24), 16);
        return data.rfind("PSISOIMG", 0) == 0 || data.rfind("PSTITLEIMG", 0) == 0 ? Ps1 : Psp;
    }
    if (ext == ".chd") { // what it was made from, at its beginning and in its notes
        File f(path);
        const std::string head = f.at(0, 124);
        if (head.size() < 124 || head.compare(0, 8, "MComprHD") != 0 || head[15] != 5) return -1;
        std::uint64_t at = 0;
        for (std::size_t i = 48; i < 56; ++i) at = at << 8 | static_cast<unsigned char>(head[i]);
        const std::string note = f.at(static_cast<long long>(at), 4);
        return note == "CHT2" || note == "CHTR" || note == "CHCD" ? Ps1 : note == "DVD " ? Psp : -1;
    }
    if (ext == ".iso" || ext == ".bin" || ext == ".img") {
        File f(path);
        if (const int d = disc(f); d >= 0) return d;
        return ext == ".bin" && sega(f) ? Sega : -1;
    }
    if (ext == ".cue" || ext == ".m3u")
        for (const std::string& n : named(path)) {
            const std::string near = (fs::path(path).parent_path() / n).string();
            if (near != path && isFile(near))
                if (const int p = pageOf(near); p >= 0) return p;
        }
    return -1;
}

std::vector<Moved> place(const std::vector<std::string>& files, const std::string& root, const std::string& vista) {
    // Games of several files first: their parts are not looked at alone.
    std::vector<std::pair<int, std::vector<std::string>>> games;
    std::set<std::string> taken;
    for (const char* list : {".m3u", ".cue"})
        for (const auto& f : files) {
            if (endingOf(f) != list || taken.count(f)) continue;
            const int page = pageOf(f);
            if (page != Ps1) continue; // the only one here with discs in parts
            std::vector<std::string> game{f};
            for (std::size_t i = 0; i < game.size() && game.size() < 200; ++i) { // and those that its .cue name
                const std::string e = endingOf(game[i]);
                if (e != ".cue" && e != ".m3u") continue;
                for (const std::string& n : named(game[i])) {
                    const std::string near = (fs::path(game[i]).parent_path() / n).string();
                    if (isFile(near) && !taken.count(near) && std::find(game.begin(), game.end(), near) == game.end()) game.push_back(near);
                }
            }
            taken.insert(game.begin(), game.end());
            games.emplace_back(page, std::move(game));
        }
    for (const auto& f : files) {
        const std::string e = endingOf(f);
        if (!taken.count(f) && isFile(f) && forVista(f)) {
            taken.insert(f);
            games.push_back({kVitaPage, {f}});
            continue;
        }
        if (taken.count(f) || e == ".cue" || e == ".m3u" || !isFile(f)) continue;
        const int page = pageOf(f);
        // The track of a disc without its .cue: its page would not list it.
        if (page < 0 || (page == Ps1 && (e == ".bin" || e == ".img"))) continue;
        const std::vector<std::string> game = piecesOf(f);
        taken.insert(game.begin(), game.end());
        games.push_back({page, game});
    }

    std::vector<Moved> out;
    for (const auto& [page, game] : games) {
        const retro::System* sys = retro::byPage(page);
        std::error_code ec;
        std::string dir;
        if (page == kVitaPage) {
            dir = vista;
        } else {
            if (!sys || sys->dirs.empty()) continue;
            for (const char* d : sys->dirs) // the one the owner uses already
                if (dir.empty() && fs::is_directory(root + "/" + d, ec)) dir = root + "/" + d;
            if (dir.empty()) dir = root + "/" + sys->dirs.front();
        }
        const auto free = [&](const std::string& in) {
            return std::none_of(game.begin(), game.end(), [&](const std::string& f) {
                std::error_code e2;
                return fs::exists(in + "/" + fs::path(f).filename().string(), e2);
            });
        };
        std::string rename; // of one alone
        if (game.size() > 1) {
            const std::string own = dir + "/" + fs::path(game.front()).stem().string();
            if (game.size() > 2 || !free(dir)) dir = own; // many tracks: in a folder of their own
        }
        if (!free(dir)) {
            // An arcade game goes by its name, and the parts of a disc name each other.
            if (game.size() > 1 || page == Arcade) {
                DebugLog::log("[roms] '%s' is there already: the new one stays", game.front().c_str());
                continue;
            }
            const fs::path p(game.front());
            for (int n = 2; n < 100 && rename.empty(); ++n) {
                const std::string name = p.stem().string() + " (" + std::to_string(n) + ")" + p.extension().string();
                if (!fs::exists(dir + "/" + name, ec)) rename = name;
            }
            if (rename.empty()) continue;
        }
        fs::create_directories(dir, ec);
        std::vector<Moved> now;
        bool ok = true;
        for (const auto& f : game) {
            const std::string to = dir + "/" + (rename.empty() ? fs::path(f).filename().string() : rename);
            ec.clear();
            fs::rename(f, to, ec);
            if (ec) { ok = false; break; }
            now.push_back({f, to, page});
        }
        if (!ok) { // all or none
            for (const auto& m : now) fs::rename(m.to, m.from, ec);
            DebugLog::log("[roms] '%s' could not be moved to %s", game.front().c_str(), dir.c_str());
            continue;
        }
        DebugLog::log("[roms] '%s' to %s (%zu file(s))", game.front().c_str(), dir.c_str(), now.size());
        out.insert(out.end(), now.begin(), now.end());
    }
    return out;
}

int sweepOnce(const std::string& folder, const std::string& mark, const std::string& root) {
    if (isFile(mark)) return 0;
    std::vector<std::string> files;
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end && files.size() < 2000; it.increment(ec))
        if (it->is_regular_file(ec)) files.push_back(it->path().string());
    const int moved = static_cast<int>(place(files, root).size());
    if (std::FILE* f = std::fopen(mark.c_str(), "w")) {
        std::fprintf(f, "%d\n", moved);
        std::fclose(f);
    }
    return moved;
}

} // namespace romplace
