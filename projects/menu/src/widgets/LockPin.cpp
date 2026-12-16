#include "widgets/LockPin.hpp"
#include "core/DebugLog.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#ifdef SWITCHU_MENU
#include <switch.h>
#include <switchu/sd_commit.hpp>
#endif

namespace lockpin {
namespace {

std::string digest(const std::string& pin) {
#ifdef SWITCHU_MENU
    const std::string data = "prisma-lock-pin:" + pin;
    unsigned char d[32];
    sha256CalculateHash(d, data.data(), data.size());
    char hex[65] = {};
    for (int i = 0; i < 32; ++i)
        std::snprintf(hex + i * 2, 3, "%02x", d[i]);
    return std::string(hex, 64);
#else
    (void)pin;
    return {};
#endif
}

bool readStored(std::size_t& length, std::string& hash) {
    std::ifstream in(kPath);
    if (!in)
        return false;
    in >> length >> hash;
    return hash.size() == 64 && length >= kMin && length <= kMax;
}

void commit(const char* why) {
#ifdef SWITCHU_MENU
    switchu::commitSdCard(why);
#else
    (void)why;
#endif
}

} // namespace

std::size_t storedLength() {
    std::size_t n = 0;
    std::string h;
    return readStored(n, h) ? n : 0;
}

bool check(const std::string& pin) {
    std::size_t n = 0;
    std::string h;
    return readStored(n, h) && n == pin.size() && digest(pin) == h;
}

bool save(const std::string& pin) {
    std::error_code ec;
    if (pin.empty()) {
        std::filesystem::remove(kPath, ec);
        commit("lock pin removed");
        DebugLog::log("[lock] PIN removed");
        return storedLength() == 0;
    }
    if (pin.size() < kMin || pin.size() > kMax || pin.find_first_not_of("0123456789") != std::string::npos)
        return false;
    const std::string tmp = std::string(kPath) + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << pin.size() << ' ' << digest(pin) << '\n';
        if (!out.flush())
            return false;
    }
    std::filesystem::remove(kPath, ec); // FAT: a rename does not replace
    std::filesystem::rename(tmp, kPath, ec);
    commit("lock pin saved");
    const bool ok = !ec && check(pin);
    DebugLog::log("[lock] PIN saved: %s", ok ? "ok" : "FAILED");
    return ok;
}

} // namespace lockpin
