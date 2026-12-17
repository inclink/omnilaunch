#include "localsend/LocalSendSender.hpp"
#include "core/DebugLog.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <switch.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace localsend {

namespace {

std::once_flag g_curlInit;

// The other side's certificate against the fingerprint it announced
// (LocalSend: SHA-256 of the DER certificate, upper-case hex).
struct PeerCheck {
    std::string want;   // upper case; empty: plain http, nothing to compare
    enum { Unknown, Same, Unreadable, Different } result = Unknown;
};

std::string upper(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return s;
}

// The base64 between the PEM lines, as bytes. Empty if it is not base64.
std::vector<unsigned char> pemToDer(const char* pem) {
    std::vector<unsigned char> out;
    const char* body = std::strstr(pem, "-----BEGIN CERTIFICATE-----");
    if (!body) return out;
    body += std::strlen("-----BEGIN CERTIFICATE-----");
    const char* end = std::strstr(body, "-----END CERTIFICATE-----");
    if (!end) return out;
    unsigned value = 0;
    int bits = 0;
    for (const char* q = body; q < end; ++q) {
        const char ch = *q;
        int v;
        if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
        else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 26;
        else if (ch >= '0' && ch <= '9') v = ch - '0' + 52;
        else if (ch == '+') v = 62;
        else if (ch == '/') v = 63;
        else if (ch == '=' || ch == '\r' || ch == '\n' || ch == ' ') continue;
        else return {};
        value = (value << 6) | static_cast<unsigned>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<unsigned char>((value >> bits) & 0xFF));
        }
    }
    return out;
}

// Once per connection, before the request body: is this the device picked?
// The handshake is over by then, so the certificate is already known.
bool peerAllowed(CURL* c, PeerCheck& pc) {
    if (pc.want.empty() || pc.result == PeerCheck::Same || pc.result == PeerCheck::Unreadable)
        return true;
    if (pc.result == PeerCheck::Different)
        return false;
    curl_certinfo* ci = nullptr;
    const char* pem = nullptr;
    if (curl_easy_getinfo(c, CURLINFO_CERTINFO, &ci) == CURLE_OK && ci && ci->num_of_certs > 0)
        for (curl_slist* e = ci->certinfo[0]; e; e = e->next)
            if (std::strncmp(e->data, "Cert:", 5) == 0) {
                pem = e->data + 5;
                break;
            }
    const std::vector<unsigned char> der = pem ? pemToDer(pem) : std::vector<unsigned char>{};
    if (der.empty()) {
        pc.result = PeerCheck::Unreadable;
        DebugLog::log("[localsend] certificate not readable (%d certs): sent without checking",
                      ci ? ci->num_of_certs : -1);
        return true;
    }
    unsigned char hash[SHA256_HASH_SIZE];
    sha256CalculateHash(hash, der.data(), der.size());
    char hex[SHA256_HASH_SIZE * 2 + 1];
    for (int i = 0; i < SHA256_HASH_SIZE; ++i)
        std::snprintf(hex + i * 2, 3, "%02X", hash[i]);
    if (pc.want == hex) {
        pc.result = PeerCheck::Same;
        return true;
    }
    pc.result = PeerCheck::Different;
    // Fingerprints are public (announced on the network): fine in the log.
    DebugLog::log("[localsend] certificate %s is not the announced %s: not sent", hex, pc.want.c_str());
    return false;
}

struct BodyCtx { // the prepare-upload request, given out only to the right device
    CURL* handle = nullptr;
    PeerCheck* check = nullptr;
    SendJob* job = nullptr;
    const std::string* body = nullptr;
    std::size_t at = 0;
};

size_t readBody(char* buf, size_t size, size_t count, void* user) {
    auto* ctx = static_cast<BodyCtx*>(user);
    if (ctx->job->cancel.load() || !peerAllowed(ctx->handle, *ctx->check))
        return CURL_READFUNC_ABORT;
    const std::size_t n = std::min(size * count, ctx->body->size() - ctx->at);
    std::memcpy(buf, ctx->body->data() + ctx->at, n);
    ctx->at += n;
    return n;
}

size_t collect(char* data, size_t size, size_t count, void* user) {
    auto* out = static_cast<std::string*>(user);
    if (out->size() + size * count > (1u << 20))
        return 0;
    out->append(data, size * count);
    return size * count;
}

struct UploadCtx {
    std::FILE* file = nullptr;
    SendJob* job = nullptr;
    std::uint64_t base = 0; // bytes of the files before this one
    CURL* handle = nullptr;
    PeerCheck* check = nullptr;
};

size_t readFile(char* buf, size_t size, size_t count, void* user) {
    auto* ctx = static_cast<UploadCtx*>(user);
    if (ctx->job->cancel.load() || !peerAllowed(ctx->handle, *ctx->check))
        return CURL_READFUNC_ABORT;
    return std::fread(buf, 1, size * count, ctx->file);
}

int uploadProgress(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t sent) {
    auto* ctx = static_cast<UploadCtx*>(user);
    ctx->job->done.store(ctx->base + static_cast<std::uint64_t>(sent));
    return ctx->job->cancel.load() ? 1 : 0;
}

int askProgress(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<SendJob*>(user)->cancel.load() ? 1 : 0;
}

CURL* newHandle(const std::string& url, long timeoutMs) {
    CURL* c = curl_easy_init();
    if (!c) return nullptr;
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 6000L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, timeoutMs);
    curl_easy_setopt(c, CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
    // The other device's certificate is its own, self-signed (see the header).
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "Prisma-HOME LocalSend");
    curl_easy_setopt(c, CURLOPT_CERTINFO, 1L); // compared with the fingerprint (peerAllowed)
    return c;
}

void fail(SendJob& job, SendJob::State state, const std::string& why) {
    {
        std::lock_guard<std::mutex> lk(job.mutex);
        job.error = why;
    }
    job.state.store(state);
    DebugLog::log("[localsend] send ended: %s", why.c_str());
}

} // namespace

void sendFiles(const Peer& peer, const std::vector<SendFile>& files, const std::string& alias,
               const std::string& fingerprint, SendJob& job) {
    std::call_once(g_curlInit, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    const std::string base = (peer.protocol == "http" ? "http://" : "https://") + peer.ip + ":" +
                             std::to_string(peer.port) + "/api/localsend/v2/";
    PeerCheck check;
    if (peer.protocol != "http") {
        check.want = upper(peer.fingerprint);
        if (check.want.empty())
            DebugLog::log("[localsend] %s announced no fingerprint: sent without checking", peer.alias.c_str());
    }
    std::uint64_t total = 0;
    for (const auto& f : files) total += f.size;
    job.total.store(total);
    job.files.store(static_cast<int>(files.size()));
    job.state.store(SendJob::State::Asking);

    // 1. Ask: the other side shows the files and its owner accepts.
    nlohmann::json req;
    req["info"] = {{"alias", alias},          {"version", "2.1"}, {"deviceModel", "Nintendo Switch"},
                   {"deviceType", "desktop"}, {"fingerprint", fingerprint}, {"port", 53317},
                   {"protocol", "http"},      {"download", false}};
    nlohmann::json list = nlohmann::json::object();
    for (std::size_t i = 0; i < files.size(); ++i) {
        const std::string id = "f" + std::to_string(i);
        list[id] = {{"id", id}, {"fileName", files[i].name}, {"size", files[i].size}, {"fileType", files[i].mime}};
    }
    req["files"] = list;
    const std::string body = req.dump();
    std::string answer;
    long status = 0;
    {
        CURL* c = newHandle(base + "prepare-upload", 120000); // the owner has time to accept
        if (!c) return fail(job, SendJob::State::Failed, "curl");
        curl_slist* headers = curl_slist_append(nullptr, "Content-Type: application/json");
        BodyCtx out;
        out.handle = c;
        out.check = &check;
        out.job = &job;
        out.body = &body;
        curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(c, CURLOPT_POST, 1L);
        curl_easy_setopt(c, CURLOPT_READFUNCTION, readBody);
        curl_easy_setopt(c, CURLOPT_READDATA, &out);
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, collect);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &answer);
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, askProgress);
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, &job);
        const CURLcode rc = curl_easy_perform(c);
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
        curl_slist_free_all(headers);
        curl_easy_cleanup(c);
        if (job.cancel.load()) return fail(job, SendJob::State::Cancelled, "cancelled");
        if (check.result == PeerCheck::Different) return fail(job, SendJob::State::Untrusted, "certificate");
        if (rc != CURLE_OK) return fail(job, SendJob::State::Failed, curl_easy_strerror(rc));
    }
    if (status == 403) return fail(job, SendJob::State::Declined, "declined");
    if (status == 409 || status == 429) return fail(job, SendJob::State::Busy, "busy");
    if (status == 204) { // nothing it needs
        job.state.store(SendJob::State::Done);
        return;
    }
    if (status != 200) return fail(job, SendJob::State::Failed, "HTTP " + std::to_string(status));
    const auto j = nlohmann::json::parse(answer, nullptr, false);
    if (!j.is_object() || !j.contains("sessionId") || !j.contains("files"))
        return fail(job, SendJob::State::Failed, "bad answer");
    const std::string session = j["sessionId"].get<std::string>();
    const auto& tokens = j["files"];

    // 2. The files, one after another.
    job.state.store(SendJob::State::Sending);
    std::uint64_t sent = 0;
    for (std::size_t i = 0; i < files.size(); ++i) {
        const std::string id = "f" + std::to_string(i);
        job.file.store(static_cast<int>(i));
        if (!tokens.contains(id) || !tokens[id].is_string()) { // the other side did not want this one
            sent += files[i].size;
            job.done.store(sent);
            continue;
        }
        UploadCtx ctx;
        ctx.job = &job;
        ctx.base = sent;
        ctx.check = &check;
        ctx.file = std::fopen(files[i].path.c_str(), "rb");
        if (!ctx.file) return fail(job, SendJob::State::Failed, "could not read " + files[i].name);
        char* escSession = curl_easy_escape(nullptr, session.c_str(), 0);
        char* escToken = curl_easy_escape(nullptr, tokens[id].get<std::string>().c_str(), 0);
        const std::string url = base + "upload?sessionId=" + escSession + "&fileId=" + id + "&token=" + escToken;
        curl_free(escSession);
        curl_free(escToken);
        CURL* c = newHandle(url, 0); // no overall limit: a video can be big
        if (!c) {
            std::fclose(ctx.file);
            return fail(job, SendJob::State::Failed, "curl");
        }
        ctx.handle = c;
        // Each handle has its own connection: its certificate is checked again.
        if (check.result == PeerCheck::Same)
            check.result = PeerCheck::Unknown;
        curl_slist* headers = curl_slist_append(nullptr, "Content-Type: application/octet-stream");
        std::string ignored;
        curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(c, CURLOPT_POST, 1L);
        curl_easy_setopt(c, CURLOPT_READFUNCTION, readFile);
        curl_easy_setopt(c, CURLOPT_READDATA, &ctx);
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(files[i].size));
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, collect);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &ignored);
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, uploadProgress);
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, &ctx);
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);   // a stalled transfer ends
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
        const CURLcode rc = curl_easy_perform(c);
        long code = 0;
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
        curl_slist_free_all(headers);
        curl_easy_cleanup(c);
        std::fclose(ctx.file);
        if (job.cancel.load()) {
            // Tell the other side, so it does not wait for the rest.
            if (CURL* k = newHandle(base + "cancel?sessionId=" + session, 4000)) {
                curl_easy_setopt(k, CURLOPT_POST, 1L);
                curl_easy_setopt(k, CURLOPT_POSTFIELDSIZE, 0L);
                curl_easy_perform(k);
                curl_easy_cleanup(k);
            }
            return fail(job, SendJob::State::Cancelled, "cancelled");
        }
        if (check.result == PeerCheck::Different) return fail(job, SendJob::State::Untrusted, "certificate");
        if (rc != CURLE_OK) return fail(job, SendJob::State::Failed, curl_easy_strerror(rc));
        if (code != 200) return fail(job, SendJob::State::Failed, "HTTP " + std::to_string(code));
        sent += files[i].size;
        job.done.store(sent);
    }
    job.state.store(SendJob::State::Done);
    DebugLog::log("[localsend] sent %zu files to %s", files.size(), peer.alias.c_str());
}

} // namespace localsend
