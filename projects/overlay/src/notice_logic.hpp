// Prisma overlay (Ronda 83): when to say something above a game. Plain logic,
// no libnx: tools/overlay_test plays it on the PC.
#pragma once
#include "ui.hpp"

#include <algorithm>
#include <cstdint>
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

// The console's downloads (games, updates, DLC), told by the state of each
// title. One that stops downloading has ended or was cancelled: how far it was
// tells them apart. In the HOME, where it can be cancelled, that has to be sure.
struct DownloadWatch {
    static constexpr float kSettle = 2.f; // it may stop for a moment between two parts
    struct Item {
        std::uint64_t title = 0, done = 0, total = 0;
        float stoppedAt = -1.f;
    };
    std::vector<Item> going;

    bool watching(std::uint64_t title) const {
        return std::any_of(going.begin(), going.end(), [&](const Item& i) { return i.title == title; });
    }
    // The state of one title now. True when its download has just ended well.
    bool step(float now, std::uint64_t title, bool downloading, bool installed, std::uint64_t done, std::uint64_t total,
              bool inGame) {
        const auto it = std::find_if(going.begin(), going.end(), [&](const Item& i) { return i.title == title; });
        if (downloading) {
            if (it == going.end()) {
                if (going.size() < 16) going.push_back({title, done, total, -1.f});
            } else {
                it->stoppedAt = -1.f;
                if (total > 0) it->done = done, it->total = total;
            }
            return false;
        }
        if (it == going.end())
            return false;
        if (it->stoppedAt < 0.f) {
            it->stoppedAt = now;
            return false;
        }
        if (now - it->stoppedAt < kSettle)
            return false;
        const bool nearly = it->total > 0 && it->done >= it->total / 10 * 9;
        going.erase(it);
        return installed && (inGame || nearly);
    }
};

// The captures. Two things tell of one: the console's message and its picture,
// in either order. Each capture is said once, with its picture; without it only
// if it does not come in a while.
struct ShotWatch {
    static constexpr float kWait = 0.7f, kSame = 1.5f;
    float asked[2] = {-1.f, -1.f}; // a message whose picture has not come
    float found[2] = {-100.f, -100.f}; // a picture whose message has not come
    void message(int kind, float now) {
        if (now - found[kind] < kSame) found[kind] = -100.f; // the same one
        else if (asked[kind] < 0.f) asked[kind] = now;
    }
    // 1: say it with the picture just read; 2: say it without; 0: nothing.
    int step(int kind, bool isNew, float now) {
        if (isNew) {
            if (asked[kind] >= 0.f) asked[kind] = -1.f;
            else found[kind] = now;
            return 1;
        }
        if (asked[kind] >= 0.f && now - asked[kind] >= kWait) {
            asked[kind] = -1.f;
            return 2;
        }
        return 0;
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
