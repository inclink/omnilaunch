#pragma once
// OmniLaunch-Mod: asks the console, once, how it describes the Wi-Fi networks
// around, and writes the raw answer to the card. The layout changed with the
// firmware and is not documented: the Wi-Fi screen is written from this, not
// from a guess. It only reads: nothing is connected, changed or sent, and no
// password is asked for or written.

#include <functional>

namespace wifiprobe {

/// Blocking (a few seconds): run it on a worker. Does nothing if the file
/// exists. `stop` true leaves it for another time.
void runOnce(const std::function<bool()>& stop);

} // namespace wifiprobe
