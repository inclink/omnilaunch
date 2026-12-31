#pragma once
// Graphics tweaks of a Switch game (5.1): more FPS, another resolution, shadows...
// They are ChanseyIsTheBest/NX-60FPS-RES-GFX-Cheats, a community list, and what
// applies them is Atmosphère's own cheat engine: nothing is installed. It reads
// atmosphere/contents/<title>/cheats/<build>.txt when the game starts and, unless
// told otherwise, turns on everything it finds there. The files of the list have
// options that contradict each other ("60 FPS" and "30 FPS"), so only what the
// owner chose is written, one of each kind, under names that begin with kMark.
// Whatever else is in the file is the owner's and stays as it was.
// Nothing here draws nor asks the console. Tested on the PC with the whole list
// (tools/tweaks_test).
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace tweaks {

inline constexpr const char* kMark = "Prisma: ";
inline constexpr const char* kList = "https://raw.githubusercontent.com/ChanseyIsTheBest/NX-60FPS-RES-GFX-Cheats/main/";

// ── Which games, and which versions of them ────────────────────────────────
struct Build {
    std::string id;             // 16 hex digits, as in the list
    std::vector<std::uint32_t> versions; // those of the game it is; none: the list does not know
};
struct Title {
    std::string id;             // as the list writes it (in its address)
    std::vector<Build> builds;
};
using Index = std::map<std::uint64_t, Title>;
/// GAMES.md, as downloaded (UTF-16 or UTF-8). Empty if it is not that.
Index readIndex(const std::string& bytes);
/// The build of that version of the game; "" when the list does not say.
std::string buildFor(const Title& title, std::uint32_t version);
/// Every build says its version: one that is not there is really not there.
bool allKnown(const Title& title);
std::string url(const Title& title, const std::string& build);
/// The build of a version of any game, from another list (switch-cheats-db); "" if it is not there.
inline constexpr const char* kVersions = "https://raw.githubusercontent.com/HamletDuFromage/switch-cheats-db/master/versions/";
std::string buildIn(const std::string& json, std::uint32_t version);

// ── Graphics packs (5.2) ───────────────────────────────────────────────────
/// One pack of cucholix's NX-IPS-romfs-compilation (MIT), from romfs/data/patches.tsv:
/// it goes in whole, as its author tried it, and Atmosphère puts it in the game when
/// it is loaded, before it starts (atmosphere/exefs_patches).
struct Pack {
    std::uint64_t title = 0;
    std::string build;              // complete, as its file has to be called
    std::int64_t version = -1;
    std::vector<std::string> does;  // "hand720", "aniso"...
    std::map<std::uint32_t, std::string> bytes; // where (counting the header of 0x100) and what
};
std::vector<Pack> readPacks(const std::string& table, std::uint64_t title);
/// Its file: IPS32.
std::string ipsOf(const Pack& pack);

// ── What there is for one of them ──────────────────────────────────────────
struct Option {
    std::string name;           // as its author wrote it
    std::vector<std::string> lines; // its codes, checked
    int words = 0;
    std::map<std::string, std::string> writes; // where it writes, and what
    bool pack = false;          // a Pack, not codes: it goes in a file of its own
};
/// The entries of a file. One with anything that is not a code is left out:
/// Atmosphère would refuse the whole file for it.
std::vector<Option> readOptions(const std::string& text);

enum class Place { Speed, Graphics, Other };
struct Choice {
    std::string label;          // "60 FPS", "900p", "x2"
    std::string word;           // set: said in the owner's language ("off", "low"...)
    int option = 0;             // in Tweaks::options
    bool native = false;        // the resolution the game has at its best, held there
};
/// One thing to choose. Its first answer is always the game as it is.
struct Group {
    std::string key;            // "fps", "shadow"...; empty: it is only known by `label`
    std::string label;
    Place place = Place::Other;
    std::vector<Choice> choices;
};
struct Tweaks {
    std::vector<Option> options;
    std::vector<Group> groups;
    /// What is chosen: option of each group, -1: as the game is.
    std::vector<int> chosen;
    bool any() const;
    bool packChosen() const;
    /// Chooses, and lets go of the others that write the same with another value.
    /// False: it does not fit with the rest (Atmosphère's own limit).
    bool choose(std::size_t group, int option);
    void clear();
};
/// `pack`: the graphics pack of that build, or none.
Tweaks arrange(std::vector<Option> options, const Pack* pack = nullptr);
/// Both write the same place with different values.
bool conflict(const Option& a, const Option& b);

// ── The file that Atmosphère reads ─────────────────────────────────────────
/// `file` with what is chosen in it, and nothing else of ours. "" if nothing is left.
std::string compose(const std::string& file, const Tweaks& t);
/// What `file` has of ours becomes what is chosen.
void recall(const std::string& file, Tweaks& t);
bool hasOurs(const std::string& file);
/// The same for toggles.txt, which says which ones are on: only needed when it is
/// there or cheats start turned off (`offByDefault`).
std::string composeToggles(const std::string& file, const Tweaks& t, bool offByDefault);

} // namespace tweaks
