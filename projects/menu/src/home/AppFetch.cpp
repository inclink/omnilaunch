#include "home/AppFetch.hpp"

#include "core/DebugLog.hpp"
#include "core/Xenosphere.hpp"
#include "homebrew/HomebrewUpdateCatalog.hpp"
#include "net/NetService.hpp"
#include "themeshop/ZipReader.hpp"
#include <nxui/core/ThreadPool.hpp>
#include <switchu/sd_commit.hpp>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace home {

namespace {
// The other BrowseNX: a small program (ours is 14 MB) with that text in it.
bool isOtherBrowser(const char* path) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > 4u * 1024u * 1024u)
        return false;
    std::string data(static_cast<std::size_t>(size), '\0');
    std::FILE* f = std::fopen(path, "rb");
    if (!f)
        return false;
    data.resize(std::fread(data.data(), 1, data.size(), f));
    std::fclose(f);
    return data.find("to choose url") != std::string::npos;
}

// The archive at `part` becomes the one program it brings, or the one at `entry`.
bool takeFromZip(const std::string& part, const std::string& entry) {
    namespace fs = std::filesystem;
    const std::string folder = part + ".files";
    std::error_code ec;
    fs::remove_all(folder, ec);
    fs::create_directories(folder, ec);
    themeshop::ZipExtractPolicy policy;
    policy.allowExecutablePayload = true;
    if (!entry.empty()) policy.onlyRoots = {entry};
    const auto un = themeshop::extractZipFile(part, folder, {}, policy);
    std::string nro;
    if (un.success)
        for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
            if (it->path().extension() == ".nro") nro = it->path().string();
    std::remove(part.c_str());
    const bool ok = !nro.empty() && std::rename(nro.c_str(), part.c_str()) == 0;
    if (!ok) DebugLog::log("[fetch] archive: %s", un.success ? "no program in it" : un.error.c_str());
    fs::remove_all(folder, ec);
    return ok;
}
} // namespace

std::string installedBrowserPath() {
    std::error_code ec;
    for (const char* candidate : {kBrowserNro, kLegacyBrowserNro})
        if (std::filesystem::is_regular_file(candidate, ec) && std::filesystem::file_size(candidate, ec) > 0 && !isOtherBrowser(candidate))
            return candidate;
    return {};
}

std::string browserDownloadPath() {
    std::error_code ec;
    if (std::filesystem::is_regular_file(kBrowserNro, ec) && isOtherBrowser(kBrowserNro)) {
        DebugLog::log("[fetch] %s is the other BrowseNX", kBrowserNro);
        return kLegacyBrowserNro;
    }
    return kBrowserNro;
}

bool AppFetch::start(net::NetService& net, nxui::ThreadPool& pool, const std::string& url,
                     const std::string& dest, const std::string& name, const std::string& sha256,
                     const Release& release) {
    if (running() || !pool.acceptingTasks())
        return false;
    if (m_future.valid()) {
        m_future.wait();
        try { m_future.get(); } catch (...) {}
    }
    auto shared = std::make_shared<Shared>();
    shared->state.store(Running);
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(dest).parent_path(), ec);
    net::NetService* service = &net;
    try {
        m_future = pool.submit([shared, service, known = url, dest, sum = sha256, release]() {
          try {
            std::string url = known, sha256 = sum;
            const std::string part = dest + ".part";
            if (!release.repo.empty()) {
                net::Request ask;
                ask.url = "https://api.github.com/repos/" + release.repo + "/releases/latest";
                ask.headers = {"Accept: application/vnd.github+json"};
                ask.attempts = 2;
                ask.cancel = &shared->stop;
                const auto said = service->request(ask);
                hbupdate::ReleaseFile file;
                if (said.ok() && hbupdate::releaseFile(said.body, release.suffix, file)) {
                    url = file.url;
                    sha256 = file.sha256;
                }
                DebugLog::log("[fetch] newest of %s: %ld, %s", release.repo.c_str(), said.status, url.c_str());
            }
            net::Download dl;
            dl.url = url;
            dl.path = part;
            dl.timeoutMs = sha256.empty() ? 180000 : 900000; // a big one, over a slow network
            dl.cancel = &shared->stop;
            dl.progress = [shared](std::uint64_t done, std::uint64_t total) {
                shared->done.store(done);
                if (total)
                    shared->total.store(total);
            };
            auto res = service->download(dl);
            if (!res.ok() && !shared->stop.load()) // a network that has just come up fails once
                res = service->download(dl);
            bool ok = res.ok();
            if (ok && !sha256.empty()) {
                shared->installing.store(true);
                ok = xeno::hashOfFile(part) == sha256;
                if (!ok) DebugLog::log("[fetch] %s is not the expected file", dest.c_str());
            }
            if (ok && url.size() > 4 && url.compare(url.size() - 4, 4, ".zip") == 0) {
                shared->installing.store(true);
                ok = takeFromZip(part, release.entry);
            }
            if (ok) {
                shared->installing.store(true);
                // Only a real .nro replaces the installed file.
                char magic[4] = {};
                if (std::FILE* f = std::fopen(part.c_str(), "rb")) {
                    ok = std::fseek(f, 0x10, SEEK_SET) == 0 && std::fread(magic, 1, 4, f) == 4 &&
                         std::memcmp(magic, "NRO0", 4) == 0;
                    std::fclose(f);
                } else {
                    ok = false;
                }
            }
            const bool stopped = shared->stop.load();
            if (ok && stopped)
                ok = false; // cancelled, power action or frontend leaving: write nothing more
            if (ok) {
                // Keep any file already there until the new one is in place.
                const std::string old = dest + ".old";
                std::error_code ec;
                const bool hadOld = std::filesystem::exists(dest, ec);
                std::remove(old.c_str());
                if (hadOld && std::rename(dest.c_str(), old.c_str()) != 0) {
                    ok = false;
                } else {
                    ok = std::rename(part.c_str(), dest.c_str()) == 0;
                    if (ok)
                        std::remove(old.c_str());
                    else if (hadOld)
                        std::rename(old.c_str(), dest.c_str());
                }
            }
            if (!ok)
                std::remove(part.c_str());
            switchu::commitSdCard("app fetch");
            DebugLog::log("[fetch] %s status=%ld ok=%d stopped=%d %s", dest.c_str(), res.status, ok ? 1 : 0,
                          stopped ? 1 : 0, res.error.c_str());
            shared->state.store(ok ? Done : (stopped ? Cancelled : Failed));
          } catch (...) {
            shared->state.store(Failed); // never leave the dialog waiting on Running
          }
        });
    } catch (...) {
        return false;
    }
    m_shared = shared;
    m_dest = dest;
    m_name = name;
    return true;
}

void AppFetch::cancel() {
    if (m_shared)
        m_shared->stop.store(true);
}

void AppFetch::stop() {
    cancel();
    if (m_future.valid()) {
        m_future.wait();
        try { m_future.get(); } catch (...) {}
    }
}

AppFetch::State AppFetch::poll() {
    if (!m_shared)
        return Idle;
    const int state = m_shared->state.load();
    if (state == Running)
        return Running;
    if (m_future.valid()) {
        try { m_future.get(); } catch (...) {}
    }
    m_shared.reset();
    return static_cast<State>(state);
}

float AppFetch::progress() const {
    if (!m_shared || m_shared->installing.load())
        return -1.f;
    const std::uint64_t total = m_shared->total.load();
    if (total == 0)
        return -1.f;
    const float p = static_cast<float>(m_shared->done.load()) / static_cast<float>(total);
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

} // namespace home
