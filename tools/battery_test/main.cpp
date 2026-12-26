// The charge limit, on the PC: a battery that charges and drains (test.sh).
#include <switchu/battery_limit.hpp>
#include <cassert>
#include <cstdio>
using namespace switchu::battery;
int main() {
    const char* f = "/tmp/battery_limit_test.txt";
    const auto put = [&](const char* s) { std::FILE* o = std::fopen(f, "w"); std::fputs(s, o); std::fclose(o); return readLimit(f); };
    assert(put("85\n") == 85 && put("") == 0 && put("12") == 0 && put("100") == 0 && put("abc") == 0); std::remove(f); assert(readLimit(f) == 0);
    Limiter l; bool on = true; int pct = 70, changes = 0; const auto step = [&](int limit, bool plugged) {
        const Act a = l.decide(pct, limit, plugged, on); if (a != Act::None) { ++changes; on = a == Act::Resume; } };
    for (int i = 0; i < 30; ++i) { step(85, true); if (on && pct < 100) ++pct; }
    assert(pct == 85 && !on && changes == 1);
    on = true; step(85, true); assert(!on);                          // the console turned it on by itself
    pct = 82; on = true; step(85, true); assert(!on);                // and between the marks
    pct = 80; step(85, true); assert(on); pct = 83; step(85, true); assert(on); // up again, until the limit
    pct = 85; step(85, true); assert(!on); step(85, false); assert(on); // unplugged: given back
    pct = 90; step(85, true); assert(!on); step(0, true); assert(on);   // limit off
    Limiter fresh; on = false; pct = 95; const Act a = fresh.decide(pct, 0, true, on); assert(a == Act::Resume); // left stopped before
    std::puts("battery: all good");
}
