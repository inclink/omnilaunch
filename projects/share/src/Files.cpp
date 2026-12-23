#include "Files.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

namespace share {

namespace {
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
        if (!sizeOf(m_root + path, s.size) || !filePrint((m_root + path).c_str(), s.size, buf, s.print)) return "read";
        m.streams.push_back(s);
        m_paths.push_back(m_root + path);
    }
    if (m.streams.empty()) return "read";
    return m.streams.size() > 4096 ? "toomany" : nullptr;
}

Reason FileSource::read(std::uint32_t stream, std::uint64_t off, std::uint8_t* buf, std::size_t n) {
    if (!m_file || m_open != stream) {
        close();
        m_file = std::fopen(m_paths[stream].c_str(), "rb");
        if (!m_file) return "read";
        std::setvbuf(m_file, nullptr, _IONBF, 0);
        m_open = stream;
        m_at = 0;
    }
    if (m_at != off && std::fseek(m_file, static_cast<long>(off), SEEK_SET) != 0) return "read";
    if (std::fread(buf, 1, n, m_file) != n) return "read";
    m_at = off + n;
    return nullptr;
}

// ── Here ────────────────────────────────────────────────────────────────────
void FileSink::look(const Manifest& m, std::uint8_t* buf, std::uint64_t& missing, unsigned& replaces) {
    m_streams = m.streams;
    m_here.assign(m_streams.size(), false);
    missing = 0;
    replaces = 0;
    for (std::size_t i = 0; i < m_streams.size(); ++i) {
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
    if (!m_file) return "write";
    std::setvbuf(m_file, nullptr, _IONBF, 0);
    m_parts.push_back(stream);
    return nullptr;
}

Reason FileSink::write(std::uint32_t, std::uint64_t off, const std::uint8_t* buf, std::size_t n) {
    // FAT32 takes files of up to 4 GB.
    if (std::fwrite(buf, 1, n, m_file) != n) return off + n > 0xFFFF0000ull && off < 0x100000000ull ? "fat32" : "write";
    return nullptr;
}

Reason FileSink::close(std::uint32_t stream) {
    const bool ok = std::fclose(m_file) == 0;
    m_file = nullptr;
    std::uint64_t size = 0;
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
            return "write";
        }
        if (had) std::remove(old.c_str());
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
