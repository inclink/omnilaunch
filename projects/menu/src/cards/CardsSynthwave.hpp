#pragma once
// The animated background of the music player (3.0): a synthwave evening. A
// striped sun behind the horizon, mountains with lit edges and a grid that
// comes towards the viewer. All of it drawn with triangles, no pictures.

#include <nxui/core/Renderer.hpp>

namespace cards::synthwave {

struct Look {
    float travel = 0.f; // how far the grid has come (grows while the song plays)
    float time = 0.f;   // seconds, for the stars and the sun's stripes
    float bass = 0.f;   // 0..1, the song's low notes: the sun and the horizon glow with it
};

/// Fills the 1280x720 screen. `a`: how much it shows.
void draw(nxui::Renderer& ren, const Look& look, float a);

} // namespace cards::synthwave
