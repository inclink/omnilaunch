#pragma once
// What a song file says about itself without playing it (Ronda 75): its
// length, and the picture inside an OGG/Opus file. CPU and file reads only:
// call them on a worker thread.

#include <cstdint>
#include <string>
#include <vector>

namespace songinfo {

// Seconds, or a value <= 0 when it cannot be told. WAV and OGG/Opus are
// exact; MP3 is exact with a Xing/Info/VBRI header and otherwise worked out
// from the size and the bit rate of the first frame.
double seconds(const std::string& path);

// The cover inside an OGG Vorbis or Opus file (METADATA_BLOCK_PICTURE, or
// the older COVERART). The image's bytes (JPG or PNG) go in `out`.
bool oggCover(const std::string& path, std::vector<std::uint8_t>& out);

// "3:25", or "1:02:07" from an hour.
std::string label(double seconds);

// Ronda 78: the song's own name, artist and album, in UTF-8. MP3: ID3v2
// (2.2, 2.3, 2.4; the album artist when there is no artist) or ID3v1 at the
// end; OGG Vorbis / Opus: the comments. Empty fields are not in the file.
struct Tags {
    std::string title, artist, album;
};
bool tags(const std::string& path, Tags& out);

} // namespace songinfo
