#include "core/PrismaFolder.hpp"
#include "core/DebugLog.hpp"
#include <switchu/sd_commit.hpp>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace prisma {
namespace {

struct Move { const char* from; const char* to; };
constexpr Move kMoves[] = {
    {kOldMusic, kMusic},
    {kOldConfigMusic, kMusic},
    {kOldImages, kImages},
    {kOldWallpapers, kImages},
    {kOldDownloads, kDownloads},
};

struct Result { unsigned moved = 0, kept = 0; };

void moveInto(const fs::path& from, const fs::path& to, Result& r) {
    std::error_code ec;
    const bool taken = fs::exists(to, ec);
    if (ec) { ++r.kept; return; }
    if (!taken) {
        // The whole folder at once: one rename, however much it holds.
        fs::rename(from, to, ec);
        if (!ec) { ++r.moved; return; }
        ec.clear();
        fs::create_directories(to, ec);
        if (ec) { ++r.kept; return; }
    }
    // Listed before moving: renaming entries while reading a folder skips some.
    std::vector<fs::path> entries;
    for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec))
        entries.push_back(it->path());
    ec.clear();
    for (const auto& source : entries) {
        const fs::path target = to / source.filename();
        std::error_code e;
        const bool exists = fs::exists(target, e);
        if (e) { ++r.kept; continue; }
        if (!exists) {
            fs::rename(source, target, e);
            if (e) ++r.kept; else ++r.moved;
        } else if (fs::is_directory(source, e) && fs::is_directory(target, e)) {
            moveInto(source, target, r);
        } else {
            ++r.kept; // same name in both places: both stay
        }
    }
    if (fs::is_empty(from, ec) && !ec)
        fs::remove(from, ec); // only ever an empty folder
}

} // namespace

namespace {
// The names a sound can have, whatever the language of the menu is.
struct TabName { int page; const char* name; };
constexpr TabName kTabNames[] = {
    {0, "Juegos"}, {1, "Homebrew"}, {2, "Nintendo"}, {3, "Multimedia"}, {10, "Arcade"}, {11, "SNES"},
    {12, "Game Boy Advance"}, {13, "Nintendo 64"}, {14, "PlayStation"}, {15, "PSP"}, {16, "PlayStation 2"},
    {17, "GameCube"}, {18, "Sega"}, {19, "Nintendo DS"}, {20, "PS Vita"}, {21, "Nintendo 3DS"},
};
void writeStartSoundsNote() {
    const std::string path = std::string(kStartSounds) + "/LEEME.txt";
    std::error_code ec;
    if (fs::exists(path, ec))
        return;
    std::FILE* f = std::fopen(path.c_str(), "w");
    if (!f)
        return;
    std::fputs("Sonido al iniciar un juego, uno por pesta\xC3\xB1" "a.\r\n"
               "Copia aqu\xC3\xAD el archivo con el nombre de la pesta\xC3\xB1" "a. Por ejemplo: PlayStation 2.wav\r\n"
               "WAV (8 MB m\xC3\xA1x.), OGG o MP3 (1 MB m\xC3\xA1x.). Suena hasta 10 segundos.\r\n\r\nNombres:\r\n", f);
    for (const auto& t : kTabNames)
        std::fprintf(f, "%s\r\n", t.name);
    std::fclose(f);
}
} // namespace

std::string startSound(int page) {
    const auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };
    std::string want;
    for (const auto& t : kTabNames)
        if (t.page == page) want = lower(t.name);
    if (want.empty())
        return {};
    std::error_code ec;
    for (fs::directory_iterator it(kStartSounds, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string ext = lower(it->path().extension().string());
        if ((ext == ".wav" || ext == ".ogg" || ext == ".mp3") && lower(it->path().stem().string()) == want)
            return it->path().string();
    }
    return {};
}

void prepareFolders() {
    std::error_code ec;
    fs::create_directories(kRoot, ec);
    Result r;
    for (const auto& m : kMoves) {
        ec.clear();
        if (fs::is_directory(m.from, ec) && !ec)
            moveInto(m.from, m.to, r);
    }
    for (const char* dir : {kMusic, kMenuMusic, kSounds, kCartSounds, kStartSounds, kImages, kDownloads}) {
        ec.clear();
        fs::create_directories(dir, ec);
        if (ec)
            DebugLog::log("[prisma] could not create %s: %s", dir, ec.message().c_str());
    }
    writeStartSoundsNote();
    if (r.moved > 0) {
        switchu::commitSdCard("prisma folders");
        DebugLog::log("[prisma] folders: %u moved, %u left in place", r.moved, r.kept);
    }
}

std::string movedPath(const std::string& path) {
    for (const auto& m : kMoves) {
        const std::string prefix = std::string(m.from) + "/";
        if (path.size() <= prefix.size() || path.compare(0, prefix.size(), prefix) != 0)
            continue;
        std::error_code ec;
        if (fs::exists(path, ec))
            return path; // stayed in its old place
        const std::string now = std::string(m.to) + "/" + path.substr(prefix.size());
        return fs::exists(now, ec) && !ec ? now : path;
    }
    return path;
}

std::string noticeSound() {
    std::string best;
    std::error_code ec;
    for (fs::directory_iterator it(kSounds, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        if (!it->is_regular_file(e) || e)
            continue;
        const std::string name = it->path().filename().string();
        std::string ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (name.empty() || name[0] == '.' || (ext != ".wav" && ext != ".ogg" && ext != ".mp3"))
            continue;
        const std::string path = it->path().string();
        if (best.empty() || path < best)
            best = path;
    }
    return best;
}

} // namespace prisma
