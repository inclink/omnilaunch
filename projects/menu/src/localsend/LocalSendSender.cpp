#include "localsend/LocalSendSender.hpp"
#include "localsend/LocalSendIdentity.hpp"
#include "localsend/LocalSendLink.hpp"
#include "core/DebugLog.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

namespace localsend {

namespace {

std::string escaped(const std::string& s) {
    std::string out;
    for (const unsigned char c : s) {
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || std::strchr("-_.~", c)) {
            out += static_cast<char>(c);
        } else {
            char b[4];
            std::snprintf(b, sizeof(b), "%%%02X", c);
            out += b;
        }
    }
    return out;
}

void fail(SendJob& job, SendJob::State state, const std::string& why) {
    {
        std::lock_guard<std::mutex> lk(job.mutex);
        job.error = why;
    }
    job.state.store(state);
    DebugLog::log("[localsend] send ended: %s", why.c_str());
}

void failed(SendJob& job, const Reply& r) {
    using E = Reply::End;
    if (r.end == E::Stopped) return fail(job, SendJob::State::Cancelled, "cancelled");
    if (r.end == E::Untrusted) return fail(job, SendJob::State::Untrusted, r.why);
    fail(job, SendJob::State::Failed, r.why);
}

} // namespace

void sendFiles(const Peer& peer, const std::vector<SendFile>& files, const std::string& alias,
               const std::string& fingerprint, SendJob& job) {
    std::uint64_t total = 0;
    for (const auto& f : files) total += f.size;
    job.total.store(total);
    job.files.store(static_cast<int>(files.size()));
    job.state.store(SendJob::State::Asking);
    const auto stop = [&job]() { return job.cancel.load(); };

    Identity me;
    Post base;
    base.ip = peer.ip;
    base.port = peer.port;
    base.tls = peer.protocol != "http";
    if (base.tls) {
        if (!me.loadOrMake())
            return fail(job, SendJob::State::Failed, "certificate");
        base.wanted = peer.fingerprint;
        if (base.wanted.empty())
            DebugLog::log("[localsend] %s announced no fingerprint: sent without checking", peer.alias.c_str());
    }
    const std::string root = "/api/localsend/v2/";

    // 1. Ask: the other side shows the files and its owner accepts.
    nlohmann::json req;
    req["info"] = {{"alias", alias},          {"version", "2.1"}, {"deviceModel", "Nintendo Switch"},
                   {"deviceType", "desktop"}, {"fingerprint", base.tls ? me.fingerprint : fingerprint}, {"port", 53317},
                   {"protocol", "http"},      {"download", false}};
    nlohmann::json list = nlohmann::json::object();
    for (std::size_t i = 0; i < files.size(); ++i) {
        const std::string id = "f" + std::to_string(i);
        list[id] = {{"id", id}, {"fileName", files[i].name}, {"size", files[i].size}, {"fileType", files[i].mime}};
    }
    req["files"] = list;
    const std::string body = req.dump();
    std::size_t at = 0;
    Post ask = base;
    ask.path = root + "prepare-upload";
    ask.type = "application/json";
    ask.size = body.size();
    ask.read = [&](char* to, std::size_t room) {
        const std::size_t n = std::min(room, body.size() - at);
        std::memcpy(to, body.data() + at, n);
        at += n;
        return n;
    };
    ask.answerMs = 120000; // the owner has time to accept
    const Reply asked = post(ask, &me, stop);
    if (asked.end != Reply::End::Ok) return failed(job, asked);
    const int status = asked.status;
    if (status == 401) return fail(job, SendJob::State::Pin, "PIN");
    if (status == 403) return fail(job, SendJob::State::Declined, "declined");
    if (status == 409 || status == 429) return fail(job, SendJob::State::Busy, "busy");
    if (status == 204) { // nothing it needs
        job.state.store(SendJob::State::Done);
        return;
    }
    if (status != 200) return fail(job, SendJob::State::Failed, "HTTP " + std::to_string(status));
    const auto j = nlohmann::json::parse(asked.body, nullptr, false);
    if (!j.is_object() || !j.contains("sessionId") || !j["sessionId"].is_string() || !j.contains("files")) {
        // Its shape only: what it holds opens the way to send there.
        DebugLog::log("[localsend] %s answered %zu bytes, %s", peer.alias.c_str(), asked.body.size(),
                      j.is_discarded() ? "not JSON" : j.is_object() ? "without a session" : "not an object");
        return fail(job, SendJob::State::Failed, "bad answer");
    }
    const std::string session = j["sessionId"].get<std::string>();
    const auto& tokens = j["files"];
    // Tells the other side it is over, so it does not wait for the rest: until
    // then it answers "busy" to everything else.
    const auto bye = [&]() {
        Post end = base;
        end.path = root + "cancel?sessionId=" + escaped(session);
        end.answerMs = 3000;
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(4);
        post(end, &me, [until]() { return std::chrono::steady_clock::now() > until; });
    };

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
        std::FILE* file = std::fopen(files[i].path.c_str(), "rb");
        if (!file) {
            bye();
            return fail(job, SendJob::State::Failed, "could not read " + files[i].name);
        }
        Post up = base; // its own connection: its certificate is compared again
        up.path = root + "upload?sessionId=" + escaped(session) + "&fileId=" + id + "&token=" + escaped(tokens[id].get<std::string>());
        up.type = "application/octet-stream";
        up.size = files[i].size;
        up.read = [file](char* to, std::size_t room) { return std::fread(to, 1, room, file); };
        up.progress = [&job, sent](std::uint64_t n) { job.done.store(sent + n); };
        const Reply r = post(up, &me, stop);
        std::fclose(file);
        if (job.cancel.load()) {
            bye();
            return fail(job, SendJob::State::Cancelled, "cancelled");
        }
        if (r.end != Reply::End::Ok || r.status != 200) bye();
        if (r.end != Reply::End::Ok) return failed(job, r);
        if (r.status != 200) return fail(job, SendJob::State::Failed, "HTTP " + std::to_string(r.status));
        sent += files[i].size;
        job.done.store(sent);
    }
    job.state.store(SendJob::State::Done);
    DebugLog::log("[localsend] sent %zu files to %s", files.size(), peer.alias.c_str());
}

} // namespace localsend
