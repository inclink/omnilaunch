#pragma once
// PS Vita games (4.2), played with Vista (github.com/aks796/Vista). Prisma shows
// the ones that are installed and the ones that wait in Vista's folder, and opens
// Vista on them. Vista installs and runs them: nothing of it is in here, only the
// files it reads (its RC13 and the code after it).
//
// Vista runs from an icon of its own on the HOME menu. It reads what to start with
// from switch/vista/forwarders/<title id of the icon>.cfg ("<nro>\0<arguments>\0"),
// as its own shortcuts do, so one icon opens every game.

#include <cstdint>
#include <string>
#include <vector>

namespace vita {

inline constexpr const char* kRoot = "sdmc:/switch/vista";
inline constexpr const char* kProgram = "sdmc:/switch/vista/vista.nro";
inline constexpr const char* kIcons = "sdmc:/config/OmniLaunch/vita_icons";
/// The icon that Vista makes for itself (its switch_shortcut_tid("vista")).
inline constexpr std::uint64_t kVistaTitle = 0x055043A4E7895000ULL;

inline constexpr std::uint64_t kIdBase = 0xFB00000000000000ULL;
inline bool isId(std::uint64_t id) { return (id & 0xFF00000000000000ULL) == kIdBase; }

struct Game {
    std::string titleId;        ///< PCSE00000; empty: the file does not say
    std::string title;
    std::string icon;           ///< a picture on the SD card, or empty
    std::string file;           ///< what there is to install, or what is left of it
    bool installed = false;
    bool licence = true;        ///< false: a .pkg without its work.bin
    std::uint64_t bytes = 0;    ///< of `file`
    /// The same card before and after it is installed.
    std::uint64_t id() const;
    bool operator==(const Game&) const = default;
};

/// Everything there is, by name. Reads the SD card: off the UI thread.
std::vector<Game> scan(const std::string& root = kRoot, const std::string& icons = kIcons);

/// The Vita games that already have an icon of their own on the HOME menu, by
/// Vista's shortcuts: title id of the icon, and of the game.
struct Shortcut { std::uint64_t icon = 0; std::string game; };
std::vector<Shortcut> shortcuts(std::uint64_t vistaIcon, const std::string& root = kRoot);

/// What Vista opens on the next time that its icon starts: the game `titleId`, or
/// (empty) its own menu; `library`: its list of what there is to install.
/// False: it could not be written.
bool aim(std::uint64_t vistaIcon, const std::string& titleId, bool library = false, const std::string& root = kRoot);
/// Only that last part: Vista opens on that list, once.
void openOnLibrary(bool library, const std::string& root = kRoot);
/// The game that aim() left there; empty if none.
std::string aimedAt(const std::string& root = kRoot);

/// "1.4 GB".
std::string sizeText(std::uint64_t bytes);

/// param.sfo: one of its texts.
std::string sfoText(const std::string& sfo, const char* key);

} // namespace vita
