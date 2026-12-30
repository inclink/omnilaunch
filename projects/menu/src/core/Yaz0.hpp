#pragma once
// Yaz0, how the console packs some of its own files. No libnx here.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace yaz0 {

/// False if it is not one, is damaged, or says it is bigger than `most`.
inline bool unpack(const std::vector<std::uint8_t>& in, std::vector<std::uint8_t>& out, std::size_t most) {
    if (in.size() < 16 || std::memcmp(in.data(), "Yaz0", 4) != 0)
        return false;
    const std::size_t size = (std::size_t{in[4]} << 24) | (std::size_t{in[5]} << 16) | (std::size_t{in[6]} << 8) | in[7];
    if (size == 0 || size > most)
        return false;
    out.clear();
    out.reserve(size);
    std::size_t at = 16;
    while (out.size() < size) {
        if (at >= in.size())
            return false;
        const std::uint8_t code = in[at++];
        for (int bit = 7; bit >= 0 && out.size() < size; --bit) {
            if (code & (1 << bit)) {
                if (at >= in.size())
                    return false;
                out.push_back(in[at++]);
                continue;
            }
            if (at + 2 > in.size())
                return false;
            const unsigned b1 = in[at], b2 = in[at + 1];
            at += 2;
            const std::size_t back = (((b1 & 0x0F) << 8) | b2) + 1;
            std::size_t n = b1 >> 4;
            if (n == 0) {
                if (at >= in.size())
                    return false;
                n = std::size_t{in[at++]} + 0x12;
            } else {
                n += 2;
            }
            if (back > out.size())
                return false;
            for (; n > 0 && out.size() < size; --n)
                out.push_back(out[out.size() - back]);
        }
    }
    return true;
}

} // namespace yaz0
