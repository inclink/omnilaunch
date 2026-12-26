#include "cards/CardsLayout.hpp"
#include <algorithm>
#include <cmath>

namespace cards::layout {

bool onRow(float x, float y) {
    if (isList()) return x >= kListX - 20.f && y >= 85.f && y <= 690.f;
    return y >= 85.f && y <= (g_view == View::Covers ? 318.f : 285.f);
}

float libraryTarget(int index, float scroll) {
    const float col = static_cast<float>(std::max(0, index) / kLibRows);
    constexpr float kWhole = static_cast<float>(kLibColsVisible - 2); // one more shows what comes next
    if (col < scroll) return col;
    if (col > scroll + kWhole) return col - kWhole;
    return scroll;
}

bool cardRect(int index, float scroll, nxui::Rect& out, float& chosen) {
    const float rel = static_cast<float>(index) - scroll;
    chosen = std::clamp(1.f - std::abs(rel), 0.f, 1.f);
    if (isList()) {
        // The chosen one stays in the middle, bigger and a little to the left.
        const float side = kListS + (kListB - kListS) * chosen;
        const float cy = kListCy + rel * kListPitch + (kListB - kListS) * 0.5f * std::clamp(rel, -1.f, 1.f);
        if (cy + side * 0.5f < 70.f || cy - side * 0.5f > 730.f)
            return false;
        out = {kListX + (kListB - kListS) * 0.5f * (1.f - chosen), cy - side * 0.5f, side, side};
        return true;
    }
    const bool covers = g_view == View::Covers;
    const float small = covers ? kCoverW : kTileS, more = extra();
    // Tiles after the focus are pushed right by the focused tile's extra size;
    // the blend keeps a constant gap while the row scrolls.
    const float x = kRowX + rel * pitch() + more * std::clamp(rel, 0.f, 1.f);
    const float side = small + more * chosen;
    if (x > 1290.f || x + side < -10.f)
        return false;
    out = {x, covers ? kCoverTop : kRowTop, side, covers ? side * 1.5f : side};
    return true;
}

} // namespace cards::layout
