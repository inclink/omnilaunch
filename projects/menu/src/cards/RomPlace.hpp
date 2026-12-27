#pragma once
// OmniLaunch-Mod (3.8): what arrives with LocalSend and is a ROM goes to its
// system's folder (roms/nds, roms/snes...), where its page finds it. It is told
// by what is inside, not only by its ending: .zip, .bin, .iso, .chd or .pbp can
// be of several systems. When it is not sure, the file stays where it was.
// Nothing is deleted nor replaced.

#include <string>
#include <vector>

namespace romplace {

/// The page (retro::System) of a ROM, or -1. For a .cue, the .bin it names is
/// looked at in the same folder.
int pageOf(const std::string& path);

struct Moved { std::string from, to; int page; };
/// Moves the ROMs among those files, together those that are one game (.cue and
/// its .bin, .m3u and its discs). `root`: sdmc:/roms.
std::vector<Moved> place(const std::vector<std::string>& files, const std::string& root = "sdmc:/roms");

/// Once: the ROMs that earlier versions left in the received files' folder.
int sweepOnce(const std::string& folder, const std::string& mark, const std::string& root = "sdmc:/roms");

} // namespace romplace
