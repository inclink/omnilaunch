// Mods of the games (core/GameMods) on the PC: how each layout is read, what is copied
// and that turning off leaves the card as it was.
#include "core/GameMods.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
namespace fs = std::filesystem;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d %s\n", __LINE__, #x); } } while (0)
static const std::uint64_t T = 0x0100ABCDEF012000ULL;
static const std::string ID = "0100ABCDEF012000", B = "contents/0100ABCDEF012000/";
static void spill(const std::string& p, const std::string& t) { fs::create_directories(fs::path(p).parent_path()); std::ofstream(p, std::ios::binary) << t; }
static std::string slurp(const std::string& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static std::map<std::string, std::string> tree(const std::string& p) {
    std::map<std::string, std::string> m; // folders too: none may be left behind
    for (const auto& e : fs::recursive_directory_iterator(p)) m[e.path().string()] = e.is_regular_file() ? slurp(e.path().string()) : "/";
    return m;
}
static const mods::Mod* named(const mods::Found& f, const std::string& n) { for (const auto& m : f.mods) if (m.name == n) return &m; return nullptr; }

int main() {
    using mods::placeOf; using mods::Result;
    const std::string ips = std::string(40, 'A') + ".ips";
    for (const auto& [in, to] : std::map<std::string, std::string>{
        {"contents/0100abcdef012000/romfs/a/b.bin", B + "romfs/a/b.bin"}, {"atmosphere/contents/0100ABCDEF012000/exefs/main.npdm", B + "exefs/main.npdm"},
        {"Best Mod v2/atmosphere/contents/0100ABCDEF012000/romfs/x", B + "romfs/x"}, {"0100ABCDEF012000/RomFS/x", B + "romfs/x"}, {"romfs/contents/x", B + "romfs/contents/x"},
        {"atmosphere/titles/0100ABCDEF012000/romfs/x", B + "romfs/x"}, {"exefs/subsdk9", B + "exefs/subsdk9"}, {"cheats/1.txt", B + "cheats/1.txt"}, {"romfs.bin", B + "romfs.bin"},
        {"atmosphere/exefs_patches/dir/" + ips, "exefs_patches/dir/" + ips}, {"exefs_patches/" + ips, "exefs_patches/The mod/" + ips}, {ips, "exefs_patches/The mod/" + ips},
        // Not for it, or not for a mod to touch.
        {"contents/0100000000001000/romfs/x", ""}, {"contents/0100ABCDEF012000/boot2.flag", ""}, {"contents/0100ABCDEF012000/flags/boot2.flag", ""}, {"0100000000001000/romfs/x", ""}, {"atmosphere/package3", ""}, {"atmosphere/config/system_settings.ini", ""},
        {"atmosphere/kip_patches/a/b.ips", ""}, {"readme.txt", ""}, {"switch/app.nro", ""}, {"romfs/../../x", ""}, {"romfs/.DS_Store", ""}, {"__MACOSX/romfs/x", ""}, {"romfs", ""}, {"", ""}})
        if (placeOf(in, T, "The mod") != to) { ++bad; std::printf("!! %s -> %s\n", in.c_str(), placeOf(in, T, "The mod").c_str()); }

    const std::string root = "card";
    fs::remove_all(root);
    const mods::Roots r{root + "/mods", root + "/atmosphere", root + "/state"};
    const std::vector<std::string> names{"Pokémon™: Ñandú?", "Rhea Game"};
    auto f = mods::look(r, T, names); // nothing at all on the card
    CHECK(f.mods.empty() && !f.byHand && f.folder == r.mods + "/Pokémon Ñandú [" + ID + "]");

    spill(r.ams + "/contents/" + ID + "/cheats/AA.txt", "mine");
    spill(r.ams + "/exefs_patches/other/z.ips", "z");
    spill(r.mods + "/pokemon nandu/Light/contents/0100abcdef012000/romfs/a.bin", std::string(700000, 'a'));
    spill(r.mods + "/pokemon nandu/Light/contents/0100abcdef012000/romfs/deep/er/b.bin", "bb");
    spill(r.mods + "/pokemon nandu/Light/readme.txt", "hello");
    spill(r.mods + "/RHEA  game/Dark/romfs/a.bin", "dark");
    spill(r.mods + "/whatever/Program/atmosphere/exefs_patches/p/" + ips, "p");
    spill(r.mods + "/whatever/Program/atmosphere/contents/" + ID + "/exefs/subsdk9", "s");
    spill(r.mods + "/x [0100abcdef012000]/Packed.zip", "zip"); spill(r.mods + "/x [0100abcdef012000]/Old.rar", "rar");
    spill(r.mods + "/x [0100abcdef012000]/Cheat/cheats/AA.txt", "theirs");
    spill(r.mods + "/x [0100abcdef012000]/Nothing/readme.txt", "x"); spill(r.mods + "/x [0100abcdef012000]/Empty size/romfs/zero", "");
    spill(r.mods + "/Another game/Mod/romfs/a.bin", "no");
    const auto before = tree(r.ams);
    f = mods::look(r, T, names);
    for (const char* n : {"Light", "Dark", "Program", "Packed", "Old", "Cheat", "Empty size"}) CHECK(named(f, n) && !named(f, n)->on);
    CHECK(f.mods.size() == 7 && !f.byHand);
    CHECK(named(f, "Light")->files.size() == 2 && named(f, "Light")->size == 700002 && named(f, "Light")->what == mods::Files);
    CHECK(named(f, "Program")->what == mods::Program && named(f, "Cheat")->what == mods::Cheats);
    CHECK(named(f, "Packed")->kind == mods::Mod::Kind::Zip && named(f, "Old")->kind == mods::Mod::Kind::Closed);

    // On, seen as such, and off: as it was.
    int calls = 0; mods::Work w; w.progress = [&](std::uint64_t d, std::uint64_t of) { ++calls; CHECK(d <= of); };
    for (const char* n : {"Light", "Program", "Empty size"}) {
        CHECK(mods::turnOn(r, T, *named(f, n), w) == Result::Ok);
        const auto now = mods::look(r, T, names); CHECK(named(now, n)->on && !now.byHand);
        CHECK(mods::turnOff(r, T, n) && tree(r.ams) == before && !fs::exists(r.state + "/" + ID + ".txt"));
    }
    CHECK(calls >= 4);
    // Two that change the same, and one that does not.
    CHECK(mods::turnOn(r, T, *named(f, "Light"), {}) == Result::Ok && mods::turnOn(r, T, *named(f, "Program"), {}) == Result::Ok);
    CHECK(mods::sharedWith(r, T, *named(f, "Dark")) == std::vector<std::string>{"Light"} && mods::sharedWith(r, T, *named(f, "Light")).empty());
    std::string where; const auto both = tree(r.ams);
    CHECK(mods::turnOn(r, T, *named(f, "Dark"), {}, &where) == Result::Taken && where == B + "romfs/a.bin" && tree(r.ams) == both);
    CHECK(mods::turnOff(r, T, "Light") && mods::turnOn(r, T, *named(f, "Dark"), {}) == Result::Ok && slurp(r.ams + "/" + B + "romfs/a.bin") == "dark" && !fs::exists(r.ams + "/" + B + "romfs/deep"));
    // Its folder is gone: it can still be turned off.
    fs::remove_all(r.mods + "/RHEA  game");
    { const auto now = mods::look(r, T, names); CHECK(named(now, "Dark") && named(now, "Dark")->on && named(now, "Dark")->files.empty()); }
    CHECK(mods::turnOff(r, T, "Dark") && mods::turnOff(r, T, "Program") && tree(r.ams) == before);
    // What the owner put is never touched, nor what was changed after.
    CHECK(mods::turnOn(r, T, *named(f, "Cheat"), {}) == Result::Taken && tree(r.ams) == before);
    spill(r.ams + "/" + B + "romfs/mine.bin", "mine"); CHECK(mods::look(r, T, names).byHand);
    CHECK(mods::turnOn(r, T, *named(f, "Light"), {}) == Result::Ok); spill(r.ams + "/" + B + "romfs/deep/er/b.bin", "changed");
    CHECK(mods::turnOff(r, T, "Light") && slurp(r.ams + "/" + B + "romfs/deep/er/b.bin") == "changed" && slurp(r.ams + "/" + B + "romfs/mine.bin") == "mine" && !fs::exists(r.ams + "/" + B + "romfs/a.bin"));
    fs::remove_all(r.ams + "/" + B + "romfs");
    // Stopped half way, a file that goes away, and a cut of the power.
    std::atomic<bool> stop{false}; mods::Work cut; cut.stop = &stop; cut.progress = [&](std::uint64_t, std::uint64_t) { stop = true; };
    CHECK(mods::turnOn(r, T, *named(f, "Light"), cut) == Result::Cancelled && tree(r.ams) == before && !fs::exists(r.state + "/" + ID + ".txt"));
    auto gone = *named(f, "Light"); gone.files.push_back({"nowhere", B + "romfs/c", 3});
    CHECK(mods::turnOn(r, T, gone, {}) == Result::Failed && tree(r.ams) == before);
    spill(r.state + "/" + ID + ".txt", "H\tLight\nF\t" + B + "romfs/a.bin\t700000\nF\t" + B + "romfs/deep/er/b.bin\t2\n"); spill(r.ams + "/" + B + "romfs/a.bin", "half");
    mods::mend(r, T); CHECK(tree(r.ams) == before && !fs::exists(r.state + "/" + ID + ".txt"));
    auto huge = *named(f, "Light"); huge.size = 1ull << 60; CHECK(mods::turnOn(r, T, huge, {}) == Result::Space && tree(r.ams) == before);
    fs::remove_all(root);
    std::puts(bad ? "FAILED" : "mods: all well");
    return bad ? 1 : 0;
}
