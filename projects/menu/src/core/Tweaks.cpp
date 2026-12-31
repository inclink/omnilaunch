#include "core/Tweaks.hpp"
#include <algorithm>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <regex>
#include <set>

namespace tweaks {
namespace {

// Atmosphère's own (dmnt_cheat_types.hpp, dmnt_cheat_vm.hpp).
constexpr std::size_t kNameMost = 63;   // of 64 with its end
constexpr int kWordsEach = 0x100;
constexpr int kWordsAll = 0x400;
constexpr int kEntries = 127;           // 128 with the master one

bool hex(char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }
bool hexId(const std::string& s) { return s.size() == 16 && std::all_of(s.begin(), s.end(), hex); }
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

/// Only what a path and a table need: the pictures of the list are left out.
std::string toAscii(const std::string& in) {
    if (in.size() < 2 || static_cast<unsigned char>(in[0]) != 0xFF || static_cast<unsigned char>(in[1]) != 0xFE)
        return in;
    std::string out;
    out.reserve(in.size() / 2);
    for (std::size_t i = 2; i + 1 < in.size(); i += 2)
        out.push_back(in[i + 1] == 0 && static_cast<unsigned char>(in[i]) < 0x80 ? in[i] : '?');
    return out;
}

template <class F>
void eachLine(const std::string& text, F f) {
    for (std::size_t at = 0; at < text.size();) {
        auto end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        f(text.substr(at, end - at));
        at = end + 1;
    }
}

std::string ourName(const std::string& name) {
    std::string out = kMark + name;
    if (out.size() > kNameMost) out.resize(kNameMost);
    while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back(); // never half a letter
    if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0) out.pop_back();
    return trim(out);
}

/// Where a code ends up writing: from the game itself, or through a chain of
/// pointers. Two options about the same thing end in the same place.
std::map<std::string, std::string> writesOf(const std::vector<std::string>& lines) {
    std::map<std::string, std::string> out;
    std::map<char, std::string> chain; // of each register
    for (const auto& l : lines) {
        std::vector<std::string> w;
        for (std::size_t at = 0; at + 8 <= l.size(); at += 9) w.push_back(l.substr(at, 8));
        if (w.empty()) continue;
        const std::string& a = w[0];
        const char reg = a[3];
        std::string rest;
        for (std::size_t i = 1; i < w.size(); ++i) rest += w[i];
        switch (a[0]) {
        case '0': // 0TMR00AA AAAAAAAA value
            if (w.size() >= 3) out[a.substr(2, 6) + w[1]] = rest.substr(8);
            break;
        case '4': chain[reg] = "=" + rest; break;
        case '5': // from memory, or from itself (…1…)
            if (a[4] == '0') chain[reg] = a[2] + a.substr(6) + rest;
            else chain[reg] += ">" + a.substr(6) + rest;
            break;
        case '7': chain[reg] += "+" + a.substr(4, 1) + rest; break;
        case '6': // 6T0RIor0 value: I moves the register on
            out[chain[reg] + (a[5] == '1' ? "@" + a.substr(6, 1) : std::string())] = rest;
            if (a[4] == '1') chain[reg] += "+0" + std::string(1, a[1]);
            break;
        case 'A': out["A" + chain[a[4]] + a.substr(5)  + rest] = chain[reg]; break;
        default: break; // conditions
        }
    }
    return out;
}

struct Kind {
    const char* key;
    Place place;
    const char* name; // what its options are called (a regular expression, in lower case)
};
// The first that fits. The names are free text; what fits none keeps its own.
constexpr Kind kKinds[] = {
    {"preset", Place::Graphics, "(max|min|low|high|medium|ultra)\\w* gfx quality|gfx (quality )?preset"},
    {"drs_goal", Place::Speed, "(dynamic res\\w*|drs|dr)\\b.*(target|\\d+ ?fps)"},
    {"drs_fps", Place::Speed, "target \\d+ ?fps"},
    {"drs", Place::Speed, "dynamic res|\\bdrs\\b|\\bdynres|\\bno dr\\b"},
    {"fps", Place::Speed, "\\d+ ?fps|\\bfps\\b.*\\d|uncapped fps|\\bfps (un)?(cap|lock)"},
    {"vsync", Place::Speed, "v-?sync"},
    {"shadow_far", Place::Graphics, "shadow\\w* dist"},
    {"shadow_res", Place::Graphics, "shadow\\w* res|\\d+p? shadow"},
    {"shadow", Place::Graphics, "^shadows? (quality )?(off|very low|low|medium|high|max|very high|ultra|epic|on|standard)\\b"},
    {"view", Place::Graphics, "(view|draw|visual) ?dist"},
    {"ssao", Place::Graphics, "\\bssa[0o]\\b|ambient occ"},
    {"ssr", Place::Graphics, "\\bssr\\b|screen ?space refl"},
    {"aniso", Place::Graphics, "aniso"},
    {"msaa", Place::Graphics, "^msaa"},
    {"aa", Place::Graphics, "^aa\\b|^(fxaa|taa|smaa)\\b|anti-?alias"},
    {"bloom", Place::Graphics, "^bloom"},
    {"dof", Place::Graphics, "^dof\\b|depth of field"},
    {"blur", Place::Graphics, "motion ?blur"},
    {"vignette", Place::Graphics, "vignette"},
    {"sharp", Place::Graphics, "sharpen"},
    {"grain", Place::Graphics, "film grain"},
    {"flare", Place::Graphics, "lens ?flare"},
    {"chroma", Place::Graphics, "chrom ab|chromatic"},
    {"exposure", Place::Graphics, "adaptive exposure"},
    {"sky", Place::Graphics, "sky lighting"},
    {"distort", Place::Graphics, "distortion effect"},
    {"fog_scene", Place::Graphics, "foggy scene"},
    {"fog_vol", Place::Graphics, "volumetric fog"},
    {"fog", Place::Graphics, "^fog\\b"},
    {"foliage", Place::Graphics, "^foliage"},
    {"detail", Place::Graphics, "^detail mode"},
    {"upscale", Place::Graphics, "upscale quality"},
    {"filter", Place::Graphics, "^filtering type"},
};

/// Resolutions say where they are for in many ways.
const char* resolutionKind(const std::string& n) {
    static const std::regex size("\\brrs\\b|\\d{3,4} ?p\\b|\\bresolution\\b|\\bres\\b.*\\d");
    static const std::regex both("h\\. ?& ?d\\.|\\bh ?& ?d\\b|\\bhh\\b.*\\bd\\b|handheld.*dock|dock.*handheld");
    if (has(n, "shadow") || has(n, "reflec") || has(n, "texture") || has(n, "cutscene") || !std::regex_search(n, size)) return nullptr;
    // "720p Overall Resolution (Handheld's Default)" is for both.
    if (has(n, "overall")) return "res";
    if (std::regex_search(n, both)) return "res";
    if (has(n, "handheld") || has(n, "portable")) return "res_hand";
    if (has(n, "dock")) return "res_dock";
    return "res";
}

/// As the game already is: the answer that is always there.
bool isDefault(const std::string& n) {
    static const std::regex word("^defaults?\\b(?! ?settings)|[(,] ?default( \\w)?\\)|\\(default,");
    return std::regex_search(n, word);
}

struct Label { std::string text, word; };
/// What sets one option apart inside its kind.
Label labelOf(const std::string& key, const std::string& name) {
    const std::string n = lower(name);
    std::smatch m;
    if (key == "fps" || key == "drs_goal" || key == "drs_fps") {
        static const std::regex plain("^(\\d+) ?fps$");
        if (std::regex_match(n, m, plain)) return {m[1].str() + " FPS", {}};
        return {name, {}};
    }
    if (key.rfind("res", 0) == 0) {
        static const std::regex tidy("^(docked|handheld|h\\. ?& ?d\\.|h&d)?\\s*(rrs|res|resolution)?\\s*", std::regex::icase);
        static const std::regex pair("^(\\d+(\\.\\d+)? ?%) ?\\((\\d{3,4}p)\\)$");
        static const std::regex overall("^(\\d{3,4}p) overall resolution", std::regex::icase);
        if (std::regex_search(name, m, overall)) return {lower(m[1].str()), {}};
        static const std::regex both("^(h\\. ?& ?d\\.|h&d)?\\s*(rrs|resolution)?\\s*", std::regex::icase); // "Handheld 540p / Docked 810p" says it all
        const std::string rest = trim(std::regex_replace(name, key == "res" ? both : tidy, "", std::regex_constants::format_first_only));
        if (std::regex_match(rest, m, pair)) return {m[3].str(), {}};
        return {rest.empty() ? name : rest, {}};
    }
    static const std::pair<const char*, const char*> kWords[] = {
        {"off", "off"}, {"disable", "off"}, {"disabled", "off"}, {"on", "on"}, {"enable", "on"}, {"enabled", "on"}, {"very low", "very_low"}, {"low", "low"},
        {"medium", "medium"}, {"normal", "medium"}, {"high", "high"}, {"very high", "very_high"}, {"max", "max"}, {"extreme", "max"}, {"min", "low"}};
    std::string rest = n;
    if (key == "preset") rest = n.substr(0, n.find(' '));
    else if (key.empty()) return {name, {}};
    else {
        // The name of the kind goes away: "bloom very low" is "very low".
        static const std::regex heads("^(shadows? (distance|quality)|shadows?|view distance( scale)?|visual distance|draw distance|ssa[0o]|ssr|anisotropic filtering|aniso\\w*|msaa|aa|bloom|dof|depth of field|motion blur|vignette|image sharpening|"
                                      "film grain|lens flares?|chrom ab|adaptive exposure|sky lighting( quality)?|distortion effects?|foggy scene|volumetric fog|fog|foliage|detail mode|upscale quality|v-?sync)\\s*(=|:)?\\s*");
        if (std::regex_search(n, m, heads)) rest = trim(n.substr(static_cast<std::size_t>(m.length())));
        else if (has(n, "disable")) rest = "off";
        else if (has(n, "enable")) rest = "on";
    }
    for (const auto& [from, to] : kWords)
        if (rest == from) return {trim(name), to};
    if (rest.empty() || rest == n) return {trim(name), {}};
    // The same part, as it was written.
    return {trim(name.substr(name.size() - rest.size())), {}};
}

/// "Enable X", "Don't Use X", "X OFF": the X, and whether it is on.
std::string switchOf(const std::string& name, std::string& word) {
    static const std::regex before("^(re-?enable|enable|use|disable|don'?t use)\\s+(.+)$", std::regex::icase), after("^(.+?)\\s+(on|off)$", std::regex::icase);
    std::smatch m;
    if (std::regex_match(name, m, before)) {
        const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(m[1].str()[0])));
        word = c == 'd' ? "off" : "on";
        return m[2].str();
    }
    if (std::regex_match(name, m, after)) {
        word = lower(m[2].str());
        return m[1].str();
    }
    return {};
}

std::string firstWords(const std::string& a, const std::string& b) {
    std::size_t i = 0;
    while (i < a.size() && i < b.size() && a[i] == b[i]) ++i;
    while (i > 0 && !((i == a.size() || a[i] == ' ') && (i == b.size() || b[i] == ' '))) --i;
    return trim(a.substr(0, i));
}

struct Entry { std::size_t from, to; std::string name; bool master; };
/// The entries of a file as they are, with everything between them.
std::vector<Entry> entriesOf(const std::string& s) {
    std::vector<Entry> out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '[' && s[i] != '{') continue;
        const auto end = s.find(s[i] == '[' ? ']' : '}', i);
        if (end == std::string::npos) break;
        if (!out.empty()) out.back().to = i;
        out.push_back({i, s.size(), s.substr(i + 1, end - i - 1), s[i] == '{'});
        i = end;
    }
    return out;
}
bool ours(const std::string& name) { return name.rfind(kMark, 0) == 0; }

std::string without(const std::string& file) {
    std::string out;
    std::size_t at = 0;
    for (const auto& e : entriesOf(file)) {
        out += file.substr(at, e.from - at);
        if (!ours(e.name)) out += file.substr(e.from, e.to - e.from);
        at = e.to;
    }
    return at < file.size() ? out + file.substr(at) : out;
}

} // namespace

Index readIndex(const std::string& bytes) {
    Index out;
    const std::string text = toAscii(bytes);
    const std::string open = "](titles/";
    eachLine(text, [&](const std::string& line) {
        // Each build and each version is a link to its file: "[262144](titles/<title>/cheats/<build>.txt)".
        for (std::size_t at = line.find(open); at != std::string::npos; at = line.find(open, at + 1)) {
            const auto name = line.rfind('[', at);
            const std::string path = line.substr(at + open.size(), 16 + 8 + 16 + 4);
            if (name == std::string::npos || path.size() < 44 || path.compare(16, 8, "/cheats/") != 0 || path.compare(40, 4, ".txt") != 0) continue;
            const std::string title = path.substr(0, 16), build = path.substr(24, 16), said = line.substr(name + 1, at - name - 1);
            if (!hexId(title) || !hexId(build)) continue;
            Title& t = out[std::strtoull(title.c_str(), nullptr, 16)];
            t.id = title;
            auto b = std::find_if(t.builds.begin(), t.builds.end(), [&](const Build& x) { return x.id == build; });
            if (b == t.builds.end()) b = t.builds.insert(t.builds.end(), {build, {}});
            if (said != build && !said.empty() && said.size() <= 10 && std::all_of(said.begin(), said.end(), [](char c) { return c >= '0' && c <= '9'; }))
                b->versions.push_back(static_cast<std::uint32_t>(std::strtoul(said.c_str(), nullptr, 10)));
        }
    });
    return out;
}

std::string buildFor(const Title& title, std::uint32_t version) {
    for (const auto& b : title.builds)
        if (std::find(b.versions.begin(), b.versions.end(), version) != b.versions.end()) return b.id;
    return {};
}

bool allKnown(const Title& title) {
    return std::none_of(title.builds.begin(), title.builds.end(), [](const Build& b) { return b.versions.empty(); });
}

std::string url(const Title& title, const std::string& build) { return std::string(kList) + "titles/" + title.id + "/cheats/" + build + ".txt"; }

std::string buildIn(const std::string& json, std::uint32_t version) {
    const std::string key = "\"" + std::to_string(version) + "\"";
    auto at = json.find(key);
    if (at == std::string::npos) return {};
    at = json.find_first_not_of(" :\t\r\n", at + key.size());
    if (at == std::string::npos || json[at] != '"' || at + 18 > json.size() || json[at + 17] != '"') return {};
    std::string id = json.substr(at + 1, 16);
    if (!hexId(id)) return {};
    for (char& c : id) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return id;
}

std::vector<Pack> readPacks(const std::string& table, std::uint64_t title) {
    std::vector<Pack> out;
    char id[24];
    std::snprintf(id, sizeof(id), "%016llX", static_cast<unsigned long long>(title));
    const auto split = [](const std::string& s, char by) {
        std::vector<std::string> v;
        for (std::size_t at = 0; at <= s.size();) {
            const auto end = std::min(s.find(by, at), s.size());
            v.push_back(s.substr(at, end - at));
            at = end + 1;
        }
        return v;
    };
    eachLine(table, [&](const std::string& line) {
        if (line.compare(0, 16, id) != 0) return;
        const auto f = split(trim(line), '\t');
        if (f.size() != 5 || f[1].size() < 32 || f[1].size() > 64 || f[1].size() % 2 || !std::all_of(f[1].begin(), f[1].end(), hex)) return;
        Pack p;
        p.title = title;
        p.build = f[1];
        p.version = std::atoll(f[2].c_str());
        for (const auto& t : split(f[3], ',')) if (!t.empty()) p.does.push_back(t);
        for (const auto& w : split(f[4], ' ')) {
            const auto colon = w.find(':');
            const std::string what = colon == std::string::npos ? std::string() : w.substr(colon + 1);
            const auto where = std::strtoul(w.c_str(), nullptr, 16);
            // The first 0x100 are not the game's: Atmosphère does not touch them either.
            if (what.empty() || what.size() % 2 || what.size() / 2 > 0xFFFF || where < 0x100 || !std::all_of(what.begin(), what.end(), hex)) return;
            std::string raw;
            for (std::size_t i = 0; i < what.size(); i += 2) raw.push_back(static_cast<char>(std::strtoul(what.substr(i, 2).c_str(), nullptr, 16)));
            p.bytes[static_cast<std::uint32_t>(where)] = raw;
        }
        if (!p.bytes.empty()) out.push_back(std::move(p));
    });
    return out;
}

std::string ipsOf(const Pack& pack) {
    std::string out = "IPS32";
    for (const auto& [at, what] : pack.bytes) {
        for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<char>(at >> s));
        out.push_back(static_cast<char>(what.size() >> 8));
        out.push_back(static_cast<char>(what.size()));
        out += what;
    }
    return out + "EEOF";
}

std::vector<Option> readOptions(const std::string& raw) {
    const std::string text = raw.rfind("\xEF\xBB\xBF", 0) == 0 ? raw.substr(3) : raw;
    std::vector<Option> out;
    Option now;
    bool open = false, good = false;
    const auto done = [&]() {
        if (open && good && now.words > 0 && now.words <= kWordsEach) {
            now.writes = writesOf(now.lines);
            const bool twice = std::any_of(out.begin(), out.end(), [&](const Option& o) { return o.name == now.name && o.lines == now.lines; });
            int same = 1;
            const std::string name = now.name;
            while (std::any_of(out.begin(), out.end(), [&](const Option& o) { return ourName(o.name) == ourName(now.name); }))
                now.name = name.substr(0, 48) + " (" + std::to_string(++same) + ")";
            if (!twice) out.push_back(now);
        }
        now = {};
        open = false;
    };
    eachLine(text, [&](const std::string& whole) {
        const std::string l = trim(whole);
        if (l.empty()) return;
        if (l[0] == '[' || l[0] == '{') {
            done();
            const auto end = l.find(l[0] == '[' ? ']' : '}');
            // One that is always on, or a name that does not end where it should, is not for choosing.
            open = true;
            good = l[0] == '[' && end == l.size() - 1 && end > 1;
            if (good) now.name = trim(l.substr(1, end - 1));
            if (now.name.empty()) good = false;
            return;
        }
        std::string line;
        std::size_t at = 0;
        while (at < l.size()) {
            if (std::isspace(static_cast<unsigned char>(l[at]))) { ++at; continue; }
            if (at + 8 > l.size() || !std::all_of(l.begin() + static_cast<long>(at), l.begin() + static_cast<long>(at) + 8, hex)) { good = false; return; }
            for (std::size_t i = 0; i < 8; ++i) line.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(l[at + i]))));
            line.push_back(' ');
            ++now.words;
            at += 8;
        }
        line.pop_back();
        now.lines.push_back(line);
    });
    done();
    return out;
}

bool conflict(const Option& a, const Option& b) {
    return std::any_of(a.writes.begin(), a.writes.end(), [&](const auto& w) {
        const auto other = b.writes.find(w.first);
        return other != b.writes.end() && other->second != w.second;
    });
}

Tweaks arrange(std::vector<Option> options, const Pack* pack) {
    Tweaks t;
    t.options = std::move(options);
    if (pack) { // as one more, so that whatever does the opposite is noticed
        Option o;
        o.pack = true;
        std::map<std::uint32_t, std::string> words; // as a code of 4 bytes would say it
        for (const auto& [at, what] : pack->bytes)
            for (std::size_t i = 0; i < what.size(); ++i) {
                const auto place = static_cast<std::uint32_t>(at - 0x100 + i);
                std::string& w = words.try_emplace(place & ~3u, "........").first->second;
                char two[4];
                std::snprintf(two, sizeof(two), "%02X", static_cast<unsigned char>(what[i]));
                const std::size_t digit = (3 - (place & 3u)) * 2;
                w[digit] = two[0];
                w[digit + 1] = two[1];
            }
        for (const auto& [place, value] : words) {
            char key[24];
            std::snprintf(key, sizeof(key), "000000%08X", place);
            o.writes[key] = value;
        }
        t.options.push_back(std::move(o));
        t.groups.push_back({"pack", {}, Place::Speed, {{{}, "on", static_cast<int>(t.options.size()) - 1}}});
    }
    static const std::vector<std::pair<const Kind*, std::regex>> kinds = [] {
        std::vector<std::pair<const Kind*, std::regex>> v;
        for (const auto& k : kKinds) v.emplace_back(&k, std::regex(k.name));
        return v;
    }();
    const auto into = [&](const std::string& key, Place place) -> Group& {
        for (auto& g : t.groups)
            if (g.key == key) return g;
        t.groups.push_back({key, {}, place, {}});
        return t.groups.back();
    };
    std::vector<int> rest;
    for (int i = 0; i < static_cast<int>(t.options.size()); ++i) {
        const Option& o = t.options[static_cast<std::size_t>(i)];
        if (o.pack) continue;
        std::string n = lower(o.name), name = o.name;
        // "Default Handheld RRS 100% (720p)" is not the game as it is: it holds it at
        // its best, where the game alone goes down when there is much on the screen.
        const bool native = n.rfind("default ", 0) == 0 && resolutionKind(n) && !has(n, "<") && !has(n, "drs") && !has(n, "dynamic") && !has(n, "dr active");
        if (native) { n = trim(n.substr(8)); name = trim(name.substr(8)); }
        if ((!native && isDefault(n)) || has(n, "game speed x") || has(n, "game speed toggle")) continue; // the second is not how it looks
        std::string key;
        Place place = Place::Other;
        for (const auto& [k, called] : kinds)
            if (std::regex_search(n, called)) { key = k->key; place = k->place; break; }
        if (key.empty())
            if (const char* r = resolutionKind(n)) { key = r; place = Place::Speed; }
        if (key == "drs_fps") key = "drs_goal";
        if (key.empty()) { rest.push_back(i); continue; }
        const Label l = labelOf(key, name);
        into(key, place).choices.push_back({l.text, l.word, i, native});
    }
    // What has no kind: the ones that write in the same places are one thing.
    for (std::size_t a = 0; a < rest.size(); ++a) {
        if (rest[a] < 0) continue;
        const Option& first = t.options[static_cast<std::size_t>(rest[a])];
        Group g;
        g.choices.push_back({first.name, {}, rest[a]});
        std::string common = first.name;
        for (std::size_t b = a + 1; b < rest.size(); ++b) {
            if (rest[b] < 0) continue;
            const Option& o = t.options[static_cast<std::size_t>(rest[b])];
            const bool same = !first.writes.empty() && o.writes.size() == first.writes.size() &&
                              std::equal(o.writes.begin(), o.writes.end(), first.writes.begin(), [](const auto& x, const auto& y) { return x.first == y.first; });
            std::string one, two;
            const std::string thing = switchOf(first.name, one);
            if (same && !thing.empty() && lower(thing) == lower(switchOf(o.name, two)) && one != two && g.choices.size() == 1) {
                g.choices[0].word = one;
                g.choices.push_back({o.name, two, rest[b]});
                common = thing;
                rest[b] = -1;
                break; // on and off: there is no third
            }
            const std::string both = firstWords(common, o.name);
            if (!same || both.empty()) continue;
            common = both;
            g.choices.push_back({o.name, {}, rest[b]});
            rest[b] = -1;
        }
        g.label = common;
        if (g.choices.size() == 1) g.choices[0].word = "on"; // on or not
        t.groups.push_back(std::move(g));
    }
    // Two that would read the same: with their whole name.
    for (auto& g : t.groups) {
        for (std::size_t i = 0; i < g.choices.size(); ++i) {
            const auto same = [&](const Choice& c) { return c.word == g.choices[i].word && (!c.word.empty() || c.label == g.choices[i].label); };
            if (std::count_if(g.choices.begin(), g.choices.end(), same) < 2) continue;
            const std::string word = g.choices[i].word, label = g.choices[i].label;
            for (auto& c : g.choices)
                if (c.word == word && (!word.empty() || c.label == label)) {
                    c.word.clear();
                    c.label = t.options[static_cast<std::size_t>(c.option)].name;
                }
        }
    }
    // In the order of kKinds, resolutions after the FPS.
    const auto order = [](const std::string& key) {
        static const std::vector<std::string> v = [] {
            std::vector<std::string> o{"pack", "fps", "res", "res_hand", "res_dock", "drs", "drs_goal", "vsync"};
            for (const auto& k : kKinds) o.emplace_back(k.key);
            return o;
        }();
        return std::find(v.begin(), v.end(), key) - v.begin();
    };
    std::stable_sort(t.groups.begin(), t.groups.end(), [&](const Group& a, const Group& b) {
        return a.place != b.place ? a.place < b.place : order(a.key) < order(b.key);
    });
    t.chosen.assign(t.groups.size(), -1);
    return t;
}

bool Tweaks::any() const {
    return std::any_of(chosen.begin(), chosen.end(), [](int c) { return c >= 0; });
}
bool Tweaks::packChosen() const {
    return std::any_of(chosen.begin(), chosen.end(), [&](int c) { return c >= 0 && options[static_cast<std::size_t>(c)].pack; });
}
void Tweaks::clear() { std::fill(chosen.begin(), chosen.end(), -1); }

bool Tweaks::choose(std::size_t group, int option) {
    if (group >= chosen.size()) return false;
    std::vector<int> next = chosen;
    next[group] = option;
    if (option >= 0) {
        const Option& it = options.at(static_cast<std::size_t>(option));
        for (std::size_t i = 0; i < next.size(); ++i)
            if (i != group && next[i] >= 0 && conflict(it, options.at(static_cast<std::size_t>(next[i])))) next[i] = -1;
    }
    int words = 0;
    for (const int c : next) words += c >= 0 && !options.at(static_cast<std::size_t>(c)).pack ? options.at(static_cast<std::size_t>(c)).words + 2 : 0; // each is wrapped in two of the engine's
    if (words > kWordsAll) return false;
    chosen = std::move(next);
    return true;
}

bool hasOurs(const std::string& file) {
    const auto all = entriesOf(file);
    return std::any_of(all.begin(), all.end(), [](const Entry& e) { return ours(e.name); });
}

std::string compose(const std::string& file, const Tweaks& t) {
    std::string out = without(file);
    int entries = 0;
    for (const auto& e : entriesOf(out)) entries += e.master ? 0 : 1;
    while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back()))) out.pop_back();
    if (!out.empty()) out += "\n";
    for (const int c : t.chosen) {
        if (c < 0 || t.options.at(static_cast<std::size_t>(c)).pack || ++entries > kEntries) continue;
        const Option& o = t.options.at(static_cast<std::size_t>(c));
        if (!out.empty()) out += "\n";
        out += "[" + ourName(o.name) + "]\n";
        for (const auto& l : o.lines) out += l + "\n";
    }
    return out;
}

void recall(const std::string& file, Tweaks& t) {
    t.clear();
    for (const auto& e : entriesOf(file)) {
        if (!ours(e.name)) continue;
        for (std::size_t g = 0; g < t.groups.size(); ++g)
            for (const auto& c : t.groups[g].choices)
                if (!t.options.at(static_cast<std::size_t>(c.option)).pack && ourName(t.options.at(static_cast<std::size_t>(c.option)).name) == e.name) t.chosen[g] = c.option;
    }
}

std::string composeToggles(const std::string& file, const Tweaks& t, bool offByDefault) {
    const bool codes = std::any_of(t.chosen.begin(), t.chosen.end(), [&](int c) { return c >= 0 && !t.options.at(static_cast<std::size_t>(c)).pack; });
    if (file.empty() && !(offByDefault && codes)) return {};
    std::string out = without(file);
    while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back()))) out.pop_back();
    if (!out.empty()) out += "\n";
    for (const int c : t.chosen)
        if (c >= 0 && !t.options.at(static_cast<std::size_t>(c)).pack) out += "[" + ourName(t.options.at(static_cast<std::size_t>(c)).name) + "]\ntrue\n";
    return out;
}

} // namespace tweaks
