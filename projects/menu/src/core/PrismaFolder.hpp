#pragma once
// OmniLaunch-Mod: one folder on the SD card for everything the owner puts in
// by hand or receives (names without accents: they survive USB / MTP copies).

#include <map>
#include <string>

namespace prisma {

inline constexpr const char* kRoot = "sdmc:/Prisma HOME";
inline constexpr const char* kMusic = "sdmc:/Prisma HOME/Musica";             // the player's songs
inline constexpr const char* kMenuMusic = "sdmc:/Prisma HOME/Musica de fondo"; // the menu's own music
inline constexpr const char* kSounds = "sdmc:/Prisma HOME/Sonidos";           // the notice sound
// The owner's sounds for a game card, or the games of a drive, going in and
// out: juego-entra.wav and juego-sale.wav.
inline constexpr const char* kCartSounds = "sdmc:/Prisma HOME/Sonidos/Cartuchos";
// One sound for each tab, when a game of it opens: "PlayStation 2.wav" (the
// names are in kStartSoundsNote, written there).
inline constexpr const char* kStartSounds = "sdmc:/Prisma HOME/Sonidos/Inicio";
// 5.7: the sound of the console turning on: the newest one in it, any name.
inline constexpr const char* kBootSound = "sdmc:/Prisma HOME/Sonidos/Encendido";
// 3.0: a song of its own for each place of the menu, by name: "Ajustes.mp3"
// (the names are in the note written there).
inline constexpr const char* kPlaceMusic = "sdmc:/Prisma HOME/Musica por apartado";
// 3.2: sounds that travel with Prisma HOME (romfs/sounds/incluidos in the
// repository), in folders with the same names as the owner's. They only sound
// where the owner has not put one. Nothing goes there that cannot be given away.
inline constexpr const char* kIncluded = "sdmc:/switch/OmniLaunch/sounds/incluidos";
inline constexpr const char* kImages = "sdmc:/Prisma HOME/Imagenes";
inline constexpr const char* kDownloads = "sdmc:/Prisma HOME/Descargas";

// Where those things lived before. Still read: a file that could not be moved
// (its name is taken in the new folder) stays in its old place.
inline constexpr const char* kOldMusic = "sdmc:/music";
inline constexpr const char* kOldConfigMusic = "sdmc:/config/OmniLaunch/music";
inline constexpr const char* kOldImages = "sdmc:/imagenes";
inline constexpr const char* kOldWallpapers = "sdmc:/switch/OmniLaunch/wallpapers";
inline constexpr const char* kOldDownloads = "sdmc:/descargas";

/// Moves the old folders into the new one and creates what is missing. Never
/// deletes or replaces a file; only folders left empty go. Cheap when there is
/// nothing to move. Call once, with the SD card mounted, before anything reads it.
void prepareFolders();

/// A path saved before the move: its new place when the file is there now,
/// otherwise the same path.
std::string movedPath(const std::string& path);

/// The sound of turning on: the newest WAV / OGG / MP3 of kBootSound, or empty.
std::string bootSound();
/// The notice sound: the first WAV / OGG / MP3 of kSounds by name, or empty.
std::string noticeSound();

/// The sound of a game card going in or out, or empty.
std::string cartSound(bool in);

/// The folder of the included sounds that goes with one of the owner's.
std::string included(const char* ownersFolder);

/// The songs of kPlaceMusic: name of the place (small letters) and file.
std::map<std::string, std::string> placeSongs();

/// The name of a tab in those folders, or nullptr.
const char* tabName(int page);

/// The sound of a tab (its HomeNX page id) when a game opens, or empty.
std::string startSound(int page);

} // namespace prisma
