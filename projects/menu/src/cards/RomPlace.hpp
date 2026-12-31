#pragma once
// OmniLaunch-Mod (3.8): what arrives with LocalSend and is a ROM goes to its
// system's folder (roms/nds, roms/snes...), where its page finds it. It is told
// by what is inside, not only by its ending: .zip, .bin, .iso, .chd or .pbp can
// be of several systems. When it is not sure, the file stays where it was.
// Nothing is deleted nor replaced.

#include <cstdint>
#include <string>
#include <vector>

namespace romplace {

/// 4.0: a PS Vita game (.vpk, .pkg) or its licence (work.bin, .rif): not a ROM
/// that opens by itself, Vista installs it. By what is inside as well.
bool forVista(const std::string& path);
inline constexpr const char* kVistaInstall = "sdmc:/switch/vista/install";
inline constexpr int kVitaPage = 20;

/// The page (retro::System) of a ROM, or -1. For a .cue, the .bin it names is
/// looked at in the same folder.
int pageOf(const std::string& path);

/// GameCube (17), Wii (24) or Wii U (25), or -1: a disc game by its header.
int discOf(const std::string& path);
/// The title id of a 3DS file (.3ds, .cci, .cxi, .cia) by its header, or 0. Its
/// upper half: 00040000 a game, 00040002 a demo, 0004000E an update, 0004008C DLC.
std::uint64_t ctrTitle(const std::string& path);
/// A Wii U game as a folder: with its code and its content.
bool isWiiUFolder(const std::string& path);
/// The files of a game: itself, and its other parts if it was cut for a FAT32
/// card (NAME.part0, NAME.part1...; NAME.wbfs, NAME.wbf1...).
std::vector<std::string> piecesOf(const std::string& path);

struct Moved { std::string from, to; int page; };
/// Moves the ROMs among those files, together those that are one game (.cue and
/// its .bin, .m3u and its discs). `root`: sdmc:/roms. Those of PS Vita go to `vista`.
std::vector<Moved> place(const std::vector<std::string>& files, const std::string& root = "sdmc:/roms", const std::string& vista = kVistaInstall);

/// Once: the ROMs that earlier versions left in the received files' folder.
int sweepOnce(const std::string& folder, const std::string& mark, const std::string& root = "sdmc:/roms");

} // namespace romplace
