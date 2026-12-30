#include "core/VitaGames.hpp"
#include <zlib.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>

namespace vita {
namespace fs = std::filesystem;
namespace {

struct File {
    std::FILE* f;
    long long size = 0;
    explicit File(const std::string& p) : f(std::fopen(p.c_str(), "rb")) {
        if (f && std::fseek(f, 0, SEEK_END) == 0) size = static_cast<long long>(std::ftell(f));
    }
    ~File() { if (f) std::fclose(f); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    std::string at(long long from, std::size_t n) {
        if (!f || from < 0 || from >= size || std::fseek(f, static_cast<long>(from), SEEK_SET) != 0) return {};
        std::string out(static_cast<std::size_t>(std::min<long long>(static_cast<long long>(n), size - from)), '\0');
        out.resize(std::fread(out.data(), 1, out.size(), f));
        return out;
    }
};

std::uint64_t number(const std::string& s, std::size_t at, int bytes, bool big = false) {
    if (at + static_cast<std::size_t>(bytes) > s.size()) return 0;
    std::uint64_t v = 0;
    for (int i = 0; i < bytes; ++i)
        v = v << 8 | static_cast<unsigned char>(s[at + static_cast<std::size_t>(big ? i : bytes - 1 - i)]);
    return v;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string endingOf(const std::string& p) { return lower(fs::path(p).extension().string()); }

// PCSE00000: four letters and five digits.
bool isTitleId(const std::string& s) {
    if (s.size() != 9) return false;
    for (std::size_t i = 0; i < 9; ++i)
        if (i < 4 ? !std::isupper(static_cast<unsigned char>(s[i])) : !std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    return true;
}

constexpr std::size_t kMost = 6u * 1024 * 1024; // of a picture or a param.sfo

// One file out of a .vpk or .zip, both deflated or as they are.
std::string unpack(File& f, const std::string& dir, std::size_t e) {
    const auto how = number(dir, e + 10, 2), packed = number(dir, e + 20, 4), whole = number(dir, e + 24, 4), local = number(dir, e + 42, 4);
    if (packed == 0 || whole == 0 || packed > kMost || whole > kMost || (how != 0 && how != 8)) return {};
    const std::string head = f.at(static_cast<long long>(local), 30);
    if (head.size() < 30 || head.compare(0, 4, "PK\x03\x04") != 0) return {};
    const std::string in = f.at(static_cast<long long>(local + 30 + number(head, 26, 2) + number(head, 28, 2)), packed);
    if (in.size() != packed) return {};
    if (how == 0) return in;
    std::string out(whole, '\0');
    z_stream z{};
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK) return {};
    z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(in.data()));
    z.avail_in = static_cast<uInt>(in.size());
    z.next_out = reinterpret_cast<Bytef*>(out.data());
    z.avail_out = static_cast<uInt>(out.size());
    const int rc = inflate(&z, Z_FINISH);
    const auto got = z.total_out;
    inflateEnd(&z);
    return rc == Z_STREAM_END && got == whole ? out : std::string();
}

struct Inside { std::string sfo, icon; bool pkg = false, licence = false; };

Inside lookInZip(const std::string& path) {
    Inside out;
    File f(path);
    const long long tailAt = std::max<long long>(0, f.size - 65557);
    const std::string tail = f.at(tailAt, 65557);
    const std::size_t end = tail.rfind("PK\x05\x06");
    if (end == std::string::npos || end + 22 > tail.size()) return out;
    const auto count = number(tail, end + 10, 2), size = number(tail, end + 12, 4), at = number(tail, end + 16, 4);
    if (size > 24u * 1024 * 1024) return out;
    const std::string dir = f.at(static_cast<long long>(at), size);
    // The nearest to the top: a dump may carry others deeper.
    std::size_t sfoAt = 0, sfoLen = ~std::size_t{0}, iconAt = 0, iconLen = ~std::size_t{0};
    const auto endsIn = [](const std::string& name, const char* what) {
        const std::size_t n = std::strlen(what);
        return name.size() >= n && name.compare(name.size() - n, n, what) == 0 && (name.size() == n || name[name.size() - n - 1] == '/');
    };
    std::size_t e = 0;
    for (std::uint64_t i = 0; i < count && e + 46 <= dir.size() && dir.compare(e, 4, "PK\x01\x02") == 0; ++i) {
        const std::size_t len = number(dir, e + 28, 2);
        if (e + 46 + len > dir.size()) break;
        const std::string name = lower(dir.substr(e + 46, len));
        if (endsIn(name, "sce_sys/param.sfo") && len < sfoLen) { sfoAt = e; sfoLen = len; }
        if (endsIn(name, "sce_sys/icon0.png") && len < iconLen) { iconAt = e; iconLen = len; }
        if (endingOf(name) == ".pkg") out.pkg = true;
        if (endsIn(name, "work.bin") || endingOf(name) == ".rif") out.licence = true;
        e += 46 + len + number(dir, e + 30, 2) + number(dir, e + 32, 2);
    }
    if (sfoLen != ~std::size_t{0}) out.sfo = unpack(f, dir, sfoAt);
    if (iconLen != ~std::size_t{0}) out.icon = unpack(f, dir, iconAt);
    return out;
}

// A .pkg says whose it is in the clear, and carries its param.sfo in the clear too.
bool lookInPkg(const std::string& path, std::string& titleId, std::string& sfo) {
    File f(path);
    const std::string head = f.at(0, 0x100);
    if (head.size() < 0x100 || head.compare(0, 4, "\x7FPKG") != 0) return false;
    titleId = head.substr(0x37, 9);
    if (titleId.rfind("PCS", 0) != 0 || !isTitleId(titleId)) return false; // of another console
    long long at = static_cast<long long>(number(head, 8, 4, true));
    const auto items = std::min<std::uint64_t>(number(head, 12, 4, true), 64);
    for (std::uint64_t i = 0; i < items; ++i) {
        const std::string h = f.at(at, 16);
        if (h.size() < 16) break;
        const auto type = number(h, 0, 4, true), size = number(h, 4, 4, true);
        if (type == 14) {
            const auto from = number(h, 8, 4, true), bytes = number(h, 12, 4, true);
            if (bytes > 0 && bytes < 65536) sfo = f.at(static_cast<long long>(from), bytes);
            break;
        }
        at += 8 + static_cast<long long>(size);
    }
    return true;
}

std::string wholeFile(const std::string& path) {
    File f(path);
    return f.size > 0 && f.size <= static_cast<long long>(kMost) ? f.at(0, static_cast<std::size_t>(f.size)) : std::string();
}

// The names of a folder, folders and files apart.
void list(const std::string& dir, std::vector<std::string>& folders, std::vector<std::string>& files) {
    std::error_code ec;
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code kind;
        const std::string p = it->path().string();
        if (it->path().filename().string().rfind('.', 0) == 0) continue;
        (it->is_directory(kind) ? folders : files).push_back(p);
    }
}

std::uint64_t sizeOf(const std::string& p) {
    std::error_code ec;
    if (fs::is_regular_file(p, ec)) return static_cast<std::uint64_t>(fs::file_size(p, ec));
    return 0; // a folder: counting it would read all of it
}

bool named(const std::string& title, Game& g) {
    std::string t = title;
    for (char& c : t)
        if (c == '\n' || c == '\r') c = ' ';
    while (!t.empty() && t.back() == ' ') t.pop_back();
    if (t.empty()) return false;
    g.title = t;
    return true;
}

// Its icon, out of the package, once.
std::string keepIcon(const std::string& icons, const std::string& key, const std::string& png) {
    if (png.size() < 8 || png.compare(1, 3, "PNG") != 0) return {};
    std::error_code ec;
    fs::create_directories(icons, ec);
    const std::string to = icons + "/" + key + ".png";
    if (sizeOf(to) == png.size()) return to;
    std::FILE* f = std::fopen(to.c_str(), "wb");
    if (!f) return {};
    const bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
    return std::fclose(f) == 0 && ok ? to : std::string();
}

// "gd": a game. An update (gp) or an add-on (ac) has no card of its own: Vista
// shows them in its Library.
bool isGame(const std::string& sfo) {
    const std::string kind = sfoText(sfo, "CATEGORY");
    return kind.empty() || kind.rfind("gd", 0) == 0;
}

struct Finder {
    const std::string& icons;
    std::vector<Game> found;

    void package(const std::string& path, bool licenceNear) {
        const std::string ext = endingOf(path);
        Game g;
        g.file = path;
        g.bytes = sizeOf(path);
        g.title = fs::path(path).stem().string();
        if (ext == ".pkg") {
            std::string sfo;
            if (!lookInPkg(path, g.titleId, sfo) || !isGame(sfo)) return;
            (void)(named(sfoText(sfo, "TITLE"), g));
            g.licence = licenceNear;
        } else if (ext == ".vpk" || ext == ".zip") {
            const Inside in = lookInZip(path);
            if (in.sfo.empty() && ext == ".zip" && !in.pkg) return; // something else
            if (!in.sfo.empty() && !isGame(in.sfo)) return;
            g.titleId = sfoText(in.sfo, "TITLE_ID");
            if (!isTitleId(g.titleId)) g.titleId.clear();
            (void)(named(sfoText(in.sfo, "TITLE"), g));
            g.icon = keepIcon(icons, g.titleId.empty() ? std::to_string(std::hash<std::string>{}(path)) : g.titleId, in.icon);
            g.licence = !in.pkg || in.licence;
        } else if (ext != ".vci" && ext != ".7z") {
            return;
        }
        found.push_back(std::move(g));
    }

    // A dump, as NoNpDrm or FAGDec leave it, or a folder with a .pkg in it.
    bool folder(const std::string& dir) {
        const std::string sfo = wholeFile(dir + "/sce_sys/param.sfo");
        if (!sfo.empty()) {
            if (!isGame(sfo)) return true;
            Game g;
            g.file = dir;
            g.titleId = sfoText(sfo, "TITLE_ID");
            if (!isTitleId(g.titleId)) g.titleId.clear();
            g.title = fs::path(dir).filename().string();
            (void)(named(sfoText(sfo, "TITLE"), g));
            std::error_code ec;
            if (const std::string icon = dir + "/sce_sys/icon0.png"; fs::exists(icon, ec)) g.icon = icon;
            found.push_back(std::move(g));
            return true;
        }
        return false;
    }

    void look(const std::string& dir, int depth) {
        std::vector<std::string> folders, files;
        list(dir, folders, files);
        const bool licence = std::any_of(files.begin(), files.end(), [](const std::string& f) {
            const std::string n = lower(fs::path(f).filename().string());
            return endingOf(n) == ".rif" || (endingOf(n) == ".bin" && n.rfind("work", 0) == 0);
        });
        for (const auto& f : files) package(f, licence);
        for (const auto& d : folders)
            if (!folder(d) && depth > 0) look(d, depth - 1);
    }
};

std::string cfgPath(const std::string& root, std::uint64_t icon) {
    char name[24];
    std::snprintf(name, sizeof(name), "%016llx", static_cast<unsigned long long>(icon));
    return root + "/forwarders/" + name + ".cfg";
}
std::string notePath(const std::string& root) { return root + "/.prisma_game"; }

} // namespace

std::string sfoText(const std::string& sfo, const char* key) {
    if (sfo.size() < 20 || sfo.compare(0, 4, std::string("\0PSF", 4)) != 0) return {};
    const auto keys = number(sfo, 8, 4), data = number(sfo, 12, 4), count = number(sfo, 16, 4);
    for (std::uint64_t i = 0; i < count && i < 256; ++i) {
        const std::size_t e = 20 + 16 * static_cast<std::size_t>(i);
        if (e + 16 > sfo.size()) break;
        const std::size_t k = keys + number(sfo, e, 2);
        if (k >= sfo.size() || std::strncmp(sfo.data() + k, key, sfo.size() - k) != 0) continue;
        const std::size_t from = data + number(sfo, e + 12, 4), len = number(sfo, e + 4, 4);
        if (from >= sfo.size() || len > sfo.size() - from) return {};
        const std::string v = sfo.substr(from, len);
        return v.substr(0, v.find('\0'));
    }
    return {};
}

std::string sizeText(std::uint64_t bytes) {
    char b[32];
    const double mb = static_cast<double>(bytes) / 1e6;
    if (mb >= 1000.0) std::snprintf(b, sizeof(b), "%.1f GB", mb / 1000.0);
    else std::snprintf(b, sizeof(b), "%.0f MB", std::max(1.0, mb));
    return b;
}

std::uint64_t Game::id() const {
    const std::string key = titleId.empty() ? file : titleId;
    return kIdBase | (std::hash<std::string>{}(key) & 0x00FFFFFFFFFFFFFFULL);
}

std::vector<Game> scan(const std::string& root, const std::string& icons) {
    std::map<std::string, Game> installed;
    std::vector<std::string> folders, files;
    const std::string apps = root + "/vita/ux0/app";
    list(apps, folders, files);
    for (const auto& d : folders) {
        const std::string id = fs::path(d).filename().string();
        std::error_code ec;
        // Whole: with its program and its data (an install cut short has neither, or one).
        if (!isTitleId(id) || !fs::exists(d + "/eboot.bin", ec)) continue;
        const std::string sfo = wholeFile(d + "/sce_sys/param.sfo");
        if (sfo.empty()) continue;
        Game g;
        g.titleId = id;
        g.installed = true;
        g.title = id;
        (void)(named(sfoText(sfo, "TITLE"), g));
        if (const std::string icon = d + "/sce_sys/icon0.png"; fs::exists(icon, ec)) g.icon = icon;
        installed.emplace(id, std::move(g));
    }
    Finder finder{icons, {}};
    finder.look(root + "/install", 2);
    std::vector<Game> out;
    std::map<std::string, bool> listed;
    for (auto& g : finder.found) {
        if (!g.titleId.empty()) {
            if (const auto it = installed.find(g.titleId); it != installed.end()) {
                it->second.file = g.file; // installed: what is left of it
                it->second.bytes = g.bytes;
                continue;
            }
            if (!listed.emplace(g.titleId, true).second) continue; // twice in the folder
        }
        out.push_back(std::move(g));
    }
    for (auto& [id, g] : installed) out.push_back(std::move(g));
    std::sort(out.begin(), out.end(), [](const Game& a, const Game& b) {
        const std::string x = lower(a.title), y = lower(b.title);
        return x != y ? x < y : a.file < b.file;
    });
    return out;
}

std::vector<Shortcut> shortcuts(std::uint64_t vistaIcon, const std::string& root) {
    std::vector<Shortcut> out;
    std::vector<std::string> folders, files;
    list(root + "/forwarders", folders, files);
    for (const auto& p : files) {
        const std::string name = fs::path(p).filename().string();
        if (name.size() != 20 || name.compare(16, 4, ".cfg") != 0) continue;
        char* end = nullptr;
        const std::string hex = name.substr(0, 16);
        const std::uint64_t id = std::strtoull(hex.c_str(), &end, 16);
        if (end != hex.c_str() + 16 || id == 0 || id == vistaIcon) continue;
        const std::string text = wholeFile(p);
        const std::size_t at = text.find(" -r ");
        if (at == std::string::npos) continue;
        std::string game = text.substr(at + 4);
        game = game.substr(0, game.find('\0'));
        if (isTitleId(game)) out.push_back({id, game});
    }
    return out;
}

bool aim(std::uint64_t vistaIcon, const std::string& titleId, bool library, const std::string& root) {
    std::error_code ec;
    if (vistaIcon == 0 || (!titleId.empty() && !isTitleId(titleId))) return false;
    fs::create_directories(root + "/forwarders", ec);
    const std::string nro = "sdmc:/switch/vista/vista.nro", path = cfgPath(root, vistaIcon), part = path + ".new";
    const std::string args = titleId.empty() ? nro : nro + " -r " + titleId;
    std::FILE* f = std::fopen(part.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(nro.c_str(), 1, nro.size() + 1, f) == nro.size() + 1 && std::fwrite(args.c_str(), 1, args.size() + 1, f) == args.size() + 1;
    if (std::fclose(f) != 0 || !ok) {
        std::remove(part.c_str());
        return false;
    }
    std::remove(path.c_str());
    if (std::rename(part.c_str(), path.c_str()) != 0) return false;
    // Which card is the open one, and that this is to be put back.
    std::remove(notePath(root).c_str());
    if (!titleId.empty())
        if (std::FILE* n = std::fopen(notePath(root).c_str(), "wb")) {
            std::fputs(titleId.c_str(), n);
            std::fclose(n);
        }
    openOnLibrary(library, root);
    return true;
}

void openOnLibrary(bool library, const std::string& root) {
    const std::string list = root + "/home_library.txt"; // Vista opens on it, and removes it
    std::remove(list.c_str());
    if (library)
        if (std::FILE* n = std::fopen(list.c_str(), "wb")) std::fclose(n);
}

std::string aimedAt(const std::string& root) {
    const std::string id = wholeFile(notePath(root));
    return isTitleId(id) ? id : std::string();
}

} // namespace vita
