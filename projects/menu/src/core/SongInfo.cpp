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

// ── Tags (Ronda 78) ─────────────────────────────────────────────────────────
namespace {

void putUtf8(std::string& s, std::uint32_t cp) {
    if (cp < 0x80) {
        s += static_cast<char>(cp);
    } else if (cp < 0x800) {
        s += static_cast<char>(0xC0 | (cp >> 6));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        s += static_cast<char>(0xE0 | (cp >> 12));
        s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        s += static_cast<char>(0xF0 | (cp >> 18));
        s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// Leading and trailing blanks off; the first of several values (ID3v2.4
// separates them with a 0).
std::string tidy(std::string s) {
    const auto z = s.find('\0');
    if (z != std::string::npos) s.resize(z);
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::string latin1(const std::uint8_t* p, std::size_t n) {
    std::string s;
    for (std::size_t i = 0; i < n && p[i]; ++i) putUtf8(s, p[i]);
    return s;
}

// A valid UTF-8 run is kept; anything else is read as Latin-1 (some taggers
// write UTF-8 and call it Latin-1, others the reverse).
std::string utf8OrLatin1(const std::uint8_t* p, std::size_t n) {
    std::size_t i = 0;
    while (i < n && p[i]) {
        const std::uint8_t c = p[i];
        const int more = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (more < 0 || i + static_cast<std::size_t>(more) >= n) return latin1(p, n);
        for (int k = 1; k <= more; ++k)
            if ((p[i + static_cast<std::size_t>(k)] & 0xC0) != 0x80) return latin1(p, n);
        i += 1 + static_cast<std::size_t>(more);
    }
    return std::string(reinterpret_cast<const char*>(p), i);
}

std::string utf16(const std::uint8_t* p, std::size_t n, bool bigEndian) {
    std::string s;
    std::size_t i = 0;
    if (n >= 2 && p[0] == 0xFF && p[1] == 0xFE) { bigEndian = false; i = 2; }
    else if (n >= 2 && p[0] == 0xFE && p[1] == 0xFF) { bigEndian = true; i = 2; }
    for (; i + 1 < n; i += 2) {
        std::uint32_t u = bigEndian ? (p[i] << 8 | p[i + 1]) : (p[i + 1] << 8 | p[i]);
        if (u == 0) break;
        if (u >= 0xD800 && u < 0xDC00 && i + 3 < n) {
            const std::uint32_t lo = bigEndian ? (p[i + 2] << 8 | p[i + 3]) : (p[i + 3] << 8 | p[i + 2]);
            if (lo >= 0xDC00 && lo < 0xE000) {
                u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                i += 2;
            }
        }
        putUtf8(s, u);
    }
    return s;
}

// An ID3v2 text frame: the encoding byte, then the text.
std::string id3Text(const std::vector<std::uint8_t>& d) {
    if (d.empty()) return {};
    const std::uint8_t* p = d.data() + 1;
    const std::size_t n = d.size() - 1;
    switch (d[0]) {
    case 1: return tidy(utf16(p, n, false));
    case 2: return tidy(utf16(p, n, true));
    case 3: return tidy(utf8OrLatin1(p, n));
    default: return tidy(utf8OrLatin1(p, n));
    }
}

bool id3v2Tags(const File& f, long size, Tags& out) {
    std::uint8_t h[10];
    if (size < 10 || !f.read(0, h, 10) || std::memcmp(h, "ID3", 3) != 0) return false;
    const int ver = h[3];
    if (ver < 2 || ver > 4) return false;
    if (ver < 4 && (h[5] & 0x80)) return false; // whole tag unsynchronised: rare, use ID3v1
    const long tagSize = (h[6] & 0x7F) << 21 | (h[7] & 0x7F) << 14 | (h[8] & 0x7F) << 7 | (h[9] & 0x7F);
    const long end = std::min(size, 10 + tagSize);
    long at = 10;
    if (ver >= 3 && (h[5] & 0x40)) { // extended header
        std::uint8_t e[4];
        if (!f.read(at, e, 4)) return false;
        at += ver == 4 ? ((e[0] & 0x7F) << 21 | (e[1] & 0x7F) << 14 | (e[2] & 0x7F) << 7 | (e[3] & 0x7F))
                       : static_cast<long>(be32(e)) + 4;
    }
    const int hs = ver == 2 ? 6 : 10;
    std::string albumArtist;
    for (int guard = 0; at + hs <= end && guard < 512; ++guard) {
        std::uint8_t fr[10];
        if (!f.read(at, fr, static_cast<std::size_t>(hs)) || fr[0] == 0) break;
        long n;
        if (ver == 2) n = fr[3] << 16 | fr[4] << 8 | fr[5];
        else if (ver == 4) n = (fr[4] & 0x7F) << 21 | (fr[5] & 0x7F) << 14 | (fr[6] & 0x7F) << 7 | (fr[7] & 0x7F);
        else n = static_cast<long>(be32(fr + 4));
        if (n <= 0 || at + hs + n > end) break;
        const std::string id(reinterpret_cast<const char*>(fr), ver == 2 ? 3 : 4);
        std::string* into = nullptr;
        if (id == "TIT2" || id == "TT2") into = &out.title;
        else if (id == "TPE1" || id == "TP1") into = &out.artist;
        else if (id == "TALB" || id == "TAL") into = &out.album;
        else if (id == "TPE2" || id == "TP2") into = &albumArtist;
        // Compressed or encrypted frames (2.3/2.4 flags) are skipped.
        const bool plain = ver == 2 || (ver == 3 ? (fr[9] & 0xC0) == 0 : (fr[9] & 0x0C) == 0);
        if (into && into->empty() && plain && n < 4096) {
            std::vector<std::uint8_t> d(static_cast<std::size_t>(n));
            if (f.read(at + hs, d.data(), d.size())) {
                if (ver == 4 && (fr[9] & 0x02)) { // this frame unsynchronised: FF 00 -> FF
                    std::vector<std::uint8_t> u;
                    for (std::size_t i = 0; i < d.size(); ++i)
                        if (!(i > 0 && d[i] == 0 && d[i - 1] == 0xFF)) u.push_back(d[i]);
                    d.swap(u);
                }
                *into = id3Text(d);
            }
        }
        at += hs + n;
        if (!out.title.empty() && !out.artist.empty() && !out.album.empty()) break;
    }
    if (out.artist.empty()) out.artist = albumArtist;
    return !out.title.empty() || !out.artist.empty() || !out.album.empty();
}

bool id3v1Tags(const File& f, long size, Tags& out) {
    std::uint8_t t[128];
    if (size < 128 || !f.read(size - 128, t, 128) || std::memcmp(t, "TAG", 3) != 0) return false;
    auto field = [&t](int at) { return tidy(utf8OrLatin1(t + at, 30)); };
    if (out.title.empty()) out.title = field(3);
    if (out.artist.empty()) out.artist = field(33);
    if (out.album.empty()) out.album = field(63);
    return !out.title.empty() || !out.artist.empty() || !out.album.empty();
}

bool oggTags(const File& f, long size, Tags& out) {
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
    std::string albumArtist;
    for (std::uint32_t k = 0; k < count && at + 4 <= c.size(); ++k) {
        const std::uint32_t n = u32(at);
        at += 4;
        if (n > c.size() - at) return false;
        const std::uint8_t* s = c.data() + at;
        at += n;
        auto take = [&](const char* key, std::string& into) {
            const std::size_t k2 = std::strlen(key);
            if (into.empty() && keyIs(s, n, key) && n - k2 < 4096)
                into = tidy(utf8OrLatin1(s + k2, n - k2));
        };
        take("TITLE=", out.title);
        take("ARTIST=", out.artist);
        take("ALBUM=", out.album);
        take("ALBUMARTIST=", albumArtist);
    }
    if (out.artist.empty()) out.artist = albumArtist;
    return !out.title.empty() || !out.artist.empty() || !out.album.empty();
}

} // namespace

bool tags(const std::string& path, Tags& out) {
    out = {};
    File f(path);
    const long size = f.size();
    if (size <= 0) return false;
    const std::string ext = lowerExt(path);
    if (ext == ".ogg" || ext == ".oga" || ext == ".opus") return oggTags(f, size, out);
    if (ext == ".mp3") {
        const bool v2 = id3v2Tags(f, size, out);
        if (out.title.empty() || out.artist.empty() || out.album.empty())
            return id3v1Tags(f, size, out) || v2;
        return v2;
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
