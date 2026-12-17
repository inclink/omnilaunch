// Host test of package3.hpp and hekate_entries.hpp with real files (see test.sh).
#include <switchu/hekate_entries.hpp>
#include <switchu/hekate_rtc_reason.hpp>
#include <switchu/package3.hpp>
#include <openssl/sha.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
using namespace switchu;
static void sha(void* out, const void* in, std::size_t n) { SHA256(static_cast<const unsigned char*>(in), n, static_cast<unsigned char*>(out)); }
static package3::Bytes load(const char* p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static int bad = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++bad; } } while (0)
int main(int argc, char** argv) {
    // argv: loader mitm expected.package3 base...
    const auto loader = load(argv[1]), mitm = load(argv[2]), want = load(argv[3]);
    for (int i = 4; i < argc; ++i) {
        auto d = load(argv[i]);
        const auto why = package3::putModule(d, loader, mitm, sha);
        std::printf("%s: %s\n", argv[i], why.empty() ? (d == want ? "identical" : "DIFFERENT") : why.c_str());
        CHECK(why.empty() && d == want);
    }
    auto d = want;
    CHECK(package3::putModule(d, loader, mitm, sha).empty() && d == want); // again: the same
    d = want; d.pop_back(); CHECK(!package3::putModule(d, loader, mitm, sha).empty());
    d = want; CHECK(!package3::putModule(d, mitm, loader, sha).empty()); // swapped files
    d = want; d[0x56000 + 0x3F594] ^= 1; CHECK(!package3::putModule(d, loader, mitm, sha).empty());
    for (unsigned s = 0; s < 3000; ++s) { // damaged headers: refused or harmless, never out of bounds
        std::srand(s); d = want;
        for (int k = 0; k < 3; ++k) d[std::rand() % 0x800] = static_cast<std::uint8_t>(std::rand());
        package3::putModule(d, loader, mitm, sha);
    }
    using hekate_entries::numberOf;
    const std::string mine = "[PRISMA PRUEBA]\r\npkg3=x\r\n\r\n[PRISMA ANTERIOR (RESPALDO)]\r\npkg3=y\r\n";
    CHECK(numberOf({{"zz-prisma.ini", mine}, {"android.ini", "[LineageOS]\nl4t=1\n; x\n"}}, "PRISMA PRUEBA") == 2);
    CHECK(numberOf({{"zz-prisma.ini", mine}, {"Zeta.ini", "[a]\n{cap}\n#c\n[b]\n[config]\n"}, {"android.ini", "[L]"}}, "PRISMA PRUEBA") == 4);
    CHECK(numberOf({{"zz-prisma.ini", mine}, {"a.ini", mine}}, "PRISMA PRUEBA") == 0);
    CHECK(numberOf({{"a.ini", "[x]\n"}}, "PRISMA PRUEBA") == 0);
    hekate_entries::Usual u;
    const std::string cfg = "[config]\r\nautoboot=1\r\nautoboot_list=0\r\n\r\n[CFW]\r\npkg3=atmosphere/package3\r\nx=1\r\n\r\n[STOCK]\r\npkg3=atmosphere/package3\r\nstock=1\r\n";
    CHECK(hekate_entries::usualEntry(cfg, u) && u.path == "atmosphere/package3" && cfg.compare(u.at, 19, u.path) == 0 && u.at < cfg.find("[STOCK]"));
    auto with = [&](std::string a, std::string b) { std::string c = cfg; c.replace(c.find(a), a.size(), b); return c; };
    CHECK(!hekate_entries::usualEntry(with("autoboot=1", "autoboot=0"), u));
    CHECK(!hekate_entries::usualEntry(with("autoboot=1", "autoboot=2"), u)); // stock
    CHECK(!hekate_entries::usualEntry(with("autoboot=1", "autoboot=3"), u));
    CHECK(!hekate_entries::usualEntry(with("autoboot_list=0", "autoboot_list=1"), u));
    CHECK(!hekate_entries::usualEntry(with("pkg3=", "payload="), u));
    CHECK(!hekate_entries::usualEntry(with("[config]", "[a]\r\n[config]"), u));
    // As Hekate takes it apart: reason:4, idx:4, list:1, from two 6-bit halves.
    for (int n = 1; n <= 15; ++n) {
        const unsigned r = hekate_rtc::reasonForListEntry(n), back = (r & 0x3F) | (((r >> 6) & 0x3F) << 6);
        CHECK((back & 15) == 1 && ((back >> 4) & 15) == unsigned(n) && ((back >> 8) & 1) == 1 && (back >> 9) == 0);
    }
    std::puts(bad ? "FAILED" : "all OK");
    return bad != 0;
}
