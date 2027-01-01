#pragma once
// The PlayStation 3's wave behind the menu (3.3): Ps3Wave.cpp moves it, the
// shaders/ps3_*.glsl draw it, and this runs them on the console's GPU.
#include <nxui/core/Renderer.hpp>

namespace cards::ps3bg {

/// How it is saved where the path of a picture would be.
inline constexpr const char* kPs3Waves = "waves";

/// The form and the light of the wave (cards.ps3Shape): by the hour, as the console, or one of its sets.
enum Shape { ShapeAuto = 0, ShapeDawn, ShapeDay, ShapeDusk, ShapeNight, ShapeMusic, ShapeClassic, ShapeCount };
/// Its colour (cards.ps3Colour): 0 by the month and the day, 1 to 12 always that month's.
inline constexpr int kColours = 13;

/// `flakes`: with the lights that the cloth lets go (3.4).
void setLook(int shape, int colour, bool flakes);

/// Fills the screen with as much of it as `alpha`. `motion` off: it stays still.
/// False: it could not be prepared on this console (said once in the log), and nothing was drawn.
bool draw(nxui::Renderer& ren, float alpha, bool motion);

/// The wave as it is now, into a file, and out of it in the next run of the menu:
/// back from a game it goes on from the picture that was kept (4.2).
void keep(const char* path);
void resume(const char* path);
/// While that picture is what is seen, the wave under it waits.
void hold(bool on);

/// The console turning on (5.7): how much of the cloth has come and how agitated it is, 0 to 1 each
/// (ps3::arrive). It stays so until it is said again: 1 and 0, as always.
void enter(float in, float rush);

/// Gives everything back. With nothing being drawn.
void release(nxui::GpuDevice& gpu);

} // namespace cards::ps3bg
