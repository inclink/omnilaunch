#include "core/GameMods.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>

namespace mods {
namespace {
namespace fs = std::filesystem;

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string hexOf(std::uint64_t id) {
    char b[24];
    std::snprintf(b, sizeof(b), "%016llX", static_cast<unsigned long long>(id));
    return b;
}
bool isId(const std::string& s) { return s.size() == 16 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isxdigit(c); }); }
/// Only letters and digits: "Pokémon™: Violet" and "pokemon violet" are the same.
/// Other alphabets stay as they are.
std::string core(const std::string& s) {
    static const char* const kPlain = "aaaaaaaceeeeiiiidnooooo.ouuuuypsaaaaaaaceeeeiiiidnooooo.ouuuuypy"; // U+00C0 on
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        const auto next = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0;
        if (c < 0x80) {
            if (std::isalnum(c)) out.push_back(static_cast<char>(std::tolower(c)));
        } else if (c == 0xC3 && next >= 0x80) {
            if (kPlain[next - 0x80] != '.') out.push_back(kPlain[next - 0x80]);
            ++i;
        } else if (c == 0xC2) ++i;            // ® © · and the like
        else if (c == 0xE2) i += 2;           // ™ ’ – …
        else out.push_back(s[i]);
    }
    return out;
}
/// A name for a folder, on any card.
std::string tidy(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        const auto u = static_cast<unsigned char>(c);
        if (u == 0xC2) { ++i; continue; }
        if (u == 0xE2) { i += 2; continue; }
        if (u < 0x20 || std::string("\\/:*?\"<>|").find(c) != std::string::npos) continue;
        out.push_back(c);
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    const auto a = out.find_first_not_of(' ');
    return a == std::string::npos ? std::string() : out.substr(a);
}
std::vector<std::string> parts(const std::string& path) {
    std::vector<std::string> v;
    for (std::size_t at = 0; at <= path.size();) {
        const auto end = std::min(path.find('/', at), path.size());
        if (end > at) v.push_back(path.substr(at, end - at));
        at = end + 1;
    }
    return v;
}
std::string join(const std::vector<std::string>& v, std::size_t from) {
    std::string s;
    for (std::size_t i = from; i < v.size(); ++i) s += (s.empty() ? "" : "/") + v[i];
    return s;
}

// ── What is on ─────────────────────────────────────────────────────────────
// "M <tab> name" and then its files, "F <tab> place <tab> size", as they were copied.
// "H" instead of "M": it was being copied; if it is still there, it was cut.
struct Copied { std::string to; std::uint64_t size = 0; };
struct Entry { std::string name; std::vector<Copied> files; bool half = false; };

std::string statePath(const Roots& r, std::uint64_t title) { return r.state + "/" + hexOf(title) + ".txt"; }

std::vector<Entry> readState(const Roots& r, std::uint64_t title) {
    std::vector<Entry> out;
    std::ifstream f(statePath(r, title));
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("M\t", 0) == 0 || line.rfind("H\t", 0) == 0) out.push_back({line.substr(2), {}, line[0] == 'H'});
        else if (line.rfind("F\t", 0) == 0 && !out.empty()) {
            const auto tab = line.rfind('\t');
            if (tab > 2) out.back().files.push_back({line.substr(2, tab - 2), std::strtoull(line.c_str() + tab + 1, nullptr, 10)});
        }
    }
    return out;
}
bool writeState(const Roots& r, std::uint64_t title, const std::vector<Entry>& all) {
    std::error_code ec;
    const std::string path = statePath(r, title), fresh = path + ".new";
    if (all.empty()) {
        fs::remove(path, ec);
        return !ec;
    }
    fs::create_directories(r.state, ec);
    {
        std::ofstream f(fresh, std::ios::trunc);
        for (const auto& e : all) {
            f << (e.half ? "H\t" : "M\t") << e.name << "\n";
            for (const auto& c : e.files) f << "F\t" << c.to << "\t" << c.size << "\n";
        }
        f.close();
        if (!f) { fs::remove(fresh, ec); return false; }
    }
    fs::remove(path, ec);
    fs::rename(fresh, path, ec);
    return !ec;
}

/// Takes out what is as it was copied, and the folders that are left empty.
bool takeOut(const Roots& r, const std::vector<Copied>& files, bool half) {
    bool ok = true;
    std::set<std::string> folders;
    for (const auto& c : files) {
        const fs::path p = r.ams + "/" + c.to;
        std::error_code ec, gone;
        if (fs::exists(p, ec)) {
            // Changed by someone since: it is theirs now.
            if (!half && fs::file_size(p, ec) != c.size && !ec) continue;
            if (!fs::remove(p, gone) || gone) { ok = false; continue; }
        }
        const auto v = parts(c.to);
        std::string at;
        for (std::size_t i = 0; i + 1 < v.size(); ++i) {
            at += (at.empty() ? "" : "/") + v[i];
            if (i >= 1) folders.insert(at); // never contents/ itself
        }
    }
    std::vector<std::string> deep(folders.begin(), folders.end());
    std::sort(deep.begin(), deep.end(), [](const std::string& a, const std::string& b) { return a.size() > b.size(); });
    for (const auto& d : deep) {
        std::error_code ec;
        if (fs::is_directory(r.ams + "/" + d, ec) && fs::is_empty(r.ams + "/" + d, ec) && !ec) fs::remove(r.ams + "/" + d, ec);
    }
    return ok;
}

void read(Mod& m, std::uint64_t title) {
    std::error_code ec;
    for (fs::recursive_directory_iterator it(m.path, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_regular_file(e2)) continue;
        const std::string whole = it->path().generic_string();
        const std::string to = placeOf(whole.substr(m.path.size() + 1), title, m.name);
        if (to.empty()) continue;
        File f{whole, to, static_cast<std::uint64_t>(it->file_size(e2))};
        m.size += f.size;
        const std::string l = lower(to);
        m.what |= l.find("/romfs/") != std::string::npos || l.find("/romfs.bin") != std::string::npos ? Files : l.find("/cheats/") != std::string::npos ? Cheats : Program;
        m.files.push_back(std::move(f));
    }
}

/// Folders of mods/ that are of this game: they say its id, are called the same, or
/// what is inside is for it.
bool isOf(const fs::path& folder, std::uint64_t title, const std::vector<std::string>& names) {
    const std::string name = folder.filename().string(), id = lower(hexOf(title));
    if (lower(name).find(id) != std::string::npos) return true;
    for (const auto& n : names)
        if (!core(n).empty() && core(name) == core(n)) return true;
    std::error_code ec;
    for (const auto& mod : fs::directory_iterator(folder, ec)) {
        std::error_code e2;
        if (!mod.is_directory(e2)) continue;
        for (const char* in : {"/contents/", "/atmosphere/contents/", "/titles/", "/"})
            for (const auto& written : {hexOf(title), id})
                if (fs::is_directory(mod.path().string() + in + written, e2)) return true;
    }
    return false;
}

} // namespace

std::string placeOf(const std::string& inside, std::uint64_t title, const std::string& mod) {
    const auto v = parts(inside);
    if (v.empty()) return {};
    for (const auto& p : v)
        if (p == ".." || p == "." || p[0] == '.' || p == "__MACOSX") return {}; // (.DS_Store and the like too)
    const std::string base = "contents/" + hexOf(title) + "/";
    // An archive often brings a folder or two of its own around the rest.
    for (std::size_t i = 0; i < v.size() && i < 4; ++i) {
        const std::string n = lower(v[i]);
        const std::size_t left = v.size() - i - 1; // after it
        if (n == "contents" || n == "titles") {
            if (left < 2 || !isId(v[i + 1])) return {};
            if (lower(v[i + 1]) != lower(hexOf(title))) return {}; // of another game, or another region
            const std::string in = lower(v[i + 2]);
            if (in != "romfs" && in != "exefs" && in != "cheats" && in != "romfs.bin" && in != "exefs.nsp") return {};
            return base + in + (left > 2 ? "/" + join(v, i + 3) : "");
        }
        if (n == "exefs_patches" || n == "nro_patches") {
            if (left >= 2) return n + "/" + join(v, i + 1);
            return left == 1 ? n + "/" + tidy(mod) + "/" + v[i + 1] : std::string();
        }
        if (n == "kip_patches") return {}; // that is the console's system, not a game
        if (isId(n)) {
            if (n != lower(hexOf(title))) return {};
            continue;
        }
        if ((n == "romfs" || n == "exefs" || n == "cheats") && left >= 1) return base + n + "/" + join(v, i + 1);
        if (left == 0 && (n == "romfs.bin" || n == "exefs.nsp")) return base + n;
        if (left == 0 && n.size() > 36 && n.compare(n.size() - 4, 4, ".ips") == 0) return "exefs_patches/" + tidy(mod) + "/" + v[i];
    }
    return {};
}

Found look(const Roots& r, std::uint64_t title, const std::vector<std::string>& names) {
    Found out;
    std::error_code ec;
    std::vector<fs::path> folders;
    for (const auto& d : fs::directory_iterator(r.mods, ec)) {
        std::error_code e2;
        if (d.is_directory(e2) && isOf(d.path(), title, names)) folders.push_back(d.path());
    }
    std::sort(folders.begin(), folders.end());
    const std::string clean = names.empty() ? std::string() : tidy(names[0]);
    out.folder = folders.empty() ? r.mods + "/" + (clean.empty() ? "" : clean + " ") + "[" + hexOf(title) + "]" : folders[0].generic_string();
    const auto state = readState(r, title);
    std::set<std::string> named;
    for (const auto& folder : folders) {
        std::set<std::string> open; // folders, to not show also the .zip they came from
        std::vector<fs::directory_entry> all;
        for (const auto& e : fs::directory_iterator(folder, ec)) {
            std::error_code e2;
            if (e.is_directory(e2)) open.insert(lower(e.path().filename().string()));
            all.push_back(e);
        }
        std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return lower(a.path().string()) < lower(b.path().string()); });
        for (const auto& e : all) {
            std::error_code e2;
            Mod m;
            m.path = e.path().generic_string();
            if (e.path().filename().string()[0] == '.') continue;
            if (e.is_directory(e2)) {
                m.name = e.path().filename().string();
                if (!named.insert(m.name).second) continue; // the same name in two folders
                read(m, title);
                std::sort(m.files.begin(), m.files.end(), [](const File& a, const File& b) { return a.from < b.from; });
                if (m.files.empty()) continue; // nothing for this game in it
            } else {
                const std::string ext = lower(e.path().extension().string());
                m.name = e.path().stem().string();
                if (ext == ".zip") m.kind = Mod::Kind::Zip;
                else if (ext == ".rar" || ext == ".7z") m.kind = Mod::Kind::Closed;
                else continue;
                if (open.count(lower(m.name))) continue;
                m.size = e.file_size(e2);
            }
            m.on = std::any_of(state.begin(), state.end(), [&](const Entry& s) { return s.name == m.name; });
            out.mods.push_back(std::move(m));
        }
    }
    // On, and its folder is gone: it can still be taken out.
    for (const auto& s : state)
        if (std::none_of(out.mods.begin(), out.mods.end(), [&](const Mod& m) { return m.name == s.name; })) {
            Mod m;
            m.name = s.name;
            m.on = true;
            for (const auto& c : s.files) m.size += c.size;
            out.mods.push_back(std::move(m));
        }
    // What is there and is nobody's of these.
    std::set<std::string> ours;
    for (const auto& s : state) for (const auto& c : s.files) ours.insert(lower(c.to));
    for (const char* in : {"romfs", "exefs"}) {
        const std::string base = r.ams + "/contents/" + hexOf(title) + "/" + in;
        for (fs::recursive_directory_iterator it(base, ec), end; !out.byHand && !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            if (it->is_regular_file(e2) && !ours.count(lower(it->path().generic_string().substr(r.ams.size() + 1)))) out.byHand = true;
        }
        ec.clear();
    }
    return out;
}

std::vector<std::string> sharedWith(const Roots& r, std::uint64_t title, const Mod& mod) {
    std::set<std::string> mine;
    for (const auto& f : mod.files) mine.insert(lower(f.to));
    std::vector<std::string> out;
    for (const auto& s : readState(r, title))
        if (s.name != mod.name && std::any_of(s.files.begin(), s.files.end(), [&](const Copied& c) { return mine.count(lower(c.to)) > 0; })) out.push_back(s.name);
    return out;
}

Result turnOn(const Roots& r, std::uint64_t title, const Mod& mod, const Work& w, std::string* where) {
    std::error_code ec;
    turnOff(r, title, mod.name); // what was left of a cut, or an older one with this name
    if (mod.files.empty()) return Result::Failed;
    fs::create_directories(r.ams, ec);
    const auto space = fs::space(r.ams, ec);
    if (!ec && space.available < mod.size + (32ull << 20)) return Result::Space;
    Entry entry{mod.name, {}, true};
    std::set<std::string> twice;
    for (const auto& f : mod.files) {
        if (!twice.insert(lower(f.to)).second) continue;
        std::error_code e2;
        if (fs::exists(r.ams + "/" + f.to, e2)) {
            if (where) *where = f.to;
            return Result::Taken;
        }
        entry.files.push_back({f.to, f.size});
    }
    auto state = readState(r, title);
    state.push_back(entry);
    if (!writeState(r, title, state)) return Result::Failed;

    Result result = Result::Ok;
    std::uint64_t done = 0;
    std::vector<char> chunk(256 * 1024);
    twice.clear();
    for (const auto& f : mod.files) {
        if (!twice.insert(lower(f.to)).second) continue;
        const fs::path to = r.ams + "/" + f.to;
        fs::create_directories(to.parent_path(), ec);
        std::FILE* in = std::fopen(f.from.c_str(), "rb");
        std::FILE* out = in ? std::fopen(to.string().c_str(), "wb") : nullptr;
        bool good = in && out;
        std::uint64_t written = 0;
        while (good) {
            if (w.stop && w.stop->load()) { result = Result::Cancelled; break; }
            const std::size_t n = std::fread(chunk.data(), 1, chunk.size(), in);
            if (n == 0) { good = !std::ferror(in); break; }
            good = std::fwrite(chunk.data(), 1, n, out) == n;
            written += n;
            done += n;
            if (w.progress) w.progress(done, mod.size);
        }
        if (in) std::fclose(in);
        if (out && std::fclose(out) != 0) good = false;
        if (result == Result::Ok && (!good || written != f.size)) result = Result::Failed;
        if (result != Result::Ok) {
            break;
        }
    }
    if (result == Result::Ok) {
        state.back().half = false;
        if (!writeState(r, title, state)) result = Result::Failed;
    }
    if (result != Result::Ok) turnOff(r, title, mod.name);
    return result;
}

void mend(const Roots& r, std::uint64_t title) {
    for (const auto& e : readState(r, title))
        if (e.half) turnOff(r, title, e.name);
}

bool turnOff(const Roots& r, std::uint64_t title, const std::string& name) {
    auto state = readState(r, title);
    const auto it = std::find_if(state.begin(), state.end(), [&](const Entry& e) { return e.name == name; });
    if (it == state.end()) return true;
    if (!takeOut(r, it->files, it->half)) return false;
    state.erase(it);
    return writeState(r, title, state);
}

} // namespace mods
