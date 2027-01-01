// CardsHomeActivity, drawing the HOME: background, cards, hints and the frame as a whole.

#include "cards/CardsHomeActivity.hpp"
#include "cards/Ps3Background.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsMotion.hpp"
#include "cards/CardsPages.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "core/PlayTime.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/ProgressDialog.hpp"
#include <sys/stat.h>
#include <cstring>
#include <nxui/Application.hpp>
#include <algorithm>
#include <cmath>
#include <switch.h>
#include <sys/statvfs.h>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace cards {

// Back from the library (2.9): the HOME comes in as a whole, rising a little
// and settling softly. Going there it fades out first.
float CardsHomeActivity::homeShown() const {
    if (m_libraryOpen)
        return 1.f - std::clamp((m_calm - m_libraryIn) / 0.20f, 0.f, 1.f);
    const float t = std::clamp((m_calm - m_libraryClosedAt) / 0.38f, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

void CardsHomeActivity::libraryReturnRect(nxui::Rect& r) const {
    const float t = (m_calm - m_libraryClosedAt) / 0.70f;
    if (t >= 1.f || !m_core.config().cards.motion)
        return;
    r.y += 26.f * (1.f - nxui::Easing::outCubic(std::clamp(t / 0.8f, 0.f, 1.f)));
    motion::jelly(r, t, 0.12f);
}

// The row on its way out (2.9): the tab that is left goes to the other side as
// the new one comes in, instead of vanishing.
void CardsHomeActivity::leaveRow(int dir) {
    m_rowGhosts.clear();
    if (!m_core.config().cards.motion || m_libraryOpen || m_lock.isLocked())
        return;
    const float slide = pageSlideX();
    for (int i = 0; i < m_catalog.count(); ++i) {
        nxui::Rect r;
        float chosen = 0.f;
        if (!layout::cardRect(i, m_scroll, r, chosen))
            continue;
        r.x += slide;
        const auto& e = m_catalog.at(i);
        m_rowGhosts.push_back({e.app.titleId, r, e.app.title, e.system || e.needsDownload, !e.system || e.customIcon, chosen});
    }
    m_rowGhostsAt = m_calm;
    m_rowGhostsDir = dir;
}

void CardsHomeActivity::drawRowGhosts(nxui::Renderer& ren) {
    if (m_rowGhosts.empty())
        return;
    const float t = (m_calm - m_rowGhostsAt) / 0.24f;
    if (t >= 1.f) {
        m_rowGhosts.clear();
        return;
    }
    const float was = ren.opacity();
    ren.setOpacity(was * (1.f - t) * (1.f - t));
    for (const auto& g : m_rowGhosts) {
        nxui::Rect r = g.rect;
        r.x -= 130.f * t * (0.6f + 0.4f * t) * static_cast<float>(m_rowGhostsDir);
        if (m_rowGhostsDir == 0)
            r = r.expanded(-0.05f * r.width * t);
        if (g.id == pages::libraryId()) {
            drawLibraryTile(ren, r, g.title);
            continue;
        }
        const int at = m_catalog.indexOf(g.id);
        const nxui::Texture* icon = at >= 0 && m_catalog.at(at).icon ? m_catalog.at(at).icon.get() : m_catalog.parkedIcon(g.id);
        const bool tall = r.height > r.width * 1.2f;
        if (const nxui::Texture* box = tall && !g.system ? m_art.cover(g.id) : nullptr) {
            CardsChrome::drawCover(ren, box, r, layout::kCardRadius, CardsChrome::kWhite);
        } else if (icon && icon->valid() && g.whole && !tall) {
            ren.drawTextureRounded(icon, r, layout::kCardRadius, CardsChrome::kWhite);
        } else {
            ren.drawRoundedRect(r, {0.20f, 0.23f, 0.31f, 0.88f}, layout::kCardRadius);
            if (icon && icon->valid()) {
                const float side = r.width * (g.whole ? 1.f : 0.58f);
                ren.drawTextureRounded(icon, {r.x + (r.width - side) * 0.5f, r.y + (r.height - side) * 0.5f, side, side}, 12.f, CardsChrome::kWhite);
            }
        }
        if (g.chosen < 1.f)
            ren.drawRoundedRect(r, {0.f, 0.f, 0.f, 0.30f * (1.f - g.chosen)}, layout::kCardRadius);
    }
    ren.setOpacity(was);
}

// The new tab's row: from the side it is on, slowing down gently.
float CardsHomeActivity::pageSlideX() const {
    if (m_pageIn >= 1.f)
        return 0.f;
    const float left = 1.f - m_pageIn;
    return left * left * left * left * 200.f * static_cast<float>(m_pageDir);
}

// "Game library" tile (OmniLaunch-Mod): glass with a 3x3 grid glyph. Its words
// are set once, for the tile at its biggest, and grow with it like the picture
// of an icon (3.1): they never change while the focus comes or goes.
void CardsHomeActivity::drawLibraryTile(nxui::Renderer& ren, const nxui::Rect& card, const std::string& title) {
    ren.drawRoundedRect(card, {0.20f, 0.23f, 0.31f, 0.88f}, layout::kCardRadius);
    ren.drawRoundedRectOutline(card, {1.f, 1.f, 1.f, 0.16f}, layout::kCardRadius, 1.f);
    const float cell = card.width * 0.118f, gap = card.width * 0.045f;
    const float gx = card.x + (card.width - (cell * 3.f + gap * 2.f)) * 0.5f;
    const float gy = card.y + card.height * 0.5f - card.width * 0.345f;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            ren.drawRoundedRect({gx + c * (cell + gap), gy + r * (cell + gap), cell, cell},
                                {1.f, 1.f, 1.f, 0.9f}, cell * 0.25f);
    constexpr float kInk = 0.88f; // of the label font, on a tile of kTileB
    auto& f = m_chrome.labelFont();
    const float scale = kInk * card.width / layout::kTileB;
    const auto lines = m_chrome.wrap(f, title, (layout::kTileB - 14.f) / kInk, 2);
    const float lineH = card.width * 0.142f;
    float cy = gy + (cell * 3.f + gap * 2.f) + card.width * (lines.size() > 1 ? 0.115f : 0.18f);
    for (const auto& ln : lines) {
        const nxui::Vec2 m = f.measure(ln);
        ren.drawText(ln, {card.x + (card.width - m.x * scale) * 0.5f, cy - m.y * scale * 0.5f}, &f,
                     CardsChrome::kWhite.withAlpha(0.95f), scale);
        cy += lineH;
    }
}

// Icons that are still loading (OmniLaunch-Mod). Just after a page opens
// (a tab, the library) a card whose icon is not there yet is not drawn at
// all, and its icon fades in when it arrives: no grey tiles with names
// flashing while the page fills. Later, a card still without one shows the
// glass tile with its name, and its icon fades in over it. An icon that
// replaces another shows at once.
bool CardsHomeActivity::pageJustOpened() const {
    return m_time - m_pageChangedAt < 0.7f || m_time < 1.5f ||
           m_calm - (m_libraryOpen ? std::max(m_libraryIn, m_sortAt) : m_libraryClosedAt) < 0.7f;
}

float CardsHomeActivity::iconFade(std::uint64_t id, bool hasIcon, bool* underlay) {
    if (m_iconShownAt.size() > 1500)
        m_iconShownAt.clear();
    auto it = m_iconShownAt.find(id);
    if (!hasIcon) {
        const bool hidden = pageJustOpened();
        if (it == m_iconShownAt.end())
            m_iconShownAt.emplace(id, IconSeen{-1.f, !hidden});
        else if (it->second.at < 0.f)
            it->second.under = it->second.under || !hidden;
        else if (m_time - it->second.at > 0.3f)
            it->second = IconSeen{-1.f, !hidden};
        return 0.f;
    }
    if (it == m_iconShownAt.end()) {
        m_iconShownAt.emplace(id, IconSeen{-10.f, false}); // first seen with its icon: no fade
        return 1.f;
    }
    if (it->second.at == -1.f)
        it->second.at = m_time; // it was empty: fade in from now
    if (underlay) *underlay = it->second.under;
    const float t = std::clamp((m_time - it->second.at) / 0.25f, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

// 1 = it can be opened, 0 = its game card is out and it is nowhere else (not
// installed, not on the external storage). `waking`: 0..1 while the colour
// comes back, else 1.
namespace {
constexpr float kCartFall = 0.34f; // from above to its place
constexpr float kEjectPush = 0.12f; // out: the push that lets it go (drawEject)
} // namespace
float CardsHomeActivity::cardPresence(const AppEntry& app, float* waking) {
    *waking = 1.f;
    if (!app.isGameCard())
        return 1.f;
    const bool here = app.isGameCardInserted() || app.canLaunch();
    const bool motion = m_core.config().cards.motion;
    const auto [it, added] = m_cardSeats.try_emplace(app.titleId, CardSeat{here, here ? 1.f : 0.f, -10.f});
    CardSeat& seat = it->second;
    auto now = [&]() { // the colour comes back as it lands, and goes as it pops out
        const float t = std::clamp(seat.here ? (m_calm - seat.at - kCartFall) / 0.20f
                                             : (m_calm - seat.at - (motion ? kEjectPush : 0.f)) / 0.36f, 0.f, 1.f);
        return seat.from + ((seat.here ? 1.f : 0.f) - seat.from) * t * t * (3.f - 2.f * t);
    };
    if (!added && seat.here != here) {
        seat.from = now(); // taken out halfway through: from how it looks now
        seat.here = here;
        seat.at = m_calm;
        if (here) {
            seat.at += motion ? 0.40f : -kCartFall; // the row makes room first
            m_cartLandAt = seat.at + kCartFall;
        } else {
            startEject(app.titleId); // unless trackGameCards already did
        }
    }
    if (here && m_calm >= seat.at + kCartFall)
        *waking = std::clamp((m_calm - seat.at - kCartFall) / 0.7f, 0.f, 1.f);
    return now();
}

bool CardsHomeActivity::cardFlight(const AppEntry& app, float* up, float* ink) const {
    const auto it = m_cardSeats.find(app.titleId);
    if (!app.isGameCard() || it == m_cardSeats.end() || !m_core.config().cards.motion)
        return false;
    const CardSeat& seat = it->second;
    const float t = (m_calm - seat.at) / kCartFall;
    if (!seat.here || t < 0.f || t >= 1.f)
        return false;
    *up = 1.15f * (1.f - t * t); // falls faster and faster
    *ink = std::min(1.f, t * 5.f);
    return true;
}

void CardsHomeActivity::drawCard(nxui::Renderer& ren, int index, const nxui::Rect& place, float chosen) {
    // PS5-style square tile: the installed icon fills the tile edge to edge.
    // System tiles, downloads and titles without an icon get a glass tile.
    const auto& entry = m_catalog.at(index);
    [[maybe_unused]] const std::uint64_t id = entry.app.titleId;
#ifdef SWITCHU_MENU
    nxui::Rect card = giftRect(id, place);
#else
    nxui::Rect card = place;
#endif
    if (entry.app.isGameCard() && m_core.config().cards.motion) // it clicks in: a short push down
        if (const auto seat = m_cardSeats.find(id); seat != m_cardSeats.end() && seat->second.here)
            if (const float k = (m_calm - seat->second.at - kCartFall) / 0.18f; k > 0.f && k < 1.f)
                card.y += 7.f * std::sin(k * 3.14159f);
    if (id == m_eject.id) { // where it comes out from, and the same push on the way out
        if (const float k = (m_calm - m_eject.at) / (kEjectPush * 2.f); k > 0.f && k < 1.f)
            card.y += 6.f * std::sin(k * 3.14159f);
        m_eject.tile = card;
        m_eject.tileAt = m_time;
    }
    const bool wantsIcon = !entry.system && !entry.needsDownload && id != pages::libraryId();
    const bool iconHere = entry.icon && entry.icon->valid();
    if (wantsIcon && !iconHere && pageJustOpened()) {
        (void)iconFade(id, false); // still loading: not drawn yet (no grey flash)
        return;
    }
    bool underlay = true;
    const float arrive = (wantsIcon && iconHere) ? iconFade(id, true, &underlay) : 1.f;
    // An icon arriving on a card that was not drawn: the whole card fades in.
    const float cardA = underlay ? 1.f : arrive;
    float waking = 1.f;
    const float here = cardPresence(entry.app, &waking);
    const float solid = 0.40f + 0.60f * here;
    const float shadow = (0.22f + 0.18f * chosen) * cardA * (0.25f + 0.75f * here);
    ren.drawRoundedRect({card.x - 2.f, card.y + 4.f + 4.f * chosen, card.width + 4.f, card.height + 4.f},
                        {0.f, 0.f, 0.f, shadow}, layout::kCardRadius + 2.f);

    const bool hasIcon = entry.icon && entry.icon->valid();
    if (id == pages::libraryId()) {
        drawLibraryTile(ren, card, entry.app.title);
    } else if (const nxui::Texture* box = card.height > card.width * 1.2f && !entry.system && !entry.needsDownload ? m_art.cover(id) : nullptr) {
        // The row of box arts: it comes in over what was there.
        const float t = std::clamp(m_art.coverAge(id, m_time) / 0.25f, 0.f, 1.f);
        if (t < 1.f)
            ren.drawRoundedRect(card, {0.20f, 0.23f, 0.31f, 0.88f * solid}, layout::kCardRadius);
        CardsChrome::drawCover(ren, box, card, layout::kCardRadius, CardsChrome::kWhite.withAlpha(t * solid));
    } else if (hasIcon && card.height > card.width * 1.2f && !entry.needsDownload) {
        // Without one, its icon on a plain card of that shape.
        ren.drawRoundedRect(card, {0.13f, 0.15f, 0.21f, 0.92f * solid}, layout::kCardRadius);
        ren.drawRoundedRectOutline(card, {1.f, 1.f, 1.f, 0.12f}, layout::kCardRadius, 1.f);
        const bool whole = !entry.system || entry.customIcon;
        const float side = card.width * (whole ? 1.f : 0.58f);
        ren.drawTextureRounded(entry.icon.get(), {card.x + (card.width - side) * 0.5f, card.y + (card.height - side) * 0.5f, side, side},
                               whole ? 6.f : 12.f, CardsChrome::kWhite.withAlpha((whole ? arrive : 1.f) * solid));
    } else if (hasIcon && (!entry.system || entry.customIcon) && !entry.needsDownload) {
        // A freshly loaded icon fades in over the glass tile (OmniLaunch-Mod):
        // no pop while scrolling the library.
        const float fade = arrive;
        if (fade < 1.f && underlay)
            ren.drawRoundedRect(card, {0.20f, 0.23f, 0.31f, 0.88f * solid}, layout::kCardRadius);
        ren.drawTextureRounded(entry.icon.get(), card, layout::kCardRadius, CardsChrome::kWhite.withAlpha(fade * solid));
    } else if (hasIcon && entry.needsDownload) {
        // Not here yet (the browser): the same tile, asleep. The panel says how to get it.
        ren.drawRoundedRect(card, {0.13f, 0.15f, 0.21f, 0.92f * solid}, layout::kCardRadius);
        ren.drawTextureRounded(entry.icon.get(), card, layout::kCardRadius, CardsChrome::kWhite.withAlpha(0.62f * solid));
    } else {
        ren.drawRoundedRect(card, {0.20f, 0.23f, 0.31f, 0.88f * solid}, layout::kCardRadius);
        ren.drawRoundedRectOutline(card, {1.f, 1.f, 1.f, 0.12f}, layout::kCardRadius, 1.f);
        if (hasIcon) {
            const float side = card.width * 0.58f;
            ren.drawTextureRounded(entry.icon.get(), {card.x + (card.width - side) * 0.5f, card.y + (card.height - side) * 0.5f, side, side},
                                   12.f, CardsChrome::kWhite);
        }
        if (!hasIcon && !entry.system && !entry.needsDownload)
            (void)iconFade(id, false); // waiting for its icon
        if (!hasIcon) {
            auto& f = m_chrome.smallFont();
            const std::string name = m_chrome.fit(f, entry.app.title, card.width - 16.f);
            const float w = f.measure(name).x;
            m_chrome.textMid(ren, f, name, card.x + (card.width - w) * 0.5f,
                             card.y + card.height * 0.5f, CardsChrome::kWhite);
        }
    }
    if (float up = 0.f, ink = 0.f; hasIcon && cardFlight(entry.app, &up, &ink)) {
        // The icon goes into its tile from above, as the game card into the console.
        const nxui::Rect r{card.x, card.y - card.height * up, card.width, card.height};
        const nxui::Color all = CardsChrome::kWhite.withAlpha(ink);
        ren.drawRoundedRect({r.x - 2.f, r.y + 6.f, r.width + 4.f, r.height + 4.f}, {0.f, 0.f, 0.f, 0.32f * ink}, layout::kCardRadius + 2.f);
        const nxui::Texture* box = r.height > r.width * 1.2f ? m_art.cover(id) : nullptr;
        if (box) {
            CardsChrome::drawCover(ren, box, r, layout::kCardRadius, all);
        } else if (r.height > r.width * 1.2f) {
            ren.drawRoundedRect(r, {0.13f, 0.15f, 0.21f, ink}, layout::kCardRadius);
            ren.drawTextureRounded(entry.icon.get(), {r.x, r.y + (r.height - r.width) * 0.5f, r.width, r.width}, 6.f, all);
        } else {
            ren.drawTextureRounded(entry.icon.get(), r, layout::kCardRadius, all);
        }
        ren.drawRoundedRectOutline(r, {1.f, 1.f, 1.f, 0.35f * ink}, layout::kCardRadius, 1.5f);
    }
    // Neighbours dimmed.
    if (chosen < 1.f)
        ren.drawRoundedRect(card, {0.f, 0.f, 0.f, 0.30f * (1.f - chosen) * cardA * solid}, layout::kCardRadius);
    if (waking < 1.f) {
        // Its card just went in: a soft light over it and a ring that spreads.
        ren.drawRoundedRect(card, {1.f, 1.f, 1.f, 0.26f * std::sin(waking * 3.14159f)}, layout::kCardRadius);
        const float grow = 4.f + 20.f * nxui::Easing::outCubic(waking);
        ren.drawRoundedRectOutline(card.expanded(grow), {1.f, 1.f, 1.f, 0.75f * (1.f - waking)},
                                   layout::kCardRadius + grow, 3.f);
    }
#ifdef SWITCHU_MENU
    if (isRunningCard(id) ||
        (m_leavePreviewSuspendedTitleId != 0 && m_leavePreviewSuspendedTitleId == id)) {
        // Running (OmniLaunch-Mod): a soft glow around the tile that breathes
        // slowly, green or white (Settings). No dot, no bar.
        const nxui::Color glow = CardsChrome::kGreen;
        const float breathe = 0.6f + 0.4f * std::sin(driftTime() * 2.2f);
        for (int i = 0; i < 6; ++i) {
            const float grow = 4.f + i * 3.5f;
            const float alpha = (0.30f - i * 0.045f) * breathe;
            ren.drawRoundedRectOutline(card.expanded(grow), glow.withAlpha(alpha), layout::kCardRadius + grow, 3.5f);
        }
    }
#endif
    if (entry.app.isGameCard()) {
        // Game card badge (OmniLaunch-Mod): the card itself, reduced, at the
        // lower right; fainter while it is out of the slot.
        const bool in = entry.app.isGameCardInserted();
        const float k = std::clamp(card.width / 150.f, 0.6f, 1.25f);
        const nxui::Vec2 c{card.right() - 18.f * k, card.bottom() - 18.f * k};
        ren.drawCircle(c, 16.f * k, {0.f, 0.f, 0.f, in ? 0.55f : 0.40f}, 28);
        m_chrome.icon(ren, "gamecard", c.x, c.y, 25.f * k, CardsChrome::kWhite.withAlpha(in ? 1.f : 0.6f));
    }
    if (entry.app.isUsbGame() && !entry.app.usbIconMarked && !entry.app.isGameCard()) {
        // On the external drive: its mark at the lower right.
        const float k = std::clamp(card.width / 150.f, 0.6f, 1.25f);
        const nxui::Vec2 c{card.right() - 17.f * k, card.bottom() - 17.f * k};
        ren.drawCircle(c, 15.f * k, {0.f, 0.f, 0.f, 0.55f}, 28);
        m_chrome.icon(ren, "usb", c.x, c.y, 21.f * k, CardsChrome::kWhite);
    }
    if (entry.isHomebrew && homebrewHasUpdate(entry.homebrewPath, entry.version)) {
        // Update badge (G5): an accent dot with an arrow at the top right.
        const nxui::Vec2 c{card.right() - 18.f, card.y + 18.f};
        ren.drawCircle(c, 12.f, {0.f, 0.f, 0.f, 0.45f}, 24);
        ren.drawCircle(c, 9.f, CardsChrome::accent(1.f), 24);
        ren.drawRect({c.x - 1.5f, c.y - 4.f, 3.f, 8.f}, CardsChrome::kWhite);
        ren.drawRect({c.x - 4.f, c.y - 4.f, 8.f, 2.f}, CardsChrome::kWhite);
    }
#ifdef SWITCHU_MENU
    const bool moving = transferOnCard(id);
    if (moving)
        drawTransferCard(ren, entry, card, chosen);
    else
        drawGift(ren, id, card);
#else
    const bool moving = false;
#endif
    if (moving) {
        // above
    } else if (cartInstallActive() && m_cartInstall.id == id) {
        // Installing from the game card: a real progress bar in the install
        // colour, with what is happening under it.
        const float bh = 6.f;
        const nxui::Rect bar{card.x + 8.f, card.bottom() + 10.f + 6.f * chosen, card.width - 16.f, bh};
        ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.22f}, bh * 0.5f);
        const float p = std::clamp(cartInstallFraction(), 0.f, 1.f);
        if (m_cartInstall.pending || m_cartInstall.total <= 0) {
            const float seg = bar.width * 0.3f;
            const float t = std::fmod(m_time * 0.8f, 1.f);
            const float x0 = bar.x + (bar.width + seg) * t - seg;
            const float l = std::max(bar.x, x0), r = std::min(bar.right(), x0 + seg);
            if (r > l) ren.drawRoundedRect({l, bar.y, r - l, bh}, CardsChrome::kInstallInk, bh * 0.5f);
        } else if (p > 0.f) {
            ren.drawRoundedRect({bar.x, bar.y, std::max(bh, bar.width * p), bh}, CardsChrome::kInstallInk, bh * 0.5f);
        }
        // One text at a time (OmniLaunch-Mod): with the game open, its
        // "Now playing" capsule above the logo says how the install goes.
#ifdef SWITCHU_MENU
        const bool runningHere = isRunningCard(id);
#else
        const bool runningHere = false;
#endif
        auto& sf = m_chrome.smallFont();
        const std::string text = runningHere ? std::string() : installStatusText();
        if (!text.empty()) {
            const std::string fitText = m_chrome.fit(sf, text, card.width + 40.f);
            const float tw = sf.measure(fitText).x;
            m_chrome.textWords(ren, sf, fitText, card.x + (card.width - tw) * 0.5f, bar.bottom() + 16.f,
                               CardsChrome::kWhite.withAlpha(0.9f));
        }
    } else if (singleArtRunningFor(id)) {
        // Downloading this card's pictures: a thin bar under the tile with a
        // sliding light (the download has no known size).
        const float bh = 5.f;
        const nxui::Rect bar{card.x + 10.f, card.bottom() + 10.f + 6.f * chosen, card.width - 20.f, bh};
        ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.22f}, bh * 0.5f);
        const float seg = bar.width * 0.35f;
        const float t = std::fmod((m_time - m_singleArtStart) * 0.9f, 1.f);
        const float x0 = bar.x + (bar.width + seg) * t - seg;
        const float l = std::max(bar.x, x0), r = std::min(bar.right(), x0 + seg);
        if (r > l)
            ren.drawRoundedRect({l, bar.y, r - l, bh}, CardsChrome::accent(1.f), bh * 0.5f);
    }
    if (chosen > 0.5f && !m_topZone && !m_panelZone) {
        // PS5 focus: a white ring just outside the tile.
        const float pulse = 0.75f + 0.25f * std::sin(driftTime() * 4.f);
        const float a = std::clamp((chosen - 0.5f) * 2.f, 0.f, 1.f);
        ren.drawRoundedRectOutline(card.expanded(4.f), {1.f, 1.f, 1.f, pulse * a}, layout::kCardRadius + 4.f, 3.f);
        // HOME pressed while already here (OmniLaunch-Mod): a ring that
        // spreads out from the card says "this is it".
        const float since = m_time - m_homeEmphasisAt;
        if (since >= 0.f && since < 0.6f) {
            const float k = since / 0.6f;
            ren.drawRoundedRectOutline(card.expanded(4.f + 18.f * k), {1.f, 1.f, 1.f, (1.f - k) * 0.9f * a},
                                       layout::kCardRadius + 4.f + 18.f * k, 3.f);
        }
    }
}

// PS5-style page tabs at the top left (ZL / ZR switch pages). With the retro
// system pages the row can be longer than its room: it then scrolls so the
// current page stays in view, cut softly at both ends (OmniLaunch-Mod).
void CardsHomeActivity::drawHintChips(nxui::Renderer& ren, const std::string& /*pageLabel*/) {
    auto& lf = m_chrome.labelFont();
    const float y = layout::kTopY;
    const float gs = 0.95f;
    const std::string zl = ui::glyph::button(nxui::Button::ZL);
    const std::string zr = ui::glyph::button(nxui::Button::ZR);
    const float gh = m_fontIcons.measure(zl).y * gs;
    float x = layout::kTabsX;
    ren.drawText(zl, {x, y - gh * 0.5f}, &m_fontIcons, CardsChrome::kWhite.withAlpha(0.8f * buildK(BuildPart::Tab, 0)), gs);
    x += m_fontIcons.measure(zl).x * gs + 14.f;
    const auto shown = pages::shown(m_core.config().cards);
    std::vector<std::string> labels;
    std::vector<float> widths;
    float total = 0.f, curStart = 0.f, curW = 0.f, gap = 0.f;
    for (int page : shown) {
        labels.push_back(retro::pageName(page));
        widths.push_back(lf.measure(labels.back()).x);
        if (page == m_page) { // lifted, the others close in on its place
            curStart = total;
            curW = widths.back();
            gap = tabRoom(curW, true);
            widths.back() = tabRoom(curW, false);
            total += gap + 26.f;
            continue;
        }
        total += widths.back() + 26.f;
    }
    total -= 26.f;
    const float room = 560.f;
    const float zrW = m_fontIcons.measure(zr).x * gs;
    // Scroll: keep the current tab inside the room, cut off at the ends.
    float want = 0.f;
    if (total > room)
        want = std::clamp(curStart + gap * 0.5f - room * 0.5f, 0.f, total - room);
    if (m_tabScroll < 0.f) m_tabScroll = want;
    m_tabScroll += (want - m_tabScroll) * 0.2f;
    const float visible = std::min(total, room);
    const float side = tabShake() != 0.f ? 9.f : 2.f; // shaking, its first letter is not cut
    ren.pushClipRect({x - side, y - 26.f, visible + 2.f * side, 52.f});
    // The line slides to the tab, and each name lights up as it gets there (2.9).
    if (m_tabX < 0.f || !m_core.config().cards.motion) {
        m_tabX = curStart;
        m_tabW = curW;
    }
    m_tabX += (curStart - m_tabX) * 0.19f;
    m_tabW += (curW - m_tabW) * 0.19f;
    const float tx0 = x - (total > room ? m_tabScroll : 0.f);
    const bool lifted = m_tabMove.on || !m_tabMove.seats.empty();
    const float lift = std::clamp(m_tabMove.up, 0.f, 1.f), no = lifted ? 0.f : tabShake();
    float at = 0.f;
    for (std::size_t k = 0; k < shown.size(); ++k) {
        const float px = tx0 + tabSeat(shown[k], at);
        if (shown[k] == m_page && lifted) { // drawTabMove has it, over the row
            at += widths[k] + 26.f;
            continue;
        }
        const float over = std::min(m_tabX + m_tabW, at + widths[k]) - std::max(m_tabX, at);
        const float lit = std::clamp(over / std::max(1.f, widths[k]), 0.f, 1.f);
        const float in = buildK(BuildPart::Tab, static_cast<int>(k) + 1); // 4.0: from left to right, once
        m_chrome.textMid(ren, lf, labels[k], px - 26.f * (1.f - in) + (shown[k] == m_page ? no : 0.f), y,
                         CardsChrome::kWhite.withAlpha((0.50f + 0.50f * lit * (1.f - lift)) * in));
        at += widths[k] + 26.f;
    }
    if (!lifted) // it goes up with the name
        ren.drawRoundedRect({tx0 + m_tabX + no, y + 16.f, m_tabW, 3.f}, CardsChrome::kWhite.withAlpha(buildK(BuildPart::Focus)), 1.5f);
    ren.popClipRect();
    drawTabMove(ren, x, x + visible, x - tx0, y, lifted ? gap : curW);
    x += visible + 14.f;
    ren.drawText(zr, {x, y - gh * 0.5f}, &m_fontIcons, CardsChrome::kWhite.withAlpha(0.8f * buildK(BuildPart::Tab, static_cast<int>(shown.size()) + 1)), gs);
    // The status islands (top right) stop short of the tabs.
    m_chrome.setIslandsLeftLimit(x + zrW + 28.f);
}

// The HOME background (OmniLaunch-Mod): a stack of layers, each a title's
// art or the default background, bottom to top. A new one is laid on top
// at 0 and fades in; once it covers the screen the ones under it go. So the
// screen is always fully covered by what was there plus what comes: moving
// on before a fade ends never shows the default background through, and
// going to a title with no art fades the default background in on top, the
// same way and at the same speed as one art to another.
float CardsHomeActivity::framedArtFrame(std::uint64_t id, float out[3]) const {
    if (m_framing && m_frameId == id) {
        std::copy(m_frame, m_frame + 3, out);
        return 1.f;
    }
    return m_core.config().cards.artFrame(id, out[0], out[1], out[2]) ? 1.f : 0.f;
}

// With one background for everything the art of a game is not seen behind the
// row: while it is being placed it comes over that one, and then it goes (5.7.2).
void CardsHomeActivity::drawArtBeingPlaced(nxui::Renderer& ren, float dt) {
    const float before = m_frameShown;
    m_frameShown = std::clamp(m_frameShown + (m_framing ? dt : -dt) / 0.35f, 0.f, 1.f);
    if (m_frameShown <= 0.f) {
        if (before > 0.f) m_art.setPinnedBackgrounds({});
        return;
    }
    m_art.setPinnedBackgrounds({m_frameId});
    const nxui::Texture* tex = m_art.background(m_frameId);
    if (!tex) return;
    const float a = m_frameShown * m_frameShown * (3.f - 2.f * m_frameShown);
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.02f, 0.03f, 0.06f, a});
    float frame[3];
    const bool framed = framedArtFrame(m_frameId, frame) > 0.f;
    CardsChrome::drawFramedArt(ren, tex, m_art.backgroundBlur(m_frameId), a, framed ? frame : nullptr, driftTime(), m_core.config().cards.haze, false);
}

void CardsHomeActivity::drawHomeBackground(nxui::Renderer& ren) {
    const auto& cfg = m_core.config();
    const bool motion = !m_framing && cfg.cards.bgMotion;
    const float dt = std::clamp(m_time - m_bgLayerClock, 0.f, 0.1f);
    m_bgLayerClock = m_time;
    if (m_wallTex && m_wallTex->valid()) {
        // One picture for everything (Settings > Background picture).
        m_bgLayers.clear();
        CardsChrome::drawBlueBackground(ren, driftTime(), false); // under it: the wave would not be seen
        // As it is: "Darken" and "Motion" are for the art of the games (4.5).
        CardsChrome::drawFramedArt(ren, m_wallTex.get(), nullptr, 1.f, nullptr, driftTime(), 0, false);
        drawArtBeingPlaced(ren, dt);
        CardsChrome::drawBackgroundScrims(ren);
        return;
    }
    if (drawFixedBackground(ren, 1.f)) { // the waves
        m_bgLayers.clear();
        drawArtBeingPlaced(ren, dt);
        CardsChrome::drawBackgroundScrims(ren);
        return;
    }
    // What should be on top now.
    const auto& plainTitles = cfg.cards.plainBackgroundTitles;
    const bool plain = std::find(plainTitles.begin(), plainTitles.end(), m_bgId) != plainTitles.end();
    const nxui::Texture* art = !plain && m_bgId ? m_art.background(m_bgId) : nullptr;
    const bool sysPlain = pages::isSystemId(m_bgId) && !tileHasArt(m_bgId);
    bool wantPlain = false, decided = true;
    const bool splash = leaveSplashActive();
    if (!m_listSeen && m_time < 8.f) {
        decided = false; // turning on, or back from a game: the games are still on their way
    } else if (!art && !m_bgId && splash) {
        decided = false; // back from a game: the list is still loading under the picture
    } else if (art) {
        wantPlain = false;
    } else if (!m_bgId || plain || sysPlain || m_art.backgroundSettled(m_bgId)) {
        wantPlain = true; // no art for it
    } else if (m_time - m_bgChangedAt > (m_bgLayers.empty() ? 3.f : 1.2f)) {
        wantPlain = true; // still not here: do not hold the old one forever
    } else {
        decided = false;   // decoding: keep what is shown
    }
    if (art && leaveSplashActive())
        m_splashBgId = m_bgId;
    if (decided) {
        const bool topMatches = !m_bgLayers.empty() && m_bgLayers.back().plain == wantPlain &&
                                (wantPlain || m_bgLayers.back().id == m_bgId);
        if (!topMatches) {
            // A new layer from 0 on top of what shows now, even for a title
            // that is still under it (going back): the screen never jumps.
            BgLayer layer{wantPlain ? 0 : m_bgId, wantPlain, 0.f};
            if (splash || (m_bgLayers.empty() && !wantPlain && m_bgId == m_splashBgId))
                layer.t = 1.f; // already up under the return splash: no second fade
            m_bgLayers.push_back(layer);
            while (m_bgLayers.size() > 4)
                m_bgLayers.erase(m_bgLayers.begin());
        }
    }
    if (!m_bgLayers.empty()) {
        auto& top = m_bgLayers.back();
        top.t = std::min(1.f, top.t + dt / 0.7f);
        if (top.t >= 1.f && m_bgLayers.size() > 1)
            m_bgLayers.erase(m_bgLayers.begin(), m_bgLayers.end() - 1);
    }
    // Keep the art of every layer loaded while it is on screen.
    std::vector<std::uint64_t> pins;
    for (const auto& l : m_bgLayers)
        if (!l.plain) pins.push_back(l.id);
    m_art.setPinnedBackgrounds(pins);

    auto ease = [](float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); };
    // The bottom layer is drawn over the default background when it is not
    // complete itself (the very first fade).
    const bool baseCovered = !m_bgLayers.empty() && ease(m_bgLayers.front().t) >= 0.999f;
    // Turning on, dark until it is known which one it is: the default one was
    // seen for a moment before the picture of the last game (4.2).
    if (!baseCovered)
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.02f, 0.03f, 0.06f, 1.f});
    for (const auto& l : m_bgLayers) {
        const float a = ease(l.t);
        if (a <= 0.001f) continue;
        const nxui::Texture* tex = l.plain ? nullptr : m_art.background(l.id);
        if (!tex) {
            CardsChrome::drawDefaultBackground(ren, driftTime(), !m_framing, a);
            continue;
        }
        float frame[3];
        const bool framed = framedArtFrame(l.id, frame) > 0.f;
        CardsChrome::drawFramedArt(ren, tex, m_art.backgroundBlur(l.id), a, framed ? frame : nullptr, driftTime(),
                                   cfg.cards.haze, motion);
    }
    CardsChrome::drawBackgroundScrims(ren);
    // For the code that still asks what was on screen.
    m_lastBgAlpha = (!m_bgLayers.empty() && !m_bgLayers.back().plain && m_bgLayers.back().id == m_bgId)
        ? ease(m_bgLayers.back().t) : 0.f;
    m_lastPrevAlpha = 0.f;
}

// The HOME itself, over its background: top bar, row and what is under it.
void CardsHomeActivity::drawHomeFront(nxui::Renderer& ren) {
    if (m_core.config().waveEnabled) {
        if (m_waveVis > 0.f && !(m_launching && m_leaveCapturePending)) // not in the picture for the way back
            CardsChrome::drawWave(ren, m_wave, m_wavePeak, AudioManager::kBands,
                                  static_cast<float>(m_core.config().waveHeight), waveColor(),
                                  m_core.config().waveStyle, m_waveVis);
    }
    ren.setBaseShift(0.f, 46.f * m_tabMove.k); // a tab is lifted: the screen makes room for it (4.5)
    const float homeA = homeShown();
    if (homeA > 0.f) {
        const float k = buildK(BuildPart::Bar);
        ren.setOpacity(homeA * k);
        ren.setShift(0.f, -60.f * (1.f - k));
        m_chrome.drawTopBar(ren, m_status, static_cast<TopButton>(m_topIndex), m_topZone, m_time);
        ren.setShift(0.f, 0.f);
        ren.setOpacity(1.f);
    }
    auto& tr = nxui::I18n::instance();
    const std::string pageLabel = retro::pageName(m_page);

    // Reflow (OmniLaunch-Mod): a card that changed place glides from its old
    // spot; a new one rises and grows in.
    const float reflowT = std::clamp((m_time - m_reflowAt) / 0.42f, 0.f, 1.f);
    const float reflowK = 1.f - nxui::Easing::outCubic(reflowT);
    // Waiting for the games that leave (USB drive out) before it closes up.
    const bool reflowHeld = m_time < m_reflowAt;
    auto applyReflow = [&](int i, nxui::Rect& r) { // false = not drawn yet
        if (i < 0 || i >= m_catalog.count())
            return true;
        const std::uint64_t id = m_catalog.at(i).app.titleId;
        if (!m_usbWaiting.empty() || !m_usbDrop.empty()) {
            const bool usbCard = std::find(m_usbWaiting.begin(), m_usbWaiting.end(), id) != m_usbWaiting.end() ||
                                 std::any_of(m_usbDrop.begin(), m_usbDrop.end(),
                                             [id](const UsbDrop& d) { return d.id == id; });
            if (usbCard)
                return usbCardRect(id, r); // it drops in: no glide of its own
        }
#ifdef SWITCHU_MENU
        // What another console sends: its neighbours make room and it grows
        // into the gap, with light around it (drawTransferCard).
        if (id == m_incomingCard && m_time - m_incomingAt < 0.8f) {
            const float t = std::clamp((m_time - m_incomingAt - 0.20f) / 0.55f, 0.f, 1.f);
            if (t <= 0.f)
                return false;
            const float s = 0.45f + 0.55f * nxui::Easing::outCubic(t);
            r = {r.x + r.width * (1.f - s) * 0.5f, r.y + r.height * (1.f - s) * 0.5f, r.width * s, r.height * s};
            return true;
        }
#endif
        if (reflowK <= 0.f)
            return true;
        const bool isNew = std::find(m_reflowNew.begin(), m_reflowNew.end(), id) != m_reflowNew.end();
        if (isNew && reflowHeld)
            return false;
        if (id == m_reflowGrow) {
            const float k = 1.f - layout::extra() * reflowK / std::max(1.f, r.width);
            r.width *= k;
            r.height *= k;
        }
        if (!isNew) {
            // Exactly where it was: also the room the bigger focused tile
            // takes from the ones after it.
            const auto it = m_reflowOff.find(id);
            const float moved = m_reflowShift + (it != m_reflowOff.end() ? it->second : 0.f);
            const float rel = static_cast<float>(i) - m_scroll;
            const float room = layout::isList() ? 0.f : std::clamp(rel + moved, 0.f, 1.f) - std::clamp(rel, 0.f, 1.f);
            (layout::isList() ? r.y : r.x) += (moved * layout::pitch() + layout::extra() * room) * reflowK;
        }
        if (isNew) {
            const float s = 1.f - 0.25f * reflowK;
            const float cx = r.x + r.width * 0.5f, cy = r.y + r.height * 0.5f;
            r.width *= s;
            r.height *= s;
            r.x = cx - r.width * 0.5f;
            r.y = cy - r.height * 0.5f + 40.f * reflowK;
        }
        return true;
    };
    // Neighbours first, focused card last so its outline sits on top.
    const bool zoomLeaving = m_leaving && m_core.config().cardsLaunchStyle == 1;
    // Page change (E1): the new row slides in from the side it came from.
    // The whole row together, no cascade, fading in as it comes (2.9).
    const float slide = pageSlideX();
    drawRowGhosts(ren); // under what comes in
    if (!m_libraryOpen)
        ren.setOpacity(homeA * std::clamp(m_pageIn / 0.55f, 0.f, 1.f));
    if (layout::isList() && !m_libraryOpen) {
        // Darker towards the edge, so the names read over any art; under the
        // top bar nothing.
        for (int k = 0; k < 16; ++k)
            ren.drawRect({640.f + 40.f * static_cast<float>(k), 0.f, 40.f, 720.f}, {0.01f, 0.02f, 0.04f, 0.045f * static_cast<float>(k + 1) * 0.9f});
        ren.pushClipRect({0.f, 84.f, 1280.f, 636.f});
    }
    // The name beside each one of the list, softer the farther it is.
    const auto listName = [&](int i, const nxui::Rect& r, float chosen) {
        if (!layout::isList()) return;
        const auto& card = m_catalog.at(i);
        const float far = std::abs(static_cast<float>(i) - m_scroll), a = std::clamp(1.05f - 0.17f * far, 0.25f, 1.f);
        const float x = r.right() + layout::kListText, w = 1244.f - x, cy = r.y + r.height * 0.5f;
        auto& f = chosen > 0.5f ? m_chrome.titleFont() : m_chrome.labelFont();
        const nxui::Color ink = CardsChrome::kWhite.withAlpha(a);
        std::string about;
        if (chosen > 0.5f && !card.system) {
            const std::uint64_t played = m_core.config().playtimeOf(card.app.titleId);
            about = card.isHomebrew ? card.author
                  : played > 0 ? tr.tr("cards.played", "Played") + " " + switchu::menu::playtime::format(played) : tr.tr("cards.not_played", "Not played yet");
        }
        const float up = about.empty() ? 0.f : 15.f;
        if (i == m_selected) m_chrome.textMarquee(ren, f, card.app.title, x, cy - up, w, ink);
        else m_chrome.textMid(ren, f, m_chrome.fit(f, card.app.title, w), x, cy - up, ink);
        if (!about.empty())
            m_chrome.textMid(ren, m_chrome.smallFont(), m_chrome.fit(m_chrome.smallFont(), about, w), x, cy + 20.f, CardsChrome::kWhite.withAlpha(0.7f * a));
    };
    // After an unlock the row rises into place while the lock screen lifts
    // away (OmniLaunch-Mod), instead of simply being there underneath.
    const float unlockT = std::clamp((m_time - m_unlockEnterAt) / 0.7f, 0.f, 1.f);
    const float unlockRise = (1.f - nxui::Easing::outCubic(unlockT)) * 70.f;
    for (int i = 0; i < m_catalog.count() && !m_libraryOpen; ++i) {
        if (i == m_selected)
            continue;
        if (zoomLeaving && i == m_leaveIndex)
            continue;
        nxui::Rect r;
        float chosen = 0.f;
        if (layout::cardRect(i, m_scroll, r, chosen)) {
            r.x += slide;
            if (!applyReflow(i, r))
                continue;
            // Neighbours trail the focused card a little.
            r.y += unlockRise * (1.f + 0.12f * std::min(4.f, std::abs(static_cast<float>(i - m_selected))));
            libraryReturnRect(r);
            float ink = 1.f;
            if (!buildCard(i, r, ink))
                continue;
            const float was = ren.opacity();
            ren.setOpacity(was * ink);
            drawCard(ren, i, r, chosen);
            listName(i, r, chosen);
            ren.setOpacity(was);
        }
    }
    if (m_libraryOpen) {
        drawLibrary(ren);
    } else if (m_selected >= 0 && m_selected < m_catalog.count()) {
        if (!(zoomLeaving && m_selected == m_leaveIndex)) {
            nxui::Rect r;
            float chosen = 0.f;
            if (layout::cardRect(m_selected, m_scroll, r, chosen)) {
                r.x += slide;
                const bool here = applyReflow(m_selected, r);
                r.y += unlockRise;
                if (m_moving)
                    r.y += 10.f; // the carried card drops below the row (C-IN-5)
                libraryReturnRect(r);
                float ink = 1.f;
                if (here && buildCard(m_selected, r, ink)) {
                    const float was = ren.opacity();
                    ren.setOpacity(was * ink);
                    drawCard(ren, m_selected, r, chosen * buildK(BuildPart::Focus));
                    listName(m_selected, r, chosen);
                    ren.setOpacity(was);
                }
                if (m_moving)
                    ren.drawRoundedRectOutline({r.x - 6.f, r.y - 6.f, r.width + 12.f, r.height + 12.f},
                                               CardsChrome::accent(0.95f), layout::kCardRadius + 6.f, 4.f);
            }
        }
    }
    if (layout::isList() && !m_libraryOpen)
        ren.popClipRect();
    ren.setOpacity(1.f);
    drawUsbLeaving(ren);
    if (homeA > 0.f) {
        ren.setOpacity(homeA);
        if (!m_moving)
            drawHintChips(ren, pageLabel);
        if (!m_libraryOpen) {
            const float k = buildK(BuildPart::Info);
            ren.setOpacity(homeA * k);
            ren.setShift(0.f, 44.f * (1.f - k));
            drawPanel(ren);
            ren.setShift(0.f, 0.f);
        }
        ren.setOpacity(1.f);
        drawBuildShine(ren);
    }
    ren.setBaseShift(0.f, 0.f);
    if (m_launching && m_leaveCapturePending)
        m_leaveKeep = ren.keepFrame(); // the HOME for the way back, under the black
    drawLaunch(ren);
}

void CardsHomeActivity::onRender(nxui::Renderer& ren) {
    m_lastRenderedTouchPageIds = m_catalog.pageIds();
    samplePerfFrame();
    if (drawSwipeHome(ren)) { // a finger from the bottom has what was open
        drawTopmost(ren);
        return;
    }
    if (m_sheet.covers() || m_musicSheet.covers() || (m_guide.open && m_guide.in >= 1.f)) {
        drawOverSheet(ren); // Settings, the Music app or the Guide covers all of it
        return;
    }
    if (tourCovers()) { // the welcome, or the moment before the HOME comes together
        drawTourGround(ren);
        drawOverSheet(ren);
        return;
    }
    drawHomeBackground(ren);
    if (m_tour.boot)
        drawIntroOver(ren);
    else if (const float left = 1.f - buildK(BuildPart::Ground); left > 0.f) // the welcome's shade goes
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.02f, 0.03f, 0.06f, 0.30f * left});
    if (m_framing) {
        // Only the picture and the controls while it is being placed.
        drawFramingHint(ren);
        return;
    }

    drawHomeFront(ren);

    drawMoveHint(ren);
    drawDots(ren);
    drawPower(ren);
    drawCardOptions(ren);
    drawInstallDialog(ren);
#ifdef SWITCHU_MENU
    drawSendPanel(ren);
#endif
    drawOverSheet(ren);
}

// Settings (or another sheet) and everything that can be over it.
void CardsHomeActivity::drawOverSheet(nxui::Renderer& ren) {
    OverlayDialog::setSolid(m_sheet.inSettings());
    m_sheet.render(ren, m_chrome);
    drawTour(ren); // under the Wi-Fi window, which it opens
    // Opened from Settings they sit on top of it; Settings stays behind.
    drawWifi(ren);
    drawScreen(ren);
#ifdef SWITCHU_MENU
    drawActivity(ren);
#endif
    m_musicSheet.render(ren, m_chrome, m_core.audioServices());
    drawShare(ren);
    m_newsSheet.render(ren, m_chrome, m_time);
    drawTip(ren);
    drawGuide(ren); // over whatever it was opened from
    if (m_picker && m_picker->isActive())
        m_picker->render(ren);
    if (m_padTest && m_padTest->isActive())
        m_padTest->render(ren);
    if (m_text && m_text->isActive())
        m_text->render(ren);
    if (m_profiles && m_profiles->isActive())
        m_profiles->render(ren);
    if (m_userSelect && m_userSelect->isActive())
        m_userSelect->render(ren);
    if (m_deleteProgress && m_deleteProgress->isActive())
        m_deleteProgress->render(ren);
    if (m_fetchProgress && m_fetchProgress->isActive())
        m_fetchProgress->render(ren);
    drawWhatsNew(ren);
    drawEgg(ren);
#ifdef SWITCHU_MENU
    drawReceivePanel(ren); // comes up on its own, wherever the owner is
#endif
    drawMiniPlayer(ren); // on top of sheets and the library
    if (m_musicIdleT > 0.f)
        drawMusicScreen(ren);
    drawTopmost(ren);
}

// What is over everything, whatever is open.
void CardsHomeActivity::drawTopmost(nxui::Renderer& ren) {
    drawEject(ren);
    drawToast(ren); // notices drop from the top, over everything
    // D2 switch: fade to black on the way out, from black on the way in.
    float black = m_fadeIn;
    if (m_switchFade >= 0.f)
        black = std::max(black, std::min(1.f, m_switchFade / kSwitchFadeOut));
    if (black > 0.f)
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, black});
#ifdef SWITCHU_MENU
    if (m_fastReturnStartupTick != 0) {
        const auto elapsedMs = static_cast<unsigned long>(
            armTicksToNs(armGetSystemTick() - m_fastReturnStartupTick) /
            1'000'000ULL);
        DebugLog::log("[first-frame] fast HOME return rendered in %lums (cards)", elapsedMs);
        m_fastReturnStartupTick = 0;
        m_fastReturn = false;
    }
#endif
    if (leaveSplashActive() && m_leaveSplashTex.valid()) {
        const float alpha = (m_leaveSplashPhase == LeaveSplashPhase::Hold)
            ? 1.f
            : m_leaveSplashFade;
        const float e = nxui::Easing::outCubic(m_returnAnimT);
        const float scale = kReturnStartScale - (kReturnStartScale - 1.f) * e;
        ren.drawTexture(&m_leaveSplashTex, {640.f * (1.f - scale), 360.f * (1.f - scale), 1280.f * scale,
                                            720.f * scale},
                        nxui::Color::white().withAlpha(alpha));
        if (e < 1.f)
            ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.f, 0.f, 0.f, kReturnStartDim * (1.f - e) * alpha));
    }
    keepSwipePicture(ren);
    drawSwipeMark(ren);
    m_lock.render(ren);
#ifdef SWITCHU_MENU
    if (m_wakeTick != 0 && m_lock.isLocked() && !m_lock.hidesScene()) {
        DebugLog::log("[wake] lock screen drawn %llu ms after the wake notice",
                      static_cast<unsigned long long>(armTicksToNs(armGetSystemTick() - m_wakeTick) / 1'000'000ULL));
        m_wakeTick = 0;
    }
#endif
    drawChargeAnim(ren);
    drawPowerOut(ren); // over everything: the last thing on screen
}

// A system tile (Music, Receive files...) with a background picture of the
// owner's (OmniLaunch-Mod). Cached: one file check per tile.
bool CardsHomeActivity::tileHasArt(std::uint64_t id) const {
    auto it = m_tileArt.find(id);
    if (it != m_tileArt.end())
        return it->second;
    const bool has = !CardsArt::heroPath(id).empty();
    m_tileArt[id] = has;
    return has;
}

nxui::Color CardsHomeActivity::waveColor() const {
    const auto& c = m_core.config();
    const float a = c.waveOpacity / 100.f;
    switch (c.waveColor) {
    case 1: return {1.f, 1.f, 1.f, a};
    case 2: return {0.35f, 0.92f, 0.55f, a};
    case 3: return {0.30f, 0.62f, 1.f, a};
    case 4: return {1.f, 0.42f, 0.70f, a};
    case 5: return {1.f, 0.80f, 0.30f, a};
    default: return CardsChrome::accent(a);
    }
}

void CardsHomeActivity::loadDefaultBackground() {
    m_defaultBgTex.reset();
    CardsChrome::setDefaultPicture(nullptr);
    const std::string& path = m_core.config().defaultBgPicture;
    // Where a game has no picture: the wave (3.3), or a picture chosen before for that.
    CardsChrome::setDefaultWaves(!m_core.config().safeMode() && (path.empty() || path == ps3bg::kPs3Waves));
    ps3bg::setLook(m_core.config().cards.ps3Shape, m_core.config().cards.ps3Colour, m_core.config().cards.ps3Flakes);
    if (path.empty() || path == ps3bg::kPs3Waves)
        return;
    nxui::DecodedImage img = nxui::Texture::decodeFile(path, 1920);
    auto tex = std::make_unique<nxui::Texture>();
    if (img.valid() && tex->loadFromDecoded(app().gpu(), app().renderer(), img)) {
        m_defaultBgTex = std::move(tex);
        CardsChrome::setDefaultPicture(m_defaultBgTex.get());
    }
}

} // namespace cards
