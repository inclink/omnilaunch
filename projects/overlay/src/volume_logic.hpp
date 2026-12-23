// Who moves the volume (Ronda 82). The console itself answers the volume
// buttons; the overlay only does it if nobody else did. Before, a change the
// console made just before the press was seen here was not counted: the
// overlay thought nobody had answered and moved it once more, so one click
// went up two steps. No libnx: tools/overlay_test checks it on the PC.
#pragma once
#include <algorithm>

namespace ovl {

struct VolumeButtons {
    // A change this close to a press (before or after) is that press's.
    static constexpr float kNear = 0.3f;
    // How long the console has to answer before the overlay does.
    static constexpr float kWait = 0.25f;

    bool consoleDoes = false; // seen answering a press: never doubled again
    bool held[2] = {false, false};
    float pressAt = -100.f, changeAt = -100.f;
    bool waiting = false;
    int dir = 0, from = 0;

    struct Step {
        bool show = false; // the island comes out
        int set = -1;      // the level the overlay has to put (-1 = none)
    };

    // Every frame: the level read now, whether it differs from the last one
    // known (changed by somebody else), and the two buttons (up, down).
    Step step(float now, int level, bool changed, bool up, bool down, int max) {
        Step out;
        if (changed) {
            changeAt = now;
            out.show = true;
            if (now - pressAt < kNear || held[0] || held[1])
                consoleDoes = true;
            waiting = false;
        }
        const bool is[2] = {up, down};
        for (int i = 0; i < 2; ++i) {
            if (is[i] && !held[i]) {
                pressAt = now;
                if (now - changeAt < kNear) {
                    // Already answered: the change was seen before the button.
                    consoleDoes = true;
                    waiting = false;
                } else {
                    waiting = true;
                    dir = i == 0 ? 1 : -1;
                    from = level;
                }
            }
            held[i] = is[i];
        }
        if (waiting && now - pressAt > kWait) {
            waiting = false;
            const int want = std::clamp(from + dir, 0, max);
            if (want == level)
                out.show = true; // at the end: the island bounces
            else if (!consoleDoes && level == from) {
                out.set = want;
                out.show = true;
            }
        }
        return out;
    }
};

} // namespace ovl
