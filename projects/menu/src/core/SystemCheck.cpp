#include "core/SystemCheck.hpp"
#include <filesystem>
#include <system_error>

namespace syscheck {
namespace fs = std::filesystem;

namespace {
// Atmosphère, and the last firmware its notes give. In between two of them, the
// next one counts: better to say nothing than to say something that is not so.
constexpr struct { Version ams, last; } kReleased[] = {
    {{1, 9, 1}, {20, 1, 0}},  {{1, 11, 0}, {22, 0, 0}}, {{1, 11, 2}, {22, 5, 0}},
    {{1, 12, 0}, {23, 0, 1}}, {{1, 12, 2}, {23, 5, 0}}, {{1, 12, 3}, {23, 6, 0}},
};

bool fileThere(const std::string& path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec) && fs::file_size(path, ec) > 0;
}

bool hasAnything(const std::string& folder) {
    std::error_code ec;
    fs::directory_iterator it(folder, ec);
    return !ec && it != fs::directory_iterator();
}
} // namespace

std::string Version::text() const { return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(micro); }

Version lastFirmwareFor(const Version& atmosphere) {
    if (atmosphere.known())
        for (const auto& r : kReleased)
            if (compare(atmosphere, r.ams) <= 0) return r.last;
    return {};
}

bool firmwareTooNew(const Version& atmosphere, const Version& firmware) {
    const Version last = lastFirmwareFor(atmosphere);
    return last.known() && firmware.known() && compare(firmware, last) > 0;
}

Patches patches(const std::string& root) {
    const std::string module = root + "/atmosphere/contents/420000000000000B";
    std::error_code ec;
    if (fileThere(module + "/exefs.nsp") && fs::exists(module + "/flags/boot2.flag", ec)) return Patches::Module; // the flag is empty
    if (hasAnything(root + "/atmosphere/exefs_patches/es_patches")) return Patches::Files;
    return fileThere(module + "/exefs.nsp") ? Patches::Off : Patches::None;
}

bool hasKeys(const std::string& root) {
    for (const char* p : {"/switch/prod.keys", "/prod.keys", "/switch/keys.txt"}) // as cart_install.cpp in the daemon
        if (fileThere(root + p)) return true;
    return false;
}

} // namespace syscheck
