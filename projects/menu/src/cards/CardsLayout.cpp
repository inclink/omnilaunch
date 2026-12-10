#include "cards/CardsLayout.hpp"
#include <algorithm>
#include <cmath>

namespace cards::layout {

bool cardRect(int index, float scroll, nxui::Rect& out, float& chosen) {
    const float rel = static_cast<float>(index) - scroll;
    chosen = std::clamp(1.f - std::abs(rel), 0.f, 1.f);
    const float extra = kTileB - kTileS;
    // Tiles after the focus are pushed right by the focused tile's extra size;
    // the blend keeps a constant gap while the row scrolls.
    const float x = kRowX + rel * kCardPitch + extra * std::clamp(rel, 0.f, 1.f);
    const float side = kTileS + extra * chosen;
    if (x > 1290.f || x + side < -10.f)
        return false;
    out = {x, kRowTop, side, side};
    return true;
}

} // namespace cards::layout
