// GameCube, Wii and Wii U: which cards there are, how they are called, their
// covers, what opens them, and the newest Cachalote. Run where "sdmc:" is a folder.
#include "cards/RetroSystems.hpp"
#include "homebrew/HomebrewUpdateCatalog.hpp"
#include <nxui/core/I18n.hpp>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
namespace fs = std::filesystem;
namespace nxui { I18n& I18n::instance() { static I18n i; return i; } std::string I18n::tr(std::string_view, std::string_view f) const { return std::string(f); } }
int bad = 0;
void check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "ok " : "BAD", what.c_str()); bad += !ok; }
void put(const std::string& p, const std::string& d = "x") { fs::create_directories(fs::path(p).parent_path()); std::ofstream(p, std::ios::binary) << d; }
std::string all(const std::string& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
std::string titles(int page) { std::string o; for (const auto& r : retro::scan(*retro::byPage(page))) o += r.title + "|"; return o; }
int main() {
    const std::string gc = std::string(0x1C, '\0') + "\xC2\x33\x9F\x3D" + std::string(100, '\0'), wii = std::string(0x18, '\0') + "\x5D\x1C\x9E\xA3" + std::string(100, '\0');
    const std::string R = "sdmc:/roms/", G = "sdmc:/cachalote/games/";
    put(R + "gamecube/Metroid Prime (USA).rvz"); put(R + "gamecube/Tales of Symphonia (USA) (Disc 1).rvz"); put(R + "gamecube/Tales of Symphonia (USA) (Disc 2).rvz");
    put(R + "gamecube/Only Second (Disc 2).iso"); put(R + "gamecube/Resident Evil 4 [G4BE08]/game.iso"); put(R + "gamecube/Resident Evil 4 [G4BE08]/disc2.iso"); put(R + "gamecube/x.gcz");
    put(R + "wii/Mario Kart Wii [RMCE01]/RMCE01.wbfs"); put(R + "wii/Mario Kart Wii [RMCE01]/RMCE01.wbf1"); put(R + "wii/Super Mario Galaxy (USA).nkit.iso"); put(R + "wii/Xenoblade Chronicles (USA).rvz.part0"); put(R + "wii/Xenoblade Chronicles (USA).rvz.part1");
    put(R + "wiiu/Splatoon (USA)/code/cos.xml"); put(R + "wiiu/Splatoon (USA)/content/a"); put(R + "wiiu/Splatoon (USA)/meta/meta.xml"); put(R + "wiiu/Bayonetta 2 (USA).wua"); put(R + "wiiu/keys/common.key");
    put(G + "Luigi's Mansion.iso", gc); put(G + "sub/Wii Sports.iso", wii); put(G + "Yoshi's Woolly World.wux"); put(G + "photo.iso");
    check(titles(17) == "Luigi's Mansion|Metroid Prime|Only Second|Resident Evil 4|Tales of Symphonia|", titles(17));
    check(titles(24) == "Mario Kart Wii|Super Mario Galaxy|Wii Sports|Xenoblade Chronicles|", titles(24));
    check(titles(25) == "Bayonetta 2|Splatoon|Yoshi's Woolly World|", titles(25));
    check(retro::pageOfRomPath(R + "wii/a.rvz") == 24 && retro::pageOfRomPath(R + "wiiu/a.wua") == 25 && retro::pageOfRomPath(R + "gc/a.iso") == 17 && retro::pageOfRomPath(G + "sub/Wii Sports.iso") == 24, "its console");
    const auto art = [](const std::string& p) { const auto m = retro::thumbnailMatches(p, {}, retro::ThumbKind::Box, 1, true); return m.empty() ? std::string("none") : retro::thumbnailUrl(m[0], retro::ThumbKind::Box); };
    for (const auto& p : {R + "gamecube/Metroid Prime (USA).rvz", R + "gamecube/Resident Evil 4 [G4BE08]/game.iso", R + "wii/Mario Kart Wii [RMCE01]/RMCE01.wbfs", R + "wii/Xenoblade Chronicles (USA).rvz.part0", R + "wii/Super Mario Galaxy (USA).nkit.iso", R + "wiiu/Splatoon (USA)", R + "wiiu/Bayonetta 2 (USA).wua"})
        check(art(p) != "none", art(p));
    // the emulator
    const auto& sys = *retro::byPage(25);
    check(retro::coreFor(sys, "x").empty() && retro::wantedCore(sys, "x").file == "cachalote", "offered");
    put(retro::kCachalote);
    check(retro::coreFor(sys, "x") == retro::kCachalote && retro::isEmulator(retro::kCachalote) && retro::isCachalote("sdmc:/SWITCH/Cachalote.nro") && !retro::isPrismaDs(retro::kCachalote), "found");
    put("sdmc:/cachalote/folders.txt", "sdmc:/mine\nsdmc:/roms/wii");
    retro::tellCachalote(); const std::string once = all("sdmc:/cachalote/folders.txt"); retro::tellCachalote();
    check(once == "sdmc:/mine\nsdmc:/roms/wii\nsdmc:/roms/gamecube\nsdmc:/roms/wiiu\n" && all("sdmc:/cachalote/folders.txt") == once, "its folders");
    // sending and deleting
    check(!retro::oneFile(R + "wiiu/Splatoon (USA)") && !retro::oneFile(R + "wii/Xenoblade Chronicles (USA).rvz.part0") && retro::oneFile(R + "wiiu/Bayonetta 2 (USA).wua"), "one file");
    check(retro::deleteRom(R + "wii/Xenoblade Chronicles (USA).rvz.part0") && !fs::exists(R + "wii/Xenoblade Chronicles (USA).rvz.part1"), "all its parts");
    check(!retro::deleteRom(R + "wiiu/keys") && fs::exists(R + "wiiu/keys/common.key") && retro::deleteRom(R + "wiiu/Splatoon (USA)") && !fs::exists(R + "wiiu/Splatoon (USA)") && fs::exists(R + "wiiu/Bayonetta 2 (USA).wua"), "only a game's folder");
    // the newest
    const std::string sum(64, 'A'), json = R"({"tag_name":"v0.1.3","assets":[{"name":"cachalote-0.1.3-switch2.zip","browser_download_url":"https://x/2.zip"},{"name":"cachalote-0.1.3-switch.zip","browser_download_url":"https://x/1.zip","digest":"sha256:)" + sum + R"("}]})";
    hbupdate::ReleaseFile f; hbupdate::Offer o; hbupdate::Installed app{retro::kCachalote, "Cachalote", "0.1.2"};
    check(hbupdate::releaseFile(json, "-switch.zip", f) && f.url == "https://x/1.zip" && f.sha256 == std::string(64, 'a'), "the Switch's, not the Switch 2's");
    check(!hbupdate::releaseFile("{}", "-switch.zip", f) && !hbupdate::releaseFile("no", "-switch.zip", f), "no answer");
    check(hbupdate::githubOffer(json, hbupdate::knownRepo(app.name), app, 1, o) && o.latest == "0.1.3" && o.zipEntry == "switch/cachalote/cachalote.nro" && hbupdate::isNewer(o.latest, app.version), "its update");
    std::puts(bad ? "FAILED" : "DISCS OK");
    return bad != 0;
}
