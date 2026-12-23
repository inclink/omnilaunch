// Prisma overlay (Ronda 83): when to say something above a game. Plain logic,
// no libnx: tools/overlay_test plays it on the PC.
#pragma once
#include "ui.hpp"

#include <algorithm>
#include <vector>

namespace ovl {

// The battery: once at 15 % and once at 5 %, going down and without a charger.
struct BatteryWatch {
    int said = 101; // the lowest one said since it was last charged
    // The percentage to say, or -1.
    int step(int percent, bool charging) {
        if (percent < 0)
            return -1;
        if (charging || percent > 20) {
            said = 101;
            return -1;
        }
        const int mark = percent <= 5 ? 5 : percent <= 15 ? 15 : 101;
        if (mark >= said)
            return -1;
        said = mark;
        return percent;
    }
};

// The controllers. A game that opens moves them around, and they all go for a
// moment: only what is still so 1.5 s later is said, and one that only changed
// its place is not.
struct PadWatch {
    struct Event {
        enum Kind { None, Arrived, Left, Low } kind = None;
        PadInfo pad;
    };
    static constexpr float kSettle = 1.5f;
    std::vector<PadInfo> known, seen;
    bool ready = false;
    float since = 0.f;

    // After sleeping, or when it was not looking: what there is now is not news.
    void forget() { ready = false; seen.clear(); since = -100.f; }

    static bool samePlaces(const std::vector<PadInfo>& a, const std::vector<PadInfo>& b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const PadInfo& p, const PadInfo& q) {
            return p.slot == q.slot && p.kind == q.kind;
        });
    }
    static const PadInfo* at(const std::vector<PadInfo>& list, int slot) {
        for (const auto& p : list)
            if (p.slot == slot) return &p;
        return nullptr;
    }

    // `now` moves on also between looks; one event at a time.
    Event step(float now, const std::vector<PadInfo>& pads) {
        Event e;
        if (since < 0.f || !samePlaces(pads, seen)) {
            seen = pads;
            since = std::max(0.f, now);
            return e;
        }
        if (now - since < kSettle)
            return e;
        if (ready && pads.size() > known.size()) {
            // The Joy-Con put on the console are not news: they are in sight.
            for (const auto& p : pads)
                if (p.slot < 8 && !at(known, p.slot)) e = {Event::Arrived, p};
        } else if (ready && pads.size() < known.size()) {
            for (const auto& p : known)
                if (p.slot < 8 && !at(pads, p.slot)) e = {Event::Left, p};
        } else if (ready) {
            for (const auto& p : pads) {
                const PadInfo* was = at(known, p.slot);
                if (p.slot < 8 && was && was->kind == p.kind && was->bars > 1 && p.bars <= 1 && !p.charging && !p.wired)
                    e = {Event::Low, p};
            }
        }
        known = pads;
        ready = true;
        return e;
    }
};

} // namespace ovl
