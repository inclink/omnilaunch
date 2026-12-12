#pragma once

#include <algorithm>

// OmniLaunch-Mod: one rule for how every window comes and goes, so none
// pops in or vanishes "dry". A window keeps an In value (0..1): it rises
// while the window is open and falls once it closes; the window is drawn
// while In > 0, its alpha eased. Steps are per frame (60 fps), as the rest
// of the HOME's popups.
namespace cards::motion {

constexpr float kInStep = 1.f / 11.f;  // ~0.18 s in
constexpr float kOutStep = 1.f / 9.f;  // ~0.15 s out

/// Advances In toward the window's state; returns the eased alpha (0 = not drawn).
inline float step(float& in, bool open) {
    in = open ? std::min(1.f, in + kInStep) : std::max(0.f, in - kOutStep);
    const float k = 1.f - in;
    return 1.f - k * k;
}

/// A small rise as it comes in and drops as it goes (pixels).
inline float rise(float in, float px = 16.f) {
    const float k = 1.f - in;
    return px * k * k;
}

} // namespace cards::motion
