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

/// The entry of hekate_ipl.ini that starts the console as it is now, for the
/// ones that wait in Hekate's menu too (130): the one that starts by itself or,
/// if it is not that one, the only custom-firmware entry of this mode (emuMMC or
/// not). `body`: its lines, to make another one like it.
/// False when there is any doubt, or when it brings a kernel or a KIP of its own,
/// which would take the place of what is inside package3.
inline bool entryInUse(const std::string& ipl, bool emummc, Usual& out, std::vector<std::string>& body) {
    struct Entry {
        Usual use;
        std::vector<std::string> body;
        int packages = 0;
        bool own = false, stock = false, other = false, force = false, off = false;
    };
    std::vector<Entry> all; // [0] is [config]
    int autoboot = 0, list = 0;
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
            if ((line == "[config]") != all.empty()) return false; // once, and first
            all.emplace_back();
            continue;
        }
        const std::size_t eq = line.find('=');
        if (all.empty() || eq == std::string::npos || line[0] == '#' || line[0] == '{' || line[0] == ';') continue;
        const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
        const bool on = std::atoi(value.c_str()) != 0;
        if (all.size() == 1) {
            if (key == "autoboot") autoboot = std::atoi(value.c_str());
            else if (key == "autoboot_list") list = std::atoi(value.c_str());
            continue;
        }
        Entry& e = all.back();
        e.body.push_back(line);
        if (key == "pkg3" || key == "fss0") {
            ++e.packages;
            e.use.path = value;
            e.use.at = start + eq + 1;
        } else if (key == "kernel" || key == "kip1" || key == "secmon" || key == "warmboot") {
            e.own = true;
        } else if (key == "payload" || key == "l4t") {
            e.other = true;
        } else if (key == "stock") {
            e.stock = on;
        } else if (key == "emummcforce") {
            e.force = on;
        } else if (key == "emummc_force_disable") {
            e.off = on;
        }
    }
    if (list != 0) return false; // it starts one of bootloader/ini
    int found = 0;
    for (int i = 1; i < static_cast<int>(all.size()); ++i) {
        const Entry& e = all[static_cast<std::size_t>(i)];
        if (e.packages == 0 || e.stock || e.other || (emummc ? e.off : e.force)) continue;
        if (i == autoboot) { found = i; break; }
        found = found ? -1 : i; // two: only the usual one, if it comes later, settles it
    }
    if (found < 1) return false;
    const Entry& e = all[static_cast<std::size_t>(found)];
    if (e.packages != 1 || e.own) return false;
    out = e.use;
    body = e.body;
    return true;
}

/// An entry like the one with those lines, with another package3. `usb3`: 0 or 1
/// to say it here; -1 to leave it as it was.
inline std::string entryLike(const std::string& name, const std::vector<std::string>& body, const std::string& package, int usb3) {
    std::string out = "[" + name + "]\r\n";
    for (const auto& line : body) {
        const std::string key = line.substr(0, line.find('='));
        if (key == "id" || (key == "usb3force" && usb3 >= 0)) continue; // an id is of one entry only
        out += (key == "pkg3" || key == "fss0" ? key + "=" + package : line) + "\r\n";
    }
    if (usb3 >= 0) out += std::string("usb3force=") + (usb3 ? "1" : "0") + "\r\n";
    return out + "\r\n";
}

} // namespace switchu::hekate_entries
