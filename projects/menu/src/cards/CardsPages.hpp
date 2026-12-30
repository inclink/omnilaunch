#pragma once
// Cards HOME pages (HomeNX E1/E2, requirements C-PG-1,3,4,5 and C-IN-5).
// Pure helpers over AppConfig::CardsPrefs, kept free of GPU and libnx so the
// host unit tests cover them. Page model adapted from
// upstream/homenx @ 0448cd4, projects/cards/src/CardsActivity.cpp:1430-1455
// (pagePos / pageHidden / firstShownPage / switchPage); see
// integration/provenance/homenx-intake.md.

#include "core/Config.hpp"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace cards::pages {

using Prefs = AppConfig::CardsPrefs;

/// Pages in the user's order, hidden ones left out (never empty).
std::vector<int> shown(const Prefs& prefs);
/// Where the frontend opens: the first shown page.
int first(const Prefs& prefs);
/// The next (dir > 0) or previous shown page from `current`, wrapping.
int step(const Prefs& prefs, int current, int dir);
/// Moves `page` one place earlier (dir < 0) or later in the order.
bool movePage(Prefs& prefs, int page, int dir);
/// The same among the tabs that show: past the hidden and empty ones between them.
bool moveShown(Prefs& prefs, int page, int dir);
/// Shows or hides `page`. Refuses to hide the last shown page.
bool togglePage(Prefs& prefs, int page);
/// Updates the runtime availability of optional non-retro pages.
void setOptionalPageAvailable(int page, bool available);
bool optionalPageAvailable(int page);
bool isPsVitaName(const std::string& name);
// The games Vista (PS Vita on the Switch) put on the HOME menu: it leaves one
// file per shortcut, named after its title id. Read from the SD card.
void loadVistaShortcuts();
// An installed title of the PS Vita tab: a Vista shortcut, or one named so.
bool isPsVitaTitle(std::uint64_t id, const std::string& title, const std::string& englishTitle);
// The folders whose .nro files are PS Vita / 3DS games.
std::string psVitaFolder(const std::string& romsBase);
std::vector<std::string> threeDsFolders(const std::string& romsBase);
bool isPsVitaPath(const std::string& path, const std::string& romsBase);
bool isThreeDsPath(const std::string& path, const std::string& romsBase);

/// `ids` reordered: those listed in `order` first, in that order; the rest
/// after them, keeping their relative order (stable).
std::vector<std::uint64_t> ordered(const std::vector<std::uint64_t>& ids,
                                   const std::vector<std::uint64_t>& order);
/// Index of `id` in `order`, or order.size() when absent.
std::size_t rank(const std::vector<std::uint64_t>& order, std::uint64_t id);

/// Moves `id` into or out of the Media page by hand. Returns true on change.
bool setMedia(Prefs& prefs, std::uint64_t id, bool media);

/// Drops every Cards preference that names `id` (orders, Media membership,
/// image choices, the panel shortcut), after the title was deleted (E4).
/// Returns true when anything changed.
bool forgetTitle(Prefs& prefs, std::uint64_t id);
/// Out of the row under the cards (4.9). False: it was not there.
bool forgetDock(Prefs& prefs, std::uint64_t id);

/// Synthetic ids for the Nintendo page tiles (0xFF) and Homebrew cards (0xFE).
/// Real application ids never use top bytes 0xFE or 0xFF.
inline constexpr std::uint64_t kSystemIdBase = 0xFF00000000000000ULL;
inline constexpr std::uint64_t kHomebrewIdBase = 0xFE00000000000000ULL;
inline bool isSystemId(std::uint64_t id) { return (id & 0xFF00000000000000ULL) == kSystemIdBase; }
inline bool isHomebrewId(std::uint64_t id) { return (id & 0xFF00000000000000ULL) == kHomebrewIdBase; }
/// Card id of the homebrew at `path` (Homebrew page, running badge).
inline std::uint64_t homebrewId(const std::string& path) {
    return kHomebrewIdBase | (std::hash<std::string>{}(path) & 0x00FFFFFFFFFFFFFFULL);
}

/// Nintendo page tiles (C-PG-3). Safe F1: Album, Controllers, Mii, Internet,
/// Users and Settings open local services; Eshop, Friends and Switch Online
/// are safe-blocked by design to protect the console from bans.
enum class SystemTile : int {
    Album = 1,
    Controllers,
    MiiEditor,
    Internet,
    Users,
    HomeSettings,
    Eshop,
    SwitchOnline,
    Friends,
    News,
    Browser, // retired tile id (BrowseNX is a Media card now); kept for saved orders
    Library, // OmniLaunch-Mod: "Game library" tile at the end of the recent games row
    Music,         // OmniLaunch-Mod: local MP3 player, on the Media page
    Updates,       // OmniLaunch-Mod: homebrew updates, on the Homebrew page
    QuickSettings, // retired in 2.6; id kept for saved orders and shortcuts
    Activity,      // 2.7: play activity, on the System page (it was the retired Achievements)
    Receive,       // OmniLaunch-Mod: "Receive files" (LocalSend), on the System page
    LiveTv,        // OmniLaunch-Mod: "Live TV" on the Media page (opens an IPTV homebrew)
    Guide          // 4.1: what Prisma HOME does and how, on the System page (CardsGuide.cpp)
};
/// Media page app fetched on first use (as CardsNX).
inline constexpr const char* kTikTokNro = "sdmc:/switch/TikTok/TikTok.nro";
inline constexpr const char* kTikTokUrl =
    "https://github.com/ad3333m/tiktok-nx/releases/download/latest/TikTok.nro";
inline std::uint64_t systemId(SystemTile t) { return kSystemIdBase | static_cast<std::uint64_t>(t); }
inline SystemTile systemTileOf(std::uint64_t id) { return static_cast<SystemTile>(id & 0xFFu); }
inline std::uint64_t libraryId() { return systemId(SystemTile::Library); }
/// Installed title that is not a retail game: every Nintendo-issued
/// application id starts with 0x01, NSP forwarders of homebrew use other
/// ranges (usually 0x05). Those go to the Homebrew page. (OmniLaunch-Mod)
inline bool isForwarderId(std::uint64_t id) { return (id >> 56) != 0x01; }
/// Games shown on the HOME row before the Library tile (PS5 style).
inline constexpr int kRecentGames = 12;

} // namespace cards::pages
