// What arrives from another console waits with a ribbon on its card until it is
// opened for the first time: A unties it, the next A opens it as always.

#include "cards/CardsHomeActivity.hpp"
#include "home/HomeCore.hpp"
#include <nxui/core/Animation.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

#ifdef SWITCHU_MENU

namespace {
constexpr float kTie = 0.55f;    // the ribbon goes on
constexpr float kUntie = 0.95f;  // and comes off
constexpr float kPi = 3.14159265f;
const nxui::Color kSatin{0.89f, 0.16f, 0.26f, 1.f}, kShade{0.60f, 0.07f, 0.16f, 1.f}, kShine{1.f, 0.55f, 0.58f, 1.f};

float part(float t, float from, float to) { return std::clamp((t - from) / (to - from), 0.f, 1.f); }
float ease(float t) { return t * t * (3.f - 2.f * t); }
} // namespace

bool CardsHomeActivity::hasGift(std::uint64_t id) const {
    const auto& g = m_core.config().cards.gifts;
    return id != 0 && std::find(g.begin(), g.end(), id) != g.end();
}

void CardsHomeActivity::tieGift(std::uint64_t id) {
    if (id == 0 || hasGift(id))
        return;
    auto& g = m_core.config().cards.gifts;
    g.push_back(id);
    if (g.size() > 60) // never opened, or deleted since
        g.erase(g.begin());
    m_configSaveDirty = true;
    m_giftTied = id;
    m_giftTiedAt = m_time;
}

void CardsHomeActivity::forgetGift(std::uint64_t id) {
    if (!hasGift(id))
        return;
    std::erase(m_core.config().cards.gifts, id);
    m_configSaveDirty = true;
}

bool CardsHomeActivity::openGift(std::uint64_t id) {
    if (id != 0 && id == m_giftOpen && m_time - m_giftOpenAt < 0.6f)
        return true; // still coming off
    if (!hasGift(id) || transferOnCard(id))
        return false;
    forgetGift(id);
    m_giftOpen = id;
    m_giftOpenAt = m_time;
    m_audio.playSfx(Sfx::GiftOpen);
    return true;
}

// The card gives a small jump as the ribbon lets go (the only bounce in the
// HOME, asked for this).
nxui::Rect CardsHomeActivity::giftRect(std::uint64_t id, const nxui::Rect& card) const {
    if (id == 0 || id != m_giftOpen)
        return card;
    const float t = part(m_time - m_giftOpenAt, 0.24f, 0.86f);
    if (t <= 0.f || t >= 1.f)
        return card;
    const float s = 1.f + 0.11f * std::sin(t * 2.5f * kPi) * (1.f - t) * (1.f - t);
    return {card.x + card.width * (1.f - s) * 0.5f, card.y + card.height * (1.f - s) * 0.5f, card.width * s, card.height * s};
}

void CardsHomeActivity::drawGift(nxui::Renderer& ren, std::uint64_t id, const nxui::Rect& card) {
    const float off = id != 0 && id == m_giftOpen ? m_time - m_giftOpenAt : 100.f;
    const bool leaving = off < kUntie;
    if (!leaving && !hasGift(id))
        return;
    const float on = id == m_giftTied ? part(m_time - m_giftTiedAt, 0.f, kTie) : 1.f;
    const float w = card.width, band = 0.12f * w;
    const nxui::Vec2 c{card.x + 0.70f * w, card.y + 0.31f * card.height}; // where they cross
    const float laid = nxui::Easing::outCubic(part(on, 0.f, 0.65f)), away = leaving ? ease(part(off, 0.20f, 0.62f)) : 0.f;

    // The two bands, inside the card. They come from the knot, and leave each
    // half by its own side.
    if (laid > 0.f && away < 1.f) {
        ren.pushClipRect(card);
        const auto strip = [&](const nxui::Rect& r, bool down) {
            const float line = std::max(1.f, 0.012f * w), in = 0.16f * band;
            ren.drawRect(down ? nxui::Rect{r.x + 0.02f * w, r.y, r.width, r.height} : nxui::Rect{r.x, r.y + 0.02f * w, r.width, r.height},
                         {0.f, 0.f, 0.f, 0.28f});
            ren.drawRect(r, kSatin);
            for (const float at : {in, band - in - line})
                ren.drawRect(down ? nxui::Rect{r.x + at, r.y, line, r.height} : nxui::Rect{r.x, r.y + at, r.width, line},
                             kShine.withAlpha(0.55f));
        };
        const float up = (c.y - card.y) * laid, dn = (card.bottom() - c.y) * laid;
        const float lf = (c.x - card.x) * laid, rt = (card.right() - c.x) * laid;
        const float goV = away * card.height, goH = away * w;
        if (up - goV > 0.f) strip({c.x - band * 0.5f, c.y - up - goV, band, up}, true);
        if (dn - goV > 0.f || away <= 0.f) strip({c.x - band * 0.5f, c.y + goV, band, dn}, true);
        strip({c.x - lf - goH, c.y - band * 0.5f, lf, band}, false);
        strip({c.x + goH, c.y - band * 0.5f, rt, band}, false);
        ren.popClipRect();
    }

    // The bow: two loops and two ends, a line of round strokes each. Pulled,
    // the loops go into the knot while the ends grow.
    const float tied = nxui::Easing::outCubic(part(on, 0.45f, 1.f));
    const float loop = tied * (leaving ? 1.f - ease(part(off, 0.f, 0.26f)) : 1.f);
    const float tail = tied * (leaving ? (1.f + 0.7f * part(off, 0.f, 0.24f)) * (1.f - ease(part(off, 0.24f, 0.42f))) : 1.f);
    const float thick = 0.040f * w;
    const int steps = w > 130.f ? 26 : 18;
    for (int pass = 0; pass < 3; ++pass) { // its edge, itself, its light
        const float rad = pass == 0 ? thick + std::max(1.f, 0.010f * w) : pass == 1 ? thick : thick * 0.26f;
        const nxui::Color ink = pass == 0 ? kShade : pass == 1 ? kSatin : kShine;
        const int n = pass == 2 ? steps * 5 / 2 : steps; // thinner: closer together, or it reads as beads
        for (int side = -1; side <= 1; side += 2) {
            const float s = static_cast<float>(side);
            if (tail > 0.02f)
                for (int i = 0; i <= n / 2; ++i) {
                    const float u = static_cast<float>(i) / static_cast<float>(n / 2);
                    const nxui::Vec2 p{c.x + s * tail * w * (0.05f + 0.10f * u + 0.03f * std::sin(u * kPi)), c.y + tail * w * 0.25f * u};
                    ren.drawCircle(p, rad * (pass == 2 ? 0.8f : 0.72f + 0.28f * u), ink, 12);
                }
            if (loop > 0.02f)
                for (int i = 0; i <= n; ++i) {
                    const float u = static_cast<float>(i) / static_cast<float>(n) * 2.f * kPi;
                    const float x = 0.5f * (1.f - std::cos(u)), y = 0.5f * std::sin(u) * x; // a drop, from the knot
                    const float lx = loop * w * 0.235f * x, ly = loop * w * 0.30f * y;
                    // Turned a little upwards.
                    ren.drawCircle({c.x + s * (lx * 0.90f + ly * 0.42f), c.y - lx * 0.42f + ly * 0.90f}, rad * (0.62f + 0.38f * x), ink, 12);
                }
        }
        const float knot = tied * (leaving ? 1.f - ease(part(off, 0.18f, 0.32f)) : 1.f);
        if (knot > 0.02f) {
            const float k = (pass == 0 ? 0.062f : pass == 1 ? 0.052f : 0.018f) * w * knot;
            ren.drawRoundedRect({c.x - k, c.y - k * 1.1f - (pass == 2 ? 0.018f * w : 0.f), k * 2.f, k * 2.2f}, ink, k * 0.7f);
        }
    }

    // A few sparks as it lets go.
    if (leaving && off > 0.22f) {
        const float t = part(off, 0.22f, kUntie), e = 1.f - (1.f - t) * (1.f - t);
        for (int i = 0; i < 14; ++i) {
            const float ang = 2.f * kPi * static_cast<float>(i) / 14.f + 0.35f * static_cast<float>(i % 3);
            const float far = w * (0.34f + 0.13f * static_cast<float>(i % 4));
            const nxui::Color ink = i % 3 == 0 ? CardsChrome::kWhite : i % 3 == 1 ? nxui::Color(1.f, 0.80f, 0.32f, 1.f) : kShine;
            ren.drawCircle({c.x + std::cos(ang) * far * e, c.y + std::sin(ang) * far * e + 0.16f * w * t * t},
                           (0.022f + 0.008f * static_cast<float>(i % 3)) * w * (1.f - t), ink.withAlpha(1.f - t * t), 12);
        }
    }
}

#endif

} // namespace cards
