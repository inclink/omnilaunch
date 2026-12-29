#pragma once
// The backgrounds of the music player: a synthwave evening (3.0), drawn with
// triangles (CardsSceneMesh.hpp), or the waves of the menu (4.5, Ps3Background.hpp).

#include <nxui/core/Renderer.hpp>

namespace cards::scene {

/// As it is saved (cards.musicScene).
enum Which { Sunset = 1, Waves = 2 };

struct Look {
    float travel = 0.f; // how far it has gone (grows while the song plays, barely while it does not)
    float time = 0.f;   // seconds, for what moves on its own
    float bass = 0.f;   // 0..1, the song's low notes
    float beat = 0.f;   // 1 on each beat, gone in a third of a second
    float treble = 0.f; // 0..1, the high notes
    const float* bands = nullptr; // the spectrum, kBands of them, 0..1 (nullptr: none)
};

inline constexpr int kBands = 48;

/// Fills the 1280x720 screen. `a`: how much it shows.
void drawSunset(nxui::Renderer& ren, const Look& look, float a); // CardsSynthwave.cpp

} // namespace cards::scene
