#include "core/SongInfo.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace songinfo {

namespace {

struct File {
    FILE* f = nullptr;
    explicit File(const std::string& path) : f(std::fopen(path.c_str(), "rb")) {}
    ~File() { if (f) std::fclose(f); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    long size() const {
        if (!f || std::fseek(f, 0, SEEK_END) != 0) return -1;
        const long n = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        return n;
    }
    bool read(long at, void* out, std::size_t n) const {
        return f && std::fseek(f, at, SEEK_SET) == 0 && std::fread(out, 1, n, f) == n;
    }
};

std::uint32_t le32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 |
           static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
}
std::uint32_t be32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) << 24 | static_cast<std::uint32_t>(p[1]) << 16 |
           static_cast<std::uint32_t>(p[2]) << 8 | static_cast<std::uint32_t>(p[3]);
}
std::uint64_t le64(const std::uint8_t* p) {
    return static_cast<std::uint64_t>(le32(p)) | static_cast<std::uint64_t>(le32(p + 4)) << 32;
}

std::string lowerExt(const std::string& path) {
    const auto slash = path.find_last_of('/');
    const auto dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return {};
    std::string e = path.substr(dot);
    for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e;
}

// ── WAV ─────────────────────────────────────────────────────────────────────
double wavSeconds(const File& f, long size) {
    std::uint8_t h[12];
    if (size < 44 || !f.read(0, h, 12) || std::memcmp(h, "RIFF", 4) != 0 || std::memcmp(h + 8, "WAVE", 4) != 0)
        return 0.0;
    std::uint32_t byteRate = 0, data = 0;
    bool haveData = false;
    long at = 12;
    for (int guard = 0; at + 8 <= size && guard < 64 && (!byteRate || !haveData); ++guard) {
        std::uint8_t c[8];
        if (!f.read(at, c, 8)) break;
        const std::uint32_t n = le32(c + 4);
        if (std::memcmp(c, "fmt ", 4) == 0 && n >= 16) {
            std::uint8_t fmt[16];
            if (!f.read(at + 8, fmt, 16)) break;
            byteRate = le32(fmt + 8);
        } else if (std::memcmp(c, "data", 4) == 0) {
            data = n;
            haveData = true;
            // A file cut short (or "size unknown"): what is really there.
            if (static_cast<long>(at + 8 + n) > size || n == 0xFFFFFFFFu)
                data = static_cast<std::uint32_t>(size - at - 8);
        }
        at += 8 + static_cast<long>(n) + (n & 1);
    }
    return byteRate && haveData ? static_cast<double>(data) / byteRate : 0.0;
}

// ── OGG (Vorbis, Opus) ──────────────────────────────────────────────────────
// The first packets of the stream, read page by page (comment headers with
// a picture can span many pages).
std::vector<std::vector<std::uint8_t>> oggPackets(const File& f, long size, std::size_t want, std::size_t limit) {
    std::vector<std::vector<std::uint8_t>> packets;
    std::vector<std::uint8_t> cur;
    long at = 0;
    std::size_t total = 0;
    while (packets.size() < want && at + 27 <= size) {
        std::uint8_t h[27];
        if (!f.read(at, h, 27) || std::memcmp(h, "OggS", 4) != 0) break;
        const int nseg = h[26];
        std::uint8_t segs[255];
        if (!f.read(at + 27, segs, static_cast<std::size_t>(nseg))) break;
        long body = at + 27 + nseg;
        for (int i = 0; i < nseg && packets.size() < want; ++i) {
            const std::size_t n = segs[i];
            if ((total += n) > limit) return packets;
            const std::size_t old = cur.size();
            cur.resize(old + n);
            if (n && !f.read(body, cur.data() + old, n)) return packets;
            body += static_cast<long>(n);
            if (n < 255) {
                packets.push_back(std::move(cur));
                cur.clear();
            }
        }
        long next = at + 27 + nseg;
        for (int i = 0; i < nseg; ++i) next += segs[i];
        at = next;
    }
    return packets;
}

double oggSeconds(const File& f, long size) {
    const auto first = oggPackets(f, size, 1, 1024);
    if (first.empty()) return 0.0;
    const auto& p = first.front();
    double rate = 0.0;
    std::uint64_t skip = 0;
    if (p.size() >= 16 && p[0] == 1 && std::memcmp(p.data() + 1, "vorbis", 6) == 0) {
        rate = le32(p.data() + 12);
    } else if (p.size() >= 12 && std::memcmp(p.data(), "OpusHead", 8) == 0) {
        rate = 48000.0; // Opus positions always count at 48 kHz
        skip = static_cast<std::uint64_t>(p[10]) | static_cast<std::uint64_t>(p[11]) << 8;
    }
    if (rate <= 0.0) return 0.0;
    // The last page that ends a packet holds the position of the last sample.
    const long tail = std::min<long>(size, 128 * 1024);
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(tail));
    if (!f.read(size - tail, buf.data(), buf.size())) return 0.0;
    for (long i = tail - 27; i >= 0; --i) {
        const std::uint8_t* q = buf.data() + i;
        if (q[0] != 'O' || q[1] != 'g' || q[2] != 'g' || q[3] != 'S' || q[4] != 0) continue;
        const std::uint64_t g = le64(q + 6);
        if (g == ~0ULL) continue;
        return g > skip ? static_cast<double>(g - skip) / rate : 0.0;
    }
    return 0.0;
}

// ── MP3 ─────────────────────────────────────────────────────────────────────
struct Mp3Frame {
    int version = 0; // 1 = MPEG-1, 2 = MPEG-2, 25 = MPEG-2.5
    int layer = 0;
    int bitrate = 0; // kbit/s
    int rate = 0;
    bool mono = false;
    int length = 0; // bytes
    int samples = 0;
};

bool mp3Frame(const std::uint8_t* h, Mp3Frame& fr) {
    if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0) return false;
    const int v = (h[1] >> 3) & 3, l = (h[1] >> 1) & 3, bi = (h[2] >> 4) & 15, si = (h[2] >> 2) & 3;
    if (v == 1 || l == 0 || bi == 0 || bi == 15 || si == 3) return false;
    static const int kRates[3][3] = {{44100, 48000, 32000}, {22050, 24000, 16000}, {11025, 12000, 8000}};
    static const int kBit[5][15] = {
        {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448}, // MPEG-1 layer I
        {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384},    // MPEG-1 layer II
        {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},     // MPEG-1 layer III
        {0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256},    // MPEG-2 layer I
        {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160}};        // MPEG-2 layers II, III
    fr.version = v == 3 ? 1 : v == 2 ? 2 : 25;
    fr.layer = 4 - l;
    const bool one = fr.version == 1;
    fr.bitrate = kBit[one ? fr.layer - 1 : (fr.layer == 1 ? 3 : 4)][bi];
    fr.rate = kRates[one ? 0 : fr.version == 2 ? 1 : 2][si];
    fr.mono = ((h[3] >> 6) & 3) == 3;
    const int pad = (h[2] >> 1) & 1;
    if (fr.layer == 1) {
        fr.samples = 384;
        fr.length = (12 * fr.bitrate * 1000 / fr.rate + pad) * 4;
    } else {
        fr.samples = fr.layer == 3 && !one ? 576 : 1152;
        fr.length = (fr.samples / 8) * fr.bitrate * 1000 / fr.rate + pad;
    }
    return fr.length > 4;
}

double mp3Seconds(const File& f, long size) {
    long start = 0;
    std::uint8_t id3[10];
    // ID3v2 tags in front (sometimes more than one).
    for (int guard = 0; guard < 4 && f.read(start, id3, 10) && std::memcmp(id3, "ID3", 3) == 0; ++guard) {
        const long n = (id3[6] & 0x7F) << 21 | (id3[7] & 0x7F) << 14 | (id3[8] & 0x7F) << 7 | (id3[9] & 0x7F);
        start += 10 + n + ((id3[5] & 0x10) ? 10 : 0);
    }
    if (start >= size) return 0.0;
    const long window = std::min<long>(size - start, 128 * 1024);
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(window));
    if (!f.read(start, buf.data(), buf.size())) return 0.0;
    for (long i = 0; i + 4 <= window; ++i) {
        Mp3Frame fr;
        if (!mp3Frame(buf.data() + i, fr)) continue;
        // Another frame right after it: a real start, not stray bytes.
        Mp3Frame next;
        const long j = i + fr.length;
        if (j + 4 <= window && !mp3Frame(buf.data() + j, next)) continue;
        const long side = fr.version == 1 ? (fr.mono ? 17 : 32) : (fr.mono ? 9 : 17);
        const long x = i + 4 + side;
        if (x + 12 <= window && (std::memcmp(buf.data() + x, "Xing", 4) == 0 || std::memcmp(buf.data() + x, "Info", 4) == 0) &&
            (be32(buf.data() + x + 4) & 1)) {
            const std::uint32_t frames = be32(buf.data() + x + 8);
            if (frames) return static_cast<double>(frames) * fr.samples / fr.rate;
        }
        const long vb = i + 4 + 32;
        if (vb + 18 <= window && std::memcmp(buf.data() + vb, "VBRI", 4) == 0) {
            const std::uint32_t frames = be32(buf.data() + vb + 14);
            if (frames) return static_cast<double>(frames) * fr.samples / fr.rate;
        }
        long audio = size - (start + i);
        std::uint8_t tag[3];
        if (size >= 128 && f.read(size - 128, tag, 3) && std::memcmp(tag, "TAG", 3) == 0)
            audio -= 128;
        return audio > 0 ? static_cast<double>(audio) * 8.0 / (fr.bitrate * 1000.0) : 0.0;
    }
    return 0.0;
}

int b64(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

std::vector<std::uint8_t> unbase64(const std::uint8_t* p, std::size_t n) {
    std::vector<std::uint8_t> out;
    out.reserve(n * 3 / 4);
    std::uint32_t acc = 0;
    int bits = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (p[i] == '=') break;
        const int v = b64(p[i]);
        if (v < 0) continue;
        acc = (acc << 6) | static_cast<std::uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<std::uint8_t>((acc >> bits) & 0xFF));
        }
    }
    return out;
}

bool keyIs(const std::uint8_t* p, std::size_t n, const char* key) {
    const std::size_t k = std::strlen(key);
    if (n <= k) return false;
    for (std::size_t i = 0; i < k; ++i)
        if (std::toupper(p[i]) != static_cast<unsigned char>(key[i])) return false;
    return true;
}

} // namespace

double seconds(const std::string& path) {
    File f(path);
    const long size = f.size();
    if (size <= 0) return 0.0;
    const std::string ext = lowerExt(path);
    if (ext == ".wav") return wavSeconds(f, size);
    if (ext == ".ogg" || ext == ".oga" || ext == ".opus") return oggSeconds(f, size);
    if (ext == ".mp3") return mp3Seconds(f, size);
    return 0.0;
}

bool oggCover(const std::string& path, std::vector<std::uint8_t>& out) {
    out.clear();
    File f(path);
    const long size = f.size();
    if (size <= 0) return false;
    const auto packets = oggPackets(f, size, 2, 16u * 1024u * 1024u);
    if (packets.size() < 2) return false;
    const auto& c = packets[1];
    std::size_t at = 0;
    if (c.size() > 7 && c[0] == 3 && std::memcmp(c.data() + 1, "vorbis", 6) == 0) at = 7;
    else if (c.size() > 8 && std::memcmp(c.data(), "OpusTags", 8) == 0) at = 8;
    else return false;
    auto u32 = [&c](std::size_t i) { return i + 4 <= c.size() ? le32(c.data() + i) : 0xFFFFFFFFu; };
    const std::uint32_t vendor = u32(at);
    if (vendor > c.size()) return false;
    at += 4 + vendor;
    const std::uint32_t count = u32(at);
    if (count == 0xFFFFFFFFu) return false;
    at += 4;
    for (std::uint32_t k = 0; k < count && at + 4 <= c.size(); ++k) {
        const std::uint32_t n = u32(at);
        at += 4;
        if (n > c.size() - at) return false;
        const std::uint8_t* s = c.data() + at;
        at += n;
        if (keyIs(s, n, "METADATA_BLOCK_PICTURE=")) {
            const auto block = unbase64(s + 23, n - 23);
            // A FLAC picture block: type, MIME, description, size, the image.
            std::size_t i = 4;
            auto b32 = [&block](std::size_t j) { return j + 4 <= block.size() ? be32(block.data() + j) : 0xFFFFFFFFu; };
            const std::uint32_t mime = b32(i);
            if (mime > block.size()) continue;
            i += 4 + mime;
            const std::uint32_t desc = b32(i);
            if (desc > block.size()) continue;
            i += 4 + desc + 16;
            const std::uint32_t len = b32(i);
            i += 4;
            if (len == 0 || len > block.size() || i + len > block.size()) continue;
            out.assign(block.begin() + static_cast<long>(i), block.begin() + static_cast<long>(i + len));
            return true;
        }
        if (keyIs(s, n, "COVERART=")) {
            out = unbase64(s + 9, n - 9);
            if (!out.empty()) return true;
        }
    }
    return false;
}

std::string label(double s) {
    if (!(s > 0.0)) return {};
    const long t = static_cast<long>(s + 0.5);
    char buf[24];
    if (t >= 3600)
        std::snprintf(buf, sizeof(buf), "%ld:%02ld:%02ld", t / 3600, (t / 60) % 60, t % 60);
    else
        std::snprintf(buf, sizeof(buf), "%ld:%02ld", t / 60, t % 60);
    return buf;
}

} // namespace songinfo
