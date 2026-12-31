#pragma once
// What Prisma leaves in Hekate (5.5): two entries to start without Prisma HOME and
// to put it back, and whether Hekate goes straight into the usual entry. Nothing of
// the console here: `root` is the card. Tested in tools/rescue_test.
#include <string>

namespace hekset {

inline constexpr const char* kIni = "bootloader/ini/zzz-prisma-hekate.ini"; // last by name: the others keep their numbers
inline constexpr const char* kFolder = "bootloader/prisma";

/// The programs (switch/OmniLaunch/bin/prisma-off.bin and -on.bin) and the entries that
/// open them; and, on a console opened from Hekate's Payloads, one more that starts it
/// with that same fusee ("Prisma HOME"). Only writes what is different. "" or what is missing: "hekate" (this card
/// does not start with it), "files" (Prisma's are not whole), "order", "write".
std::string placeEntries(const std::string& root, bool spanish);

struct Direct {
    enum class State { Unknown, On, Waiting } state = State::Unknown;
    std::string entry; ///< Waiting: the one it would start by itself; "" when it is not certain
    bool back = false; ///< Waiting: it was turned off here, and can go back exactly as it was
};
/// 5.5.2: Hekate starting by itself with one of our two entries goes round for ever
/// (they end in Hekate). True if it was so and now it waits in its menu.
bool stopLoop(const std::string& root);
Direct look(const std::string& root, bool emummc);
/// Changes `autoboot` (and `autoboot_list`) of hekate_ipl.ini and nothing else, with a
/// copy kept first. "" or "hekate" (it is not certain which entry), "write".
std::string setDirect(const std::string& root, bool emummc, bool on);

/// For the tests: the text with those two values. "" when it cannot be done for sure.
std::string withAutoboot(const std::string& ipl, int entry, int list);

} // namespace hekset
