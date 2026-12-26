#pragma once
// The charge limit on the console (2.8, switchu/battery_limit.hpp).
namespace switchu::daemon::battery_care {
/// From the event thread, each second or so; it looks every 15 s.
void tick();
/// The charge is given back: before sleep, power off or restart.
void giveBack(const char* why);
}
