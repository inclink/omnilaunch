#include "core/HekateSetup.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>
#ifdef SWITCHU_MENU
#include <switchu/sd_commit.hpp>
#endif

namespace hekset {
namespace {
namespace fs = std::filesystem;
constexpr const char* kIpl = "bootloader/hekate_ipl.ini";
constexpr const char* kBackup = "bootloader/hekate_ipl.ini.prisma-directo-respaldo";
constexpr const char* kOwnEntry = "Prisma HOME"; // in our file, only with loneFusee()
constexpr const char* kBefore = "config/OmniLaunch/hekate_direct.ini"; // as it was when it was turned off here

bool commit() {
#ifdef SWITCHU_MENU
    return switchu::commitSdCard("hekate setup");
#else
    return true;
#endif
}

bool read(const std::string& path, std::string& out) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || size > (1u << 20)) return false;
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return !f.bad() && out.size() == size;
}

// Whole and read back before it takes the name.
bool write(const std::string& path, const std::string& text) {
    const std::string fresh = path + ".nuevo";
    std::string back;
    {
        std::ofstream f(fresh, std::ios::binary | std::ios::trunc);
        f.write(text.data(), static_cast<std::streamsize>(text.size()));
        f.close();
        if (f.fail()) { std::remove(fresh.c_str()); return false; }
    }
    if (!commit() || !read(fresh, back) || back != text) {
        std::remove(fresh.c_str());
        return false;
    }
    std::remove(path.c_str()); // the card's rename does not replace
    return std::rename(fresh.c_str(), path.c_str()) == 0 && commit();
}

// The same length: only the bytes that change, so the file is never away.
bool overwrite(const std::string& path, const std::string& was, const std::string& now) {
    std::FILE* f = std::fopen(path.c_str(), "r+b");
    if (!f) return false;
    bool ok = true;
    for (std::size_t i = 0; ok && i < now.size(); ++i)
        if (was[i] != now[i])
            ok = std::fseek(f, static_cast<long>(i), SEEK_SET) == 0 && std::fputc(now[i], f) != EOF;
    ok = std::fclose(f) == 0 && ok;
    std::string back;
    return commit() && ok && read(path, back) && back == now;
}

// A power cut while hekate_ipl.ini was being replaced: the whole new one is beside it.
void heal(const std::string& root) {
    std::error_code ec;
    std::string text;
    if (fs::exists(root + kIpl, ec) || ec) return;
    if (read(root + kIpl + std::string(".nuevo"), text) && !text.empty() && read(root + kBackup, text) && !text.empty())
        write(root + kIpl, text); // the copy is the one known to be good
}

std::uint32_t wordAt(const std::string& data, std::size_t at) {
    std::uint32_t v = 0;
    if (data.size() >= at + 4)
        for (int i = 3; i >= 0; --i) v = (v << 8) | static_cast<unsigned char>(data[at + static_cast<std::size_t>(i)]);
    return v;
}
bool isHekate(const std::string& path) {
    std::string data;
    return read(path, data) && data.size() <= 0x30000 && wordAt(data, 0x118) == 0x43544349;
}

struct Line { std::size_t at = 0, valueAt = 0; std::string section, key, value; bool head = false; };
// Every line as Hekate's ini_parse sees it. False for what it would cut or read in another way.
bool lines(const std::string& text, std::vector<Line>& out) {
    std::string section;
    for (std::size_t at = 0; at < text.size();) {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        const std::size_t start = at;
        at = end + 1;
        if (line.size() > 500 || line.find('\0') != std::string::npos) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find('\r') != std::string::npos) return false;
        if (line.size() >= 2 && line[0] == '[') {
            const std::size_t close = line.find(']');
            if (close == std::string::npos) return false;
            section = line.substr(1, close - 1);
            out.push_back({start, at, section, {}, {}, true});
            continue;
        }
        const std::size_t eq = line.find('=');
        if (section.empty() || eq == std::string::npos || line[0] == '#' || line[0] == '{' || line[0] == ';') continue;
        out.push_back({start, start + eq + 1, section, line.substr(0, eq), line.substr(eq + 1), false});
    }
    return true;
}

struct Now { int autoboot = 0, list = 0; bool good = false; };
Now nowOf(const std::vector<Line>& all) {
    Now n;
    int autoboots = 0, lists = 0, heads = 0;
    for (const auto& l : all) {
        if (l.head) { heads += l.section == "config"; continue; }
        if (l.section != "config") continue;
        if (l.key == "autoboot") { n.autoboot = std::atoi(l.value.c_str()); ++autoboots; }
        if (l.key == "autoboot_list") { n.list = std::atoi(l.value.c_str()); ++lists; }
    }
    n.good = heads == 1 && !all.empty() && all[0].head && all[0].section == "config" && autoboots < 2 && lists < 2;
    return n;
}

bool emummcEnabled(const std::string& root) {
    std::string text;
    std::vector<Line> all;
    if (!read(root + "emuMMC/emummc.ini", text) || !lines(text, all)) return false;
    for (const auto& l : all)
        if (l.section == "emummc" && l.key == "enabled") return std::atoi(l.value.c_str()) != 0;
    return false;
}

struct Entry { std::string name, payload; bool cfw = false, stock = false, other = false, force = false, off = false; };
std::vector<Entry> entriesOf(const std::vector<Line>& all) {
    std::vector<Entry> entries;
    for (const auto& l : all) {
        if (l.head) { entries.push_back({l.section, {}}); continue; }
        Entry& e = entries.back();
        const bool on = std::atoi(l.value.c_str()) != 0;
        if (l.key == "pkg3" || l.key == "fss0") e.cfw = true;
        else if (l.key == "payload") {
            e.payload = l.value;
            (l.value.find("fusee") != std::string::npos ? e.cfw : e.other) = true;
        }
        else if (l.key == "l4t") e.other = true;
        else if (l.key == "stock") e.stock = on;
        else if (l.key == "emummcforce") e.force = on;
        else if (l.key == "emummc_force_disable") e.off = on;
    }
    return entries;
}

// The only entry that starts the console as it is now; 0 with none or several.
int usual(const std::vector<Line>& all, bool emummc, bool emummcOn, std::string& name) {
    const std::vector<Entry> entries = entriesOf(all);
    int found = 0;
    for (std::size_t i = 1; i < entries.size(); ++i) {
        const Entry& e = entries[i];
        const bool startsEmummc = e.force || (emummcOn && !e.off);
        if (!e.cfw || e.stock || e.other || startsEmummc != emummc) continue;
        if (found) { name.clear(); return 0; }
        found = static_cast<int>(i);
        name = e.name;
    }
    return found;
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The entries of bootloader/ini as Hekate counts them, from 1. False when that is not certain.
bool listed(const std::string& root, std::vector<Entry>& out) {
    std::vector<std::string> names;
    std::error_code ec;
    out.assign(1, {});
    for (auto it = fs::directory_iterator(root + "bootloader/ini", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name[0] != '.' && lower(it->path().extension().string()) == ".ini" && !it->is_directory(ec)) names.push_back(name);
    }
    if (ec) return false;
    std::sort(names.begin(), names.end());
    for (const auto& name : names) {
        std::string text;
        std::vector<Line> all;
        if (!read(root + "bootloader/ini/" + name, text) || !lines(text, all)) return false;
        for (auto& e : entriesOf(all))
            if (e.name != "config") out.push_back(std::move(e));
    }
    return true;
}

// 5.5.2: Hekate starts by itself with one of our two programs, which open Hekate
// again: the console never gets past them. (Options > Auto Boot offers them.)
bool goesRound(const std::string& root, const std::string& ipl) {
    std::vector<Line> all;
    if (!lines(ipl, all)) return false;
    const Now n = nowOf(all);
    if (!n.good || n.autoboot <= 0) return false;
    std::vector<Entry> entries = entriesOf(all);
    if (n.list && !listed(root, entries)) return false;
    const auto at = static_cast<std::size_t>(n.autoboot);
    return at < entries.size() && entries[at].payload.find(std::string(kFolder) + "/prisma-o") != std::string::npos;
}

// The console whose owner opens Atmosphere from Hekate's Payloads: no entry of
// hekate_ipl.ini starts it, and there is one fusee and no other.
std::string loneFusee(const std::string& root) {
    std::string ipl, found;
    std::vector<Line> all;
    if (!read(root + kIpl, ipl) || !lines(ipl, all) || !nowOf(all).good) return {};
    for (const auto& e : entriesOf(all))
        if (e.cfw && !e.stock) return {};
    std::error_code ec;
    for (auto it = fs::directory_iterator(root + "bootloader/payloads", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name[0] == '.' || lower(it->path().extension().string()) != ".bin" || lower(name).find("fusee") == std::string::npos) continue;
        if (!found.empty()) return {};
        found = name;
    }
    return ec ? std::string() : found;
}

// The number of the entry that opens it (kOwnEntry, in our file); 0 when it is not there.
int fuseeEntry(const std::string& root, bool emummc, std::string& name) {
    const std::string fusee = loneFusee(root);
    std::vector<Entry> entries;
    if (fusee.empty() || emummcEnabled(root) != emummc || !listed(root, entries)) return 0;
    int found = 0;
    for (std::size_t i = 1; i < entries.size(); ++i)
        if (entries[i].name == kOwnEntry && entries[i].payload == "bootloader/payloads/" + fusee) {
            if (found) return 0;
            found = static_cast<int>(i);
        }
    if (found) name = fusee;
    return found;
}

// hekate_ipl.ini from `ipl` to `to`, with a copy kept first.
std::string replaceIpl(const std::string& root, const std::string& ipl, const std::string& to) {
    if (!write(root + kBackup, ipl)) return "write";
    if (to.size() == ipl.size() ? overwrite(root + kIpl, ipl, to) : write(root + kIpl, to)) return "";
    std::string now;
    if (!read(root + kIpl, now) || now != ipl) write(root + kIpl, ipl);
    return "write";
}
} // namespace

std::string withAutoboot(const std::string& ipl, int entry, int list) {
    std::vector<Line> all;
    if (!lines(ipl, all) || !nowOf(all).good || entry < 0 || list < 0) return {};
    std::string out = ipl;
    const std::string eol = ipl.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    const std::string keys[] = {"autoboot_list", "autoboot"};
    const int values[] = {list, entry};
    for (int k = 0; k < 2; ++k) {
        all.clear();
        lines(out, all);
        const Line* have = nullptr;
        for (const auto& l : all)
            if (!l.head && l.section == "config" && l.key == keys[k]) have = &l;
        if (have) out.replace(have->valueAt, have->value.size(), std::to_string(values[k]));
        else if (values[k] != 0) {
            std::size_t at = all[0].valueAt; // right after [config]
            if (at > out.size()) { out += eol; at = out.size(); }
            out.insert(at, keys[k] + "=" + std::to_string(values[k]) + eol);
        }
    }
    all.clear();
    if (!lines(out, all)) return {};
    const Now n = nowOf(all);
    return n.good && n.autoboot == entry && n.list == list ? out : std::string();
}

std::string placeEntries(const std::string& root, bool spanish) {
    std::error_code ec;
    heal(root);
    if (!fs::is_regular_file(root + kIpl, ec) || (!isHekate(root + "bootloader/update.bin") && !isHekate(root + "payload.bin")))
        return "hekate";
    // Another file after ours would change its numbers, and Hekate may start by one of them.
    const std::string mine = fs::path(kIni).filename().string();
    fs::create_directories(root + "bootloader/ini", ec);
    fs::create_directories(root + kFolder, ec);
    for (auto it = fs::directory_iterator(root + "bootloader/ini", ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        if (it->path().extension() == ".ini" && it->path().filename().string() > mine) return "order";
    if (ec) return "write";
    // The programs first: an entry never names one that is not whole.
    for (const char* name : {"prisma-off.bin", "prisma-on.bin"}) {
        std::string fresh, have;
        if (!read(root + "switch/OmniLaunch/bin/" + name, fresh) || fresh.size() < 0x1000 || wordAt(fresh, 0x118) != 0x4D535250 ||
            fresh.compare(fresh.size() - 8, 8, "PRISMFIN") != 0)
            return "files";
        const std::string to = root + kFolder + "/" + name;
        if ((!read(to, have) || have != fresh) && !write(to, fresh)) return "write";
    }
    // The last of the three: the other two keep their numbers.
    const std::string fusee = loneFusee(root);
    const std::string start = fusee.empty() ? std::string() : std::string("\r\n[") + kOwnEntry + "]\r\npayload=bootloader/payloads/" + fusee + "\r\n";
    const std::string text = std::string("[") + (spanish ? "CFW sin Prisma HOME" : "CFW without Prisma HOME") + "]\r\npayload=" + kFolder +
                             "/prisma-off.bin\r\n\r\n[" + (spanish ? "Volver a Prisma HOME" : "Back to Prisma HOME") + "]\r\npayload=" + kFolder + "/prisma-on.bin\r\n" + start;
    std::string have;
    return (read(root + kIni, have) && have == text) || write(root + kIni, text) ? "" : "write";
}

Direct look(const std::string& root, bool emummc) {
    Direct d;
    std::string ipl;
    std::vector<Line> all;
    heal(root);
    if (!read(root + kIpl, ipl) || !lines(ipl, all)) return d;
    const Now n = nowOf(all);
    if (!n.good) return d;
    d.state = n.autoboot > 0 && !goesRound(root, ipl) ? Direct::State::On : Direct::State::Waiting;
    if (d.state == Direct::State::Waiting) {
        std::string before;
        if (!usual(all, emummc, emummcEnabled(root), d.entry)) fuseeEntry(root, emummc, d.entry);
        d.back = read(root + kBefore, before) && withAutoboot(before, 0, 0) == ipl && !goesRound(root, before);
    }
    return d;
}

bool stopLoop(const std::string& root) {
    std::string ipl;
    if (!read(root + kIpl, ipl) || !goesRound(root, ipl)) return false;
    const std::string to = withAutoboot(ipl, 0, 0);
    return !to.empty() && replaceIpl(root, ipl, to).empty();
}

std::string setDirect(const std::string& root, bool emummc, bool on) {
    std::string ipl, before, to;
    std::vector<Line> all;
    if (!read(root + kIpl, ipl) || !lines(ipl, all) || !nowOf(all).good) return "hekate";
    const Now n = nowOf(all);
    if ((n.autoboot > 0) == on && !goesRound(root, ipl)) return "";
    if (!on) {
        to = withAutoboot(ipl, 0, 0);
        std::error_code ec;
        fs::create_directories(root + "config/OmniLaunch", ec);
        if (!to.empty() && !write(root + kBefore, ipl)) return "write";
    } else if (read(root + kBefore, before) && withAutoboot(before, 0, 0) == ipl && !goesRound(root, before)) {
        to = before; // exactly as it was, whichever entry that is
    } else {
        std::string name;
        const int entry = usual(all, emummc, emummcEnabled(root), name);
        if (entry) to = withAutoboot(ipl, entry, 0);
        else if (const int own = fuseeEntry(root, emummc, name)) to = withAutoboot(ipl, own, 1);
    }
    if (to.empty()) return "hekate";
    return replaceIpl(root, ipl, to);
}

} // namespace hekset
