#pragma once
// Where Prisma HOME looks for its new versions (Ronda 147): the service of
// tools/update_server/worker.js, which reads a private repository and wants an
// access code, typed once in each console. While the old public repository
// exists it is the way out: a console without the code, or that the service does
// not answer, still takes from there a version newer than its own.
// No libnx and no window here: tools/updates_test runs it against the service.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace updates {

inline constexpr const char* kServer = "https://prisma-updates.grobuts12.workers.dev";
inline constexpr const char* kPublic = "https://api.github.com/repos/inclink/omnilaunch";
inline constexpr const char* kCodeFile = "sdmc:/config/OmniLaunch/update_code.txt"; // never in the report

struct Reply {
    int status = 0; // 0: nothing answered
    std::string body, error;
};
/// A GET: the address and its headers ("Name: value").
using Get = std::function<Reply(const std::string&, const std::vector<std::string>&)>;

/// Only its letters and numbers, in lower case: as the service compares it.
std::string cleanCode(const std::string& typed);
inline constexpr std::size_t kCodeLeast = 12; // the service takes no shorter one
std::string readCode(const std::string& file = kCodeFile);
bool writeCode(const std::string& code, const std::string& file = kCodeFile);

int buildOfTag(const std::string& tag); // "b123"; 0: none

struct Latest {
    enum class State { Found, NeedsCode, WrongCode, Failed } state = State::Failed;
    int build = 0;
    std::string title, url, sha; // the title of the release has the version
    std::uint64_t size = 0;
    std::string error;
};
/// The version to offer a console that runs `installed`.
Latest latest(const Get& get, const std::string& code, int installed, const std::string& server = kServer, const std::string& open = kPublic);

/// The last versions, with their notes: JSON as GitHub gives it.
Reply releases(const Get& get, const std::string& code, const std::string& server = kServer, const std::string& open = kPublic);

} // namespace updates
