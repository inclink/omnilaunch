// What arrives from another console waits with a ribbon on its card until it is
// opened for the first time: A unties it, the next A opens it as always.

#include "cards/CardsHomeActivity.hpp"
#include "home/HomeCore.hpp"
#include <nxui/core/Animation.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

namespace cards {

#ifdef SWITCHU_MENU

namespace {
constexpr float kTie = 1.05f;    // the ribbon goes on
constexpr float kUntie = 1.35f;  // and comes off
constexpr float kLetGo = 0.26f;  // pulled until here; then it lets go
constexpr float kPi = 3.14159265f;
const nxui::Color kSatin{0.86f, 0.12f, 0.24f, 1.f}, kShade{0.52f, 0.04f, 0.14f, 1.f}, kShine{1.f, 0.56f, 0.60f, 1.f};

float part(float t, float from, float to) { return std::clamp((t - from) / (to - from), 0.f, 1.f); }
float ease(float t) { return t * t * (3.f - 2.f * t); }
// A little past its place and back: the bow is the one thing that may (asked for).
float spring(float t) { const float u = t - 1.f; return 1.f + 2.4f * u * u * u + 1.4f * u * u; }

nxui::Color blend(const nxui::Color& a, const nxui::Color& b, float k) {
    k = std::clamp(k, 0.f, 1.f);
    return {a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k, a.a + (b.a - a.a) * k};
}

// A satin ribbon along a line: dark at its edges, lit along the middle, with
// soft borders. All its triangles go in one draw.
class Ribbon {
public:
    struct Node { nxui::Vec2 at; float half; float light; float a; };
    void begin() { m_line.clear(); }
    void add(nxui::Vec2 at, float half, float light = 0.f, float a = 1.f) { m_line.push_back({at, half, light, a}); }
    /// `notch`: how far the edges go past the middle at the end (a swallowtail).
    void end(float notch = 0.f) {
        const int n = static_cast<int>(m_line.size());
        if (n < 2) return;
        constexpr int kLanes = 7;
        static constexpr float kAt[kLanes] = {-1.f, -1.f, -0.62f, 0.08f, 0.62f, 1.f, 1.f};
        nxui::Vec2 before[kLanes];
        nxui::Color inkBefore[kLanes];
        for (int i = 0; i < n; ++i) {
            const Node& at = m_line[static_cast<std::size_t>(i)];
            const nxui::Vec2 p = m_line[static_cast<std::size_t>(std::max(0, i - 1))].at, q = m_line[static_cast<std::size_t>(std::min(n - 1, i + 1))].at;
            float dx = q.x - p.x, dy = q.y - p.y;
            const float len = std::max(0.001f, std::sqrt(dx * dx + dy * dy));
            dx /= len;
            dy /= len;
            nxui::Vec2 now[kLanes];
            nxui::Color ink[kLanes];
            for (int l = 0; l < kLanes; ++l) {
                const float off = kAt[l] * at.half + (l == 0 ? -1.1f : l == kLanes - 1 ? 1.1f : 0.f);
                const float past = i == n - 1 ? notch * std::abs(kAt[l]) : 0.f;
                now[l] = {at.at.x - dy * off + dx * past, at.at.y + dx * off + dy * past};
                const float middle = 1.f - std::abs(kAt[l] - 0.08f);
                nxui::Color c = blend(kShade, kSatin, 0.35f + 1.1f * middle + 0.5f * at.light);
                c = blend(c, kShine, std::max(0.f, middle - 0.45f) * (0.55f + 0.9f * at.light));
                ink[l] = c.withAlpha(l == 0 || l == kLanes - 1 ? 0.f : at.a);
            }
            if (i > 0)
                for (int l = 0; l + 1 < kLanes; ++l) {
                    put(before[l], inkBefore[l]); put(before[l + 1], inkBefore[l + 1]); put(now[l], ink[l]);
                    put(before[l + 1], inkBefore[l + 1]); put(now[l + 1], ink[l + 1]); put(now[l], ink[l]);
                }
            std::copy(now, now + kLanes, before);
            std::copy(ink, ink + kLanes, inkBefore);
        }
    }
    void triangle(nxui::Vec2 a, nxui::Vec2 b, nxui::Vec2 c, const nxui::Color& ink) { put(a, ink); put(b, ink); put(c, ink); }
    void draw(nxui::Renderer& ren) {
        if (!m_points.empty()) ren.drawMesh(m_points.data(), m_inks.data(), static_cast<int>(m_points.size()));
        m_points.clear();
        m_inks.clear();
    }
private:
    void put(nxui::Vec2 p, const nxui::Color& c) { m_points.push_back(p); m_inks.push_back(c); }
    std::vector<Node> m_line;
    std::vector<nxui::Vec2> m_points;
    std::vector<nxui::Color> m_inks;
};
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

// The card gathers itself while the ends are pulled and gives a small jump as
// the ribbon lets go (the only bounce in the HOME, asked for this).
nxui::Rect CardsHomeActivity::giftRect(std::uint64_t id, const nxui::Rect& card) const {
    if (id == 0 || id != m_giftOpen)
        return card;
    const float off = m_time - m_giftOpenAt;
    if (off <= 0.f || off >= 1.1f)
        return card;
    float s = 1.f - 0.045f * ease(part(off, 0.f, kLetGo));
    if (off > kLetGo) {
        const float t = part(off, kLetGo, 1.1f);
        s = 1.f + (0.12f * std::sin(t * 2.5f * kPi) - 0.045f * std::cos(t * 2.5f * kPi)) * (1.f - t) * (1.f - t);
    }
    return {card.x + card.width * (1.f - s) * 0.5f, card.y + card.height * (1.f - s) * 0.5f, card.width * s, card.height * s};
}

void CardsHomeActivity::drawGift(nxui::Renderer& ren, std::uint64_t id, const nxui::Rect& card) {
    const float off = id != 0 && id == m_giftOpen ? m_time - m_giftOpenAt : 100.f;
    const bool leaving = off < kUntie;
    if (!leaving && !hasGift(id))
        return;
    const float on = id == m_giftTied ? m_time - m_giftTiedAt : 100.f; // seconds since it was tied
    const float w = card.width, half = 0.058f * w;
    const nxui::Vec2 c{card.x + 0.70f * w, card.y + 0.31f * card.height}; // where they cross
    static Ribbon satin; // its lists are kept: nothing is allocated per frame

    // A light that runs along it now and then, and once as soon as it is tied.
    const float run = on < 3.f ? part(on, 0.85f, 1.65f) : std::min(1.f, std::fmod(m_time + static_cast<float>(id % 7) * 0.6f, 5.2f) / 1.1f);
    const auto lit = [&](float x, float y) {
        if (run <= 0.f || run >= 1.f || leaving) return 0.f;
        const float d = ((x - card.x) + (y - card.y)) / (2.f * w) - (-0.15f + 1.3f * run);
        return std::max(0.f, 1.f - std::abs(d) * 9.f);
    };

    // The two bands: one runs down the card and then the other across it. Let
    // go, each half slips off by its own side, waving as it goes.
    const float down = nxui::Easing::outCubic(part(on, 0.f, 0.36f)), across = nxui::Easing::outCubic(part(on, 0.20f, 0.56f));
    const float away = leaving ? part(off, kLetGo, 0.95f) : 0.f;
    if (away < 1.f) {
        ren.pushClipRect(card.expanded(leaving && away > 0.f ? 0.45f * w : 0.f));
        const auto band = [&](nxui::Vec2 from, nxui::Vec2 to, int seed) { // from the knot outwards
            const float dx = to.x - from.x, dy = to.y - from.y, len = std::sqrt(dx * dx + dy * dy);
            if (len < 1.f) return;
            const float ux = dx / len, uy = dy / len;
            const float t = std::max(0.f, away - 0.04f * static_cast<float>(seed)), go = t * t * (0.9f + 0.25f * static_cast<float>(seed % 2)) * w;
            const float wave = 0.10f * w * std::sin(std::min(1.f, t * 1.6f) * kPi * 0.5f);
            const int n = t > 0.f ? 12 : 8;
            const float a = 1.f - ease(part(t, 0.45f, 0.95f));
            for (int shadow = t > 0.f ? 0 : 1; shadow >= 0; --shadow) {
                if (shadow) {
                    ren.drawRect({std::min(from.x, to.x) - (uy != 0.f ? half : 0.f) + 0.018f * w, std::min(from.y, to.y) - (ux != 0.f ? half : 0.f) + 0.018f * w,
                                  uy != 0.f ? half * 2.f : std::abs(dx), ux != 0.f ? half * 2.f : std::abs(dy)}, {0.f, 0.f, 0.f, 0.26f});
                    continue;
                }
                satin.begin();
                for (int i = 0; i <= n; ++i) {
                    const float u = static_cast<float>(i) / static_cast<float>(n);
                    const float side = wave * std::sin(u * 5.2f + t * 9.f + static_cast<float>(seed)) * (0.35f + 0.65f * (1.f - u));
                    const nxui::Vec2 p{from.x + ux * (go + len * u) - uy * side, from.y + uy * (go + len * u) + ux * side + 0.30f * w * t * t};
                    satin.add(p, half * (1.f - 0.25f * t * std::abs(std::sin(u * 4.f + t * 7.f))),
                              lit(p.x, p.y) + (t > 0.f ? 0.5f * std::sin(u * 6.f + t * 10.f) : 0.f), a);
                }
                satin.end();
                satin.draw(ren);
            }
        };
        const float top = card.y, low = card.y + card.height * down, left = card.x, right = card.x + w * across;
        if (down > 0.f) {
            band({c.x, std::min(c.y, low)}, {c.x, top}, 0);
            if (low > c.y) band({c.x, c.y}, {c.x, low}, 1);
        }
        if (across > 0.f) {
            band({std::min(c.x, right), c.y}, {left, c.y}, 2);
            if (right > c.x) band({c.x, c.y}, {right, c.y}, 3);
        }
        ren.popClipRect();
    }

    // The bow. Tied, its loops open and the ends fall into place; then it
    // breathes and the ends sway a little. Pulled, the loops run into the knot
    // while the ends grow, and what is left drops.
    const float open = on < 3.f ? spring(part(on, 0.46f, 0.92f)) * (on > 0.46f ? 1.f : 0.f) : 1.f;
    const float pull = leaving ? ease(part(off, 0.f, kLetGo)) : 0.f, fall = leaving ? part(off, kLetGo, 0.80f) : 0.f;
    const float breath = leaving ? 1.f : 1.f + 0.022f * std::sin(m_time * 1.9f + static_cast<float>(id % 5));
    const float loop = open * breath * (1.f - pull), tail = open * (1.f + 0.75f * pull);
    const float gone = 1.f - ease(fall), drop = 0.42f * w * fall * fall;
    // Just tied, the ends swing until they rest.
    const float swing = 0.020f * std::sin(m_time * 1.5f) + (on < 3.f ? 0.10f * std::exp(-3.2f * std::max(0.f, on - 0.6f)) * std::sin((on - 0.6f) * 11.f) : 0.f);
    const int steps = w > 130.f ? 22 : 14;
    if (open > 0.02f && gone > 0.01f) {
        const nxui::Vec2 k{c.x, c.y + drop};
        // What it casts on the card.
        if (!leaving)
            for (int side = -1; side <= 1; side += 2)
                ren.drawCircle({k.x + static_cast<float>(side) * 0.12f * w * loop + 0.015f * w, k.y - 0.03f * w}, 0.095f * w * loop, {0.f, 0.f, 0.f, 0.13f}, 24);
        for (int side = -1; side <= 1; side += 2) {
            const float s = static_cast<float>(side);
            // The end: it leaves the knot, opens out and is cut in a V.
            satin.begin();
            const int n = steps / 2;
            for (int i = 0; i <= n; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(n);
                const float sway = (swing * s * 0.5f + swing * 0.8f) * u * u * w;
                const nxui::Vec2 p{k.x + s * tail * w * (0.02f + 0.13f * u + 0.035f * std::sin(u * kPi) - 0.05f * pull * u) + sway,
                                   k.y + tail * w * (0.02f + 0.25f * u)};
                satin.add(p, w * (0.022f + 0.026f * u) * std::min(1.f, tail), 0.25f * std::sin(u * 5.f + 1.f) + lit(p.x, p.y), gone);
            }
            satin.end(0.035f * w * std::min(1.f, tail));
            // The loop: the far side first, darker, then the near one over it.
            if (loop > 0.02f) {
                const auto at = [&](float u) { // 0..1 round a drop that starts and ends in the knot
                    const float r = u * 2.f * kPi, x = 0.5f * (1.f - std::cos(r)), y = 0.5f * std::sin(r) * std::sqrt(std::max(0.f, x));
                    const float lx = loop * w * 0.250f * x, ly = loop * w * 0.215f * y;
                    const float lift = 0.40f + 0.25f * swing * s;
                    return nxui::Vec2{k.x + s * (lx * 0.92f + ly * lift), k.y - lx * lift + ly * 0.92f};
                };
                for (int near = 0; near < 2; ++near) {
                    satin.begin();
                    for (int i = 0; i <= steps; ++i) {
                        const float u = static_cast<float>(i) / static_cast<float>(steps);
                        const float round = near ? 0.5f + 0.5f * u : 0.5f * (1.f - u);
                        const float x = 0.5f * (1.f - std::cos(round * 2.f * kPi));
                        const nxui::Vec2 p = at(round);
                        satin.add(p, w * (0.016f + 0.026f * x) * std::min(1.f, loop + 0.2f), (near ? 0.35f * std::sin(u * kPi) : -0.75f) + lit(p.x, p.y), gone);
                    }
                    satin.end();
                }
            }
        }
        // The knot over all of it.
        const float kn = 0.050f * w * std::min(1.f, open) * (1.f - 0.25f * pull);
        satin.begin();
        for (int i = 0; i <= 6; ++i) {
            const float u = static_cast<float>(i) / 6.f;
            satin.add({k.x, k.y + kn * 1.15f * (2.f * u - 1.f)}, kn * (0.86f + 0.14f * std::sin(u * kPi)), 0.45f * std::sin(u * kPi) + lit(k.x, k.y), gone);
        }
        satin.end();
        satin.draw(ren);
    }
    if (!leaving || off < kLetGo)
        return;

    // It lets go: a flash where the knot was, a ring round the card, and bits
    // of paper that turn as they fall.
    const float t = off - kLetGo;
    if (const float f = 1.f - part(t, 0.f, 0.34f); f > 0.f)
        for (int i = 0; i < 5; ++i)
            ren.drawCircle(c, w * (0.07f + 0.075f * static_cast<float>(i)) * (1.2f - 0.5f * f), {1.f, 0.93f, 0.80f, 0.17f * f}, 28);
    if (const float r = part(t, 0.02f, 0.62f); r > 0.f && r < 1.f) {
        const float grow = 4.f + 0.26f * w * nxui::Easing::outCubic(r);
        ren.drawRoundedRectOutline(card.expanded(grow), {1.f, 0.90f, 0.78f, 0.70f * (1.f - r) * (1.f - r)}, layout::kCardRadius + grow, 3.f - 2.f * r);
    }
    static const nxui::Color kPaper[5] = {{1.f, 0.80f, 0.32f, 1.f}, {1.f, 1.f, 1.f, 1.f}, {1.f, 0.42f, 0.50f, 1.f}, {0.45f, 0.78f, 1.f, 1.f}, {0.62f, 0.90f, 0.55f, 1.f}};
    const float life = kUntie - kLetGo, a = 1.f - ease(part(t, 0.55f * life, life));
    for (int i = 0; i < 26; ++i) {
        // Fixed but uneven: a golden-angle fan, faster ones further out.
        const float ang = 2.39996f * static_cast<float>(i) - 0.4f, speed = w * (0.55f + 1.75f * static_cast<float>((i * 7) % 11) / 10.f);
        const float slow = (1.f - std::exp(-3.6f * t)) / 3.6f; // the air holds them
        const nxui::Vec2 p{c.x + std::cos(ang) * speed * slow, c.y + (std::sin(ang) * speed - 0.55f * w) * slow + 0.62f * w * t * t};
        const float spin = t * (6.f + static_cast<float>(i % 5) * 1.7f) * (i % 2 ? 1.f : -1.f) + static_cast<float>(i);
        const float side = w * (0.020f + 0.006f * static_cast<float>(i % 3)), turn = 0.35f + 0.65f * std::abs(std::cos(spin * 1.3f)); // seen edge on, thinner
        const nxui::Color ink = blend(kPaper[i % 5], {1.f, 1.f, 1.f, 1.f}, 0.35f * std::max(0.f, std::sin(spin))).withAlpha(a);
        if (i % 4 == 3) {
            ren.drawCircle(p, side * 0.8f, ink, 12);
            continue;
        }
        const float cs = std::cos(spin), sn = std::sin(spin), lx = side * (i % 3 == 0 ? 1.9f : 1.2f), ly = side * turn;
        const auto corner = [&](float x, float y) { return nxui::Vec2{p.x + x * cs - y * sn, p.y + x * sn + y * cs}; };
        const nxui::Vec2 q0 = corner(-lx, -ly), q1 = corner(lx, -ly), q2 = corner(lx, ly), q3 = corner(-lx, ly);
        satin.triangle(q0, q1, q2, ink);
        satin.triangle(q0, q2, q3, ink);
    }
    satin.draw(ren);
}

#endif

} // namespace cards
