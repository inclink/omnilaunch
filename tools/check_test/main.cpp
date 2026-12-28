// core/SystemCheck on the PC, with a card made here.
#include "core/SystemCheck.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
using namespace syscheck; namespace fs = std::filesystem; static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("!! line %d: %s\n", __LINE__, #x); } } while (0)
static void put(const std::string& p, const char* what) { fs::create_directories(fs::path(p).parent_path()); std::ofstream(p) << what; }
int main(int, char** v) {
    const std::string card = v[1]; fs::remove_all(card); fs::create_directories(card);
    CHECK(!firmwareTooNew({1, 12, 2}, {22, 5, 0})); // the owner's
    CHECK(!firmwareTooNew({1, 12, 2}, {23, 5, 0})); CHECK(firmwareTooNew({1, 12, 2}, {23, 6, 0})); CHECK(!firmwareTooNew({1, 12, 3}, {23, 6, 0}));
    CHECK(!firmwareTooNew({1, 12, 4}, {24, 0, 0})); CHECK(!firmwareTooNew({}, {23, 6, 0})); CHECK(!firmwareTooNew({1, 12, 2}, {}));
    CHECK(firmwareTooNew({1, 11, 0}, {22, 5, 0})); CHECK(!firmwareTooNew({1, 11, 1}, {22, 5, 0})); // in between: not said
    CHECK(lastFirmwareFor({1, 12, 2}).text() == "23.5.0");
    CHECK(patches(card) == Patches::None); CHECK(!hasKeys(card));
    const std::string m = card + "/atmosphere/contents/420000000000000B";
    put(m + "/exefs.nsp", "x"); CHECK(patches(card) == Patches::Off && !patched(patches(card)));
    put(m + "/flags/boot2.flag", ""); CHECK(patches(card) == Patches::Module);
    fs::remove_all(m); fs::create_directories(card + "/atmosphere/exefs_patches/es_patches"); CHECK(patches(card) == Patches::None);
    put(card + "/atmosphere/exefs_patches/es_patches/a.ips", "x"); CHECK(patched(patches(card)));
    put(card + "/switch/prod.keys", ""); CHECK(!hasKeys(card)); put(card + "/switch/prod.keys", "header_key = 1"); CHECK(hasKeys(card));
    std::puts(bad ? "FAILED" : "all good"); return bad;
}
