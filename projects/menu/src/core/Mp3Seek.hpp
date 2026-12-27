#pragma once
// Where in an MP3's bytes a second of it is (3.4), to start there without
// decoding all that comes before. Only std: tools/places_test runs it.

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace mp3 {

struct Frame { std::size_t bytes = 0; int kbps = 0, freq = 0, samples = 0; std::size_t info = 0; std::uint32_t kind = 0; };

// `B`: the song's bytes, in memory (a vector) or on the card: size() and [].

/// The Layer III frame that starts at `at`. bytes == 0: none does.
template <class B> Frame frameAt(const B& b, std::size_t at) {
    Frame f;
    if (at + 4 > b.size() || b[at] != 0xFF || (b[at + 1] & 0xE0) != 0xE0) return f;
    const int version = (b[at + 1] >> 3) & 3, layer = (b[at + 1] >> 1) & 3; // 3 MPEG-1, 2 MPEG-2, 0 MPEG-2.5; 1 is Layer III
    const int rate = (b[at + 2] >> 4) & 15, freq = (b[at + 2] >> 2) & 3, pad = (b[at + 2] >> 1) & 1;
    if (layer != 1 || version == 1 || rate == 0 || rate == 15 || freq == 3) return f;
    static constexpr int kRates1[] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
    static constexpr int kRates2[] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
    static constexpr int kFreqs[] = {44100, 48000, 32000};
    const bool one = version == 3, mono = ((b[at + 3] >> 6) & 3) == 3;
    f.kbps = (one ? kRates1 : kRates2)[rate];
    f.freq = kFreqs[freq] >> (one ? 0 : version == 2 ? 1 : 2);
    f.samples = one ? 1152 : 576;
    f.info = 4 + (one ? (mono ? 17 : 32) : (mono ? 9 : 17));
    f.kind = static_cast<std::uint32_t>(version << 4 | freq);
    f.bytes = static_cast<std::size_t>(f.samples / 8 * f.kbps * 1000 / f.freq + pad);
    return f;
}

/// The first frame from `at` on that has two more like it right behind.
template <class B> std::size_t nextFrame(const B& b, std::size_t at) {
    for (const std::size_t end = std::min(b.size(), at + 256 * 1024); at + 4 < end; ++at) {
        const Frame one = frameAt(b, at);
        if (!one.bytes) continue;
        const Frame two = frameAt(b, at + one.bytes);
        if (!two.bytes || two.kind != one.kind) continue;
        if (const Frame three = frameAt(b, at + one.bytes + two.bytes); three.bytes && three.kind == one.kind) return at;
    }
    return 0;
}

/// The byte to start from to hear the song from `seconds` on. 0: not known, or its start.
template <class B> std::size_t startOf(const B& b, double seconds) {
    if (seconds <= 0.0 || b.size() < 1024) return 0;
    std::size_t from = 0;
    if (b[0] == 'I' && b[1] == 'D' && b[2] == '3')
        from = 10 + ((std::size_t(b[6] & 0x7F) << 21) | (std::size_t(b[7] & 0x7F) << 14) | (std::size_t(b[8] & 0x7F) << 7) | (b[9] & 0x7F));
    const std::size_t first = nextFrame(b, from);
    const Frame f = frameAt(b, first);
    if (!f.bytes) return 0;
    const double size = double(b.size() - first);
    double at = seconds * f.kbps * 125.0; // the same bit rate all along
    const std::size_t x = first + f.info;
    const auto word = [&b](std::size_t i) { return (std::uint32_t(b[i]) << 24) | (std::uint32_t(b[i + 1]) << 16) | (std::uint32_t(b[i + 2]) << 8) | b[i + 3]; };
    if (x + 120 < b.size() && (word(x) == 0x58696E67u /* Xing */ || word(x) == 0x496E666Fu /* Info */) && (b[x + 7] & 1)) {
        const double length = double(word(x + 8)) * f.samples / f.freq;
        if (length <= 0.0 || seconds >= length) return 0;
        const double share = seconds / length;
        at = share * size;
        if (b[x + 7] & 4) { // its own table: where each hundredth of the song is
            const std::size_t table = x + 12 + (b[x + 7] & 2 ? 4 : 0);
            const int i = std::min(99, int(share * 100));
            const double a = b[table + std::size_t(i)], z = i < 99 ? b[table + std::size_t(i) + 1] : 256.0;
            at = (a + (z - a) * (share * 100 - i)) / 256.0 * size;
        }
    }
    if (at >= size - 8192) return 0;
    const std::size_t start = nextFrame(b, first + static_cast<std::size_t>(at));
    return start > first ? start : 0;
}

} // namespace mp3
