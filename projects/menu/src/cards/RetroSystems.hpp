#pragma once
// OmniLaunch-Mod: retro systems as HOME pages (Arcade, SNES, GBA, N64, PS1,
// PSP, and PS2 / GameCube for their emulators and ports). ROMs live in
// sdmc:/roms/<system>/; each opens straight into the game with a RetroArch
// core NRO (the ROM path is passed to it). Known PC ports and standalone
// emulators show on their system's page too.

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace retro {

struct System {
    int page;                         // CardsPrefs page id (10..19, 22, 23)
    const char* key;                  // i18n key (cards.sys_*)
    const char* name;                 // fallback name
    const char* icon;                 // romfs icon for its ROM cards
    std::vector<const char*> dirs;    // under sdmc:/roms/ (first is the one to use)
    std::vector<const char*> exts;    // lower-case, with the dot
    std::vector<const char*> cores;   // sdmc:/retroarch/cores/<core>_libretro_libnx.nro, best first
    std::vector<const char*> ports;   // lower-case pieces of NRO file names that belong here
};

const std::vector<System>& systems();
const System* byPage(int page);
inline bool isRetroPage(int page) { return (page >= 10 && page <= 19) || page == 22 || page == 23; } // 20 PS Vita, 21 3DS

struct Rom {
    std::string path;   // full sdmc: path
    std::string title;  // shown name ("Super Mario World")
};

/// Pool thread: the ROMs of one system (two folder levels, sorted by title).
std::vector<Rom> scan(const System& sys);
/// The first core of the system that is on the SD card, or "".
std::string coreFor(const System& sys);
/// The core for one ROM: its folder can ask for one (roms/mame -> MAME 2003-Plus).
std::string coreFor(const System& sys, const std::string& romPath);
/// The emulator a ROM would be opened with if it were on the card (4.3): it is
/// offered the first time that one needs it. `file` is the core's name ("snes9x"),
/// `mb` about what it weighs (0: not known).
struct Wanted {
    std::string file, path, url;
    int mb = 0;
};
Wanted wantedCore(const System& sys, const std::string& romPath);
Wanted wantedCore(const std::string& file);
/// Prisma DS (3.5, projects/ds): melonDS with its JIT, for Nintendo DS. It
/// travels with Prisma HOME; the two of RetroArch have no JIT and are slow.
inline constexpr const char* kPrismaDs = "sdmc:/switch/OmniLaunch/bin/prisma-ds.nro";
/// The owner's choice (Settings, Home): DS games with RetroArch instead.
inline bool g_dsRetroArch = false;
/// Whether this program is an emulator opened with a ROM (it closes on HOME, saving).
bool isPrismaDs(const std::string& nroPath);
bool isEmulator(const std::string& nroPath);
/// Card id of a ROM (top byte 0xFD, never a real title id).
std::uint64_t romId(const std::string& path);
inline bool isRomId(std::uint64_t id) { return (id & 0xFF00000000000000ULL) == 0xFD00000000000000ULL; }
/// The system page a homebrew belongs to by its file name (ports), or -1.
int portPage(const std::string& nroPath);
/// A cover the owner put next to the ROM or in roms/<system>/covers, or "".
std::string romCover(const std::string& romPath);
/// Name of any HOME page (built-in or retro), short enough for the tab row.
std::string pageName(int page);
/// Pages that have something to show (ROMs or ports); the others stay hidden.
void setAvailable(const std::vector<int>& pages);
bool available(int page);
/// Retro pages that hold titles moved there by hand (shown even with no ROMs).
void setMovedPages(const std::vector<int>& pages);
/// Remembers / looks up the ROM behind a card id (art lookups on the pool).
void rememberRom(std::uint64_t id, const std::string& path);
std::string romPathOf(std::uint64_t id);
/// The retro page a ROM path belongs to (by its roms/<folder>), or -1.
int pageOfRomPath(const std::string& romPath);
/// The libretro thumbnail library (the one RetroArch uses; free, no key).
enum class ThumbKind { Box, Title, Snap, Logo };
struct ThumbName {
    std::string folder; // repository: "Nintendo_-_Nintendo_64"
    std::string name;   // "Super Mario 64 (USA)"
};
/// Pictures of that kind the library holds for a ROM, best match first, from
/// the index in romfs (no network). `query`: a name typed by the owner instead
/// of the file's. `sure`: only the same game, to choose without asking.
std::vector<ThumbName> thumbnailMatches(const std::string& romPath, const std::string& query, ThumbKind kind,
                                        std::size_t max, bool sure);
std::string thumbnailUrl(const ThumbName& name, ThumbKind kind);
/// Arcade set name ("mslug4") -> title ("Metal Slug 4").
std::unordered_map<std::string, std::string> arcadeTitles();

} // namespace retro
