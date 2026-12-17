#pragma once
// Puts the USB module in the console's own Atmosphère package3: the same steps
// as tools/usbloader/make_package.py and swap_module.py (branch
// usbloader-xenosphere), which made the packages already tested. Pure std code,
// tested on a computer with the real files (tools/usbmodule/test.sh).
//
// Nothing here decides that a result is good: the caller compares its SHA-256
// with the one known beforehand, and only those bytes are ever written.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace switchu::package3 {

using Bytes = std::vector<std::uint8_t>;
using Sha256 = void (*)(void* digest32, const void* data, std::size_t size);

inline constexpr std::size_t kSize = 0x800000;

namespace detail {
inline constexpr std::size_t kArea = 0x100000, kAreaEnd = 0x400000; // where the KIPs go
inline constexpr std::size_t kMetas = 0x400, kMetaSize = 0x30;      // program, offset, size, SHA-256
inline constexpr std::size_t kEntrySize = 0x20;                     // offset, size, kind, 4 flags, name
inline constexpr int kKip = 6, kEmummc = 8;
// One instruction of the kernel: 13 MB for the System pool on firmware
// 21.0-22.x instead of 7 (see POOL in make_package.py).
inline constexpr std::size_t kPoolAt = 0x3F594;
inline constexpr std::uint32_t kPoolOld = 0xD15C0260, kPoolNew = 0xD1740260;

inline std::uint32_t read32(const Bytes& b, std::size_t at) {
    std::uint32_t v = 0;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}
inline void write32(Bytes& b, std::size_t at, std::uint32_t v) { std::memcpy(b.data() + at, &v, 4); }

struct Part {
    std::size_t entry = 0; // where its header is
    std::uint32_t off = 0, size = 0;
    int kind = 0;
    std::string name;
};

inline bool parse(const Bytes& b, std::vector<Part>& out) {
    if (b.size() != kSize || std::memcmp(b.data(), "PK31", 4) != 0)
        return false;
    const std::uint32_t table = read32(b, 0x2C), count = read32(b, 0x30);
    if (count == 0 || count > 32 || table > kMetas || table + count * kEntrySize > kMetas)
        return false;
    for (std::uint32_t i = 0; i < count; ++i) {
        Part p;
        p.entry = table + i * kEntrySize;
        p.off = read32(b, p.entry);
        p.size = read32(b, p.entry + 4);
        p.kind = b[p.entry + 8];
        const char* name = reinterpret_cast<const char*>(b.data() + p.entry + 16);
        p.name.assign(name, std::find(name, name + 16, char{0}));
        if (p.off > kSize || p.size > kSize - p.off)
            return false;
        out.push_back(std::move(p));
    }
    return true;
}
} // namespace detail

/// Replaces `Loader` and `ams_mitm` inside `data`. "" when done, or why not
/// (then `data` may be half changed: throw it away).
inline std::string putModule(Bytes& data, const Bytes& loader, const Bytes& mitm, Sha256 sha) {
    using namespace detail;
    std::vector<Part> parts;
    if (!parse(data, parts))
        return "not a package3";

    const auto kernel = std::find_if(parts.begin(), parts.end(), [](const Part& p) { return p.name == "mesosphere"; });
    if (kernel == parts.end() || kernel->size < kPoolAt + 4)
        return "no kernel";
    const std::uint32_t pool = read32(data, kernel->off + kPoolAt);
    if (pool != kPoolOld && pool != kPoolNew)
        return "another kernel";
    write32(data, kernel->off + kPoolAt, kPoolNew);

    // The emuMMC part first, then the KIPs in the order they are in.
    std::vector<Part> order;
    for (const auto& p : parts)
        if (p.kind == kEmummc || p.kind == kKip) {
            if (p.off < kArea || p.off + p.size > kAreaEnd || p.size < 0x18)
                return "unexpected layout";
            order.push_back(p);
        }
    std::stable_sort(order.begin(), order.end(), [](const Part& a, const Part& b) {
        return (a.kind == kEmummc) != (b.kind == kEmummc) ? a.kind == kEmummc : a.off < b.off;
    });
    if (order.empty() || order[0].off != kArea || kMetas + order.size() * kMetaSize > 0x800)
        return "unexpected layout";

    const Bytes old(data.begin() + kArea, data.begin() + kAreaEnd);
    std::fill(data.begin() + kArea, data.begin() + kAreaEnd, std::uint8_t{0xCC});
    std::size_t at = kArea, meta = kMetas;
    int replaced = 0;
    for (const auto& p : order) {
        const std::uint8_t* blob = old.data() + (p.off - kArea);
        std::size_t size = p.size;
        if (p.kind == kKip && (p.name == "Loader" || p.name == "ams_mitm")) {
            const Bytes& fresh = p.name == "Loader" ? loader : mitm;
            // A KIP says at 0x10 which program it is.
            if (fresh.size() < 0x18 || std::memcmp(fresh.data(), "KIP1", 4) != 0 ||
                std::memcmp(fresh.data() + 0x10, blob + 0x10, 8) != 0)
                return "wrong module file";
            blob = fresh.data();
            size = fresh.size();
            ++replaced;
        }
        if (at + size > kAreaEnd)
            return "does not fit";
        if (std::memcmp(data.data() + meta, blob + 0x10, 8) != 0)
            return "unexpected order";
        std::memcpy(data.data() + at, blob, size);
        write32(data, meta + 8, static_cast<std::uint32_t>(at - kArea));
        write32(data, meta + 12, static_cast<std::uint32_t>(size));
        sha(data.data() + meta + 16, blob, size);
        write32(data, p.entry, static_cast<std::uint32_t>(at));
        write32(data, p.entry + 4, static_cast<std::uint32_t>(size));
        at = (at + size + 15) & ~std::size_t{15};
        meta += kMetaSize;
    }
    return replaced == 2 ? "" : "no module inside";
}

} // namespace switchu::package3
