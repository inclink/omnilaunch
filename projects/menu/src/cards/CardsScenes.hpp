#pragma once
// The animated backgrounds of the music player: a synthwave evening (3.0), a
// sea of neon lines and a city at night (3.1). All of it drawn with triangles
// (CardsSceneMesh.hpp), no pictures.

#include <nxui/core/Renderer.hpp>

namespace cards::scene {

/// As it is saved (cards.musicScene). Cover: no scene, the colours of the song.
enum Which { Cover = 0, Sunset = 1, Waves = 2, City = 3, Count = 4 };

struct Look {
    float travel = 0.f; // how far it has gone (grows while the song plays, barely while it does not)
    float time = 0.f;   // seconds, for what moves on its own
    float bass = 0.f;   // 0..1, the song's low notes
};

/// Fills the 1280x720 screen. `a`: how much it shows.
void drawSunset(nxui::Renderer& ren, const Look& look, float a); // CardsSynthwave.cpp
void drawWaves(nxui::Renderer& ren, const Look& look, float a);  // CardsNeonWaves.cpp
void drawCity(nxui::Renderer& ren, const Look& look, float a);   // CardsNeonCity.cpp

inline void draw(nxui::Renderer& ren, int which, const Look& look, float a) {
    if (which == Waves) drawWaves(ren, look, a);
    else if (which == City) drawCity(ren, look, a);
    else if (which == Sunset) drawSunset(ren, look, a);
}

} // namespace cards::scene
