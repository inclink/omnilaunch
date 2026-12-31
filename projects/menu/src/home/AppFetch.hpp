#pragma once
// AppFetch: downloads one homebrew .nro (BrowseNX, TikTok) for either HOME
// frontend, with progress and cancellation. The worker owns only a shared
// state block and value copies, so a frontend that leaves (after stop())
// leaves nothing dangling. One fetch at a time per instance.

#include <atomic>
#include <cstdint>
#include <future>
#include <memory>
#include <string>

namespace net { class NetService; }
namespace nxui { class ThreadPool; }

namespace home {

/// BrowseNX (ad3333m): not shipped in the package, fetched on first use.
inline constexpr const char* kBrowserNro = "sdmc:/switch/BrowseNX/BrowseNX.nro";
/// A copy left by an older package is still opened; and the place of ours when
/// kBrowserNro is another program.
inline constexpr const char* kLegacyBrowserNro = "sdmc:/switch/OmniLaunch/apps/BrowseNX.nro";
inline constexpr const char* kBrowserUrl =
    "https://github.com/ad3333m/browsenx/releases/download/latest/BrowseNX.nro";

/// Installed BrowseNX path, or empty when it still has to be downloaded.
/// An older program (crc-32) has the same name and the same folder: it only
/// opens Nintendo's hidden browser after a menu of its own ("Press [L] to
/// choose url"), so it does not count.
std::string installedBrowserPath();
/// Where the download goes: kBrowserNro, or beside it when that other program
/// is there (it is the owner's file: it stays).
std::string browserDownloadPath();

class AppFetch {
public:
    enum State : int { Idle = 0, Running = 1, Done = 2, Failed = 3, Cancelled = 4 };

    /// A program that its author publishes inside an archive (5.3): the newest
    /// release of `repo`, its file that ends in `suffix`, and `entry` in it.
    struct Release { std::string repo, suffix, entry; };

    AppFetch() = default;
    ~AppFetch() { stop(); }
    AppFetch(const AppFetch&) = delete;
    AppFetch& operator=(const AppFetch&) = delete;

    /// Starts the download of `url` to `dest` (through `dest`.part, checked to
    /// be an NRO before it replaces anything). A `url` that ends in .zip brings
    /// the NRO inside (4.3, the emulators). False when one is running or the
    /// pool refuses work. `sha256`: what is downloaded has to be exactly that (5.0).
    /// `release`: asked first; `url` and `sha256` are for when nobody answers.
    bool start(net::NetService& net, nxui::ThreadPool& pool, const std::string& url,
               const std::string& dest, const std::string& name, const std::string& sha256 = {}, const Release& release = {});
    /// Asks the worker to stop; poll() reports Cancelled.
    void cancel();
    /// Cancels and joins (frontend leaving, power action).
    void stop();
    /// Joins a finished worker and returns its outcome once (Done, Failed or
    /// Cancelled); Running while it works, Idle otherwise.
    State poll();

    bool running() const { return m_shared && m_shared->state.load() == Running; }
    /// 0..1, or -1 while the size is unknown or the file is being installed.
    float progress() const;
    bool installing() const { return m_shared && m_shared->installing.load(); }
    std::uint64_t received() const { return m_shared ? m_shared->done.load() : 0; }
    std::uint64_t total() const { return m_shared ? m_shared->total.load() : 0; }
    const std::string& dest() const { return m_dest; }
    const std::string& name() const { return m_name; }

private:
    struct Shared {
        std::atomic<int> state{Idle};
        std::atomic<bool> stop{false};
        std::atomic<bool> installing{false};
        std::atomic<std::uint64_t> done{0};
        std::atomic<std::uint64_t> total{0};
    };
    std::shared_ptr<Shared> m_shared;
    std::future<void> m_future;
    std::string m_dest;
    std::string m_name;
};

} // namespace home
