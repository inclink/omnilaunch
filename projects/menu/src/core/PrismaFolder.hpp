#pragma once
// OmniLaunch-Mod: one folder on the SD card for everything the owner puts in
// by hand or receives (names without accents: they survive USB / MTP copies).

#include <string>

namespace prisma {

inline constexpr const char* kRoot = "sdmc:/Prisma HOME";
inline constexpr const char* kMusic = "sdmc:/Prisma HOME/Musica";             // the player's songs
inline constexpr const char* kMenuMusic = "sdmc:/Prisma HOME/Musica de fondo"; // the menu's own music
inline constexpr const char* kSounds = "sdmc:/Prisma HOME/Sonidos";           // the notice sound
// The owner's sounds for a game card, or the games of a drive, going in and
// out: juego-entra.wav and juego-sale.wav.
inline constexpr const char* kCartSounds = "sdmc:/Prisma HOME/Sonidos/Cartuchos";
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

/// The notice sound: the first WAV / OGG / MP3 of kSounds by name, or empty.
std::string noticeSound();

} // namespace prisma
