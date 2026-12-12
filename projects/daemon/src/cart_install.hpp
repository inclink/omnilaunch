#pragma once

// OmniLaunch-Mod: installs the game in the game card slot on the console
// (micro SD or system memory), in the background. The menu asks through files
// in sdmc:/config/OmniLaunch/cart_install/ and shows the progress the worker
// writes there:
//   request.txt   "<application id hex> <storage: 5 = SD card, 4 = system memory>"
//   cancel        present: stop and clean up
//   progress.txt  "<id hex> <bytes done> <bytes total> <state> <reason>"
//                 state 1 copying, 2 done, 3 failed, 4 cancelled
// The contents are copied straight from the card's storage to the console's
// with ncm, as the system installs: no dump file is written, and nothing of
// the card's certificate is read.

namespace switchu::daemon::cart_install {

void start();
// The daemon's main loop says whether a game is in front; the copy waits then.
void setGameInFront(bool inFront);
//   progress reason "paused" while it waits.

} // namespace switchu::daemon::cart_install
