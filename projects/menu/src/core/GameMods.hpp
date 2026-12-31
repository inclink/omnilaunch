#pragma once
// Mods of a Switch game (5.2): files of their own that Atmosphère gives the game
// instead of its own (LayeredFS), or patches of its program. They live in
// sdmc:/mods/<game>/<mod>/, as SimpleModManager has them, and turning one on copies
// it to atmosphere/. What was copied is written down before copying, so turning it
// off takes out that and nothing else, also after a cut in the middle.
// Nothing here draws nor asks the console: tools/mods_test runs it on the PC.
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace mods {

struct Roots {
    std::string mods = "sdmc:/mods", ams = "sdmc:/atmosphere", state = "sdmc:/config/OmniLaunch/mods";
};

struct File {
    std::string from;  // complete
    std::string to;    // inside atmosphere/
    std::uint64_t size = 0;
};
enum What { Files = 1, Program = 2, Cheats = 4 }; // what a mod changes
struct Mod {
    std::string name, path;
    std::vector<File> files;
    std::uint64_t size = 0;
    int what = 0;
    bool on = false;
    enum class Kind { Folder, Zip, Closed } kind = Kind::Folder; // Closed: .rar, .7z
};
struct Found {
    std::vector<Mod> mods;
    std::string folder;        // where new ones go; it may not be there yet
    bool byHand = false;       // the game has files in atmosphere/ that nobody here put
};

/// All of it: where its mods are, which ones there are and which ones are on.
/// `names`: as the game is called here, and in English.
Found look(const Roots& r, std::uint64_t title, const std::vector<std::string>& names);
/// The place in atmosphere/ of a file of a mod; "" if it is not for this game, or
/// not something a mod should touch.
std::string placeOf(const std::string& inside, std::uint64_t title, const std::string& mod);

enum class Result { Ok, Cancelled, Space, Taken, Failed };
struct Work {
    std::function<void(std::uint64_t done, std::uint64_t of)> progress;
    const std::atomic<bool>* stop = nullptr;
};
/// The ones that are on and write the same files.
std::vector<std::string> sharedWith(const Roots& r, std::uint64_t title, const Mod& mod);
/// Copies it. Those of sharedWith have to be off before. Taken: there is a file that
/// nobody here put (`where`), and it is not touched.
Result turnOn(const Roots& r, std::uint64_t title, const Mod& mod, const Work& w, std::string* where = nullptr);
bool turnOff(const Roots& r, std::uint64_t title, const std::string& name);
/// Takes out what was left by a copy that was cut (the console turned off).
void mend(const Roots& r, std::uint64_t title);

} // namespace mods
