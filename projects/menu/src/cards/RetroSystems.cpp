#include "cards/RetroSystems.hpp"
#include "core/DebugLog.hpp"
#include "core/FileNames.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cstring>
#include <cctype>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <nxui/core/I18n.hpp>
#ifdef __SWITCH__
#include <switch.h>
#endif

namespace retro {

namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool isFile(const std::string& p) {
    std::error_code ec;
    return std::filesystem::is_regular_file(p, ec);
}
std::vector<int> g_available;
std::mutex g_romsMutex;
std::unordered_map<std::uint64_t, std::string> g_roms;
// Files whose name lost a letter: the real path and the one the console lists.
// Their id is still that of the listed one, so what the owner did with the
// game (its pictures, its place) stays.
std::unordered_map<std::string, std::string> g_listed;
} // namespace

const std::vector<System>& systems() {
    static const std::vector<System> s = {
        {10, "cards.sys_arcade", "Arcade", "consoles/arcade.png", {"arcade", "mame", "fbneo"}, {".zip", ".7z"},
         {"fbneo", "mame2003_plus", "mame2003", "fbalpha2012"}, {}},
        {11, "cards.sys_snes", "SNES", "consoles/snes.png", {"snes", "sfc"}, {".sfc", ".smc", ".zip"},
         {"snes9x", "snes9x2010", "bsnes"}, {}},
        {22, "cards.sys_nes", "NES", "consoles/nes.png", {"nes", "famicom", "fc"}, {".nes", ".fds", ".unf", ".unif", ".zip"},
         {"fceumm", "nestopia", "quicknes", "mesen"}, {}},
        // Game Boy and Game Boy Color: one tab, one emulator.
        {23, "cards.sys_gb", "Game Boy", "consoles/game_boy.png", {"gb", "gbc", "gameboy", "game boy", "gameboy color", "game boy color"},
         {".gb", ".gbc", ".zip"}, {"gambatte", "sameboy", "gearboy", "mgba"}, {}},
        {12, "cards.sys_gba", "Game Boy Advance", "consoles/gameboy_advance.png", {"gba"}, {".gba", ".zip"},
         {"mgba", "gpsp", "vba_next"}, {"mgba"}},
        {13, "cards.sys_n64", "Nintendo 64", "consoles/nintendo_64.png", {"n64"}, {".z64", ".n64", ".v64", ".zip"},
         {"mupen64plus_next", "parallel_n64"}, {"soh", "2s2h", "2ship", "starship", "sm64", "spaghetti"}},
        {14, "cards.sys_ps1", "PlayStation", "consoles/psx.png", {"ps1", "psx"}, {".cue", ".chd", ".pbp", ".m3u"},
         {"pcsx_rearmed", "swanstation"}, {}},
        {15, "cards.sys_psp", "PSP", "consoles/psp.png", {"psp"}, {".iso", ".cso", ".pbp", ".chd"},
         {"ppsspp"}, {"ppsspp"}},
        // Emulators and ports only (their own pickers open the games).
        {16, "cards.sys_ps2", "PlayStation 2", "consoles/ps2.png", {}, {}, {}, {"nethersx2", "re3", "revc", "reiii"}},
        {17, "cards.sys_gc", "GameCube", "consoles/gamecube.png", {}, {}, {}, {"dolphiin", "dolphin"}},
        // Sega: Genesis / Mega Drive, plus Master System and Game Gear (same core).
        {18, "cards.sys_sega", "Sega", "consoles/genesis.png",
         {"genesis", "sega genesis", "megadrive", "mega drive", "segagenesis", "md", "mastersystem", "gamegear"},
         {".md", ".gen", ".smd", ".bin", ".sms", ".gg", ".zip", ".7z"}, {"genesis_plus_gx", "picodrive"}, {}},
        {19, "cards.sys_nds", "Nintendo DS", "consoles/nintendo_ds.png", {"nds", "ds"}, {".nds", ".zip", ".7z"},
         {"desmume", "melonds", "desmume2015"}, {}},
    };
    return s;
}

const System* byPage(int page) {
    for (const auto& s : systems())
        if (s.page == page) return &s;
    return nullptr;
}

std::uint64_t romId(const std::string& real) {
    std::string path = real;
    {
        std::lock_guard<std::mutex> lk(g_romsMutex);
        if (const auto it = g_listed.find(real); it != g_listed.end()) path = it->second;
    }
    return 0xFD00000000000000ULL | (std::hash<std::string>{}(path) & 0x00FFFFFFFFFFFFFFULL);
}

namespace {
// "Super Mario World (USA) [!]" -> "Super Mario World"
std::string niceTitle(const std::string& stem) {
    std::string out;
    int depth = 0;
    for (char c : stem) {
        if (c == '(' || c == '[') { ++depth; continue; }
        if ((c == ')' || c == ']') && depth > 0) { --depth; continue; }
        if (depth == 0) out.push_back(c == '_' ? ' ' : c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    return out.empty() ? stem : out;
}

// Once for each folder and start: gives names that open to the files that have none.
void mendFolder(const std::string& dir) {
#ifdef __SWITCH__
    static std::mutex once;
    static std::vector<std::string> seen;
    std::lock_guard<std::mutex> lk(once);
    if (std::find(seen.begin(), seen.end(), dir) != seen.end()) return;
    seen.push_back(dir);
    FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc");
    if (!sd || dir.rfind("sdmc:/", 0) != 0) return;
    const std::string inside = dir.substr(5);
    const auto list = [&] {
        std::vector<names::Listed> out;
        FsDir d;
        if (R_FAILED(fsFsOpenDirectory(sd, inside.c_str(), FsDirOpenMode_ReadFiles, &d))) return out;
        std::vector<FsDirectoryEntry> some(16);
        for (s64 got = 0; R_SUCCEEDED(fsDirRead(&d, &got, some.size(), some.data())) && got > 0;)
            for (s64 i = 0; i < got; ++i) out.push_back({some[static_cast<std::size_t>(i)].name, some[static_cast<std::size_t>(i)].file_size});
        fsDirClose(&d);
        return out;
    };
    Result last = 0;
    const auto size = [&](const std::string& name) -> std::int64_t {
        std::error_code ec;
        const auto n = std::filesystem::file_size(dir + "/" + name, ec);
        if (ec) last = fsdevGetLastResult();
        return ec ? -1 : static_cast<std::int64_t>(n);
    };
    const auto rename = [&](const std::string& from, const std::string& to) {
        const bool ok = std::rename((dir + "/" + from).c_str(), (dir + "/" + to).c_str()) == 0;
        DebugLog::log("[roms] '%s' to '%s': %s 0x%X", from.c_str(), to.c_str(), ok ? "done" : "no", ok ? 0u : fsdevGetLastResult());
        return ok;
    };
    const int done = names::mend(list, size, rename);
    DebugLog::log("[roms] %s: %d file(s) got a name that opens (last answer 0x%X)", dir.c_str(), done, last);
#else
    (void)dir;
#endif
}

void scanDir(const System& sys, const std::filesystem::path& dir, int depth, std::vector<Rom>& out) {
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        const auto& p = it->path();
        if (it->is_directory(ec)) {
            const std::string name = lower(p.filename().string());
            if (depth < 1 && name != "covers" && name != "images" && name.rfind('.', 0) != 0)
                scanDir(sys, p, depth + 1, out);
            continue;
        }
        const std::string ext = lower(p.extension().string());
        if (std::find_if(sys.exts.begin(), sys.exts.end(), [&ext](const char* e) { return ext == e; }) == sys.exts.end())
            continue;
        std::string path = p.string();
        if (p.filename().string().find('_') != std::string::npos && !isFile(path)) {
            std::string real = names::recover(path, isFile);
            if (real.empty()) {
                mendFolder(dir.string());
                if (isFile(path)) real = path; // by its short name (3.4)
            }
            DebugLog::log("[roms] listed as '%s': %s", path.c_str(), real.empty() ? "its real name was not found" : "found with its real name");
            if (!real.empty() && real != path) {
                {
                    std::lock_guard<std::mutex> lk(g_romsMutex);
                    g_listed[real] = path;
                }
                path = real;
            }
        }
        out.push_back({path, niceTitle(std::filesystem::path(path).stem().string())});
        if (out.size() >= 4000) return; // a sane limit for one page
    }
}
} // namespace

std::vector<Rom> scan(const System& sys) {
    std::vector<Rom> out;
    for (const char* d : sys.dirs) {
        const std::string dir = std::string("sdmc:/roms/") + d;
        std::error_code ec;
        if (std::filesystem::is_directory(dir, ec))
            scanDir(sys, dir, 0, out);
    }
    if (sys.page == 10) {
        // Arcade files keep their short name ("mslug4.zip": the emulator needs
        // it); the card shows the game's ("Metal Slug 4").
        const auto titles = arcadeTitles();
        std::unordered_map<std::string, int> seen;
        for (auto& rom : out) {
            const auto it = titles.find(lower(std::filesystem::path(rom.path).stem().string()));
            if (it != titles.end()) rom.title = it->second;
            ++seen[rom.title];
        }
        for (auto& rom : out) // two versions of one game: told apart by the file
            if (seen[rom.title] > 1)
                if (const std::string set = std::filesystem::path(rom.path).stem().string(); set != rom.title)
                    rom.title += " (" + set + ")";
    }
    // PS1: a .bin listed by a .cue is not a game of its own (only .cue/.chd... are listed anyway).
    std::sort(out.begin(), out.end(), [](const Rom& a, const Rom& b) { return lower(a.title) < lower(b.title); });
    return out;
}

std::string coreFor(const System& sys) {
    for (const char* c : sys.cores) {
        const std::string p = std::string("sdmc:/retroarch/cores/") + c + "_libretro_libnx.nro";
        if (isFile(p)) return p;
    }
    return {};
}

std::string coreFor(const System& sys, const std::string& romPath) {
    // Arcade sets only open with the emulator they were made for
    // (OmniLaunch-Mod): a MAME folder gets MAME 2003-Plus, the rest FBNeo.
    const std::string low = lower(romPath);
    if (sys.page == 10 && low.find("/roms/mame/") != std::string::npos) {
        for (const char* c : {"mame2003_plus", "mame2003", "mame2010", "mame2000"}) {
            const std::string p = std::string("sdmc:/retroarch/cores/") + c + "_libretro_libnx.nro";
            if (isFile(p)) return p;
        }
    }
    if (sys.page == 19) { // Nintendo DS
        const auto ends = [&](const char* e) { return low.size() > 4 && low.compare(low.size() - 4, 4, e) == 0; };
        const std::string other = coreFor(sys);
        // It does not open .7z: RetroArch does.
        if ((ends(".nds") || ends(".zip")) && (!g_dsRetroArch || other.empty()) && isFile(kPrismaDs))
            return kPrismaDs;
        return other;
    }
    return coreFor(sys);
}

Wanted wantedCore(const std::string& file) {
    // What each one weighed on 2026-12-27, in MB, to say it before downloading.
    static constexpr struct { const char* file; int mb; } kWeight[] = {
        {"snes9x", 11}, {"mgba", 11}, {"mupen64plus_next", 12}, {"pcsx_rearmed", 11}, {"ppsspp", 17}, {"genesis_plus_gx", 11}, {"fbneo", 26},
        {"fceumm", 11}, {"gambatte", 11}, {"mame2003_plus", 19}, {"desmume", 11}}; // 2026-12-28
    Wanted w;
    w.file = file;
    w.path = "sdmc:/retroarch/cores/" + file + "_libretro_libnx.nro";
    w.url = "https://buildbot.libretro.com/nightly/nintendo/switch/libnx/latest/" + file + "_libretro_libnx.nro.zip";
    for (const auto& k : kWeight)
        if (file == k.file) w.mb = k.mb;
    return w;
}

Wanted wantedCore(const System& sys, const std::string& romPath) {
    if (sys.page == 10 && lower(romPath).find("/roms/mame/") != std::string::npos) return wantedCore("mame2003_plus");
    return sys.cores.empty() ? Wanted{} : wantedCore(sys.cores.front());
}

bool isPrismaDs(const std::string& nroPath) { return lower(nroPath) == lower(kPrismaDs); }

bool isEmulator(const std::string& nroPath) {
    return lower(nroPath).find("/retroarch/cores/") != std::string::npos || isPrismaDs(nroPath);
}

int portPage(const std::string& nroPath) {
    const std::string name = lower(std::filesystem::path(nroPath).stem().string());
    for (const auto& s : systems())
        for (const char* piece : s.ports)
            if (name.find(piece) != std::string::npos)
                return s.page;
    return -1;
}

std::string romCover(const std::string& romPath) {
    const std::filesystem::path p(romPath);
    const std::string stem = p.stem().string();
    const std::filesystem::path dir = p.parent_path();
    for (const char* ext : {".png", ".jpg", ".jpeg"}) {
        const std::string a = (dir / (stem + ext)).string();
        if (isFile(a)) return a;
        const std::string b = (dir / "covers" / (stem + ext)).string();
        if (isFile(b)) return b;
        const std::string c = (dir.parent_path() / "covers" / (stem + ext)).string();
        if (isFile(c)) return c;
    }
    return {};
}

std::string pageName(int page) {
    auto& t = nxui::I18n::instance();
    switch (page) {
    case 0: return t.tr("cards.page_games", "Games");
    case 1: return t.tr("cards.page_homebrew", "Homebrew");
    case 2: return t.tr("cards.page_nintendo", "Nintendo");
    case 3: return t.tr("cards.page_media", "Media");
    case 20: return t.tr("cards.page_ps_vita", "PS Vita");
    case 21: return t.tr("cards.page_3ds", "3DS");
    default: break;
    }
    if (const System* s = byPage(page))
        return t.tr(s->key, s->name);
    return t.tr("cards.page_games", "Games");
}

void setAvailable(const std::vector<int>& pages) { g_available = pages; }
namespace {
std::vector<int> g_moved;
}
void setMovedPages(const std::vector<int>& pages) { g_moved = pages; }

bool available(int page) {
    return std::find(g_available.begin(), g_available.end(), page) != g_available.end() ||
           std::find(g_moved.begin(), g_moved.end(), page) != g_moved.end();
}

void rememberRom(std::uint64_t id, const std::string& path) {
    std::lock_guard<std::mutex> lk(g_romsMutex);
    g_roms[id] = path;
}

std::string romPathOf(std::uint64_t id) {
    std::lock_guard<std::mutex> lk(g_romsMutex);
    const auto it = g_roms.find(id);
    return it == g_roms.end() ? std::string() : it->second;
}

int pageOfRomPath(const std::string& romPath) {
    const std::string low = lower(romPath);
    for (const auto& s : systems())
        for (const char* d : s.dirs)
            if (low.find(std::string("/roms/") + lower(d) + "/") != std::string::npos)
                return s.page;
    return -1;
}

namespace {
std::string pctEncode(const std::string& s) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 15];
        }
    }
    return out;
}
} // namespace

namespace {
// Straight from the library's repositories: its own server
// (thumbnails.libretro.com) was found empty in December 2026.
constexpr const char* kThumbs = "https://raw.githubusercontent.com/libretro-thumbnails/";
constexpr const char* kArcadeTable = "arcade_art.tsv"; // tools/make_rom_art_index.py

// A table of romfs/data. The installed menu has no romfs of its own: its
// files are on the SD card; only the .nro build carries them inside. Read in
// one go (line by line from the card is slow).
std::istringstream dataFile(const std::string& name) {
    for (const char* dir : {"sdmc:/switch/OmniLaunch/data/", "romfs:/data/"}) {
        std::ifstream in(dir + name, std::ios::binary | std::ios::ate);
        const auto size = in ? static_cast<std::streamoff>(in.tellg()) : std::streamoff(0);
        if (size <= 0) continue;
        std::string text(static_cast<std::size_t>(size), '\0');
        in.seekg(0);
        if (in.read(text.data(), size)) return std::istringstream(std::move(text));
    }
    DebugLog::log("[art] table %s not found", name.c_str());
    return {};
}

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    std::size_t at = 0;
    for (;;) {
        const std::size_t end = line.find('\t', at);
        out.push_back(line.substr(at, end == std::string::npos ? std::string::npos : end - at));
        if (end == std::string::npos) return out;
        at = end + 1;
    }
}

// One picture of an arcade row ("M<name>" or "F<name>", "=" as the one before).
std::string arcadeCell(const std::vector<std::string>& cols, int kind) {
    std::string before;
    for (int k = 0; k <= kind && k + 2 < static_cast<int>(cols.size()); ++k)
        if (cols[k + 2] != "=") before = cols[k + 2];
    return before;
}
ThumbName arcadeName(const std::string& cell) {
    if (cell.size() < 2) return {};
    return {cell[0] == 'F' ? "FBNeo_-_Arcade_Games" : "MAME", cell.substr(1)};
}

// A name as words that compare: lower case, no tags, articles or
// punctuation, Roman numerals as digits. `cut` is how many words come before
// its " - " subtitle.
struct Words {
    std::vector<std::string> w;
    std::size_t cut = 0;
};
Words wordsOf(const std::string& name) {
    Words out;
    const std::string base = lower(name.substr(0, std::min(name.find(" ("), name.find(" ["))));
    static const std::unordered_map<std::string, std::string> kRoman = {
        {"ii", "2"}, {"iii", "3"}, {"iv", "4"}, {"v", "5"}, {"vi", "6"}, {"vii", "7"}, {"viii", "8"}, {"ix", "9"}};
    std::string word;
    auto flush = [&]() {
        if (word.empty()) return;
        if (const auto it = kRoman.find(word); it != kRoman.end()) word = it->second;
        if (word != "the" && word != "and" && word != "a" && word != "an" && word != "version") out.w.push_back(word);
        word.clear();
    };
    for (std::size_t i = 0; i < base.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(base[i]);
        if (c == '\'' || c == '.' ) continue; // "Bros." "Yoshi's"
        if (std::isalnum(c) || c >= 128) { word += static_cast<char>(c); continue; }
        flush();
        if (out.cut == 0 && (base.compare(i, 3, " - ") == 0 || c == ':' || base.compare(i, 2, "_ ") == 0))
            out.cut = out.w.size();
    }
    flush();
    return out;
}
std::string joined(const std::vector<std::string>& w, std::size_t n) {
    std::string out;
    for (std::size_t i = 0; i < n && i < w.size(); ++i) out += w[i];
    return out;
}
bool startsWithNumber(const std::string& w) { return !w.empty() && std::isdigit(static_cast<unsigned char>(w[0])); }

constexpr int kSure = 70; // the same game, good enough to pick without asking

// How well a library name fits the wanted one, 0-100.
int likeness(const Words& want, const Words& have) {
    if (want.w.empty() || have.w.empty()) return 0;
    const std::string a = joined(want.w, want.w.size()), b = joined(have.w, have.w.size());
    if (a == b) return 100;
    // One is the other plus a subtitle ("Donkey Kong Country 2" and
    // "Donkey Kong Country 2 - Diddy's Kong Quest").
    if (have.cut > 0 && joined(have.w, have.cut) == a) return 78;
    if (want.cut > 0 && joined(want.w, want.cut) == b) return 72;
    std::size_t same = 0;
    while (same < want.w.size() && same < have.w.size() && want.w[same] == have.w[same]) ++same;
    const bool prefix = same == std::min(want.w.size(), have.w.size());
    const auto& longer = want.w.size() > have.w.size() ? want.w : have.w;
    if (prefix && !startsWithNumber(longer[same])) return 55;
    if (a.size() >= 5 && b.compare(0, a.size(), a) == 0) return 50; // "megaman"
    std::size_t common = 0;
    for (const auto& w : want.w)
        if (std::find(have.w.begin(), have.w.end(), w) != have.w.end()) ++common;
    return static_cast<int>(60 * common / (want.w.size() + have.w.size() - common));
}

// Regions of the tags: No-Intro "(USA, Europe)" and GoodTools "(U)".
int regionsOf(const std::string& name) {
    int out = 0;
    for (std::size_t at = name.find('('); at != std::string::npos; at = name.find('(', at + 1)) {
        const std::string tag = lower(name.substr(at + 1, name.find(')', at) - at - 1));
        if (tag.find("usa") != std::string::npos || tag == "u" || tag == "ue" || tag == "ju" || tag == "jue") out |= 1;
        if (tag.find("world") != std::string::npos || tag == "w" || tag == "jue") out |= 2;
        if (tag.find("europe") != std::string::npos || tag == "e" || tag == "ue" || tag == "jue") out |= 4;
        if (tag.find("japan") != std::string::npos || tag == "j" || tag == "ju" || tag == "jue") out |= 8;
        if (tag.find("spain") != std::string::npos || tag == "s") out |= 16;
    }
    return out;
}
int regionScore(int want, const std::string& name) {
    const int has = regionsOf(name);
    int score = (want & has) ? 10 : 0;
    score += (has & 1) ? 5 : (has & 2) ? 4 : (has & 4) ? 3 : (has & 8) ? 1 : 0;
    const std::string low = lower(name);
    for (const char* odd : {"(beta", "(proto", "(demo", "(sample", "(kiosk", "(hack", "(pirate", "[b]", "(unl"})
        if (low.find(odd) != std::string::npos) score -= 12;
    return score;
}
} // namespace

std::unordered_map<std::string, std::string> arcadeTitles() {
    std::unordered_map<std::string, std::string> out;
    auto in = dataFile(kArcadeTable);
    std::string line;
    while (std::getline(in, line)) {
        const std::size_t a = line.find('\t');
        const std::size_t b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b != std::string::npos && b > a + 1) out.emplace(line.substr(0, a), line.substr(a + 1, b - a - 1));
    }
    return out;
}

std::vector<ThumbName> thumbnailMatches(const std::string& romPath, const std::string& query, ThumbKind kind,
                                        std::size_t max, bool sure) {
    const std::filesystem::path path(romPath);
    const std::string ext = lower(path.extension().string());
    const std::string stem = path.stem().string();
    const int page = pageOfRomPath(romPath);
    struct Hit { ThumbName name; int like; int region; };
    std::vector<Hit> hits;
    std::string wanted = query.empty() ? stem : query;
    const int regions = regionsOf(stem);

    if (page == 10) {
        auto in = dataFile(kArcadeTable);
        std::string line;
        if (query.empty()) {
            // By its set name: the table knows its picture, or that it has none.
            const std::string key = lower(stem) + "\t";
            while (std::getline(in, line)) {
                if (line.compare(0, key.size(), key) != 0) continue;
                const ThumbName name = arcadeName(arcadeCell(splitTabs(line), static_cast<int>(kind)));
                if (name.name.empty()) return {};
                return {name};
            }
            in.clear();
            in.seekg(0);
        }
        const Words want = wordsOf(wanted);
        while (std::getline(in, line)) {
            const auto cols = splitTabs(line);
            if (cols.size() < 2) continue;
            const ThumbName name = arcadeName(arcadeCell(cols, static_cast<int>(kind)));
            if (name.name.empty()) continue;
            const int like = std::max(likeness(want, wordsOf(cols[1])), likeness(want, wordsOf(name.name)));
            if (like >= 30) hits.push_back({name, like, regionScore(regions, name.name)});
        }
    } else {
        std::vector<const char*> folders;
        switch (page) {
        case 11: folders = {"Nintendo_-_Super_Nintendo_Entertainment_System"}; break;
        case 12: folders = {"Nintendo_-_Game_Boy_Advance"}; break;
        case 13: folders = {"Nintendo_-_Nintendo_64"}; break;
        case 14: folders = {"Sony_-_PlayStation"}; break;
        case 15: folders = {"Sony_-_PlayStation_Portable"}; break;
        case 18:
            if (ext == ".sms") folders = {"Sega_-_Master_System_-_Mark_III"};
            else if (ext == ".gg") folders = {"Sega_-_Game_Gear"};
            else if (ext == ".zip" || ext == ".7z")
                folders = {"Sega_-_Mega_Drive_-_Genesis", "Sega_-_Master_System_-_Mark_III", "Sega_-_Game_Gear"};
            else folders = {"Sega_-_Mega_Drive_-_Genesis"};
            break;
        case 19: folders = {"Nintendo_-_Nintendo_DS"}; break;
        case 22: folders = {"Nintendo_-_Nintendo_Entertainment_System"}; break;
        case 23: // a game of one is often in the other's
            if (ext == ".gbc") folders = {"Nintendo_-_Game_Boy_Color", "Nintendo_-_Game_Boy"};
            else folders = {"Nintendo_-_Game_Boy", "Nintendo_-_Game_Boy_Color"};
            break;
        default: return {};
        }
        // "Super_Mario_World" -> "Super Mario World"; a "_" inside spaces stands
        // for a character the library cannot write, as in its own names.
        if (wanted.find(' ') == std::string::npos)
            std::replace(wanted.begin(), wanted.end(), '_', ' ');
        const Words want = wordsOf(wanted);
        const int bit = 1 << static_cast<int>(kind);
        for (const char* folder : folders) {
            auto in = dataFile(std::string("thumbs/") + folder + ".tsv");
            std::string line;
            while (std::getline(in, line)) {
                if (line.size() < 3) continue;
                const int kinds = line[0] >= 'a' ? line[0] - 'a' + 10 : line[0] - '0';
                if (!(kinds & bit)) continue;
                // A third column: the picture has another name there.
                const std::size_t tab = line.find('\t', 2);
                const std::string name = line.substr(2, tab == std::string::npos ? tab : tab - 2);
                const int like = likeness(want, wordsOf(name));
                if (like >= 30)
                    hits.push_back({{folder, tab == std::string::npos ? name : line.substr(tab + 1)}, like,
                                    regionScore(regions, name)});
            }
        }
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        return a.like != b.like ? a.like > b.like : a.region != b.region ? a.region > b.region
                                                                          : a.name.name.size() < b.name.name.size();
    });
    if (sure && !hits.empty() && hits.front().like < 100) {
        // Several games share that start ("Castlevania - ..."): not sure.
        const auto first = wordsOf(hits.front().name.name).w;
        for (const auto& h : hits)
            if (h.like == hits.front().like && wordsOf(h.name.name).w != first) return {};
    }
    std::vector<ThumbName> out;
    for (const auto& h : hits) {
        if (out.size() >= max || (sure && (h.like < kSure || h.like != hits.front().like))) break;
        if (std::none_of(out.begin(), out.end(), [&h](const ThumbName& n) {
                return n.folder == h.name.folder && n.name == h.name.name; }))
            out.push_back(h.name);
    }
    return out;
}

std::string thumbnailUrl(const ThumbName& n, ThumbKind kind) {
    static const char* const kKinds[] = {"Named_Boxarts", "Named_Titles", "Named_Snaps", "Named_Logos"};
    return std::string(kThumbs) + pctEncode(n.folder) + "/master/" + kKinds[static_cast<int>(kind)] + "/" +
           pctEncode(n.name) + ".png";
}

} // namespace retro
