#include "cards/CardsTouch.hpp"
#include <algorithm>
#include <cmath>

namespace cards::touch {

namespace {
bool inCircle(float x, float y, float cx, float cy, float r) {
    return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
}
// PS5 layout: top bar ends ~y 75, the tile row spans y 100..264 (focused tile).
constexpr float kTopBarBottom = 78.f;
// In the list the name is part of the card.
nxui::Rect reach(nxui::Rect r) {
    if (cards::layout::isList()) r.width = 1250.f - r.x;
    return r;
}
} // namespace

Result hitTest(float x, float y, const Context& ctx) {
    namespace L = cards::layout;
    Result none;
    if (y < kTopBarBottom) {
        const float cy = L::kTopY;
        if (ctx.musicHit.width > 0.f && ctx.musicHit.contains(x, y)) return {Act::TopButton, kMusic};
        return none;
    }
    if (L::onRow(x, y)) {
        nxui::Rect selectedRect;
        float selectedAmount = 0.f;
        // The selected card is drawn last and therefore wins overlapping hits.
        if (ctx.selected >= 0 && ctx.selected < ctx.count &&
            L::cardRect(ctx.selected, ctx.scroll, selectedRect, selectedAmount) &&
            reach(selectedRect).contains(x, y))
            return {Act::ActivateCard, ctx.selected};
        // Other cards are painted in increasing order, so test topmost first.
        for (int i = ctx.count - 1; i >= 0; --i) {
            if (i == ctx.selected) continue;
            nxui::Rect r;
            float chosen = 0.f;
            if (L::cardRect(i, ctx.scroll, r, chosen) && reach(r).contains(x, y))
                return {Act::SelectCard, i};
        }
        return none;
    }
    if (ctx.closeHit.width > 0.f && ctx.closeHit.contains(x, y)) return {Act::PanelButton, 4};
    if (L::kPanel.contains(x, y)) {
        const float cy = L::kBtnCy;
        const float r = L::kBtnD * 0.5f + 4.f;
        for (int i = 0; i < ctx.panelPins; ++i)
            if (inCircle(x, y, L::kPanelBtnCx + L::kPinPitch * static_cast<float>(i), cy, r))
                return {Act::PanelButton, 2 + i};
        if (ctx.count > 0) {
            if (L::kPlay.contains(x, y)) return {Act::PanelPlay, 0};
            if (L::kOptBtn.contains(x, y)) return {Act::PanelDots, 1};
        }
        if (inCircle(x, y, L::kGearCx, cy, r)) return {Act::PanelButton, 2};
        if (inCircle(x, y, L::kPowerCx, cy, r)) return {Act::PanelButton, 3};
    }
    return none;
}

void Gesture::cancel() {
    m_armed = false;
    m_dragging = false;
    m_onRow = false;
    m_tapCancelled = false;
    m_downHit = {};
}

Result Gesture::update(const Pointer& p, const Context& ctx) {
    if (!ctx.interactive) {
        cancel();
        return {};
    }
    if (p.down) {
        m_armed = true;
        m_dragging = false;
        m_tapCancelled = false;
        m_startSelected = ctx.selected;
        m_onRow = cards::layout::onRow(p.startX, p.startY);
        m_downHit = hitTest(p.startX, p.startY, ctx);
    }
    if (!m_armed) return {};  // a touch that began under an overlay is none of ours
    const float travelX = p.x - p.startX, travelY = p.y - p.startY;
    if (travelX * travelX + travelY * travelY > kTapSlop * kTapSlop)
        m_tapCancelled = true;
    if (p.touching && !p.up) {
        if (m_onRow && ctx.count > 0) {
            const float dx = cards::layout::isList() ? p.y - p.startY : p.x - p.startX;
            if (!m_dragging && std::fabs(dx) > kDragSlop) m_dragging = true;
            if (m_dragging) {
                const int idx = std::clamp(
                    static_cast<int>(std::lround(static_cast<float>(m_startSelected) - dx / cards::layout::pitch())),
                    0, ctx.count - 1);
                if (idx != ctx.selected) return {Act::DragSelect, idx};
            }
        }
        return {};
    }
    if (!p.up) return {};

    m_armed = false;
    const bool wasDragging = m_dragging;
    m_dragging = false;
    if (wasDragging || m_tapCancelled) return {};
    // The selected title may change while a finger is down (controller input,
    // catalogue update, or another event). Never activate the replacement.
    if ((m_downHit.act == Act::ActivateCard || m_downHit.act == Act::PanelPlay ||
         m_downHit.act == Act::PanelDots) && ctx.selected != m_startSelected)
        return {};
    const float dx = p.x - p.startX, dy = p.y - p.startY;
    if (dx * dx + dy * dy > kTapSlop * kTapSlop) return {};
    const Result up = hitTest(p.x, p.y, ctx);
    if (up.act == Act::None || m_downHit.act == Act::None) return {};
    // Same control pressed and released (a card may flip Select<->Activate when
    // the selection moved between press and release: compare the card only).
    if (up.index != m_downHit.index) return {};
    const bool bothCards = (up.act == Act::SelectCard || up.act == Act::ActivateCard) &&
                           (m_downHit.act == Act::SelectCard || m_downHit.act == Act::ActivateCard);
    if (!bothCards && up.act != m_downHit.act) return {};
    // The decision is made against the state at PRESS time: a card that was
    // already selected when touched launches, one that was not only selects.
    if (bothCards) return {m_downHit.act, up.index};
    return up;
}

} // namespace cards::touch