#pragma once
// The colours of Settings and of the + menu (Prisma HOME 2.3): one place, so
// both look like the same system.
#include <nxui/core/Types.hpp>

namespace cards::palette {

inline nxui::Color ground(float a) { return {0.043f, 0.071f, 0.125f, a}; } // #0B1220
inline nxui::Color panel(float a) { return {0.067f, 0.114f, 0.188f, a}; }  // #111D30
inline nxui::Color row(float a) { return {0.090f, 0.141f, 0.220f, a}; }    // #172438
inline nxui::Color text(float a) { return {0.953f, 0.965f, 0.988f, a}; }   // #F3F6FC
inline nxui::Color soft(float a) { return {0.604f, 0.671f, 0.769f, a}; }   // #9AABC4
inline nxui::Color danger(float a) { return {1.f, 0.604f, 0.576f, a}; }
constexpr float kChosen = 0.40f; // how much of the highlight colour a chosen row takes

/// What is written on something of that colour: light, or dark on a light one.
inline nxui::Color on(const nxui::Color& back, float a) {
    return back.r * 0.30f + back.g * 0.59f + back.b * 0.11f > 0.66f ? nxui::Color{0.05f, 0.07f, 0.11f, a} : text(a);
}

} // namespace cards::palette
