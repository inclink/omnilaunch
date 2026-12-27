#include "cards/CardsScenes.hpp"
#include "cards/CardsSceneMesh.hpp"

// "Ciudad" (3.1): a city at night, in the rain. Three rows of buildings go by at
// their own pace, with lit windows and neon signs, over a street that mirrors
// them; now and then something flies across.

namespace cards::scene {
namespace {

constexpr float kGround = 566.f;

const Color kNeon[] = {{1.f, 0.18f, 0.62f, 1.f}, {0.10f, 0.88f, 1.f, 1.f}, {0.66f, 0.30f, 1.f, 1.f}, {1.f, 0.56f, 0.20f, 1.f}, {0.22f, 1.f, 0.72f, 1.f}};

struct Row {
    float pace, wide, low, high; // how fast it goes by; width of a plot; heights
    Color body, foot, window;
    bool windows, signs;
    unsigned seed;
};

// One row of buildings. `mirror`: upside down in the street, dimmer.
void buildings(Mesh& m, const Row& r, const Look& l, bool mirror) {
    const float shift = l.travel * r.pace + l.time * r.pace * 0.12f;
    const int first = static_cast<int>(std::floor(shift / r.wide)) - 1, count = static_cast<int>(kW / r.wide) + 4;
    const auto at = [mirror](float up) { return mirror ? kGround + up * 0.62f : kGround - up; };
    const float dim = mirror ? 0.40f : 1.f;
    for (int n = first; n < first + count; ++n) {
        Dice d(static_cast<unsigned>(n + 40000) * 31u + r.seed);
        const float x0 = static_cast<float>(n) * r.wide - shift + d() * r.wide * 0.10f, w = r.wide * (0.78f + 0.30f * d());
        const float tall = r.low + (r.high - r.low) * d() * d() + (d() > 0.86f ? 50.f : 0.f);
        const float x1 = x0 + w;
        if (x1 < -30.f || x0 > kW + 30.f) continue;
        const Color top = r.body.withAlpha(mirror ? 0.75f : 1.f), foot = mirror ? r.body.withAlpha(0.f) : r.foot;
        if (mirror) m.rect(x0, at(0.f), x1, at(tall), r.foot.withAlpha(0.75f), foot);
        else m.rect(x0, at(tall), x1, at(0.f), top, foot);
        const float kind = d();
        const Color& neon = kNeon[static_cast<int>(d() * 4.99f)];
        if (!mirror) {
            const Color rim = neon.withAlpha(r.signs ? 0.42f : 0.20f);
            m.line({x0, at(tall)}, {x1, at(tall)}, 1.2f, 1.2f, rim, rim);
            if (kind > 0.55f) { // a mast, with a red light that blinks
                const float ax = x0 + w * (0.3f + 0.4f * d()), up = 22.f + 34.f * d();
                m.line({ax, at(tall)}, {ax, at(tall + up)}, 1.4f, 0.8f, top, top);
                const float on = std::fmod(l.time * 0.7f + d(), 1.f) < 0.5f ? 1.f : 0.15f;
                m.dot({ax, at(tall + up)}, 6.f, {1.f, 0.20f, 0.24f, 0.85f * on});
            }
        }
        if (r.windows && !mirror) {
            const int across = std::max(2, static_cast<int>(w / 17.f)), down = std::min(12, static_cast<int>((tall - 24.f) / 21.f));
            const float step = (w - 14.f) / static_cast<float>(across);
            for (int j = 0; j < down; ++j)
                for (int i = 0; i < across; ++i) {
                    const float on = d(), slow = d();
                    if (on > 0.40f) continue;
                    // Someone turns a light on or off now and then.
                    const float k = slow > 0.90f ? 0.5f + 0.5f * std::tanh(6.f * std::sin(l.time * 0.23f + on * 60.f)) : 1.f;
                    const float wx = x0 + 9.f + step * static_cast<float>(i), wy = at(tall) + 13.f + 21.f * static_cast<float>(j);
                    const Color c = (slow < 0.16f ? neon : r.window).withAlpha((0.42f + 0.55f * d()) * k);
                    m.rect(wx, wy, wx + step - 5.f, wy + 9.f, c, c.withAlpha(c.a * 0.72f));
                }
        }
        if (r.signs && kind < 0.62f) { // a sign: a bright tube down its side, or across
            const float beat = 0.72f + 0.28f * l.bass, flick = d() > 0.80f && std::fmod(l.time * 1.7f + d() * 9.f, 5.f) < 0.18f ? 0.25f : 1.f;
            const Color c = neon.withAlpha(beat * flick * dim), soft = neon.withAlpha(0.30f * beat * flick * dim);
            if (kind < 0.36f) {
                const float sx = x0 + w * (d() < 0.5f ? 0.12f : 0.88f), y0 = at(tall * 0.86f), y1 = at(tall * (0.36f + 0.2f * d()));
                m.line({sx, y0}, {sx, y1}, 17.f, 17.f, soft, soft);
                m.line({sx, y0}, {sx, y1}, 3.2f, 3.2f, c, c);
            } else {
                const float sy = at(tall * 0.80f), a0 = x0 + w * 0.18f, a1 = x0 + w * 0.82f;
                m.line({a0, sy}, {a1, sy}, 17.f, 17.f, soft, soft);
                m.line({a0, sy}, {a1, sy}, 3.4f, 3.4f, c, c);
                m.line({a0, sy + 9.f}, {a0 + (a1 - a0) * 0.62f, sy + 9.f}, 1.8f, 1.8f, c, c);
            }
        }
    }
}

} // namespace

void drawCity(nxui::Renderer& ren, const Look& l, float a) {
    if (a <= 0.f) return;
    Mesh m(ren, a);
    m.band(0.f, 200.f, {0.012f, 0.012f, 0.050f, 1.f}, {0.050f, 0.024f, 0.120f, 1.f});
    m.band(200.f, 400.f, {0.050f, 0.024f, 0.120f, 1.f}, {0.190f, 0.045f, 0.250f, 1.f});
    m.band(400.f, kGround, {0.190f, 0.045f, 0.250f, 1.f}, {0.520f, 0.100f, 0.420f, 1.f});
    Dice next(17u);
    for (int i = 0; i < 40; ++i) {
        const float x = next() * kW, y = next() * 210.f, k = 0.5f + 0.5f * std::sin(l.time * (0.4f + next()) + next() * 6.f);
        m.dot({x, y}, 1.4f + 1.2f * next(), {0.86f, 0.88f, 1.f, (0.18f + 0.40f * k) * (1.f - y / 260.f)});
    }
    shootingStars(m, l.time, 6.f, 200.f, {0.85f, 0.94f, 1.f, 1.f});
    // A big moon behind the towers.
    m.glow({930.f, 214.f}, 330.f, 300.f, {0.52f, 0.30f, 1.f, 0.30f + 0.12f * l.bass});
    m.glow({930.f, 214.f}, 132.f, 132.f, {0.80f, 0.62f, 1.f, 0.55f});
    for (float y = -86.f; y < 86.f; y += 4.f) { // whole, brighter at the top
        const float h0 = std::sqrt(std::max(0.f, 86.f * 86.f - y * y)), h1 = std::sqrt(std::max(0.f, 86.f * 86.f - (y + 4.f) * (y + 4.f)));
        const Color c0 = mix({1.f, 0.95f, 1.f, 1.f}, {0.80f, 0.50f, 0.98f, 1.f}, (y + 86.f) / 172.f), c1 = mix({1.f, 0.95f, 1.f, 1.f}, {0.80f, 0.50f, 0.98f, 1.f}, (y + 90.f) / 172.f);
        m.quad({930.f - h0, 214.f + y}, {930.f + h0, 214.f + y}, {930.f + h1, 218.f + y}, {930.f - h1, 218.f + y}, c0, c0, c1, c1);
        for (const float s : {-1.f, 1.f})
            m.quad({930.f + s * h0, 214.f + y}, {930.f + s * (h0 + 1.8f), 214.f + y}, {930.f + s * (h1 + 1.8f), 218.f + y}, {930.f + s * h1, 218.f + y}, c0, c0.withAlpha(0.f), c1.withAlpha(0.f), c1);
    }

    const Row far{9.f, 74.f, 170.f, 420.f, {0.150f, 0.062f, 0.270f, 1.f}, {0.420f, 0.090f, 0.380f, 1.f}, {}, false, false, 11u};
    const Row half{20.f, 104.f, 130.f, 380.f, {0.070f, 0.042f, 0.165f, 1.f}, {0.200f, 0.056f, 0.250f, 1.f}, {1.f, 0.80f, 0.56f, 1.f}, true, true, 23u};
    const Row near{40.f, 172.f, 70.f, 270.f, {0.022f, 0.020f, 0.064f, 1.f}, {0.050f, 0.026f, 0.100f, 1.f}, {0.62f, 0.86f, 1.f, 1.f}, true, true, 47u};
    buildings(m, far, l, false);
    buildings(m, half, l, false);
    for (int i = 0; i < 4; ++i) { // what flies between the rows: a light with its trail
        const float every = 9.f + 2.7f * static_cast<float>(i), own = l.time + 3.1f * static_cast<float>(i), turn = std::floor(own / every);
        Dice d(static_cast<unsigned>(turn) * 13u + static_cast<unsigned>(i));
        const float k = (own - turn * every) / (5.f + 2.f * d()), side = d() < 0.5f ? 1.f : -1.f, y = 190.f + 150.f * d();
        if (k >= 1.f) continue;
        const float x = side > 0.f ? -80.f + 1440.f * k : 1360.f - 1440.f * k;
        const Color c = i % 2 ? Color{1.f, 0.34f, 0.44f, 0.85f} : Color{0.70f, 0.95f, 1.f, 0.85f};
        m.line({x - side * 58.f, y}, {x, y}, 0.6f, 2.2f, c.withAlpha(0.f), c);
        m.dot({x, y}, 8.f, c);
    }
    buildings(m, near, l, false);

    // The street, wet: the city upside down, and lines of light on it.
    m.band(kGround, 624.f, {0.170f, 0.040f, 0.230f, 1.f}, {0.060f, 0.022f, 0.120f, 1.f});
    m.band(624.f, kH, {0.060f, 0.022f, 0.120f, 1.f}, {0.014f, 0.008f, 0.040f, 1.f});
    m.glow({930.f, kGround}, 240.f, 150.f, {0.60f, 0.42f, 1.f, 0.20f + 0.10f * l.bass});
    buildings(m, near, l, true);
    for (int i = 0; i < 30; ++i) {
        const float k = static_cast<float>(i) / 29.f, y = kGround + 5.f + 146.f * k * k, x = next() * kW, w = 30.f + 150.f * next() * (0.4f + k);
        const float on = 0.5f + 0.5f * std::sin(l.time * (0.6f + next()) + next() * 6.f);
        const Color c = kNeon[static_cast<int>(next() * 4.99f)].withAlpha((0.10f + 0.22f * on) * (1.f - 0.5f * k)), o = c.withAlpha(0.f);
        m.line({x - w, y}, {x, y}, 0.8f, 1.2f + 1.6f * k, o, c);
        m.line({x, y}, {x + w, y}, 1.2f + 1.6f * k, 0.8f, c, o);
    }
    const Color edge{1.f, 0.42f, 0.86f, 0.55f + 0.30f * l.bass};
    m.line({0.f, kGround}, {kW, kGround}, 7.f, 7.f, edge.withAlpha(0.20f), edge.withAlpha(0.20f));
    m.line({0.f, kGround}, {kW, kGround}, 1.3f, 1.3f, edge, edge);
    // The rain.
    for (int i = 0; i < 88; ++i) {
        const float speed = 620.f + 420.f * next(), len = 16.f + 20.f * next(), x0 = next() * (kW + 160.f), from = next() * 800.f;
        const float y = std::fmod(from + l.time * speed, 800.f) - 40.f, x = x0 - y * 0.14f;
        const Color c{0.72f, 0.80f, 1.f, 0.14f + 0.18f * next()};
        m.line({x + len * 0.14f, y - len}, {x, y}, 0.6f, 0.9f, c.withAlpha(0.f), c);
    }
}

} // namespace cards::scene
