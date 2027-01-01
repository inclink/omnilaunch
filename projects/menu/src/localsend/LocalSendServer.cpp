#include "localsend/LocalSendServer.hpp"
#include "localsend/LocalSendIdentity.hpp"
#include "core/PrismaFolder.hpp"
#include "core/DebugLog.hpp"
#include "services/NetRuntime.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <set>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>
#ifdef __SWITCH__
#include <switch.h>
#endif

namespace localsend {

namespace {

// Multicast membership request. The system headers only declare it in BSD
// mode, which a strict C++ standard switches off; the layout is fixed.
#ifndef IP_ADD_MEMBERSHIP
#define IP_ADD_MEMBERSHIP 12
#endif
struct MulticastRequest {
    in_addr imr_multiaddr;
    in_addr imr_interface;
};

constexpr std::uint16_t kPort = 53317;
constexpr const char* kMulticast = "224.0.0.167";
constexpr std::size_t kMaxHeader = 16 * 1024;
constexpr std::size_t kMaxJsonBody = 2 * 1024 * 1024;
constexpr int kMaxClients = 4;

std::mutex g_fdMutex;
std::set<int> g_clientFds;

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string urlDecode(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size() && std::isxdigit(static_cast<unsigned char>(in[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(in[i + 2]))) {
            out.push_back(static_cast<char>(std::stoi(in.substr(i + 1, 2), nullptr, 16)));
            i += 2;
        } else if (in[i] == '+') {
            out.push_back(' ');
        } else {
            out.push_back(in[i]);
        }
    }
    return out;
}

std::string randomHex(std::size_t n) {
    static const char* kHex = "0123456789abcdef";
    std::random_device rd;
    std::mt19937_64 gen((static_cast<std::uint64_t>(rd()) << 32) ^ rd() ^
                        static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::string s;
    for (std::size_t i = 0; i < n; ++i) s.push_back(kHex[gen() & 15]);
    return s;
}

bool sendAll(int fd, const char* data, std::size_t len) {
    while (len > 0) {
        const ssize_t n = ::send(fd, data, len, 0);
        if (n <= 0) return false;
        data += n;
        len -= static_cast<std::size_t>(n);
    }
    return true;
}

void respond(int fd, int code, const std::string& body = {}, const char* type = "application/json") {
    const char* reason = code == 200 ? "OK" : code == 204 ? "No Content" : code == 400 ? "Bad Request"
                       : code == 403 ? "Forbidden" : code == 404 ? "Not Found" : code == 409 ? "Conflict"
                       : code == 507 ? "Insufficient Storage" : "Internal Server Error";
    char head[256];
    const int n = std::snprintf(head, sizeof(head),
                                "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                                code, reason, type, body.size());
    if (n > 0) sendAll(fd, head, static_cast<std::size_t>(n));
    if (!body.empty()) sendAll(fd, body.data(), body.size());
}

// Reads a request body (Content-Length or chunked), feeding `sink` with the
// bytes. `pending` holds what came in with the headers. Returns false on a
// broken connection or when `sink` returns false.
template <typename Sink>
bool readBody(int fd, std::string& pending, long long contentLength, bool chunked, Sink&& sink) {
    char buf[16 * 1024];
    auto fill = [&]() -> bool {
        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) return false;
        pending.append(buf, static_cast<std::size_t>(n));
        return true;
    };
    if (!chunked) {
        long long left = contentLength < 0 ? 0 : contentLength;
        while (left > 0) {
            if (pending.empty() && !fill()) return false;
            const std::size_t take = static_cast<std::size_t>(std::min<long long>(left, static_cast<long long>(pending.size())));
            if (!sink(pending.data(), take)) return false;
            pending.erase(0, take);
            left -= static_cast<long long>(take);
        }
        return true;
    }
    for (;;) {
        std::size_t eol;
        while ((eol = pending.find("\r\n")) == std::string::npos)
            if (!fill()) return false;
        const long long size = std::strtoll(pending.substr(0, eol).c_str(), nullptr, 16);
        pending.erase(0, eol + 2);
        if (size <= 0) return true; // trailers are ignored
        long long left = size;
        while (left > 0) {
            if (pending.empty() && !fill()) return false;
            const std::size_t take = static_cast<std::size_t>(std::min<long long>(left, static_cast<long long>(pending.size())));
            if (!sink(pending.data(), take)) return false;
            pending.erase(0, take);
            left -= static_cast<long long>(take);
        }
        while (pending.size() < 2)
            if (!fill()) return false;
        pending.erase(0, 2);
    }
}

std::string sanitizeName(const std::string& raw) {
    std::string name = raw;
    const std::size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos) name = name.substr(slash + 1);
    std::string out;
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 32 || std::strchr("<>:\"|?*", c)) continue;
        out.push_back(c);
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    if (out.empty() || out == "." || out == "..") out = "archivo";
    if (out.size() > 180) out = out.substr(out.size() - 180);
    return out;
}

bool exists(const std::string& p) {
    std::error_code ec;
    return std::filesystem::exists(p, ec);
}

} // namespace

std::string Server::destinationFor(const std::string& rawName) {
    const std::string name = sanitizeName(rawName);
    const std::size_t dot = name.find_last_of('.');
    const std::string stem = dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
    const std::string ext = dot == std::string::npos || dot == 0 ? std::string() : lower(name.substr(dot));
    if (ext == ".nro")
        return "sdmc:/switch/" + stem + "/" + stem + ".nro"; // a newer copy replaces the old one
    std::string dir = std::string(prisma::kDownloads) + "/";
    if (ext == ".mp3" || ext == ".ogg" || ext == ".wav" || ext == ".flac" || ext == ".m4a")
        dir = std::string(lower(stem) == "startup" || lower(stem) == "encendido" ? prisma::kBootSound : prisma::kMusic) + "/"; // 5.7: the one of turning on
    else if (ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".webp" || ext == ".gif" || ext == ".bmp")
        dir = std::string(prisma::kImages) + "/";
    std::string path = dir + name;
    for (int n = 1; exists(path) && n < 1000; ++n)
        path = dir + stem + " (" + std::to_string(n) + ")" + (dot == std::string::npos || dot == 0 ? "" : name.substr(dot));
    return path;
}

Server::~Server() { stop(); }

// A device that announced itself or answered (OmniLaunch-Mod): kept for
// sending, by its fingerprint.
void Server::notePeer(const std::string& json, std::uint32_t ip) {
    const auto j = nlohmann::json::parse(json, nullptr, false);
    if (!j.is_object() || !j.contains("alias") || !j["alias"].is_string())
        return;
    Peer p;
    p.alias = j["alias"].get<std::string>();
    p.fingerprint = j.value("fingerprint", std::string());
    if (p.fingerprint == m_fingerprint)
        return;
    in_addr a{};
    a.s_addr = ip;
    p.ip = inet_ntoa(a);
    if (j.contains("port") && j["port"].is_number_integer())
        p.port = static_cast<std::uint16_t>(j["port"].get<int>());
    p.protocol = j.value("protocol", std::string("https"));
    if (j.contains("deviceModel") && j["deviceModel"].is_string()) p.deviceModel = j["deviceModel"].get<std::string>();
    if (j.contains("deviceType") && j["deviceType"].is_string()) p.deviceType = j["deviceType"].get<std::string>();
    p.seen = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lk(m_peersMutex);
    for (auto& q : m_peers)
        if ((!p.fingerprint.empty() && q.fingerprint == p.fingerprint) || (q.ip == p.ip && q.port == p.port)) {
            q = p;
            return;
        }
    if (m_peers.size() < 32)
        m_peers.push_back(p);
}

std::vector<Peer> Server::peers() const {
    const auto now = std::chrono::steady_clock::now();
    std::vector<Peer> out;
    {
        std::lock_guard<std::mutex> lk(m_peersMutex);
        for (const auto& p : m_peers)
            if (now - p.seen < std::chrono::seconds(60))
                out.push_back(p);
    }
    std::sort(out.begin(), out.end(), [](const Peer& a, const Peer& b) { return a.alias < b.alias; });
    return out;
}

std::string Server::fingerprint() const {
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_fingerprint;
}

std::string Server::alias() const {
    std::lock_guard<std::mutex> lk(m_mutex);
    return m_status.alias;
}

std::string Server::infoJson(bool announce) const {
    nlohmann::json j;
    j["alias"] = m_status.alias;
    j["version"] = "2.1";
    j["deviceModel"] = "Nintendo Switch";
    j["deviceType"] = "desktop";
    j["fingerprint"] = m_fingerprint;
    j["port"] = kPort;
    j["protocol"] = "http";
    j["download"] = false;
    j["announce"] = announce;
    j["announcement"] = announce; // v1 peers
    return j.dump();
}

bool Server::start(const std::string& alias) {
    if (m_running.load())
        return true;
    {
        // The one of its certificate, once there is one (made with the first
        // sending): the others know it is the same console as last time.
        Identity me;
        const std::string mine = me.load() ? me.fingerprint : randomHex(32);
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status = Status{};
        m_status.alias = alias;
        m_fingerprint = mine;
    }
    auto fail = [this](const char* why) {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status.phase = Status::Phase::Error;
        m_status.error = why;
        DebugLog::log("[localsend] start failed: %s", why);
        return false;
    };
    if (!switchu::services::net::acquire())
        return fail("network");
    m_netAcquired = true;
    std::uint32_t ip = 0;
#ifdef __SWITCH__
    if (R_FAILED(nifmGetCurrentIpAddress(&ip)) || ip == 0) {
        switchu::services::net::release();
        m_netAcquired = false;
        return fail("wifi");
    }
#endif
    {
        in_addr a{};
        a.s_addr = ip;
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status.ip = inet_ntoa(a);
    }

    m_listenFd = ::socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(kPort);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (m_listenFd < 0 || ::setsockopt(m_listenFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) < 0 ||
        ::bind(m_listenFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 || ::listen(m_listenFd, 8) < 0) {
        if (m_listenFd >= 0) ::close(m_listenFd);
        m_listenFd = -1;
        switchu::services::net::release();
        m_netAcquired = false;
        return fail("port");
    }
    m_udpFd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (m_udpFd >= 0) {
        ::setsockopt(m_udpFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        if (::bind(m_udpFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
            MulticastRequest mreq{};
            mreq.imr_multiaddr.s_addr = inet_addr(kMulticast);
            mreq.imr_interface.s_addr = ip;
            if (::setsockopt(m_udpFd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0)
                DebugLog::log("[localsend] multicast join failed (send to address still works)");
        } else {
            ::close(m_udpFd);
            m_udpFd = -1;
        }
    }
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        m_status.phase = Status::Phase::Waiting;
    }
    m_running = true;
    m_tcp = std::thread([this] { tcpLoop(); });
    if (m_udpFd >= 0)
        m_udp = std::thread([this] { udpLoop(); });
    DebugLog::log("[localsend] receiving on %s:%u", m_status.ip.c_str(), kPort);
    return true;
}

void Server::stop() {
    const bool wasRunning = m_running.exchange(false);
    m_decided.notify_all();
    // Unblock connection threads first (they are joined by the accept loop).
    {
        std::lock_guard<std::mutex> lk(g_fdMutex);
        for (int fd : g_clientFds) ::shutdown(fd, SHUT_RDWR);
    }
    if (m_tcp.joinable()) m_tcp.join();
    if (m_udp.joinable()) m_udp.join();
    reapClients(true);
    if (m_listenFd >= 0) { ::close(m_listenFd); m_listenFd = -1; }
    if (m_udpFd >= 0) { ::close(m_udpFd); m_udpFd = -1; }
    // Client threads hold `this`: wait for every one of them to end.
    for (int i = 0; i < 400 && m_activeClients.load() > 0; ++i) {
        m_decided.notify_all();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (m_netAcquired) {
        switchu::services::net::release();
        m_netAcquired = false;
    }
    std::lock_guard<std::mutex> lk(m_mutex);
    m_status.phase = Status::Phase::Off;
    if (wasRunning)
        DebugLog::log("[localsend] stopped");
}

Status Server::snapshot() const {
    std::unique_lock<std::mutex> lk(m_mutex, std::try_to_lock);
    if (lk.owns_lock())
        m_uiCopy = m_status;
    return m_uiCopy;
}

void Server::accept() {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (m_status.phase == Status::Phase::Asking) m_decision = 1;
    m_decided.notify_all();
}

void Server::reject() {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (m_status.phase == Status::Phase::Asking) m_decision = -1;
    m_decided.notify_all();
}

void Server::abandonIfStalled(float seconds) {
    // Called every frame: never wait for a busy network thread.
    std::unique_lock<std::mutex> lk(m_mutex, std::try_to_lock);
    if (!lk.owns_lock() || m_status.phase != Status::Phase::Receiving)
        return;
    const float idle = std::chrono::duration<float>(std::chrono::steady_clock::now() - m_lastIo).count();
    if (idle < seconds)
        return;
    for (auto& f : m_status.files)
        if (!f.done) f.failed = true;
    m_status.phase = Status::Phase::Finished;
    m_status.error = "stalled";
    ++m_status.finishedSerial;
    m_sessionId.clear();
    ++m_abortGen;
    DebugLog::log("[localsend] transfer abandoned after %.0f s without data", static_cast<double>(idle));
}

// The files of a finished transfer to their last place, once and without the lock
// (it reads the card). Whoever comes meanwhile leaves the end to this one.
void Server::settleIfDone() {
    std::vector<std::string> paths;
    std::vector<std::size_t> which;
    unsigned gen = 0;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        if (m_settling || m_status.phase != Status::Phase::Receiving) return;
        for (std::size_t i = 0; i < m_status.files.size(); ++i) {
            const IncomingFile& f = m_status.files[i];
            if (!f.done && !f.failed) return;
            if (f.done) { paths.push_back(f.dest); which.push_back(i); }
        }
        m_settling = true;
        gen = m_abortGen.load();
        m_lastIo = std::chrono::steady_clock::now();
    }
    settle(paths);
    std::lock_guard<std::mutex> lk(m_mutex);
    m_settling = false;
    if (m_abortGen.load() == gen && paths.size() == which.size())
        for (std::size_t i = 0; i < which.size(); ++i)
            if (which[i] < m_status.files.size()) m_status.files[which[i]].dest = paths[i];
}

void Server::acknowledge() {
    std::lock_guard<std::mutex> lk(m_mutex);
    if (m_status.phase == Status::Phase::Finished || m_status.phase == Status::Phase::Error) {
        m_status.phase = m_running.load() ? Status::Phase::Waiting : Status::Phase::Off;
        m_status.files.clear();
        m_status.sender.clear();
        m_status.error.clear();
        m_sessionId.clear();
        m_tokens.clear();
    }
}

void Server::sendAnnounce(int fd, bool announce) {
    std::string msg;
    {
        std::lock_guard<std::mutex> lk(m_mutex);
        msg = infoJson(announce);
    }
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(kPort);
    to.sin_addr.s_addr = inet_addr(kMulticast);
    ::sendto(fd, msg.data(), msg.size(), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
}

void Server::udpLoop() {
    auto lastAnnounce = std::chrono::steady_clock::now() - std::chrono::seconds(10);
    char buf[4096];
    while (m_running.load()) {
        const auto now = std::chrono::steady_clock::now();
        if (now - lastAnnounce > std::chrono::seconds(4) || m_announceNow.exchange(false)) {
            sendAnnounce(m_udpFd, true);
            lastAnnounce = now;
        }
        pollfd p{m_udpFd, POLLIN, 0};
        if (::poll(&p, 1, 120) <= 0 || !(p.revents & POLLIN))
            continue;
        sockaddr_in from{};
        socklen_t fl = sizeof(from);
        const ssize_t n = ::recvfrom(m_udpFd, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fl);
        if (n <= 0)
            continue;
        try {
            const auto j = nlohmann::json::parse(std::string(buf, static_cast<std::size_t>(n)), nullptr, false);
            if (!j.is_object())
                continue;
            const auto fp = j.find("fingerprint");
            if (fp != j.end() && fp->is_string() && fp->get<std::string>() == m_fingerprint)
                continue;
            // Someone looking for devices: answer so we show up in their list.
            bool asks = false;
            for (const char* key : {"announce", "announcement"}) {
                const auto it = j.find(key);
                if (it != j.end() && it->is_boolean() && it->get<bool>()) asks = true;
            }
            if (asks)
                sendAnnounce(m_udpFd, false);
            notePeer(std::string(buf, static_cast<std::size_t>(n)), from.sin_addr.s_addr);
        } catch (...) {
        }
    }
}

void Server::tcpLoop() {
    while (m_running.load()) {
        pollfd p{m_listenFd, POLLIN, 0};
        // Short wait: stop() joins this thread from the UI thread.
        if (::poll(&p, 1, 120) <= 0 || !(p.revents & POLLIN)) {
            reapClients(false);
            continue;
        }
        sockaddr_in peer{};
        socklen_t pl = sizeof(peer);
        const int fd = ::accept(m_listenFd, reinterpret_cast<sockaddr*>(&peer), &pl);
        if (fd < 0)
            continue;
        if (m_activeClients.load() >= kMaxClients || !m_running.load()) {
            respond(fd, 409);
            ::close(fd);
            continue;
        }
        ++m_activeClients;
        {
            std::lock_guard<std::mutex> lk(g_fdMutex);
            g_clientFds.insert(fd);
        }
        const std::uint32_t peerIp = peer.sin_addr.s_addr;
        auto finished = std::make_shared<std::atomic<bool>>(false);
        try {
            std::thread th([this, fd, peerIp, finished] {
                // An exception escaping a thread would end the whole menu.
                try { handleClient(fd, peerIp); } catch (...) { DebugLog::log("[localsend] request failed"); }
                {
                    std::lock_guard<std::mutex> lk(g_fdMutex);
                    g_clientFds.erase(fd);
                }
                ::close(fd);
                --m_activeClients;
                finished->store(true);
            });
            std::lock_guard<std::mutex> lk(m_clientsMutex);
            m_clients.push_back({std::move(th), finished});
        } catch (...) {
            {
                std::lock_guard<std::mutex> lk(g_fdMutex);
                g_clientFds.erase(fd);
            }
            ::close(fd);
            --m_activeClients;
        }
        reapClients(false);
    }
    reapClients(true);
}

void Server::reapClients(bool all) {
    std::vector<Client> done;
    {
        std::lock_guard<std::mutex> lk(m_clientsMutex);
        for (auto it = m_clients.begin(); it != m_clients.end();) {
            if (all || it->finished->load()) {
                done.push_back(std::move(*it));
                it = m_clients.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& c : done)
        if (c.thread.joinable())
            c.thread.join();
}

void Server::handleClient(int fd, std::uint32_t peerIp) {
    timeval tv{20, 0};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    // Request line and headers.
    std::string data;
    char buf[4096];
    std::size_t headerEnd;
    while ((headerEnd = data.find("\r\n\r\n")) == std::string::npos) {
        if (data.size() > kMaxHeader) { respond(fd, 400); return; }
        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) return;
        data.append(buf, static_cast<std::size_t>(n));
    }
    const std::string head = data.substr(0, headerEnd);
    std::string pending = data.substr(headerEnd + 4);
    const std::size_t lineEnd = head.find("\r\n");
    const std::string line = head.substr(0, lineEnd);
    const std::size_t sp1 = line.find(' '), sp2 = line.find(' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos) { respond(fd, 400); return; }
    const std::string method = line.substr(0, sp1);
    const std::string target = line.substr(sp1 + 1, sp2 - sp1 - 1);
    const std::size_t q = target.find('?');
    const std::string path = target.substr(0, q);
    std::map<std::string, std::string> query;
    if (q != std::string::npos) {
        std::string qs = target.substr(q + 1);
        std::size_t at = 0;
        while (at <= qs.size()) {
            const std::size_t amp = qs.find('&', at);
            const std::string kv = qs.substr(at, amp == std::string::npos ? std::string::npos : amp - at);
            const std::size_t eq = kv.find('=');
            if (!kv.empty())
                query[urlDecode(kv.substr(0, eq))] = eq == std::string::npos ? "" : urlDecode(kv.substr(eq + 1));
            if (amp == std::string::npos) break;
            at = amp + 1;
        }
    }
    long long contentLength = -1;
    bool chunked = false;
    {
        std::size_t at = lineEnd == std::string::npos ? head.size() : lineEnd + 2;
        while (at < head.size()) {
            std::size_t e = head.find("\r\n", at);
            if (e == std::string::npos) e = head.size();
            const std::string h = head.substr(at, e - at);
            const std::size_t colon = h.find(':');
            if (colon != std::string::npos) {
                const std::string key = lower(h.substr(0, colon));
                std::string val = h.substr(colon + 1);
                while (!val.empty() && val.front() == ' ') val.erase(val.begin());
                if (key == "content-length") contentLength = std::strtoll(val.c_str(), nullptr, 10);
                else if (key == "transfer-encoding" && lower(val).find("chunked") != std::string::npos) chunked = true;
            }
            at = e + 2;
        }
    }
    auto readJson = [&](nlohmann::json& out) -> bool {
        std::string body;
        const bool ok = readBody(fd, pending, contentLength, chunked, [&](const char* d, std::size_t n) {
            if (body.size() + n > kMaxJsonBody) return false;
            body.append(d, n);
            return true;
        });
        if (!ok) return false;
        out = body.empty() ? nlohmann::json::object() : nlohmann::json::parse(body, nullptr, false);
        return !out.is_discarded();
    };

    const bool v1 = path.rfind("/api/localsend/v1/", 0) == 0;
    const bool v2 = path.rfind("/api/localsend/v2/", 0) == 0;
    const std::string ep = (v1 || v2) ? path.substr(18) : std::string();
    // v1 has no session for its uploads: it is only answered to be found.
    if (v1 && ep != "info" && ep != "register") {
        DebugLog::log("[localsend] v1 %s refused", ep.c_str());
        respond(fd, 404);
        return;
    }

    if (ep == "info") {
        std::string info;
        { std::lock_guard<std::mutex> lk(m_mutex); info = infoJson(false); }
        respond(fd, 200, info);
        return;
    }
    if (ep == "register") {
        nlohmann::json j;
        readJson(j);
        if (j.is_object())
            notePeer(j.dump(), peerIp);
        std::string info;
        { std::lock_guard<std::mutex> lk(m_mutex); info = infoJson(false); }
        respond(fd, 200, info);
        return;
    }
    if (ep == "cancel") {
        std::lock_guard<std::mutex> lk(m_mutex);
        if (!m_sessionId.empty() && query["sessionId"] == m_sessionId && peerIp == m_senderIp &&
            m_status.phase == Status::Phase::Receiving) {
            for (auto& f : m_status.files)
                if (!f.done) f.failed = true;
            m_status.phase = Status::Phase::Finished;
            m_status.error = "cancelled";
            ++m_status.finishedSerial;
            m_sessionId.clear();
            ++m_abortGen; // uploads still running stop writing
        }
        respond(fd, 200);
        return;
    }
    if (ep == "prepare-upload") {
        nlohmann::json j;
        if (!readJson(j) || !j.is_object()) { respond(fd, 400); return; }
        std::vector<IncomingFile> files;
        std::uint64_t total = 0;
        if (j.contains("files") && j["files"].is_object()) {
            for (auto it = j["files"].begin(); it != j["files"].end(); ++it) {
                if (!it.value().is_object()) continue;
                IncomingFile f;
                f.id = it.value().value("id", it.key());
                f.name = it.value().value("fileName", std::string("archivo"));
                f.size = it.value().value("size", 0ULL);
                total += f.size;
                files.push_back(std::move(f));
            }
        }
        if (files.empty()) { respond(fd, 204); return; }
        std::string sender = "?";
        if (j.contains("info") && j["info"].is_object())
            sender = j["info"].value("alias", sender);

        // SD query before taking the lock (the UI reads the status every frame).
        struct statvfs st{};
        const bool noSpace = ::statvfs("sdmc:/", &st) == 0 &&
            static_cast<std::uint64_t>(st.f_bavail) * st.f_bsize < total + 32ULL * 1024 * 1024;
        std::unique_lock<std::mutex> lk(m_mutex);
        if (m_status.phase == Status::Phase::Asking || m_status.phase == Status::Phase::Receiving) {
            lk.unlock();
            respond(fd, 409);
            return;
        }
        if (noSpace) {
            m_status.phase = Status::Phase::Error;
            m_status.sender = sender;
            m_status.error = "space";
            lk.unlock();
            respond(fd, 507);
            return;
        }
        m_status.phase = Status::Phase::Asking;
        m_status.sender = sender;
        m_status.files = files;
        m_status.error.clear();
        m_decision = 0;
        // Wait for the owner, a second at a time: a sender that cancels on
        // the phone closes the connection, and then the question goes away
        // at once instead of staying up for the whole 90 seconds.
        const auto askedAt = std::chrono::steady_clock::now();
        while (!m_decided.wait_for(lk, std::chrono::seconds(1),
                                   [this] { return m_decision != 0 || !m_running.load(); })) {
            if (std::chrono::steady_clock::now() - askedAt > std::chrono::seconds(90))
                break;
            // Readable with nothing to read = the other side closed.
            pollfd pf{fd, POLLIN, 0};
            bool gone = false;
            if (::poll(&pf, 1, 0) > 0) {
                if (pf.revents & (POLLHUP | POLLERR)) {
                    gone = true;
                } else if (pf.revents & POLLIN) {
                    char probe;
                    gone = ::recv(fd, &probe, 1, MSG_PEEK) == 0;
                }
            }
            if (gone) {
                DebugLog::log("[localsend] sender left while asking");
                break;
            }
        }
        if (m_decision != 1 || !m_running.load()) {
            m_status.phase = m_running.load() ? Status::Phase::Waiting : Status::Phase::Off;
            m_status.files.clear();
            lk.unlock();
            respond(fd, 403);
            return;
        }
        // Accepted: one token per file, destinations decided now (unique
        // within the batch too). The SD lookups run without the lock.
        std::vector<IncomingFile> chosen = m_status.files;
        lk.unlock();
        std::vector<std::string> dests;
        dests.reserve(chosen.size());
        for (const auto& f : chosen)
            dests.push_back(destinationFor(f.name));
        lk.lock();
        if (!m_running.load() || m_status.phase != Status::Phase::Asking) {
            lk.unlock();
            respond(fd, 403);
            return;
        }
        m_sessionId = randomHex(24);
        m_senderIp = peerIp; // the one the owner said yes to
        m_tokens.clear();
        std::set<std::string> taken;
        nlohmann::json out;
        out["sessionId"] = m_sessionId;
        out["files"] = nlohmann::json::object();
        std::size_t fi = 0;
        for (auto& f : m_status.files) {
            std::string dest = fi < dests.size() ? dests[fi] : destinationFor(f.name);
            ++fi;
            for (int n = 2; taken.count(dest) && n < 1000; ++n) {
                const std::size_t dot = dest.find_last_of('.');
                const std::size_t slash = dest.find_last_of('/');
                const bool hasExt = dot != std::string::npos && dot > slash;
                dest = (hasExt ? dest.substr(0, dot) : dest) + " (" + std::to_string(n) + ")" +
                       (hasExt ? dest.substr(dot) : "");
            }
            taken.insert(dest);
            f.dest = dest;
            const std::string token = randomHex(16);
            m_tokens.push_back(token);
            out["files"][f.id] = token;
        }
        m_status.phase = Status::Phase::Receiving;
        m_lastIo = std::chrono::steady_clock::now();
        const std::string body = out.dump();
        lk.unlock();
        respond(fd, 200, body);
        return;
    }
    if (ep == "upload") {
        std::string dest;
        std::size_t index = 0;
        {
            std::lock_guard<std::mutex> lk(m_mutex);
            const std::string fileId = query["fileId"];
            bool ok = m_status.phase == Status::Phase::Receiving && !m_sessionId.empty() &&
                      query["sessionId"] == m_sessionId && peerIp == m_senderIp;
            if (!ok && m_status.phase == Status::Phase::Receiving)
                DebugLog::log("[localsend] upload refused: %s", peerIp != m_senderIp ? "another device" : "session");
            if (ok) {
                ok = false;
                for (std::size_t i = 0; i < m_status.files.size(); ++i)
                    if (m_status.files[i].id == fileId && i < m_tokens.size() && m_tokens[i] == query["token"]) {
                        index = i;
                        dest = m_status.files[i].dest;
                        ok = !m_status.files[i].done;
                    }
            }
            if (!ok) { respond(fd, 403); return; }
        }
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(dest).parent_path(), ec);
        const std::string part = dest + ".part";
        FILE* out = std::fopen(part.c_str(), "wb");
        if (!out) {
            std::lock_guard<std::mutex> lk(m_mutex);
            m_status.files[index].failed = true;
            respond(fd, 500);
            return;
        }
        std::vector<char> vbuf(256 * 1024);
        std::setvbuf(out, vbuf.data(), _IOFBF, vbuf.size());
        const unsigned gen = m_abortGen.load();
        const bool ok = readBody(fd, pending, contentLength, chunked, [&](const char* d, std::size_t n) {
            if (!m_running.load() || m_abortGen.load() != gen || std::fwrite(d, 1, n, out) != n) return false;
            std::lock_guard<std::mutex> lk(m_mutex);
            if (index < m_status.files.size()) m_status.files[index].received += n;
            m_lastIo = std::chrono::steady_clock::now();
            return true;
        });
        const bool closed = std::fclose(out) == 0;
        bool stored = false;
        if (ok && closed) {
            if (exists(dest)) std::filesystem::remove(dest, ec); // .nro replaced by its newer copy
            ec.clear();
            std::filesystem::rename(part, dest, ec);
            stored = !ec;
        }
        if (!stored)
            std::filesystem::remove(part, ec);
        bool aborted = false;
        {
            std::lock_guard<std::mutex> lk(m_mutex);
            // A transfer given up meanwhile (cancel, stall) is already
            // finished: this late upload does not reopen it.
            if (m_abortGen.load() != gen) {
                // A file that finished in that same instant is complete: keep it.
                if (stored && index < m_status.files.size()) {
                    m_status.files[index].done = true;
                    m_status.files[index].failed = false;
                }
                aborted = true;
            } else if (index < m_status.files.size()) {
                m_status.files[index].done = stored;
                m_status.files[index].failed = !stored;
            }
        }
        if (!aborted && settle) settleIfDone();
        {
            std::lock_guard<std::mutex> lk(m_mutex);
            const bool allDone = std::all_of(m_status.files.begin(), m_status.files.end(),
                                             [](const IncomingFile& f) { return f.done || f.failed; });
            if (!aborted && allDone && !m_settling && m_abortGen.load() == gen && m_status.phase == Status::Phase::Receiving) {
                m_status.phase = Status::Phase::Finished;
                ++m_status.finishedSerial;
                m_sessionId.clear();
            }
        }
        DebugLog::log("[localsend] %s -> %s (%d)", query["fileId"].c_str(), dest.c_str(), stored ? 1 : 0);
        respond(fd, stored ? 200 : 500);
        return;
    }
    respond(fd, 404);
}

} // namespace localsend
