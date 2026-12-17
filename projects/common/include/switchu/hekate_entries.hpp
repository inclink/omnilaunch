#pragma once
// Which number Hekate gives an entry of bootloader/ini, for a restart straight
// into it. It reads every *.ini of that folder in ASCII order and counts the
// [sections], except [config], from 1 (ini_parse and _auto_launch, v6.5.6).
// A wrong number would start something else (Android, for one): any doubt is a
// 0. Pure std code, tested in tools/usbmodule/test.sh.
#include <algorithm>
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

/// What an entry of hekate_ipl.ini with this package3 looks like: the console's
/// usual start has to go through the file that would be replaced.
inline bool usesPackage3(const std::string& ipl) {
    return ipl.find("=atmosphere/package3\r") != std::string::npos || ipl.find("=atmosphere/package3\n") != std::string::npos;
}

} // namespace switchu::hekate_entries
