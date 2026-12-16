#include "cards/RetroSystems.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <cstring>
#include <cctype>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <nxui/core/I18n.hpp>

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
} // namespace

const std::vector<System>& systems() {
    static const std::vector<System> s = {
        {10, "cards.sys_arcade", "Arcade", "consoles/arcade.png", {"arcade", "mame", "fbneo"}, {".zip", ".7z"},
         {"fbneo", "mame2003_plus", "mame2003", "fbalpha2012"}, {}},
        {11, "cards.sys_snes", "SNES", "consoles/snes.png", {"snes", "sfc"}, {".sfc", ".smc", ".zip"},
         {"snes9x", "snes9x2010", "bsnes"}, {}},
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

std::uint64_t romId(const std::string& path) {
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
        out.push_back({p.string(), niceTitle(p.stem().string())});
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
    return coreFor(sys);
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
constexpr const char* kThumbs = "https://thumbnails.libretro.com/";

// The library writes &*/:`<>?\|" of a name as "_".
std::string thumbName(std::string name) {
    for (auto& c : name)
        if (std::strchr("&*/:`<>?\\|\"", c)) c = '_';
    return name;
}

// Arcade sets have short names ("sf2"): romfs/data/arcade_art.tsv
// (tools/make_arcade_index.py) gives the library's picture of each kind.
// "M<name>" is in the MAME folder, "F<name>" in the FBNeo one.
std::string arcadePicture(const std::string& set, int kind) {
    std::ifstream in("romfs:/data/arcade_art.tsv", std::ios::binary);
    std::string line;
    const std::string key = lower(set) + "\t";
    while (std::getline(in, line)) {
        if (line.compare(0, key.size(), key) != 0) continue;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string before;
        std::size_t at = key.size();
        for (int k = 0; k <= kind; ++k) {
            const std::size_t end = std::min(line.find('\t', at), line.size());
            std::string col = line.substr(at, end - at);
            if (col == "=") col = before;
            before = col;
            at = std::min(end + 1, line.size());
        }
        return before;
    }
    return {};
}
} // namespace

std::vector<ThumbName> thumbnailNames(const std::string& romPath, const std::string& query) {
    const std::string ext = lower(std::filesystem::path(romPath).extension().string());
    std::vector<std::string> folders;
    switch (pageOfRomPath(romPath)) {
    case 10: folders = {"MAME", "FBNeo - Arcade Games"}; break;
    case 11: folders = {"Nintendo - Super Nintendo Entertainment System"}; break;
    case 12: folders = {"Nintendo - Game Boy Advance"}; break;
    case 13: folders = {"Nintendo - Nintendo 64"}; break;
    case 14: folders = {"Sony - PlayStation"}; break;
    case 15: folders = {"Sony - PlayStation Portable"}; break;
    case 18:
        if (ext == ".sms") folders = {"Sega - Master System - Mark III"};
        else if (ext == ".gg") folders = {"Sega - Game Gear"};
        else if (ext == ".zip" || ext == ".7z")
            folders = {"Sega - Mega Drive - Genesis", "Sega - Master System - Mark III", "Sega - Game Gear"};
        else folders = {"Sega - Mega Drive - Genesis"};
        break;
    case 19: folders = {"Nintendo - Nintendo DS"}; break;
    default: return {};
    }
    const std::string stem = thumbName(query.empty() ? std::filesystem::path(romPath).stem().string() : query);
    // The name without tags ("Super Mario World (USA) (Rev 1)" -> "Super
    // Mario World"), "_" and "." as spaces, then the usual regions.
    std::string base = stem.substr(0, stem.find_first_of("(["));
    for (auto& c : base)
        if (c == '_' || c == '.') c = ' ';
    while (!base.empty() && base.back() == ' ') base.pop_back();
    std::vector<std::string> names;
    auto push = [&names](const std::string& n) {
        if (!n.empty() && std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n);
    };
    push(stem);
    auto regions = [&push](const std::string& b) {
        if (b.empty()) return;
        for (const char* region : {" (USA)", " (USA, Europe)", " (World)", " (Europe)", " (Japan)", " (USA) (Rev 1)", ""})
            push(b + region);
    };
    regions(base);
    // "The Legend of Zelda - X" is filed as "Legend of Zelda, The - X".
    if (lower(base).rfind("the ", 0) == 0) {
        const std::size_t dash = base.find(" - ");
        const std::size_t end = dash == std::string::npos ? base.size() : dash;
        regions(base.substr(4, end - 4) + ", " + base.substr(0, 3) + base.substr(end));
    }
    std::vector<ThumbName> out;
    for (const auto& f : folders)
        for (const auto& n : names)
            out.push_back({f, n});
    return out;
}

std::string thumbnailUrl(const ThumbName& n, ThumbKind kind) {
    static const char* const kKinds[] = {"Named_Boxarts", "Named_Titles", "Named_Snaps", "Named_Logos"};
    return std::string(kThumbs) + pctEncode(n.folder) + "/" + kKinds[static_cast<int>(kind)] + "/" + pctEncode(n.name) +
           ".png";
}

std::string arcadeThumbnailUrl(const std::string& romPath, ThumbKind kind) {
    if (pageOfRomPath(romPath) != 10)
        return {};
    const std::string pic = arcadePicture(std::filesystem::path(romPath).stem().string(), static_cast<int>(kind));
    if (pic.size() < 2)
        return {};
    return thumbnailUrl({pic[0] == 'F' ? "FBNeo - Arcade Games" : "MAME", pic.substr(1)}, kind);
}

} // namespace retro
