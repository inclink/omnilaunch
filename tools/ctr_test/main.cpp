// Nintendo 3DS (5.4): which files are cards, how they are called, their covers,
// what opens them, and the newest Toronja Loader. Run where "sdmc:" is a folder.
#include "cards/RetroSystems.hpp"
#include "cards/RomPlace.hpp"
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
void num(std::string& s, std::size_t at, std::uint64_t v, int n, bool big = false) { for (int i = 0; i < n; ++i) s[at + static_cast<std::size_t>(i)] = static_cast<char>(v >> 8 * (big ? n - 1 - i : i)); }
std::string cxi(std::uint64_t id) { std::string s(0x400, '\0'); s.replace(0x100, 4, "NCCH"); num(s, 0x118, id, 8); return s; }
std::string cci(std::uint64_t id) { std::string s(0x4000, '\0'); s.replace(0x100, 4, "NCSD"); num(s, 0x120, 0x20, 4); return s + cxi(id); }
std::string cia(std::uint64_t id) {
    std::string s(0x2040 + 0xA00 + 0x380 + 0x1000, '\0');
    num(s, 0, 0x2020, 4); num(s, 8, 0xA00, 4); num(s, 12, 0x350, 4);
    const std::size_t list = 0x2040 + 0xA00 + 0x380;
    num(s, list, 0x10004, 4, true); num(s, list + 0x140 + 0x4C, id, 8, true);
    return s;
}
int main() {
    const std::string R = "sdmc:/roms/", N = "sdmc:/3ds-nx/";
    const auto& sys = *retro::byPage(21);
    const std::uint64_t kart = 0x0004000000030800ULL;
    put(R + "Nintendo 3DS/Mario Kart 7 (USA).3ds", cci(kart)); put(R + "Nintendo 3DS/Mario Kart 7 update.cia", cia(kart | 0xEULL << 32)); put(R + "Nintendo 3DS/dlc/a.cia", cia(kart | 0x8CULL << 32));
    put(R + "Nintendo 3DS/Port.nro"); put(R + "Nintendo 3DS/model.3ds"); put(R + "Nintendo 3DS/system.cia", cia(kart | 0x10ULL << 32));
    put(N + "roms/again.cia", cia(kart)); put(N + "roms/a/b/c/0004000000033500 The Legend of Zelda Ocarina of Time 3D (CTR-P-AQEE) (U).cxi", cxi(0x0004000000033500ULL));
    put(R + "3ds/Demo_One.cci", cci(0x0004000200000100ULL)); put("sdmc:/cias/Kirby - Triple Deluxe (USA).cia", cia(0x000400000010BF00ULL));
    put(N + "games/0004000000099900/Only Here [0004000000099900].3ds", cci(0x0004000000099900ULL)); put(N + "games/0004000000030800/Mario Kart 7 [0004000000030800].3ds", cci(kart));
    std::string names; bool mine = true;
    for (const auto& r : retro::scan(sys)) { names += r.title + "|"; mine = mine && retro::pageOfRomPath(r.path) == 21; if (r.title == "Mario Kart 7") check(r.path == R + "Nintendo 3DS/Mario Kart 7 (USA).3ds", "the owner's copy, not the one made from it"); }
    check(names == "Demo One|Kirby - Triple Deluxe|Mario Kart 7|Only Here|The Legend of Zelda Ocarina of Time 3D|", names);
    check(mine && retro::pageOfRomPath(R + "nds/a.nds") == 19 && retro::pageOfRomPath(R + "gba/a.gba") == 12, "its tab");
    check(romplace::ctrTitle(R + "Nintendo 3DS/model.3ds") == 0 && romplace::ctrTitle("none.cia") == 0, "not a 3DS file");
    for (const char* p : {"Mario Kart 7 (USA).3ds", "0004000000033500 The Legend of Zelda Ocarina of Time 3D (CTR-P-AQEE) (U).cxi", "Kirby - Triple Deluxe (USA).cia"}) {
        const auto m = retro::thumbnailMatches(R + "Nintendo 3DS/" + p, {}, retro::ThumbKind::Box, 1, true);
        check(!m.empty(), m.empty() ? std::string("no cover: ") + p : retro::thumbnailUrl(m[0], retro::ThumbKind::Box));
    }
    // the program
    const auto w = retro::wantedCore(sys, "x");
    check(retro::coreFor(sys, "x.3ds").empty() && w.file == "toronja" && w.sha256.size() == 64 && w.path == retro::kToronja, "offered");
    put(retro::kToronja);
    check(retro::coreFor(sys, "x.3ds") == retro::kToronja && retro::isEmulator(retro::kToronja) && retro::isToronja("sdmc:/switch/Toronja-Loader.nro") && !retro::isToronja("sdmc:/switch/toronja-link.nro") && retro::portPage(retro::kToronja) == 21 && retro::portPage("sdmc:/switch/toronja-link.nro") == -1, "found");
    const std::string list = N + "folders.txt";
    retro::tellToronja(); check(all(list) == "folder = /roms/Nintendo 3DS\n", "its folders, a new list");
    put(list, "# mine\nfolder = usb:/3ds\nfolder = /ROMS/nintendo 3ds/"); const std::string was = all(list); retro::tellToronja(); check(all(list) == was, "there already");
    put(list, "/mine"); retro::tellToronja(); retro::tellToronja(); check(all(list) == "/mine\nfolder = /roms/Nintendo 3DS\n", "added once");
    // the newest: a list, with preliminary ones
    const auto rel = [](const std::string& tag, const std::string& more, const std::string& end = "-switch.zip") {
        return R"({"tag_name":"v)" + tag + R"(",)" + more + R"("assets":[{"name":"t-switch2.zip","browser_download_url":"https://x/two"},{"name":"t)" + end + R"(","browser_download_url":"https://x/)" + tag + R"("}]})"; };
    const std::string json = "[" + rel("0.4.9", "\"draft\":true,") + "," + rel("0.4.8", "", "-windows.zip") + "," + rel("0.2.1", "\"prerelease\":false,") + "," + rel("0.4.10", "\"prerelease\":true,") + "," + rel("0.4.6", "\"prerelease\":true,") + "]";
    hbupdate::ReleaseFile f; hbupdate::Offer o; const hbupdate::Installed app{retro::kToronja, "Toronja Loader", "0.4.6"};
    const std::string repo = hbupdate::knownRepo(app.name);
    check(repo == w.repo && hbupdate::releasesUrl(repo).ends_with("/toronja-loader/releases?per_page=10") && hbupdate::releasesUrl("Olmectron/cachalote").ends_with("/releases/latest"), "where it asks");
    check(hbupdate::releaseFile(json, w.suffix, f) && f.url == "https://x/0.4.10", "the highest version, " + f.url);
    check(hbupdate::githubOffer(json, repo, app, 1, o) && o.latest == "0.4.10" && o.url == "https://x/0.4.10" && o.zipEntry == w.entry && hbupdate::isNewer(o.latest, app.version), "its update");
    check(!hbupdate::releaseFile("[]", w.suffix, f) && !hbupdate::githubOffer("[]", repo, app, 1, o) && !hbupdate::releaseFile("[1,{}]", w.suffix, f), "no answer");
    std::puts(bad ? "FAILED" : "3DS OK");
    return bad != 0;
}
