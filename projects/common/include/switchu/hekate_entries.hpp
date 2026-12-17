#pragma once
// Which number Hekate gives an entry of bootloader/ini, for a restart straight
// into it. It reads every *.ini of that folder in ASCII order and counts the
// [sections], except [config], from 1 (ini_parse and _auto_launch, v6.5.6).
// A wrong number would start something else (Android, for one): any doubt is a
// 0. Pure std code, tested in tools/usbmodule/test.sh.
#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace switchu::hekate_entries {

struct File {
    std::string name, text;
};

/// 0 when it is not there, is there twice, or cannot be counted for sure.
inline int numberOf(std::vector<File> files, const std::string& entry) {
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.name < b.name; });
    int number = 0, found = 0;
    for (const auto& file : files) {
        std::size_t at = 0;
        while (at < file.text.size()) {
            std::size_t end = file.text.find('\n', at);
            if (end == std::string::npos) end = file.text.size();
            std::string line = file.text.substr(at, end - at);
            at = end + 1;
            line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
            if (line.size() > 500 || line.find('\0') != std::string::npos)
                return 0; // Hekate cuts lines at 511
            if (line.size() < 2 || line[0] != '[')
                continue;
            const std::string name = line.substr(1, line.find(']') == std::string::npos ? std::string::npos
                                                                                        : line.find(']') - 1);
            if (name == "config")
                continue;
            ++number;
            if (name == entry) {
                if (found) return 0;
                found = number;
            }
        }
    }
    return found;
}

/// The entry Hekate starts by itself and the package3 it names, inside
/// hekate_ipl.ini.
struct Usual {
    std::string path;                    // "atmosphere/package3"
    std::size_t at = 0;                  // where that is in the text
};
/// False when it is not plainly one custom-firmware entry with one package3:
/// the menu, an entry of bootloader/ini, stock, a payload...
inline bool usualEntry(const std::string& ipl, Usual& out) {
    int section = -1, autoboot = 0, list = 0, found = 0;
    bool stock = false;
    for (std::size_t at = 0; at < ipl.size();) {
        std::size_t end = ipl.find('\n', at);
        if (end == std::string::npos) end = ipl.size();
        const std::size_t start = at;
        std::string line = ipl.substr(at, end - at);
        at = end + 1;
        if (line.size() > 500 || line.find('\0') != std::string::npos) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find('\r') != std::string::npos) return false;
        if (line.size() >= 2 && line[0] == '[') {
            ++section;
            if ((line == "[config]") != (section == 0)) return false; // once, and first
            continue;
        }
        const std::size_t eq = line.find('=');
        if (section < 0 || eq == std::string::npos || line[0] == '#' || line[0] == '{') continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        if (section == 0) {
            if (key == "autoboot") autoboot = std::atoi(value.c_str());
            else if (key == "autoboot_list") list = std::atoi(value.c_str());
        } else if (section == autoboot) {
            if (key == "pkg3" || key == "fss0") {
                ++found;
                out.path = value;
                out.at = start + eq + 1;
            } else if (key == "stock") {
                stock = std::atoi(value.c_str()) != 0;
            }
        }
    }
    return autoboot >= 1 && list == 0 && found == 1 && !stock;
}

} // namespace switchu::hekate_entries
