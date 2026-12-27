// The settings of the owner, of a new console and of a trial never mix (AppConfig).
#include "core/Config.hpp"
#include "core/SharePack.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
static std::string text(const char* p) { std::ifstream f(p); return {std::istreambuf_iterator<char>(f), {}}; }
static void put(const char* p, const std::string& s) { std::filesystem::create_directories(std::filesystem::path(p).parent_path()); std::ofstream(p) << s; }
int main() {
    using C = AppConfig;
    { C c; CHECK(!c.load() && !C::rehearsing() && !c.cards.tutorialDone && c.cards.whatsNewSeen == 0); }                      // nothing at all
    { C o; o.cards.accent = 5; o.cards.wallpaper = "waves"; o.cards.friendCode = "ABCD"; o.cards.tutorialDone = true; o.cards.whatsNewSeen = 117; o.steamGridDbApiKey = "KEY"; put(C::kLookPath, "x"); CHECK(o.save()); }
    const std::string mine = text(C::kConfigPath), look = sharepack::lookOf(mine); CHECK(!look.empty() && look.find("KEY") == std::string::npos && look.find("ABCD") == std::string::npos);
    put(C::kRehearsalLook, look); put(C::kRehearsalMark, "x");                                                               // a trial
    { C c; CHECK(c.load() && C::rehearsing() && c.cards.accent == 5 && c.cards.wallpaper == "waves" && !c.cards.tutorialDone && c.cards.whatsNewSeen == 0 && c.steamGridDbApiKey.empty() && c.audioSourcePreference == "theme_only");
      c.cards.accent = 2; c.cards.tourStep = 3; CHECK(c.save() && c.save()); C d; CHECK(d.load() && d.cards.accent == 2 && d.cards.tourStep == 3); CHECK(text(C::kConfigPath) == mine);
      C::endRehearsal(); CHECK(c.save() && text(C::kConfigPath) == mine); }                                                  // the last save as it closes
    { C c; CHECK(c.load() && !C::rehearsing() && c.cards.accent == 5 && c.cards.friendCode == "ABCD" && c.cards.whatsNewSeen == 117); CHECK(c.save()); }
    std::filesystem::remove(C::kConfigPath); std::filesystem::remove(C::kBackupPath); put(C::kLookPath, look);               // another console, from the package
    { C c; CHECK(c.load() && c.cards.accent == 5 && !c.cards.tutorialDone && c.cards.friendCode.empty()); CHECK(c.save()); put(C::kLookPath, "{\"cards\":{\"accent\":1}}"); C d; CHECK(d.load() && d.cards.accent == 5); }
    std::printf(bad ? "settings: FAILED\n" : "settings: OK\n"); return bad;
}
