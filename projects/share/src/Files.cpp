#include "Files.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <sys/stat.h>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace share {

Fault fault;

namespace {
void failed(const std::string& path, const char* step) {
    fault.path = path;
    fault.step = step;
    fault.err = errno;
#ifdef __SWITCH__
    fault.rc = fsdevGetLastResult();
#endif
}
constexpr int kTries = 4; // the card may be busy with something else for a moment
bool again(int& tries) {
    if (++tries >= kTries) return false;
    plat::sleepMs(150u * static_cast<unsigned>(tries));
    errno = 0;
    return true;
}
bool sizeOf(const std::string& path, std::uint64_t& size) {
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
    size = static_cast<std::uint64_t>(st.st_size);
    return true;
}
} // namespace

// ── From here ───────────────────────────────────────────────────────────────
void FileSource::close() {
    if (m_file) std::fclose(m_file);
    m_file = nullptr;
}

Reason FileSource::build(const std::vector<std::string>& paths, std::uint8_t* buf, Manifest& m) {
    m.type = JobType::Files;
    for (const auto& path : paths) {
        Stream s;
        s.path = path;
        if (!safePath(path)) return "path";
        errno = 0;
        for (int tries = 0;;) {
            const bool there = sizeOf(m_root + path, s.size);
            if (there && filePrint((m_root + path).c_str(), s.size, buf, s.print)) break;
            failed(path, there ? "open" : "size");
            if (!again(tries)) return "read";
        }
        m.streams.push_back(s);
        m_paths.push_back(m_root + path);
    }
    if (m.streams.empty()) return "read";
    return m.streams.size() > 4096 ? "toomany" : nullptr;
}

void FileSource::addPictures(const std::vector<std::pair<std::string, std::string>>& list, std::uint8_t* buf, Manifest& m) {
    if (m_paths.empty()) m_first = static_cast<std::uint32_t>(m.streams.size()); // a game: the rest is not of files
    m_picture = static_cast<std::uint32_t>(m.streams.size());
    for (const auto& [to, from] : list) {
        Stream s;
        s.path = to;
        const std::string here = m_root + from;
        if (m.streams.size() >= 4096 || !artPath(to, m.title) || !sizeOf(here, s.size) || s.size == 0 || s.size > kMaxPicture ||
            !filePrint(here.c_str(), s.size, buf, s.print))
            continue;
        m.streams.push_back(s);
        m_paths.push_back(here);
        ++m.pictures;
    }
}

Reason FileSource::read(std::uint32_t stream, std::uint64_t off, std::uint8_t* buf, std::size_t n) {
    errno = 0;
    Reason why = readFile(stream, off, buf, n);
    for (int tries = 0; why && stream < m_picture && again(tries);) {
        close(); // opened again
        why = readFile(stream, off, buf, n);
    }
    if (!why || stream < m_picture) return why;
    // The menu changed it meanwhile: the other console sees it is not the one
    // that was offered, and leaves it out.
    close();
    std::memset(buf, 0, n);
    return nullptr;
}

Reason FileSource::readFile(std::uint32_t stream, std::uint64_t off, std::uint8_t* buf, std::size_t n) {
    if (!m_file || m_open != stream) {
        close();
        m_file = std::fopen(m_paths[stream - m_first].c_str(), "rb");
        if (!m_file) {
            failed(m_paths[stream - m_first], "open");
            return "read";
        }
        std::setvbuf(m_file, nullptr, _IONBF, 0);
        m_open = stream;
        m_at = 0;
    }
    if (m_at != off && std::fseek(m_file, static_cast<long>(off), SEEK_SET) != 0) {
        failed(m_paths[stream - m_first], "seek");
        return "read";
    }
    if (std::fread(buf, 1, n, m_file) != n) {
        failed(m_paths[stream - m_first], "read");
        return "read";
    }
    m_at = off + n;
    return nullptr;
}

// ── Here ────────────────────────────────────────────────────────────────────
void FileSink::look(const Manifest& m, std::uint8_t* buf, std::uint64_t& missing, unsigned& replaces) {
    m_streams = m.streams;
    m_here.assign(m_streams.size(), false);
    missing = 0;
    replaces = 0;
    m_picture = m.firstPicture();
    // What this console's owner chose for the game stays: its cover, its tile
    // icon and the rest (which go together) are only taken where there is none.
    const auto kindOf = [](const std::string& path) {
        return path.find("/covers/") != std::string::npos ? 0 : path.find("/tile_icons/") != std::string::npos ? 1 : 2;
    };
    bool own[3] = {};
    for (std::size_t i = m_picture; i < m_streams.size(); ++i) {
        const int kind = kindOf(m_streams[i].path);
        std::uint64_t size = 0;
        if (kind != 2) own[kind] = own[kind] || sizeOf(m_root + m_streams[i].path, size);
        else
            for (const char* name : {"hero.img", "logo.img", "icon.img"})
                own[2] = own[2] || sizeOf(m_root + m_streams[i].path.substr(0, m_streams[i].path.rfind('/') + 1) + name, size);
    }
    for (std::size_t i = 0; i < m_streams.size(); ++i) {
        if (i >= m_picture) {
            m_here[i] = own[kindOf(m_streams[i].path)];
            if (!m_here[i]) missing += m_streams[i].size;
            continue;
        }
        if (m.type == JobType::Game) { // not of files
            m_here[i] = true;
            continue;
        }
        const auto& s = m_streams[i];
        std::uint64_t size = 0;
        std::uint8_t print[32];
        const std::string path = m_root + s.path;
        const bool there = sizeOf(path, size);
        m_here[i] = there && size == s.size && filePrint(path.c_str(), size, buf, print) &&
                    std::memcmp(print, s.print, sizeof(print)) == 0;
        if (!m_here[i]) missing += s.size;
        if (there && !m_here[i]) ++replaces;
    }
}

Reason FileSink::open(std::uint32_t stream, bool& skip) {
    if (m_here[stream]) {
        skip = true;
        return nullptr;
    }
    const std::string to = part(stream);
    for (std::size_t at = to.find('/', m_root.size()); at != std::string::npos; at = to.find('/', at + 1))
        ::mkdir(to.substr(0, at).c_str(), 0777);
    m_journal.note("F " + to);
    m_file = std::fopen(to.c_str(), "wb");
    if (!m_file && stream >= m_picture) {
        skip = true;
        return nullptr;
    }
    if (!m_file) {
        failed(m_streams[stream].path, "open");
        return "write";
    }
    std::setvbuf(m_file, nullptr, _IONBF, 0);
    m_parts.push_back(stream);
    return nullptr;
}

Reason FileSink::write(std::uint32_t stream, std::uint64_t off, const std::uint8_t* buf, std::size_t n) {
    if (stream >= m_picture) { // what went wrong is seen when it closes
        std::fwrite(buf, 1, n, m_file);
        return nullptr;
    }
    // FAT32 takes files of up to 4 GB.
    if (std::fwrite(buf, 1, n, m_file) != n) {
        failed(m_streams[stream].path, "write");
        return off + n > 0xFFFF0000ull && off < 0x100000000ull ? "fat32" : "write";
    }
    return nullptr;
}

Reason FileSink::close(std::uint32_t stream) {
    const bool ok = std::fclose(m_file) == 0;
    m_file = nullptr;
    std::uint64_t size = 0;
    if (stream >= m_picture) {
        const auto& s = m_streams[stream];
        std::uint8_t print[32];
        const std::unique_ptr<std::uint8_t[]> buf(new (std::nothrow) std::uint8_t[2 * 64 * 1024 + 8]); // as filePrint
        const bool good = ok && buf && sizeOf(part(stream), size) && size == s.size &&
                          filePrint(part(stream).c_str(), size, buf.get(), print) && std::memcmp(print, s.print, sizeof(print)) == 0;
        if (!good) {
            std::remove(part(stream).c_str());
            m_parts.pop_back();
        }
        return nullptr;
    }
    return ok && sizeOf(part(stream), size) && size == m_streams[stream].size ? nullptr : "write";
}

Reason FileSink::finish() {
    while (!m_parts.empty()) {
        const std::uint32_t i = m_parts.back();
        const std::string from = part(i), to = m_root + m_streams[i].path, old = to + ".prisma-old";
        // The one that was there leaves only once the new one has its name.
        std::remove(old.c_str());
        const bool had = std::rename(to.c_str(), old.c_str()) == 0;
        if (std::rename(from.c_str(), to.c_str()) != 0) {
            if (had) std::rename(old.c_str(), to.c_str());
            if (i < m_picture) {
                failed(m_streams[i].path, "name");
                return "write";
            }
            std::remove(from.c_str());
        } else if (had) std::remove(old.c_str());
        m_parts.pop_back();
    }
    return nullptr;
}

void FileSink::abandon() {
    if (m_file) std::fclose(m_file);
    m_file = nullptr;
    for (const auto i : m_parts) std::remove(part(i).c_str());
    m_parts.clear();
}

} // namespace share
