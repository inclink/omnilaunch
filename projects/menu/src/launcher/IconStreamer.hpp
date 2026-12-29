#pragma once
#include <cstdint>
#include <vector>

/// Turns the compressed icon of a title into pixels, at the size of the console's own.
class IconStreamer {
public:
    struct DecodedIcon {
        std::vector<uint8_t> rgba;
        int w = 0, h = 0;
    };

    // CPU-only helper. Safe on a ThreadPool worker; upload stays on the UI thread.
    static DecodedIcon decodeIconData(const std::vector<uint8_t>& data);
};
