// ROMs that arrive are told apart by what is inside and go to their folder.
#include "cards/RomPlace.hpp"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
namespace fs = std::filesystem;
int bad = 0;
void check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "ok " : "BAD", what.c_str()); bad += !ok; }
int main(int, char** argv) {
    const std::string in = std::string(argv[1]) + "/in", roms = std::string(argv[1]) + "/roms";
    std::vector<std::string> files;
    for (const auto& e : fs::directory_iterator(in)) files.push_back(e.path().string());
    fs::create_directories(roms + "/sfc"); // the owner's own name for SNES
    fs::create_directories(roms + "/nds");
    std::ofstream(roms + "/nds/Same.nds") << "mine";
    fs::create_directories(roms + "/../vista"); std::ofstream(roms + "/../vista/Same.vpk") << "mine";
    const auto moved = romplace::place(files, roms, roms + "/../vista");
    std::map<std::string, std::string> want; // name -> place, "" stays
    std::ifstream list(std::string(argv[1]) + "/want.txt");
    for (std::string l; std::getline(list, l);) want[l.substr(0, l.find('|'))] = l.substr(l.find('|') + 1);
    std::size_t expected = 0;
    for (const auto& [name, to] : want) {
        expected += !to.empty();
        check(to.empty() ? fs::exists(in + "/" + name) : fs::exists(roms + "/" + to) && !fs::exists(in + "/" + name), name + " -> " + (to.empty() ? "(stays)" : to));
    }
    check(moved.size() == expected, "counted " + std::to_string(moved.size()));
    std::string mine; std::ifstream(roms + "/nds/Same.nds") >> mine;
    check(mine == "mine", "what was there is not touched");
    // the sweep, once
    const std::string dl = std::string(argv[1]) + "/dl", mark = std::string(argv[1]) + "/mark.txt";
    fs::create_directories(dl);
    std::ofstream(dl + "/Old.gba") << "x"; std::ofstream(dl + "/note.txt") << "x";
    check(romplace::sweepOnce(dl, mark, roms) == 1 && fs::exists(roms + "/gba/Old.gba") && fs::exists(dl + "/note.txt"), "old ones");
    std::ofstream(dl + "/New.gba") << "x";
    check(romplace::sweepOnce(dl, mark, roms) == 0 && fs::exists(dl + "/New.gba"), "only once");
    std::puts(bad ? "FAILED" : "ROM PLACE OK");
    return bad != 0;
}
