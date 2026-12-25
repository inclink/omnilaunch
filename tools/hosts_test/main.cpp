// Which game carries the homebrew: projects/daemon/src/homebrew_hosts.hpp.
//   g++ -std=gnu++20 -Wall -Iprojects/daemon/src tools/hosts_test/main.cpp -o /tmp/hosts && /tmp/hosts
#include "homebrew_hosts.hpp"
#undef NDEBUG
#include <cassert>
using namespace switchu::daemon::hosts;
int main() {
    using Ids = std::vector<std::uint64_t>;
    Memory m = parse("");
    Ids a{0xA, 0xB, 0xC, 0xD};
    order(m, a); assert((a == Ids{0xA, 0xB, 0xC, 0xD}));
    assert(learn(m, 0xA, false) && !learn(m, 0xA, false));
    order(m, a); assert((a == Ids{0xB, 0xC, 0xD, 0xA}));
    assert(learn(m, 0xC, true) && !learn(m, 0xC, true));
    order(m, a); assert((a == Ids{0xC, 0xB, 0xD, 0xA}));
    assert(!learn(m, 0xA, true) && isBad(m, 0xA) && m.good == 0xC); // once by luck
    const Memory again = parse(text(m));
    assert(again.good == 0xC && again.bad == Ids{0xA});
    assert(learn(m, 0xC, false) && m.good == 0); // the good one stopped working
    Ids only{0xA}; order(m, only); assert(only == Ids{0xA});
    for (std::uint64_t i = 1; i < 100; ++i) learn(m, 0x100 + i, false);
    assert(m.bad.size() == kMostBad && isBad(m, 0x163) && text(m).size() < 1024);
    const Memory odd = parse("good\nbad zz\n\nbad 0\ngood 01000F600B01E000\r\nbad 12");
    assert(odd.good == 0x01000F600B01E000ull && odd.bad == Ids{0x12});
    std::puts("hosts: all good");
}
