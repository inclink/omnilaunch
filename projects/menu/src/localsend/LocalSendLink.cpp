#include "localsend/LocalSendLink.hpp"

#include <mbedtls/ssl.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace localsend {

namespace {

using Clock = std::chrono::steady_clock;
constexpr int kConnectMs = 6000, kHandshakeMs = 20000, kStallMs = 30000;
constexpr std::size_t kMostAnswer = 1u << 20;

int sendRaw(void* fd, const unsigned char* data, std::size_t size) {
#ifdef MSG_NOSIGNAL
    constexpr int kFlags = MSG_NOSIGNAL;
#else
    constexpr int kFlags = 0;
#endif
    const ssize_t n = ::send(*static_cast<int*>(fd), data, size, kFlags);
    if (n >= 0) return static_cast<int>(n);
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_WRITE : -1;
}

int recvRaw(void* fd, unsigned char* data, std::size_t size) {
    const ssize_t n = ::recv(*static_cast<int*>(fd), data, size, 0);
    if (n >= 0) return static_cast<int>(n);
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_READ : -1;
}

std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

class Line {
public:
    Line(const Post& p, const std::function<bool()>& stop) : m_p(p), m_stop(stop) {
        mbedtls_ssl_init(&m_ssl);
        mbedtls_ssl_config_init(&m_conf);
    }
    ~Line() {
        if (m_up) mbedtls_ssl_close_notify(&m_ssl);
        mbedtls_ssl_free(&m_ssl);
        mbedtls_ssl_config_free(&m_conf);
        if (m_fd >= 0) ::close(m_fd);
    }
    Line(const Line&) = delete;
    Line& operator=(const Line&) = delete;

    bool open(Identity* me, Reply& r) {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(m_p.port);
        if (inet_pton(AF_INET, m_p.ip.c_str(), &to.sin_addr) != 1)
            return fail(r, Reply::End::Connect, "bad address");
        m_fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (m_fd < 0)
            return fail(r, Reply::End::Connect, "socket");
        const int flags = ::fcntl(m_fd, F_GETFL, 0);
        ::fcntl(m_fd, F_SETFL, flags | O_NONBLOCK);
        const int one = 1;
        ::setsockopt(m_fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        if (::connect(m_fd, reinterpret_cast<sockaddr*>(&to), sizeof(to)) != 0) {
            if (errno != EINPROGRESS && errno != EAGAIN)
                return fail(r, Reply::End::Connect, "no answer");
            if (!ready(POLLOUT, kConnectMs, r, Reply::End::Connect, "no answer"))
                return false;
            int err = 0;
            socklen_t len = sizeof(err);
            if (::getsockopt(m_fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0 || err != 0)
                return fail(r, Reply::End::Connect, "no answer");
        }
        return !m_p.tls || shake(me, r);
    }

    bool sendAll(const char* data, std::size_t size, Reply& r) {
        while (size > 0) {
            const int n = m_p.tls ? mbedtls_ssl_write(&m_ssl, reinterpret_cast<const unsigned char*>(data), size)
                                  : sendRaw(&m_fd, reinterpret_cast<const unsigned char*>(data), size);
            if (n > 0) {
                data += n;
                size -= static_cast<std::size_t>(n);
            } else if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) {
                if (!ready(n == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT, kStallMs, r, Reply::End::Silent, "it stopped receiving"))
                    return false;
            } else {
                return fail(r, Reply::End::Lost, code("connection lost", n));
            }
        }
        return !m_stop() || fail(r, Reply::End::Stopped, "");
    }

    /// Some bytes; 0 at the end of what it sends, -1 with `r` filled.
    int some(char* to, std::size_t room, int ms, Reply& r) {
        for (;;) {
            const int n = m_p.tls ? mbedtls_ssl_read(&m_ssl, reinterpret_cast<unsigned char*>(to), room)
                                  : recvRaw(&m_fd, reinterpret_cast<unsigned char*>(to), room);
            if (n > 0) return n;
            if (n == 0 || n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || n == MBEDTLS_ERR_SSL_CONN_EOF) return 0;
            if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) {
                if (!ready(n == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT, ms, r, Reply::End::Silent, "no answer"))
                    return -1;
                continue;
            }
            // With TLS 1.3 only here a device says that it refuses the certificate.
            fail(r, n == MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE ? Reply::End::Tls : Reply::End::Lost, code("connection lost", n));
            return -1;
        }
    }

private:
    static std::string code(const char* what, int rc) {
        char b[64];
        std::snprintf(b, sizeof(b), "%s (-0x%x)", what, static_cast<unsigned>(rc < 0 ? -rc : rc));
        return b;
    }
    static bool fail(Reply& r, Reply::End end, std::string why) {
        r.end = end;
        r.why = std::move(why);
        return false;
    }

    bool ready(short what, int ms, Reply& r, Reply::End late, const char* why) {
        const auto until = Clock::now() + std::chrono::milliseconds(ms);
        for (;;) {
            if (m_stop()) return fail(r, Reply::End::Stopped, "");
            pollfd p{m_fd, what, 0};
            const int n = ::poll(&p, 1, 100);
            if (n > 0) return true; // an error shows in the call that follows
            if (n < 0 && errno != EINTR) return fail(r, Reply::End::Lost, "poll");
            if (Clock::now() >= until) return fail(r, late, why);
        }
    }

    bool shake(Identity* me, Reply& r) {
        int rc = me ? mbedtls_ssl_config_defaults(&m_conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT) : -1;
        if (rc == 0) {
            mbedtls_ssl_conf_min_version(&m_conf, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3); // TLS 1.2
            mbedtls_ssl_conf_rng(&m_conf, randomBytes, nullptr);
            // Nobody signs the other's certificate either: it is compared below
            // with what the device announced.
            mbedtls_ssl_conf_authmode(&m_conf, MBEDTLS_SSL_VERIFY_NONE);
            rc = mbedtls_ssl_conf_own_cert(&m_conf, &me->cert, &me->key);
        }
        if (rc == 0) rc = mbedtls_ssl_setup(&m_ssl, &m_conf);
        if (rc != 0) return fail(r, Reply::End::Tls, code("TLS", rc));
        mbedtls_ssl_set_bio(&m_ssl, &m_fd, sendRaw, recvRaw, nullptr);
        while ((rc = mbedtls_ssl_handshake(&m_ssl)) != 0) {
            if (rc != MBEDTLS_ERR_SSL_WANT_READ && rc != MBEDTLS_ERR_SSL_WANT_WRITE)
                return fail(r, Reply::End::Tls, code("TLS", rc));
            if (!ready(rc == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT, kHandshakeMs, r, Reply::End::Silent, "no answer"))
                return false;
        }
        m_up = true;
        if (m_p.wanted.empty()) return true;
        const mbedtls_x509_crt* theirs = mbedtls_ssl_get_peer_cert(&m_ssl);
        const std::string got = theirs ? fingerprintOf(theirs->raw.p, theirs->raw.len) : std::string();
        // Fingerprints are public (announced on the network): fine in the log.
        return got == upper(m_p.wanted) || fail(r, Reply::End::Untrusted, "certificate " + got + ", announced " + m_p.wanted);
    }

    const Post& m_p;
    const std::function<bool()>& m_stop;
    int m_fd = -1;
    bool m_up = false;
    mbedtls_ssl_context m_ssl;
    mbedtls_ssl_config m_conf;
};

/// A body in chunks, joined. False: not all of it is here yet, or it is wrong.
bool joinChunks(const std::string& in, std::string& out) {
    out.clear();
    std::size_t at = 0;
    for (;;) {
        const std::size_t eol = in.find("\r\n", at);
        if (eol == std::string::npos) return false;
        const unsigned long n = std::strtoul(in.c_str() + at, nullptr, 16);
        at = eol + 2;
        if (n == 0) return true;
        if (n > kMostAnswer || in.size() < at + n + 2) return false;
        out.append(in, at, n);
        at += n + 2;
    }
}

bool readAnswer(Line& line, int ms, Reply& r) {
    std::string got;
    char b[4096];
    std::size_t head = std::string::npos;
    long long length = -1;
    bool chunks = false;
    for (;;) {
        if (head == std::string::npos && (head = got.find("\r\n\r\n")) != std::string::npos) {
            if (got.compare(0, 5, "HTTP/") != 0 || got.size() < 12) break;
            r.status = std::atoi(got.c_str() + got.find(' ') + 1);
            std::string low = got.substr(0, head + 2);
            for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (const auto p = low.find("\r\ncontent-length:"); p != std::string::npos) length = std::atoll(low.c_str() + p + 17);
            if (const auto p = low.find("\r\ntransfer-encoding:"); p != std::string::npos) chunks = low.substr(p + 20, low.find("\r\n", p + 20) - (p + 20)).find("chunked") != std::string::npos;
            head += 4;
            if (r.status >= 100 && r.status < 200) { // "go on": the real one follows
                got.erase(0, head);
                head = std::string::npos;
                continue;
            }
        }
        if (head != std::string::npos) {
            if (r.status == 204 || (!chunks && length >= 0 && got.size() - head >= static_cast<std::size_t>(length))) {
                r.body = length > 0 ? got.substr(head, static_cast<std::size_t>(length)) : std::string();
                r.end = Reply::End::Ok;
                return true;
            }
            if (chunks && joinChunks(got.substr(head), r.body)) {
                r.end = Reply::End::Ok;
                return true;
            }
        }
        if (got.size() > kMostAnswer) break;
        const int n = line.some(b, sizeof(b), ms, r);
        if (n < 0) return false;
        if (n == 0) {
            if (head != std::string::npos && !chunks && length < 0) { // it ends where the connection does
                r.body = got.substr(head);
                r.end = Reply::End::Ok;
                return true;
            }
            break;
        }
        got.append(b, static_cast<std::size_t>(n));
    }
    r.end = Reply::End::Lost;
    r.why = "answer cut short";
    return false;
}

} // namespace

Reply post(const Post& p, Identity* me, const std::function<bool()>& stop) {
    Reply r;
    Line line(p, stop);
    if (!line.open(me, r))
        return r;
    std::string head = "POST " + p.path + " HTTP/1.1\r\nHost: " + p.ip + ":" + std::to_string(p.port) +
                       "\r\nUser-Agent: Prisma-HOME LocalSend\r\nAccept: */*\r\nConnection: close\r\n";
    if (!p.type.empty()) head += "Content-Type: " + p.type + "\r\n";
    head += "Content-Length: " + std::to_string(p.size) + "\r\n\r\n";
    bool sent = line.sendAll(head.data(), head.size(), r);
    std::vector<char> b(p.size > 65536 ? 65536 : static_cast<std::size_t>(p.size));
    for (std::uint64_t done = 0; sent && done < p.size;) {
        const std::size_t room = static_cast<std::size_t>(std::min<std::uint64_t>(b.size(), p.size - done));
        const std::size_t n = p.read ? std::min(p.read(b.data(), room), room) : 0;
        if (n == 0) {
            r.end = Reply::End::Lost;
            r.why = "file not readable";
            return r;
        }
        sent = line.sendAll(b.data(), n, r);
        done += n;
        if (sent && p.progress) p.progress(done);
    }
    if (sent) {
        readAnswer(line, p.answerMs, r);
    } else if (r.end == Reply::End::Lost) {
        // It may have answered (a "no") and closed before all of it was sent.
        Reply early;
        if (readAnswer(line, 1000, early)) return early;
    }
    return r;
}

} // namespace localsend
