#include "core/ConsoleFaces.hpp"
#include "core/DebugLog.hpp"
#include "core/Yaz0.hpp"
#include <algorithm>
#include <cstdio>
#include <dirent.h>
#include <mutex>
#include <switch.h>

namespace console_faces {

namespace {
constexpr u64 kAvatarImage = 0x010000000000080AULL; // the system's own data with them
constexpr const char* kMount = "faces";
constexpr const char* kFolder = "faces:/chara/";
constexpr long kMostPacked = 1024 * 1024;
std::mutex g_mutex;
int g_open = 0, g_last = 0; // which one is open, 0 none

void closeNow() {
    if (g_open) romfsUnmount(kMount);
    g_open = 0;
}
} // namespace

int open(std::vector<std::string>& out) {
    std::lock_guard<std::mutex> lock(g_mutex);
    closeNow();
    out.clear();
    const Result rc = romfsMountFromDataArchive(kAvatarImage, NcmStorageId_BuiltInSystem, kMount);
    if (R_FAILED(rc)) {
        DebugLog::log("[faces] the console's pictures: rc=0x%x", rc);
        return 0;
    }
    g_open = ++g_last;
    if (DIR* dir = opendir(kFolder)) {
        while (const dirent* e = readdir(dir)) {
            const std::string name = e->d_name;
            if (name.size() > 4 && name.compare(name.size() - 4, 4, ".szs") == 0) out.push_back(name);
        }
        closedir(dir);
    }
    std::sort(out.begin(), out.end());
    DebugLog::log("[faces] the console has %zu pictures", out.size());
    return g_open;
}

face::Pixels read(int opened, const std::string& name) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::FILE* f = opened && opened == g_open ? std::fopen((kFolder + name).c_str(), "rb") : nullptr;
    if (!f)
        return {};
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<std::uint8_t> packed;
    if (size > 0 && size <= kMostPacked) {
        packed.resize(static_cast<std::size_t>(size));
        if (std::fread(packed.data(), 1, packed.size(), f) != packed.size()) packed.clear();
    }
    std::fclose(f);
    face::Pixels out;
    // Plain RGBA of 256 x 256, once unpacked; anything else is not one of these.
    if (packed.size() == face::kBytes)
        return packed;
    if (!yaz0::unpack(packed, out, face::kBytes) || out.size() != face::kBytes) {
        DebugLog::log("[faces] %s is not as expected (%ld bytes, %zu unpacked)", name.c_str(), size, out.size());
        return {};
    }
    return out;
}

void close(int opened) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (opened && opened == g_open) closeNow();
}

} // namespace console_faces
