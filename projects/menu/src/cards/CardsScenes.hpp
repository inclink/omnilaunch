#pragma once
// The animated backgrounds of the music player: a synthwave evening (3.0), a
// sea of neon lines under the cosmos (3.1, 3.2) and a record of light with the
// song's own spectrum around it (3.2; it was a city). All of it drawn with triangles
// (CardsSceneMesh.hpp), no pictures.

#include <nxui/core/Renderer.hpp>

namespace cards::scene {

/// As it is saved (cards.musicScene). Cover: no scene, the colours of the song.
enum Which { Cover = 0, Sunset = 1, Waves = 2, Record = 3, Count = 4 };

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
void drawWaves(nxui::Renderer& ren, const Look& look, float a);  // CardsNeonWaves.cpp
void drawRecord(nxui::Renderer& ren, const Look& look, float a); // CardsRecord.cpp

inline void draw(nxui::Renderer& ren, int which, const Look& look, float a) {
    if (which == Waves) drawWaves(ren, look, a);
    else if (which == Record) drawRecord(ren, look, a);
    else if (which == Sunset) drawSunset(ren, look, a);
}

} // namespace cards::scene
