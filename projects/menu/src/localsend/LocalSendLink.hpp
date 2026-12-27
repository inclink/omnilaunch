#pragma once
// One HTTP request to another LocalSend device (3.1), over TLS showing this
// console's certificate (LocalSendIdentity) or plain, as the device announced.
// The menu's libcurl cannot do it: it goes through the console's own TLS,
// which only takes a certificate wrapped in another format. Blocking, and it
// looks at `stop` at least ten times a second: workers only.

#include "localsend/LocalSendIdentity.hpp"
#include <cstdint>
#include <functional>
#include <string>

namespace localsend {

struct Reply {
    enum class End { Ok, Stopped, Connect, Tls, Untrusted, Lost, Silent };
    End end = End::Connect;
    int status = 0;         ///< of HTTP, with Ok
    std::string body;
    std::string why;        ///< for the log and the notice, unless Ok or Stopped
};

struct Post {
    std::string ip;
    std::uint16_t port = 53317;
    bool tls = true;
    std::string wanted;     ///< the fingerprint it announced; empty: not compared
    std::string path;       ///< with its query
    std::string type;       ///< Content-Type
    std::uint64_t size = 0; ///< of the body
    /// Fills up to `room` bytes of the body; 0: it could not be read.
    std::function<std::size_t(char* to, std::size_t room)> read;
    std::function<void(std::uint64_t sent)> progress;
    int answerMs = 30000;   ///< how long the answer may take once all is sent
};

/// `me` may be null only without TLS.
Reply post(const Post& what, Identity* me, const std::function<bool()>& stop);

} // namespace localsend
