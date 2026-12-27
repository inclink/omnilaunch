#pragma once
// OmniLaunch-Mod (3.9): Prisma HOME to give to somebody else. The package is the
// published OmniLaunch.zip, whole, with two files more: how this console looks
// (switch/OmniLaunch/look.json, read once by a console that has no settings yet)
// and how to install it. Nothing personal goes in it. Plain C++: tools/tour_test.

#include <string>
#include <utility>
#include <vector>

namespace sharepack {

inline constexpr const char* kLookInZip = "switch/OmniLaunch/look.json";

/// Of a config.json, only what is look and taste: no games, friends, keys,
/// pictures nor songs. Empty: it could not be read.
std::string lookOf(const std::string& configJson);

/// How to install it, in Spanish and English.
std::string readMe(const std::string& version);

/// Adds files to the end of a ZIP. False with `error`; then the ZIP is no good.
bool append(const std::string& zip, const std::vector<std::pair<std::string, std::string>>& files, std::string& error);

/// What a console needs from it. Empty: all there; else the first one missing.
std::string missing(const std::vector<std::string>& names);
/// The names in a ZIP.
std::vector<std::string> names(const std::string& zip);

} // namespace sharepack
