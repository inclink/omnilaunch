#pragma once

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <istream>
#include <array>
#include <set>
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

using ContentId = std::array<std::uint8_t, 16>;

/// The contents of one game (with its update and DLC) that a drive serves.
inline std::set<ContentId> parseContentsOf(std::istream& is, std::uint64_t applicationId) {
    std::set<ContentId> contents;
    std::uint32_t header[4]{};
    if (!is.read(reinterpret_cast<char*>(header), sizeof(header)) || header[0] != kMagic || header[1] != kVersion)
        return contents;
    const std::uint32_t count = header[2] < kMaxEntries ? header[2] : kMaxEntries;
    char entry[kEntrySize];
    for (std::uint32_t i = 0; i < count && is.read(entry, sizeof(entry)); ++i) {
        std::uint64_t id = 0;
        std::memcpy(&id, entry + kProgramIdOffset, sizeof(id));
        if (applicationOf(id) != applicationId)
            continue;
        ContentId content;
        std::memcpy(content.data(), entry, content.size());
        contents.insert(content);
    }
    return contents;
}

inline std::set<ContentId> loadContentsOf(std::uint64_t applicationId,
                                          const std::filesystem::path& path = kKnownContentsPath) {
    std::ifstream file(path, std::ios::binary);
    return file.is_open() ? parseContentsOf(file, applicationId) : std::set<ContentId>{};
}

inline std::unordered_set<std::uint64_t> loadTitleIds(const std::filesystem::path& path = kKnownContentsPath) {
    std::ifstream file(path, std::ios::binary);
    return file.is_open() ? parseKnownContents(file) : std::unordered_set<std::uint64_t>{};
}

/// Written by the daemon: the titles whose kept icon is the game's own, without
/// the mark the module draws in it. Prisma puts its mark on those.
inline constexpr const char* kPlainIconsPath = "sdmc:/config/OmniLaunch/cart_install/usb_plain_icons.txt";

inline std::unordered_set<std::uint64_t> loadPlainIcons(const std::filesystem::path& path = kPlainIconsPath) {
    std::unordered_set<std::uint64_t> titles;
    std::ifstream file(path);
    std::uint64_t id = 0;
    while (file >> std::hex >> id)
        titles.insert(id);
    return titles;
}

} // namespace switchu::usb_loader
