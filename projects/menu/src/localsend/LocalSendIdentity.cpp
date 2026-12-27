#include "localsend/LocalSendIdentity.hpp"
#include "core/DebugLog.hpp"

#include <mbedtls/bignum.h>
#include <mbedtls/rsa.h>
#include <mbedtls/sha256.h>
#include <sys/stat.h>
#ifdef __SWITCH__
#include <switch.h>
#else
#include <sys/random.h>
#endif
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

#ifndef PRISMA_LOCALSEND_ID
#define PRISMA_LOCALSEND_ID "sdmc:/config/OmniLaunch/localsend_id.pem"
#endif

namespace localsend {

namespace {

constexpr const char* kFile = PRISMA_LOCALSEND_ID; // the key, then the certificate
constexpr const char* kName = "CN=Prisma HOME";
std::mutex g_file;

void wipe(std::vector<unsigned char>& b) {
    volatile unsigned char* p = b.data();
    for (std::size_t i = 0; i < b.size(); ++i) p[i] = 0;
}

std::vector<unsigned char> readAll() {
    std::vector<unsigned char> out;
    if (std::FILE* f = std::fopen(kFile, "rb")) {
        unsigned char b[1024];
        for (std::size_t n; out.size() < 32768 && (n = std::fread(b, 1, sizeof(b), f)) > 0;)
            out.insert(out.end(), b, b + n);
        std::fclose(f);
    }
    if (!out.empty()) out.push_back(0); // mbedtls counts the final zero of a PEM
    return out;
}

} // namespace

int randomBytes(void*, unsigned char* out, std::size_t size) {
#ifdef __SWITCH__
    randomGet(out, size);
    return 0;
#else
    while (size > 0) {
        const ssize_t n = getrandom(out, size, 0);
        if (n <= 0) return -1;
        out += n;
        size -= static_cast<std::size_t>(n);
    }
    return 0;
#endif
}

std::string fingerprintOf(const unsigned char* der, std::size_t size) {
    unsigned char hash[32];
    if (!der || size == 0 || mbedtls_sha256_ret(der, size, hash, 0) != 0)
        return {};
    char hex[65];
    for (int i = 0; i < 32; ++i) std::snprintf(hex + i * 2, 3, "%02X", hash[i]);
    return hex;
}

Identity::Identity() {
    mbedtls_pk_init(&key);
    mbedtls_x509_crt_init(&cert);
}

Identity::~Identity() {
    mbedtls_x509_crt_free(&cert);
    mbedtls_pk_free(&key);
}

void Identity::clear() {
    mbedtls_x509_crt_free(&cert);
    mbedtls_pk_free(&key);
    mbedtls_pk_init(&key);
    mbedtls_x509_crt_init(&cert);
    fingerprint.clear();
}

bool Identity::load() {
    std::lock_guard<std::mutex> g(g_file);
    clear();
    auto pem = readAll();
    if (pem.empty())
        return false;
    int rc = mbedtls_pk_parse_key(&key, pem.data(), pem.size(), nullptr, 0);
    if (rc == 0) rc = mbedtls_x509_crt_parse(&cert, pem.data(), pem.size());
    if (rc == 0) rc = mbedtls_pk_check_pair(&cert.pk, &key);
    wipe(pem);
    if (rc != 0) {
        DebugLog::log("[localsend] identity not readable: -0x%x", static_cast<unsigned>(-rc));
        clear();
        return false;
    }
    fingerprint = fingerprintOf(cert.raw.p, cert.raw.len);
    return !fingerprint.empty();
}

bool Identity::loadOrMake() {
    if (load())
        return true;
    std::vector<unsigned char> keyPem(4096), certPem(4096);
    int rc = mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA));
    // RSA of 2048 bits, as LocalSend makes its own.
    if (rc == 0) rc = mbedtls_rsa_gen_key(mbedtls_pk_rsa(key), randomBytes, nullptr, 2048, 65537);
    if (rc == 0) {
        mbedtls_x509write_cert w;
        mbedtls_mpi serial;
        mbedtls_x509write_crt_init(&w);
        mbedtls_mpi_init(&serial);
        unsigned char number[16];
        randomBytes(nullptr, number, sizeof(number));
        number[0] = static_cast<unsigned char>((number[0] & 0x3F) | 0x40); // positive, always 16 bytes
        mbedtls_x509write_crt_set_version(&w, MBEDTLS_X509_CRT_VERSION_3);
        mbedtls_x509write_crt_set_md_alg(&w, MBEDTLS_MD_SHA256);
        mbedtls_x509write_crt_set_subject_key(&w, &key);
        mbedtls_x509write_crt_set_issuer_key(&w, &key);
        rc = mbedtls_mpi_read_binary(&serial, number, sizeof(number));
        if (rc == 0) rc = mbedtls_x509write_crt_set_serial(&w, &serial);
        if (rc == 0) rc = mbedtls_x509write_crt_set_subject_name(&w, kName);
        if (rc == 0) rc = mbedtls_x509write_crt_set_issuer_name(&w, kName);
        // Wide on purpose: the console's clock may be wrong, the phone's is not.
        if (rc == 0) rc = mbedtls_x509write_crt_set_validity(&w, "20200101000000", "20491231235959");
        if (rc == 0) rc = mbedtls_x509write_crt_pem(&w, certPem.data(), certPem.size(), randomBytes, nullptr);
        mbedtls_mpi_free(&serial);
        mbedtls_x509write_crt_free(&w);
    }
    if (rc == 0) rc = mbedtls_pk_write_key_pem(&key, keyPem.data(), keyPem.size());
    if (rc == 0) rc = mbedtls_x509_crt_parse(&cert, certPem.data(), std::strlen(reinterpret_cast<char*>(certPem.data())) + 1);
    if (rc != 0) {
        DebugLog::log("[localsend] identity not made: -0x%x", static_cast<unsigned>(-rc));
        wipe(keyPem);
        clear();
        return false;
    }
    fingerprint = fingerprintOf(cert.raw.p, cert.raw.len);
    {
        // Not saved is not a failure: this time it serves, next time there is another.
        std::lock_guard<std::mutex> g(g_file);
        const std::string part = std::string(kFile) + ".new";
        bool ok = false;
        if (std::FILE* f = std::fopen(part.c_str(), "wb")) {
            ok = std::fputs(reinterpret_cast<char*>(keyPem.data()), f) >= 0 &&
                 std::fputs(reinterpret_cast<char*>(certPem.data()), f) >= 0;
            ok = std::fclose(f) == 0 && ok;
        }
        if (ok) {
            std::remove(kFile);
            ok = std::rename(part.c_str(), kFile) == 0;
        }
        DebugLog::log("[localsend] identity made, saved=%d", ok ? 1 : 0);
    }
    wipe(keyPem);
    return true;
}

} // namespace localsend
