#pragma once
// "Receive files" (OmniLaunch-Mod): a LocalSend v2 receiver for the HOME menu.
//
// While the Receive screen is open the console announces itself on the local
// network (UDP multicast 224.0.0.167:53317) and serves the LocalSend HTTP API
// on port 53317 (plain HTTP; LocalSend talks to a peer with the protocol the
// peer announces). Nothing is accepted without the owner: an incoming
// transfer waits for accept() / reject() from the UI thread. Received files
// are put where they belong: music in /music, homebrew in /switch/<name>/,
// ROMs in roms/<system>, pictures and anything else in their "Prisma HOME"
// folders.
//
// Local network only, no internet, no TLS. The server runs on its own threads
// and is stopped (and joined) by stop() or the destructor.

#include <atomic>
#include <chrono>
#include <memory>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace localsend {

struct IncomingFile {
    std::string id;
    std::string name;      // as sent
    std::string dest;      // where it goes on the SD card (decided on accept)
    std::uint64_t size = 0;
    std::uint64_t received = 0;
    bool done = false;
    bool failed = false;
};

/// Another LocalSend device seen on the network (OmniLaunch-Mod: sending).
struct Peer {
    std::string alias;
    std::string ip;
    std::uint16_t port = 53317;
    std::string protocol = "https"; // what it serves: "http" or "https"
    std::string deviceModel;
    std::string deviceType;
    std::string fingerprint;
    std::chrono::steady_clock::time_point seen{};
};

/// What the UI shows. Copied out under the lock by snapshot().
struct Status {
    enum class Phase { Off, Waiting, Asking, Receiving, Finished, Error };
    Phase phase = Phase::Off;
    std::string alias;       // this console's name on the network
    std::string ip;          // this console's address, for "send to address"
    std::string sender;      // who is sending (Asking / Receiving / Finished)
    std::vector<IncomingFile> files;
    std::string error;       // Error phase, or why a transfer stopped
    unsigned finishedSerial = 0; // bumps on each completed transfer
};

class Server {
public:
    ~Server();
    /// Starts announcing and serving. False (with Status::error) on failure.
    bool start(const std::string& alias);
    void stop();
    bool running() const { return m_running.load(); }

    Status snapshot() const;
    /// Answer to the pending request (Asking phase).
    void accept();
    void reject();
    /// Back to Waiting after a finished or failed transfer.
    void acknowledge();
    /// A transfer that has not moved for `seconds` is given up (the sender
    /// vanished): its files are marked failed and the session ends.
    void abandonIfStalled(float seconds);

    /// Devices heard from in the last minute, newest first (OmniLaunch-Mod).
    std::vector<Peer> peers() const;
    /// Ask the network who is there now (an announce on the next turn).
    void announceNow() { m_announceNow.store(true); }
    std::string fingerprint() const;
    std::string alias() const;

    /// Where a file named `name` is stored (extension routing, made unique).
    static std::string destinationFor(const std::string& name);
    /// With all of a transfer here, before it is told: gets the paths of the
    /// files that arrived and says where they are now (the ROMs, moved to their
    /// system's folder). On a network thread.
    std::function<void(std::vector<std::string>&)> settle;

private:
    void settleIfDone();
    bool m_settling = false; // under the lock
    void udpLoop();
    void tcpLoop();
    void handleClient(int fd, std::uint32_t peerIp);
    std::string infoJson(bool announce) const;
    void sendAnnounce(int fd, bool announce);

    std::atomic<bool> m_running{false};
    std::atomic<bool> m_announceNow{false};
    mutable std::mutex m_peersMutex;
    std::vector<Peer> m_peers;
    void notePeer(const std::string& json, std::uint32_t ip);
    std::atomic<unsigned> m_abortGen{0}; // bumped when a transfer is given up: uploads in flight stop
    std::thread m_udp, m_tcp;
    // Connection threads. libnx cannot detach threads, so each one is kept
    // with a "finished" flag and joined (reaped) by the accept loop / stop().
    struct Client {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> finished;
    };
    std::vector<Client> m_clients;
    void reapClients(bool all);
    std::mutex m_clientsMutex;
    std::atomic<int> m_activeClients{0};
    int m_listenFd = -1;
    int m_udpFd = -1;
    bool m_netAcquired = false;

    mutable std::mutex m_mutex;
    std::condition_variable m_decided;
    Status m_status;
    // Last copy handed to the UI. snapshot() never waits for a network
    // thread that holds the lock (SD work): it returns this copy instead, so
    // a busy transfer cannot cost the HOME a frame. UI thread only.
    mutable Status m_uiCopy;
    std::string m_fingerprint;
    // Pending / active session.
    int m_decision = 0; // 0 none, 1 accepted, -1 rejected
    std::string m_sessionId;
    std::vector<std::string> m_tokens; // parallel to m_status.files
    std::uint32_t m_senderIp = 0;      // the device the owner accepted: only it uploads or cancels
    std::chrono::steady_clock::time_point m_lastIo{};
};

} // namespace localsend
