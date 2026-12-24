#pragma once
// Things with volume (Prisma HOME 2.1): the game's box in the + menu and the
// game card, drawn with Renderer::drawQuad3D.
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Texture.hpp>

namespace cards {
class CardsChrome;
}

namespace cards::solid {

/// Turned `yaw` (its left or right side comes closer) and `pitch`, in radians.
struct Turn { float yaw = 0.f, pitch = 0.f; };

/// A game's box, as big as `front` seen straight on, with its cover.
void drawCase(CardsChrome& chrome, nxui::Renderer& ren, const nxui::Texture* cover, const nxui::Rect& front, Turn turn, float a);

/// A game card `h` pixels tall centred on (cx, cy), with the game's picture as
/// its label. It has a back too, so it can go all the way round.
void drawGameCard(CardsChrome& chrome, nxui::Renderer& ren, const nxui::Texture* label, float cx, float cy, float h, Turn turn, float a);

} // namespace cards::solid
