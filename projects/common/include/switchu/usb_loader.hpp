#pragma once

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <istream>
#include <unordered_set>

// USB Loader NX (its module inside ams.mitm) keeps the contents of the games
// it has served from a USB drive in one file. Its titles are told apart here.
namespace switchu::usb_loader {

inline constexpr const char* kKnownContentsPath = "sdmc:/usbloadernx/data/known_contents.bin";
inline constexpr std::uint32_t kMagic = 0x4B4C5355; // "USLK"
inline constexpr std::uint32_t kVersion = 1;
inline constexpr std::uint32_t kEntrySize = 0x38;
inline constexpr std::uint32_t kProgramIdOffset = 0x10;
inline constexpr std::uint32_t kMaxEntries = 65536;

/// The application a program belongs to: programs of one game differ only in
/// the low bits.
inline constexpr std::uint64_t applicationOf(std::uint64_t programId) { return programId & ~std::uint64_t{0x1FFF}; }

inline std::unordered_set<std::uint64_t> parseKnownContents(std::istream& is) {
    std::unordered_set<std::uint64_t> titles;
    std::uint32_t header[4]{};
    if (!is.read(reinterpret_cast<char*>(header), sizeof(header)) || header[0] != kMagic || header[1] != kVersion)
        return titles;
    const std::uint32_t count = header[2] < kMaxEntries ? header[2] : kMaxEntries;
    char entry[kEntrySize];
    for (std::uint32_t i = 0; i < count && is.read(entry, sizeof(entry)); ++i) {
        std::uint64_t id = 0;
        std::memcpy(&id, entry + kProgramIdOffset, sizeof(id));
        if (id != 0)
            titles.insert(applicationOf(id));
    }
    return titles;
}

inline std::unordered_set<std::uint64_t> loadTitleIds(const std::filesystem::path& path = kKnownContentsPath) {
    std::ifstream file(path, std::ios::binary);
    return file.is_open() ? parseKnownContents(file) : std::unordered_set<std::uint64_t>{};
}

} // namespace switchu::usb_loader
