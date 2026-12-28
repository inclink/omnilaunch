#pragma once
// What the console has that some features need (4.3): said before they are used,
// not after they fail. Nothing here changes the console. Pure std code, tested on
// the PC (tools/check_test).
#include <string>

namespace syscheck {

struct Version {
    int major = 0, minor = 0, micro = 0;
    bool known() const { return major > 0; }
    std::string text() const;
};
inline int compare(const Version& a, const Version& b) {
    return a.major != b.major ? a.major - b.major : a.minor != b.minor ? a.minor - b.minor : a.micro - b.micro;
}

/// The last firmware that this Atmosphère was released for. Unknown (0.0.0) for one
/// newer than this list: nothing is said about it.
Version lastFirmwareFor(const Version& atmosphere);
/// The console's firmware is newer than what its Atmosphère was released for.
bool firmwareTooNew(const Version& atmosphere, const Version& firmware);

/// Signature patches: what an installed game card and an icon made by the community
/// need to open. Prisma HOME neither brings nor downloads them; it only looks.
enum class Patches {
    None,
    Files,  // the older way, files inside atmosphere/
    Off,    // sys-patch is on the card, but does not start with the console
    Module, // sys-patch
};
Patches patches(const std::string& root = "sdmc:");
inline bool patched(Patches p) { return p == Patches::Files || p == Patches::Module; }

/// The console's own keys, where the installation of game cards looks for them.
bool hasKeys(const std::string& root = "sdmc:");

} // namespace syscheck
