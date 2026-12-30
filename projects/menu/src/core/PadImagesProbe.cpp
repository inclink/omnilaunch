#include "core/PadImagesProbe.hpp"
#include "core/DebugLog.hpp"
#include "core/Yaz0.hpp"

#include <switch.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace padimages {

namespace {

constexpr const char* kOut = "sdmc:/config/OmniLaunch/pads_images.txt";
constexpr const char* kPart = "sdmc:/config/OmniLaunch/pads_images.part";
constexpr std::size_t kMaxFile = 24u << 20, kMaxPlain = 48u << 20;

using Bytes = std::vector<std::uint8_t>;

// Every read is checked: these files are not ours and their format may change.
template <typename T>
bool get(const Bytes& b, std::uint64_t at, T& out) {
    if (at > b.size() || b.size() - at < sizeof(T))
        return false;
    std::memcpy(&out, b.data() + at, sizeof(T));
    return true;
}

bool magicAt(const Bytes& b, std::uint64_t at, const char* four) {
    return at <= b.size() && b.size() - at >= 4 && std::memcmp(b.data() + at, four, 4) == 0;
}

bool readFile(const std::string& path, Bytes& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    bool ok = size > 0 && static_cast<std::size_t>(size) <= kMaxFile;
    if (ok) {
        out.resize(static_cast<std::size_t>(size));
        ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    }
    std::fclose(f);
    return ok;
}

void listTextures(std::FILE* out, const Bytes& b) {
    for (std::uint64_t at = 0; at + 4 <= b.size(); at += 8) {
        if (!magicAt(b, at, "BNTX"))
            continue;
        std::uint32_t count = 0;
        std::uint64_t table = 0;
        if (!get(b, at + 0x24, count) || !get(b, at + 0x28, table) || count > 4096)
            continue;
        std::fprintf(out, "    textures: %u\n", count);
        for (std::uint32_t i = 0; i < count; ++i) {
            std::uint64_t info = 0, name = 0;
            std::uint32_t format = 0, w = 0, h = 0;
            std::uint16_t len = 0;
            if (!get(b, at + table + i * 8ull, info) || info > b.size() || !magicAt(b, at + info, "BRTI") ||
                !get(b, at + info + 0x1C, format) || !get(b, at + info + 0x24, w) || !get(b, at + info + 0x28, h) ||
                !get(b, at + info + 0x60, name) || name > b.size() || !get(b, at + name, len))
                break;
            const std::uint64_t text = at + name + 2;
            if (len > 256 || text > b.size() || b.size() - text < len)
                break;
            std::fprintf(out, "      %.*s %ux%u format=0x%x\n", static_cast<int>(len),
                         reinterpret_cast<const char*>(b.data() + text), w, h, format);
        }
    }
}

void listArchive(std::FILE* out, const Bytes& raw) {
    Bytes plain;
    const bool packed = magicAt(raw, 0, "Yaz0");
    if (packed && !yaz0::unpack(raw, plain, kMaxPlain)) {
        std::fprintf(out, "    (cannot unpack)\n");
        return;
    }
    const Bytes& b = packed ? plain : raw;
    if (magicAt(b, 0, "SARC")) {
        std::uint16_t header = 0, nodes = 0;
        if (get(b, 4, header) && get(b, header + 6ull, nodes)) {
            const std::uint64_t first = header + 12ull, names = first + nodes * 16ull + 8;
            for (std::uint32_t i = 0; i < nodes; ++i) {
                std::uint32_t attr = 0, from = 0, to = 0;
                if (!get(b, first + i * 16ull + 4, attr) || !get(b, first + i * 16ull + 8, from) ||
                    !get(b, first + i * 16ull + 12, to))
                    break;
                const std::uint64_t at = names + (attr & 0xFFFFFF) * 4ull;
                if (at >= b.size())
                    break;
                const char* name = reinterpret_cast<const char*>(b.data() + at);
                const std::size_t most = std::min<std::size_t>(256, b.size() - at);
                const void* end = std::memchr(name, 0, most);
                const int len = static_cast<int>(end ? static_cast<const char*>(end) - name : static_cast<std::ptrdiff_t>(most));
                std::fprintf(out, "    %.*s %u\n", len, name, to >= from ? to - from : 0);
            }
        }
    }
    listTextures(out, b);
}

void walk(std::FILE* out, const std::string& dir, int depth, int& files, const std::function<bool()>& stop) {
    DIR* d = depth > 6 ? nullptr : opendir((dir + "/").c_str());
    if (!d)
        return;
    std::vector<std::string> dirs, names;
    while (const dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name == "." || name == "..")
            continue;
        (e->d_type == DT_DIR ? dirs : names).push_back(name);
    }
    closedir(d);
    for (const auto& name : names) {
        if (++files > 1500 || stop())
            return;
        const std::string path = dir + "/" + name;
        struct stat st{};
        stat(path.c_str(), &st);
        std::fprintf(out, "  %s %lld\n", path.c_str(), static_cast<long long>(st.st_size));
        Bytes raw;
        const bool message = path.find("/message") != std::string::npos; // texts: many, and no pictures
        if (!message && static_cast<std::size_t>(st.st_size) <= kMaxFile && readFile(path, raw))
            listArchive(out, raw);
    }
    for (const auto& name : dirs)
        walk(out, dir + "/" + name, depth + 1, files, stop);
}

} // namespace

void listOnce(const std::function<bool()>& stop) {
    struct stat st{};
    if (stat(kOut, &st) == 0)
        return;
    std::FILE* out = std::fopen(kPart, "w");
    if (!out)
        return;
    // The controllers screen, and the one that draws the "connected" notice.
    for (const std::uint64_t id : {0x0100000000001003ull, 0x010000000000100Cull}) {
        const Result rc = romfsMountDataStorageFromProgram(id, "padimg");
        std::fprintf(out, "%016llx mount rc=0x%x\n", static_cast<unsigned long long>(id), rc);
        int files = 0;
        if (R_SUCCEEDED(rc)) {
            walk(out, "padimg:", 0, files, stop);
            romfsUnmount("padimg");
        }
        DebugLog::log("[pads] pictures of %016llx: rc=0x%x files=%d", static_cast<unsigned long long>(id), rc, files);
    }
    const bool ok = std::fclose(out) == 0 && !stop();
    if (!ok || std::rename(kPart, kOut) != 0)
        std::remove(kPart);
}

} // namespace padimages
