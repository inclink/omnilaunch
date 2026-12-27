#pragma once
// The HOME's animated background (3.2): waves of light silk over a deep blue.
#include <nxui/core/Renderer.hpp>

namespace cards::scene {

/// How it is saved where the path of a picture would be
/// (cards.wallpaper: always behind the menu; defaultBgPicture: where there is no picture).
inline constexpr const char* kSilkWaves = "waves";

/// Fills the 1280x720 screen. `t`: seconds; `a`: how much it shows. CardsSilkWaves.cpp
void drawSilkWaves(nxui::Renderer& ren, float t, float a);

} // namespace cards::scene
