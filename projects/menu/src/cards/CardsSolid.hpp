#pragma once
// The game card with volume (Prisma HOME 2.1), drawn with Renderer::drawQuad3D.
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Texture.hpp>

namespace cards {
class CardsChrome;
}

namespace cards::solid {

/// Turned `yaw` (its left or right side comes closer) and `pitch`, in radians.
struct Turn { float yaw = 0.f, pitch = 0.f; };

/// A game card `h` pixels tall centred on (cx, cy), with the game's picture as
/// its label. It has a back too, so it can go all the way round.
void drawGameCard(CardsChrome& chrome, nxui::Renderer& ren, const nxui::Texture* label, float cx, float cy, float h, Turn turn, float a);

} // namespace cards::solid
