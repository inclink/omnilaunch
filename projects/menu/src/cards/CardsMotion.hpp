#pragma once

#include <algorithm>
#include <cmath>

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

/// 2.9: something that settles as jelly. `t` 0..1; it starts `amount` smaller,
/// goes a hair past its size (its height a moment after its width) and rests.
template <class R>
inline void jelly(R& r, float t, float amount) {
    if (t >= 1.f)
        return;
    t = std::max(0.f, t);
    const float left = amount * std::exp(-5.f * t) * (1.f - t);
    const float w = r.width * (1.f - left * std::cos(9.4f * t));
    const float h = r.height * (1.f - left * std::cos(9.4f * t - 0.7f) / 0.765f);
    r = {r.x + (r.width - w) * 0.5f, r.y + (r.height - h) * 0.5f, w, h};
}

/// Towards `to` and to a stop, without going past it. `v` is its speed, `w` how quick.
inline void spring(float& x, float& v, float to, float w, float dt) {
    for (int i = 0; i < 2; ++i) {
        v += (w * w * (to - x) - 2.f * w * v) * dt * 0.5f;
        x += v * dt * 0.5f;
    }
}

/// The same, but it goes a little past and comes back. `soft` 1 does not.
inline void wobble(float& x, float& v, float to, float w, float soft, float dt) {
    for (int i = 0; i < 4; ++i) {
        v += (w * w * (to - x) - 2.f * soft * w * v) * dt * 0.25f;
        x += v * dt * 0.25f;
    }
}

} // namespace cards::motion
