#pragma once

// OmniLaunch-Mod: installs the game in the game card slot on the console
// (micro SD or system memory), in the background. The menu asks through files
// in sdmc:/config/OmniLaunch/cart_install/ and shows the progress the worker
// writes there:
//   request.txt   "<application id hex> <storage: 5 = SD card, 4 = system memory>"
//                 and an optional third number: 1 copy it from the USB drive,
//                 2 copy it to the USB drive, 3 take it off the console (the
//                 drive has it), 4 eject the drives (id 0), 5 copy the files
//                 of files.txt to it, 6 format it ("<capacity hex> <drive> 6
//                 <serial hex>", as drive.txt gave them), 7 from the game
//                 card straight to the USB drive, 8 eject before the console
//                 turns off or restarts (id 0; the answer is written last),
//                 9 move it to that storage from the other one of the console
//   drive.txt     the USB drive, for the menu (see noteDrive)
//   files_done.txt the files of files.txt that the drive now has
//   format.txt    how the formatting went: ok, busy, none, failed
//   eject.txt     how an ejection went: ok, busy, none, failed
//   cancel        present: stop and clean up
//   progress.txt  "<id hex> <bytes done> <bytes total> <state> <reason>"
//                 state 1 copying, 2 done, 3 failed, 4 cancelled
// The contents are copied straight from the card's storage to the console's
// with ncm, as the system installs: no dump file is written, and nothing of
// the card's certificate is read.

namespace switchu::daemon::cart_install {

void start();
// The daemon's main loop says whether a game is in front (the copy waits then)
// and which one is open, in front or not.
void setGameInFront(bool inFront, unsigned long long openGame);
//   progress reason "paused" while it waits.
// Right before the power goes: stops a copy, ejects the drives and leaves the
// worker quiet. Waits for it, 25 s at most. powerCanceled() if it stays on.
void letGoForPower();
void powerCanceled();
// Right before sleep: the drive loses its power while the console sleeps. A
// copy to it stops and cleans up (the menu says why: reason "sleep"); a format
// is let finish. The drive stays mounted. Waits 12 s at most (a format, 60).
void letGoForSleep();

} // namespace switchu::daemon::cart_install
