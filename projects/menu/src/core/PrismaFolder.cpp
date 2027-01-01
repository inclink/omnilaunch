#include "core/PrismaFolder.hpp"
#include "core/DebugLog.hpp"
#include <switchu/sd_commit.hpp>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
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
    {17, "GameCube"}, {18, "Sega"}, {19, "Nintendo DS"}, {20, "PS Vita"}, {21, "Nintendo 3DS"}, {22, "NES"}, {23, "Game Boy"},
    {24, "Wii"}, {25, "Wii U"},
};
// The places that are not a tab, for their songs (CardsPlaces.cpp).
constexpr const char* kPlaceNames[] = {
    "Ajustes", "Galeria", "Biblioteca", "Musica", "Actividad", "Mandos", "Internet", "Almacenamiento",
    "Actualizaciones", "Jugar en linea", "Enviar y recibir", "Noticias",
};
std::string small(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
bool isSound(const std::string& ext) { return ext == ".wav" || ext == ".ogg" || ext == ".mp3"; }

void writePlaceMusicNote() {
    const std::string path = std::string(kPlaceMusic) + "/LEEME.txt";
    std::error_code ec;
    if (fs::exists(path, ec))
        return;
    std::FILE* f = std::fopen(path.c_str(), "w");
    if (!f)
        return;
    std::fputs("Una canci\xC3\xB3n para cada apartado de Prisma HOME.\r\n"
               "Copia aqu\xC3\xAD el archivo con el nombre del apartado. Por ejemplo: Ajustes.mp3\r\n"
               "MP3, OGG o WAV, de cualquier duraci\xC3\xB3n: se repite mientras est\xC3\xA9s ah\xC3\xAD.\r\n"
               "Donde no haya canci\xC3\xB3n sigue la m\xC3\xBAsica del men\xC3\xBA.\r\n\r\nApartados:\r\n", f);
    for (const char* name : kPlaceNames)
        std::fprintf(f, "%s\r\n", name);
    std::fputs("\r\nPesta\xC3\xB1" "as:\r\n", f);
    for (const auto& t : kTabNames)
        std::fprintf(f, "%s\r\n", t.name);
    std::fclose(f);
}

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

const char* tabName(int page) {
    for (const auto& t : kTabNames)
        if (t.page == page) return t.name;
    return nullptr;
}

std::string included(const char* ownersFolder) { return std::string(kIncluded) + (ownersFolder + std::strlen(kRoot)); }

std::string cartSound(bool in) {
    for (const std::string& dir : {std::string(kCartSounds), included(kCartSounds)}) {
        const std::string path = dir + (in ? "/juego-entra.wav" : "/juego-sale.wav");
        std::error_code ec;
        if (fs::is_regular_file(path, ec))
            return path;
    }
    return {};
}

std::map<std::string, std::string> placeSongs() {
    std::map<std::string, std::string> out;
    for (const std::string& dir : {std::string(kPlaceMusic), included(kPlaceMusic)}) { // the owner's first: they stay
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string name = small(it->path().stem().string());
            std::error_code e;
            if (!name.empty() && name[0] != '.' && isSound(small(it->path().extension().string())) && it->is_regular_file(e) && !e)
                out.emplace(name, it->path().string());
        }
    }
    return out;
}

std::string startSound(int page) {
    const char* tab = tabName(page);
    if (!tab)
        return {};
    const std::string want = small(tab);
    for (const std::string& dir : {std::string(kStartSounds), included(kStartSounds)}) {
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (isSound(small(it->path().extension().string())) && small(it->path().stem().string()) == want)
                return it->path().string();
        }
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
    for (const char* dir : {kMusic, kMenuMusic, kSounds, kCartSounds, kStartSounds, kBootSound, kPlaceMusic, kImages, kDownloads}) {
        ec.clear();
        fs::create_directories(dir, ec);
        if (ec)
            DebugLog::log("[prisma] could not create %s: %s", dir, ec.message().c_str());
    }
    writeStartSoundsNote();
    writePlaceMusicNote();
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

std::string bootSound() {
    for (const std::string& dir : {std::string(kBootSound), included(kBootSound)}) {
        std::string best;
        fs::file_time_type when{};
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e;
            const std::string name = it->path().filename().string();
            if (name.empty() || name[0] == '.' || !isSound(small(it->path().extension().string())) || !it->is_regular_file(e) || e)
                continue;
            const auto t = it->last_write_time(e);
            if (best.empty() || (!e && t > when)) { best = it->path().string(); when = t; }
        }
        if (!best.empty())
            return best;
    }
    return {};
}

std::string noticeSound() {
    std::string best;
    for (const std::string& dir : {std::string(kSounds), included(kSounds)}) {
        std::error_code ec;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e;
            if (!it->is_regular_file(e) || e)
                continue;
            const std::string name = it->path().filename().string();
            if (name.empty() || name[0] == '.' || !isSound(small(it->path().extension().string())))
                continue;
            const std::string path = it->path().string();
            if (best.empty() || path < best)
                best = path;
        }
        if (!best.empty())
            break;
    }
    return best;
}

} // namespace prisma
