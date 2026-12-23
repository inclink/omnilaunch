#pragma once
// What the link needs from the system. On the console it comes from libnx; on
// a PC from OpenSSL, so tools/share_test.sh can run two ends of the real code.
#include <cstddef>
#include <cstdint>

#ifdef __SWITCH__
#include <switch.h>
#else
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <time.h>
#endif

namespace share::plat {

#ifdef __SWITCH__
class Hmac {
public:
    Hmac(const void* key, std::size_t n) { hmacSha256ContextCreate(&m_ctx, key, n); }
    void add(const void* p, std::size_t n) { hmacSha256ContextUpdate(&m_ctx, p, n); }
    void get(std::uint8_t* out) { hmacSha256ContextGetMac(&m_ctx, out); }
private:
    HmacSha256Context m_ctx;
};
inline void sha256(std::uint8_t* out, const void* p, std::size_t n) { sha256CalculateHash(out, p, n); }
inline void random(void* p, std::size_t n) { randomGet(p, n); }
inline void sleepMs(unsigned ms) { svcSleepThread(static_cast<s64>(ms) * 1'000'000); }
inline std::uint64_t nowMs() { return armTicksToNs(armGetSystemTick()) / 1'000'000ULL; }
#else
class Hmac {
public:
    Hmac(const void* key, std::size_t n) : m_ctx(HMAC_CTX_new()) {
        HMAC_Init_ex(m_ctx, key, static_cast<int>(n), EVP_sha256(), nullptr);
    }
    ~Hmac() { HMAC_CTX_free(m_ctx); }
    Hmac(const Hmac&) = delete;
    Hmac& operator=(const Hmac&) = delete;
    void add(const void* p, std::size_t n) { HMAC_Update(m_ctx, static_cast<const unsigned char*>(p), n); }
    void get(std::uint8_t* out) { unsigned n = 0; HMAC_Final(m_ctx, out, &n); }
private:
    HMAC_CTX* m_ctx;
};
inline void sha256(std::uint8_t* out, const void* p, std::size_t n) { SHA256(static_cast<const unsigned char*>(p), n, out); }
inline void random(void* p, std::size_t n) { RAND_bytes(static_cast<unsigned char*>(p), static_cast<int>(n)); }
inline void sleepMs(unsigned ms) {
    const timespec t{static_cast<time_t>(ms / 1000), static_cast<long>(ms % 1000) * 1'000'000};
    nanosleep(&t, nullptr);
}
inline std::uint64_t nowMs() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<std::uint64_t>(t.tv_sec) * 1000 + static_cast<std::uint64_t>(t.tv_nsec) / 1'000'000;
}
#endif

inline bool sameBytes(const std::uint8_t* a, const std::uint8_t* b, std::size_t n) {
    std::uint8_t d = 0;
    for (std::size_t i = 0; i < n; ++i) d |= a[i] ^ b[i];
    return d == 0;
}

} // namespace share::plat
