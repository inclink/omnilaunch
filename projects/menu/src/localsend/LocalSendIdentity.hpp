#pragma once
// Who this console is for the other LocalSend devices (3.1): a key and a
// certificate signed with it, made here once and kept on the micro SD card.
// Since LocalSend 1.18 a phone or a computer only takes files from a device
// that shows one; before, it cut the connection ("SSL connect error").
// Nobody vouches for it, and it opens nothing: it only says "the same as last
// time". Its SHA-256 is the fingerprint the console announces.

#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>
#include <cstddef>
#include <string>

namespace localsend {

/// Random bytes, in the form mbedtls asks for them.
int randomBytes(void*, unsigned char* out, std::size_t size);
/// SHA-256 of a certificate (DER), upper-case hex.
std::string fingerprintOf(const unsigned char* der, std::size_t size);

class Identity {
public:
    Identity();
    ~Identity();
    Identity(const Identity&) = delete;
    Identity& operator=(const Identity&) = delete;

    /// The saved one. False: there is none, or it cannot be read.
    bool load();
    /// The saved one, or a new one, which takes a few seconds: workers only.
    bool loadOrMake();

    mbedtls_pk_context key;
    mbedtls_x509_crt cert;
    std::string fingerprint;

private:
    void clear();
};

} // namespace localsend
