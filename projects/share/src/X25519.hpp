#pragma once
// X25519 (RFC 7748), in the compact TweetNaCl form (public domain), so the
// module needs no cryptography library. Only used once, when pairing.
#include <cstdint>

namespace share::x25519 {

using Gf = std::int64_t[16];

inline void carry(Gf o) {
    for (int i = 0; i < 16; ++i) {
        o[i] += 1LL << 16;
        const std::int64_t c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c * 65536;
    }
}
inline void swapIf(Gf p, Gf q, int b) {
    const std::int64_t mask = ~(static_cast<std::int64_t>(b) - 1);
    for (int i = 0; i < 16; ++i) {
        const std::int64_t t = mask & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}
inline void pack(std::uint8_t* o, const Gf n) {
    Gf m, t;
    for (int i = 0; i < 16; ++i) t[i] = n[i];
    carry(t); carry(t); carry(t);
    for (int j = 0; j < 2; ++j) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; ++i) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        const int b = static_cast<int>((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        swapIf(t, m, 1 - b);
    }
    for (int i = 0; i < 16; ++i) {
        o[2 * i] = static_cast<std::uint8_t>(t[i] & 0xff);
        o[2 * i + 1] = static_cast<std::uint8_t>(t[i] >> 8);
    }
}
inline void add(Gf o, const Gf a, const Gf b) { for (int i = 0; i < 16; ++i) o[i] = a[i] + b[i]; }
inline void sub(Gf o, const Gf a, const Gf b) { for (int i = 0; i < 16; ++i) o[i] = a[i] - b[i]; }
inline void mul(Gf o, const Gf a, const Gf b) {
    std::int64_t t[31] = {};
    for (int i = 0; i < 16; ++i)
        for (int j = 0; j < 16; ++j) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; ++i) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; ++i) o[i] = t[i];
    carry(o); carry(o);
}
inline void invert(Gf o, const Gf in) {
    Gf c;
    for (int a = 0; a < 16; ++a) c[a] = in[a];
    for (int a = 253; a >= 0; --a) {
        mul(c, c, c);
        if (a != 2 && a != 4) mul(c, c, in);
    }
    for (int a = 0; a < 16; ++a) o[a] = c[a];
}

/// out = scalar * point (all 32 bytes).
inline void multiply(std::uint8_t* out, const std::uint8_t* scalar, const std::uint8_t* point) {
    static const Gf k121665 = {0xDB41, 1};
    std::uint8_t z[32];
    for (int i = 0; i < 32; ++i) z[i] = scalar[i];
    z[31] = (z[31] & 127) | 64;
    z[0] &= 248;
    Gf x, a, b, c, d, e, f;
    for (int i = 0; i < 16; ++i) x[i] = point[2 * i] + (static_cast<std::int64_t>(point[2 * i + 1]) << 8);
    x[15] &= 0x7fff;
    for (int i = 0; i < 16; ++i) { b[i] = x[i]; d[i] = a[i] = c[i] = 0; }
    a[0] = d[0] = 1;
    for (int i = 254; i >= 0; --i) {
        const int r = (z[i >> 3] >> (i & 7)) & 1;
        swapIf(a, b, r); swapIf(c, d, r);
        add(e, a, c); sub(a, a, c); add(c, b, d); sub(b, b, d);
        mul(d, e, e); mul(f, a, a); mul(a, c, a); mul(c, b, e);
        add(e, a, c); sub(a, a, c); mul(b, a, a); sub(c, d, f);
        mul(a, c, k121665); add(a, a, d); mul(c, c, a); mul(a, d, f);
        mul(d, b, x); mul(b, e, e);
        swapIf(a, b, r); swapIf(c, d, r);
    }
    invert(c, c);
    mul(a, a, c);
    pack(out, a);
}

inline void publicKey(std::uint8_t* out, const std::uint8_t* scalar) {
    const std::uint8_t base[32] = {9};
    multiply(out, scalar, base);
}

} // namespace share::x25519
