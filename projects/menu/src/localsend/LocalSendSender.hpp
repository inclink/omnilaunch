#pragma once
// Sending files to another LocalSend device (OmniLaunch-Mod): the console's
// screenshots and videos to a phone or a computer on the same Wi-Fi.
//
// LocalSend v2 upload: POST /api/localsend/v2/prepare-upload with the list of
// files (the other side asks its owner), then one POST /upload per file with
// the token it gave. Devices usually serve HTTPS with a self-signed
// certificate made when the app was installed, so the certificate is not
// checked (this is a local transfer to a device the owner picked from the
// list). Blocking: run it on a worker thread.

#include "localsend/LocalSendServer.hpp"
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace localsend {

struct SendFile {
    std::string path;     // on the SD card
    std::string name;     // as the other side will save it
    std::string mime;     // "image/jpeg", "video/mp4"
    std::uint64_t size = 0;
};

struct SendJob {
    enum class State { Asking, Sending, Done, Declined, Busy, Failed, Cancelled };
    std::atomic<State> state{State::Asking};
    std::atomic<std::uint64_t> done{0};
    std::atomic<std::uint64_t> total{0};
    std::atomic<int> file{0};        // the file being sent (0-based)
    std::atomic<int> files{0};
    std::atomic<bool> cancel{false};
    std::atomic<bool> finished{false};
    std::mutex mutex;
    std::string error;               // why it failed (under mutex)
};

/// Sends `files` to `peer`; fills `job` as it goes. `alias` and
/// `fingerprint` say who sends (this console).
void sendFiles(const Peer& peer, const std::vector<SendFile>& files, const std::string& alias,
               const std::string& fingerprint, SendJob& job);

} // namespace localsend
