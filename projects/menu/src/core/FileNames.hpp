#pragma once
// Names the console cannot give back (version 2.5). It lists "Español.smc" as
// "Espa_ol.smc", a name with which it then finds nothing. The real letter is
// looked for by asking for the file with each one that fits. Only std:
// tools/online_test runs it.

#include <cstddef>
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

} // namespace names
