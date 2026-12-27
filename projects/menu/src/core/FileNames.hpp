#pragma once
// Names the console cannot give back (version 2.5). It lists "Español.smc" as
// "Espa_ol.smc", a name with which it then finds nothing. The real letter is
// looked for by asking for the file with each one that fits. Only std:
// tools/online_test runs it.

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

namespace names {

// The usual ones first: with two letters lost, only those are tried.
inline constexpr const char* kLetters[] = {
    "ñ", "á", "é", "í", "ó", "ú", "ü", "Ñ", "Á", "É", "Í", "Ó", "Ú", "¡", "¿", "’",
    "ç", "ã", "õ", "à", "è", "ì", "ò", "ù", "â", "ê", "î", "ô", "û", "ä", "ë", "ï", "ö", "Ü", "Ç", "ß",
    "º", "ª", "°", "–", "—", "‘", "“", "”", "…", "™", "®", "©", "×", "½", "²",
    // Written apart from its letter, as a Mac does: "n" and then the tilde.
    "\xCC\x83", "\xCC\x81", "\xCC\x88", "\xCC\x80", "\xCC\x82", "\xCC\xA7"};
inline constexpr std::size_t kCommon = 16;

/// `path`, which is not there, with the letters its file name lost. Empty:
/// none fits. `there` says whether a file exists.
template <class There>
std::string recover(const std::string& path, There&& there) {
    const std::size_t from = path.find_last_of('/') + 1; // npos + 1 is 0
    std::vector<std::size_t> at;
    for (std::size_t i = from; i < path.size(); ++i)
        if (path[i] == '_') at.push_back(i);
    if (at.empty() || at.size() > 4) return {};
    const auto with = [](std::string s, std::size_t i, const char* letter) { return s.replace(i, 1, letter); };
    // One lost; the other "_" are its own.
    for (const std::size_t i : at)
        for (const char* letter : kLetters)
            if (std::string s = with(path, i, letter); there(s)) return s;
    // Two lost. The later one first: the earlier keeps its place.
    for (std::size_t b = 1; b < at.size(); ++b)
        for (std::size_t a = 0; a < b; ++a)
            for (std::size_t y = 0; y < kCommon; ++y) {
                const std::string half = with(path, at[b], kLetters[y]);
                for (std::size_t x = 0; x < kCommon; ++x)
                    if (std::string s = with(half, at[a], kLetters[x]); there(s)) return s;
            }
    return {};
}

/// The short name (8.3) that the card gave a file, with the number `n`: "SUPERM~1.SMC".
inline std::string shortName(const std::string& file, int n) {
    const std::size_t dot = file.find_last_of('.');
    const auto part = [](const std::string& s, std::size_t most) {
        std::string out;
        for (const char c : s) {
            if (c == ' ' || c == '.') continue;
            const auto u = static_cast<unsigned char>(c);
            out += u >= 0x80 || std::string("+,;=[]").find(c) != std::string::npos ? '_' : static_cast<char>(std::toupper(u));
            if (out.size() == most) break;
        }
        return out;
    };
    const std::string stem = part(file.substr(0, dot), 6), ext = dot == std::string::npos ? std::string() : part(file.substr(dot + 1), 3);
    return stem + "~" + std::to_string(n) + (ext.empty() ? "" : "." + ext);
}

/// A folder of the card: what it lists, whether a file opens and its size, and a new name for it.
struct Listed { std::string name; std::int64_t size = 0; };

/// Version 3.4: files listed with a name that does not open them ("Espa_ol")
/// and that no letter fits. The short name does open them: with it, each one
/// gets for good the name it is listed with. Which file a short name is, the
/// list says: the name that leaves it when that file is renamed. Returns how
/// many open now.
///   list() -> std::vector<Listed>, size(name) -> std::int64_t (-1: it does not open), rename(from, to) -> bool
template <class List, class Size, class Rename>
int mend(List&& list, Size&& size, Rename&& rename) {
    std::vector<Listed> before = list(), lost;
    for (const auto& f : before)
        if (f.name.find('_') != std::string::npos && size(f.name) < 0) lost.push_back(f);
    const auto take = [](std::vector<Listed> all, const std::vector<Listed>& gone) {
        for (const auto& g : gone)
            if (const auto it = std::find_if(all.begin(), all.end(), [&](const Listed& f) { return f.name == g.name; }); it != all.end()) all.erase(it);
        return all;
    };
    std::vector<std::string> tried;
    int done = 0;
    for (std::size_t k = 0; k < lost.size(); ++k)
        for (int n = 1; n <= 9; ++n) {
            const std::string brief = shortName(lost[k].name, n);
            if (std::find(tried.begin(), tried.end(), brief) != tried.end()) continue;
            tried.push_back(brief);
            const std::int64_t is = size(brief);
            if (is < 0 || std::none_of(lost.begin(), lost.end(), [&](const Listed& f) { return f.size == is; })) continue;
            if (std::any_of(before.begin(), before.end(), [&](const Listed& f) { return f.name == brief; })) continue; // its whole name
            const std::size_t dot = lost[k].name.find_last_of('.');
            const std::string ext = dot == std::string::npos ? std::string() : lost[k].name.substr(dot);
            const std::string aside = "prisma-renombrando" + ext;
            if (size(aside) >= 0 || !rename(brief, aside)) continue;
            const std::vector<Listed> left = take(before, list());
            if (left.size() != 1) { // not understood: as it was
                (void)rename(aside, brief);
                return done;
            }
            const bool ours = size(left[0].name) < 0 && std::any_of(lost.begin(), lost.end(), [&](const Listed& f) { return f.name == left[0].name; });
            std::string to = left[0].name;
            if (size(to) >= 0) { // two files listed alike
                const std::size_t d = to.find_last_of('.');
                to.insert(d == std::string::npos ? to.size() : d, " 2");
            }
            if (!rename(aside, to)) {
                (void)rename(aside, brief);
                return done;
            }
            done += ours;
            before = list();
        }
    return done;
}

} // namespace names
