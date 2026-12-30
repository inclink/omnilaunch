#pragma once
// Xenosphere (github.com/aks796/xenosphere, GPL-2.0): Atmosphère with the memory
// layout that Vista needs for PS Vita games. It is only the console's package3
// with another kernel and another Loader, so a wrong one would not let the
// console start. What is done here (5.0):
//   - Only over an official Atmosphère, byte for byte (kBuilds), and only the
//     Xenosphere made for that same version, byte for byte too. It is downloaded
//     from its author's page; Prisma HOME does not bring it.
//   - atmosphere/package3 is never written: the new one goes beside it, and is
//     tried once from an entry of its own in Hekate, a copy of the one in use
//     (so with emuMMC too). Off and on again: as before.
//   - Only when it started well, and the owner says so, does Hekate's entry name it.
// Nothing here draws. Tested on the PC with the real files (tools/xenosphere_test).
#include "core/SystemCheck.hpp"
#include <string>

namespace xeno {

/// What the console says of itself.
struct Console {
    syscheck::Version atmosphere, firmware;
    bool known = false;     // the three that follow were answered
    bool emummc = false;
    bool usb3 = false;      // USB 3.0 forced, as this start has it (see State::marker)
};

struct Build {
    syscheck::Version atmosphere;
    const char* tag;        // of its release
    const char* official;   // SHA-256 of Atmosphère's own package3
    const char* package;    // and of Xenosphere's
};
/// The one for this Atmosphère, or null.
const Build* buildFor(const syscheck::Version& atmosphere);
std::string url(const Build& build);

enum class Stage { None, Trial, Tried, Kept, Failed };

struct Status {
    bool ready = false;     // what the console starts with has it
    bool ours = false;      // because Prisma put it there: it can be taken out
    bool trying = false;    // this very start is the trial, and here we are (said once)
    bool tried = false;     // it went well (now or another time): it can be kept
    bool failed = false;    // the trial did not get here
    bool undone = false;    // Atmosphère was updated: it starts with its own again
    std::string why;        // not ready, and cannot be made so: "version", "firmware", "hekate", "changed", "read"
};
/// Reads the card (up to some 8 MB): off the UI thread.
Status look(const Console& console, const std::string& root = "sdmc:");

/// The downloaded package3 at `fresh` becomes the trial. "" when Hekate has it as
/// `entry` of bootloader/ini, or what failed ("space", "wrong", "write", or a `why`).
std::string prepare(const Console& console, const std::string& fresh, int& entry, const std::string& root = "sdmc:");
/// The same without a file, when it is there from another time. "missing" if not.
inline std::string prepareAgain(const Console& console, int& entry, const std::string& root = "sdmc:") { return prepare(console, {}, entry, root); }
/// The restart did not happen.
void forgetTrial(const std::string& root = "sdmc:");
/// The one that was tried is from now on the usual one.
std::string keep(const Console& console, const std::string& root = "sdmc:");
/// Atmosphère's own is the usual one again.
std::string remove(const Console& console, const std::string& root = "sdmc:");

/// "" if it cannot be read.
std::string hashOfFile(const std::string& path);

} // namespace xeno
