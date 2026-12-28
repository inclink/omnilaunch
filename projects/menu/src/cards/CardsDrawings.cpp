#include "cards/CardsDrawings.hpp"
#include "cards/CardsPalette.hpp"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace cards::drawings {

namespace {
const nxui::Color kInk{0.10f, 0.11f, 0.15f, 1.f}, kScreen{0.30f, 0.45f, 0.80f, 1.f}, kGood{0.36f, 0.86f, 0.58f, 1.f};
constexpr float kPi = 3.14159265f;

nxui::Color white(float a) { return {1.f, 1.f, 1.f, a}; }

/// A drawing's own space: 360 x 200 around its centre, at its scale.
struct Room {
    Pen pen;
    float cx, cy, k;

    float x(float v) const { return cx + v * k; }
    float y(float v) const { return cy + v * k; }
    nxui::Rect box(float l, float t, float w, float h) const { return {x(l), y(t), w * k, h * k}; }
    void rounded(float l, float t, float w, float h, float round, const nxui::Color& c) const {
        pen.ren.drawRoundedRect(box(l, t, w, h), c.withAlpha(c.a * pen.alpha), round * k);
    }
    void outline(float l, float t, float w, float h, float round, const nxui::Color& c, float thick = 2.f) const {
        pen.ren.drawRoundedRectOutline(box(l, t, w, h), c.withAlpha(c.a * pen.alpha), round * k, std::max(1.f, thick * k));
    }
    void circle(float px, float py, float r, const nxui::Color& c) const { pen.ren.drawCircle({x(px), y(py)}, r * k, c.withAlpha(c.a * pen.alpha), 40); }
    void line(float x0, float y0, float x1, float y1, const nxui::Color& c, float thick) const {
        pen.ren.drawLine({x(x0), y(y0)}, {x(x1), y(y1)}, c.withAlpha(c.a * pen.alpha), thick * k);
    }
    void sign(const char* name, float px, float py, float size, const nxui::Color& c) const {
        pen.chrome.icon(pen.ren, name, x(px), y(py), size * k, c.withAlpha(c.a * pen.alpha));
    }
    void picture(const char* name, float px, float py, float tall, float a = 1.f) const { pen.chrome.iconWide(pen.ren, name, x(px), y(py), tall * k, white(a * pen.alpha)); }
    void game(float px, float py, float side, int kind, float a = 1.f) const {
        if (a > 0.f && side > 0.f) tile(pen, box(px - side * 0.5f, py - side * 0.5f, side, side), kind, a * pen.alpha);
    }
};

/// 0 to 1 of a part of something that goes round every `every` seconds.
float turn(float time, float every, float from, float lasts) { return ramp(std::fmod(time, every), from, lasts); }

void phone(const Room& r, float px, float py, float tall) {
    const float w = tall * 0.52f;
    r.rounded(px - w * 0.5f, py - tall * 0.5f, w, tall, tall * 0.09f, kInk);
    r.rounded(px - w * 0.5f + 4.f, py - tall * 0.5f + 4.f, w - 8.f, tall - 8.f, tall * 0.065f, kScreen);
    r.rounded(px - tall * 0.07f, py - tall * 0.5f + 7.f, tall * 0.14f, 3.f, 1.5f, kInk);
    r.outline(px - w * 0.5f, py - tall * 0.5f, w, tall, tall * 0.09f, white(0.45f));
}

/// Things that go from one place to the other in an arc, one after another.
void flight(const Room& r, float x0, float x1, float y, float high, float every, bool files) {
    for (int i = 0; i < 3; ++i) {
        const float p = std::fmod(r.pen.time / every + static_cast<float>(i) / 3.f, 1.f);
        const float ink = std::sin(p * kPi), px = mix(x0, x1, p), py = y - high * ink, a = std::min(1.f, ink * 2.4f);
        if (files) {
            r.rounded(px - 10.f, py - 12.f, 20.f, 24.f, 4.f, white(0.95f * a));
            for (int l = 0; l < 3; ++l) r.rounded(px - 6.f, py - 5.f + 5.f * static_cast<float>(l), l == 2 ? 7.f : 12.f, 2.f, 1.f, {0.36f, 0.42f, 0.56f, a});
        } else {
            r.game(px, py, 30.f, i * 3, a);
        }
    }
}

void drive(const Room& r, float px, float py, bool on) {
    r.rounded(px - 27.f, py - 42.f, 54.f, 84.f, 10.f, {0.18f, 0.21f, 0.30f, 1.f});
    r.outline(px - 27.f, py - 42.f, 54.f, 84.f, 10.f, white(0.5f));
    r.sign("usb", px, py - 8.f, 30.f, white(1.f));
    r.circle(px, py + 28.f, 3.5f, kGood.withAlpha(on ? 1.f : 0.35f));
}

void sceneCart(const Room& r) {
    const float in = turn(r.pen.time, 3.6f, 0.4f, 0.7f) * (1.f - turn(r.pen.time, 3.6f, 3.1f, 0.4f)), hit = std::sin(std::clamp((std::fmod(r.pen.time, 3.6f) - 1.1f) / 0.3f, 0.f, 1.f) * kPi);
    r.pen.ren.pushClipRect(r.box(-140.f, -110.f, 280.f, 88.f)); // it goes in behind the upper edge
    r.sign("gamecard", 44.f, mix(-76.f, 6.f, in), 62.f, white(1.f));
    r.pen.ren.popClipRect();
    r.picture("console", 0.f, 22.f + 5.f * hit, 96.f);
}

void scenePhone(const Room& r) {
    phone(r, -112.f, 4.f, 144.f);
    r.sign("download", -112.f, 6.f, 40.f, white(0.95f));
    r.picture("console", 76.f, 26.f, 80.f);
    flight(r, -86.f, 56.f, -14.f, 60.f, 2.7f, true);
}

void sceneConsoles(const Room& r) {
    r.picture("console", -92.f, 34.f, 72.f);
    r.picture("console", 92.f, 34.f, 72.f);
    flight(r, -92.f, 92.f, 0.f, 58.f, 2.9f, false);
}

void sceneDrive(const Room& r) {
    const float come = turn(r.pen.time, 5.f, 0.3f, 0.7f), away = turn(r.pen.time, 5.f, 4.5f, 0.4f), k = come * (1.f - away);
    r.line(8.f, 14.f, mix(100.f, 88.f, k), 14.f, white(0.6f * k), 5.f);
    r.picture("console", -56.f, 14.f, 86.f);
    drive(r, mix(142.f, 116.f, k), 14.f, k >= 1.f);
}

void sceneTv(const Room& r) {
    static const nxui::Color kTones[4][2] = {{{0.93f, 0.45f, 0.40f, 1.f}, {0.98f, 0.72f, 0.36f, 1.f}}, {{0.25f, 0.52f, 0.92f, 1.f}, {0.40f, 0.80f, 0.92f, 1.f}},
                                             {{0.32f, 0.66f, 0.44f, 1.f}, {0.70f, 0.86f, 0.42f, 1.f}}, {{0.52f, 0.38f, 0.88f, 1.f}, {0.92f, 0.52f, 0.80f, 1.f}}};
    const float at = r.pen.time / 1.8f, change = ramp(std::fmod(at, 1.f), 0.f, 0.22f);
    const int now = static_cast<int>(at) % 4, was = (now + 3) % 4;
    r.rounded(-116.f, -92.f, 232.f, 142.f, 14.f, kInk);
    const nxui::Rect in = r.box(-108.f, -84.f, 216.f, 126.f);
    const auto picture = [&](int c, float a) { r.pen.ren.drawGradientRect(in, kTones[c][0].withAlpha(a * r.pen.alpha), kTones[c][1].withAlpha(a * r.pen.alpha)); };
    picture(was, 1.f);
    picture(now, change);
    r.sign("play", 0.f, -21.f, 52.f, white(0.95f));
    r.outline(-116.f, -92.f, 232.f, 142.f, 14.f, white(0.4f));
    r.rounded(-34.f, 54.f, 68.f, 6.f, 3.f, white(0.5f));
    for (int i = 0; i < 4; ++i) { // the channels, and the one that is on
        const float px = -78.f + 52.f * static_cast<float>(i);
        r.rounded(px - 21.f, 70.f, 42.f, 24.f, 7.f, kTones[i][0].withAlpha(i == now ? 1.f : 0.45f));
        if (i == now) r.outline(px - 24.f, 67.f, 48.f, 30.f, 9.f, white(0.95f));
    }
}

void sceneMusic(const Room& r) {
    r.rounded(-140.f, -78.f, 132.f, 132.f, 18.f, {0.86f, 0.28f, 0.40f, 1.f});
    r.rounded(-140.f, -78.f, 132.f, 66.f, 18.f, white(0.10f));
    r.sign("music", -74.f, -12.f, 68.f, white(0.96f));
    for (int i = 0; i < 9; ++i) {
        const float f = static_cast<float>(i), h = 20.f + 78.f * (0.5f + 0.5f * std::sin(r.pen.time * (2.2f + 0.31f * f) + f * 1.7f)) * (0.55f + 0.45f * std::sin(f * 0.9f + 0.6f));
        r.rounded(12.f + 15.f * f, 54.f - std::max(8.f, h), 9.f, std::max(8.f, h), 4.5f, CardsChrome::accent(0.95f));
    }
    const float part = std::fmod(r.pen.time * 0.06f, 1.f);
    r.rounded(-140.f, 74.f, 284.f, 6.f, 3.f, white(0.22f));
    r.rounded(-140.f, 74.f, std::max(6.f, 284.f * part), 6.f, 3.f, white(0.95f));
}

void sceneGallery(const Room& r) {
    static const nxui::Color kSky[3][2] = {{{0.20f, 0.44f, 0.82f, 1.f}, {0.62f, 0.82f, 0.96f, 1.f}}, {{0.86f, 0.36f, 0.42f, 1.f}, {0.98f, 0.76f, 0.44f, 1.f}}, {{0.22f, 0.18f, 0.46f, 1.f}, {0.62f, 0.42f, 0.78f, 1.f}}};
    const float t = std::fmod(r.pen.time, 5.f);
    phone(r, 122.f, 4.f, 144.f);
    for (int i = 0; i < 3; ++i) {
        const float f = static_cast<float>(i), y0 = -88.f + 60.f * f, picked = ramp(t, 0.4f + 0.35f * f, 0.2f), go = ramp(t, 2.f + 0.35f * f, 0.8f), back = ramp(t, 4.5f, 0.4f);
        const float px = mix(-88.f, 122.f, go), py = mix(y0 + 27.f, 4.f, go), z = mix(1.f, 0.25f, go), a = (1.f - ramp(t, 2.6f + 0.35f * f, 0.2f)) + back;
        if (a <= 0.f) continue;
        const float w = 92.f * (back > 0.f ? 1.f : z), h = 52.f * (back > 0.f ? 1.f : z), cx = back > 0.f ? -88.f : px, cy = back > 0.f ? y0 + 27.f : py, ink = std::min(1.f, a) * r.pen.alpha;
        const nxui::Rect b = r.box(cx - w * 0.5f, cy - h * 0.5f, w, h);
        r.pen.ren.drawGradientRect(b, kSky[i][0].withAlpha(ink), kSky[i][1].withAlpha(ink));
        r.pen.ren.drawRoundedRectOutline(b.expanded(1.5f), white(ink * (0.4f + 0.6f * picked)), 6.f * r.k, 2.5f * r.k);
        if (picked > 0.f && back <= 0.f) tick(r.pen.ren, b.right() - 4.f * r.k, b.y + 4.f * r.k, 10.f * r.k, picked, ink);
    }
    if (t > 3.6f && t < 4.8f) tick(r.pen.ren, r.x(122.f), r.y(4.f), 22.f * r.k, ramp(t, 3.6f, 0.3f), (1.f - ramp(t, 4.5f, 0.3f)) * r.pen.alpha);
}

void sceneDs(const Room& r) {
    const auto screen = [&](float px, float py, float w, float h, bool top) {
        r.rounded(px - w * 0.5f, py - h * 0.5f, w, h, 6.f, kInk);
        const nxui::Rect b = r.box(px - w * 0.5f + 4.f, py - h * 0.5f + 4.f, w - 8.f, h - 8.f);
        const float a = r.pen.alpha;
        if (top) {
            r.pen.ren.drawGradientRect(b, {0.32f, 0.62f, 0.95f, a}, {0.70f, 0.88f, 0.98f, a});
            r.game(px + (w * 0.5f - 22.f) * std::sin(r.pen.time * 0.9f), py + 4.f, h * 0.34f, 2);
        } else {
            r.pen.ren.drawGradientRect(b, {0.16f, 0.20f, 0.32f, a}, {0.22f, 0.28f, 0.44f, a});
            for (int i = 0; i < 3; ++i) r.rounded(px - w * 0.36f + w * 0.26f * static_cast<float>(i), py - h * 0.16f, w * 0.2f, h * 0.32f, 5.f, white(i == static_cast<int>(r.pen.time) % 3 ? 0.9f : 0.3f));
        }
        r.outline(px - w * 0.5f, py - h * 0.5f, w, h, 6.f, white(0.45f));
    };
    const float go = turn(r.pen.time, 6.f, 1.2f, 0.9f) * (1.f - turn(r.pen.time, 6.f, 5.2f, 0.7f));
    // The top one leaves for the TV and the touch one takes the console.
    r.rounded(28.f, -84.f, 144.f, 92.f, 9.f, kInk);
    r.outline(28.f, -84.f, 144.f, 92.f, 9.f, white(0.4f));
    r.rounded(78.f, 12.f, 44.f, 5.f, 2.5f, white(0.5f));
    screen(mix(-96.f, 100.f, go), mix(-46.f, -38.f, go), mix(98.f, 134.f, go), mix(74.f, 82.f, go), true);
    screen(-96.f, mix(40.f, 0.f, go), mix(98.f, 146.f, go), mix(74.f, 110.f, go), false);
}

void sceneClassic(const Room& r) {
    r.picture("../consoles/snes", 0.f, -62.f, 40.f);
    for (const float side : {-1.f, 1.f}) {
        r.rounded(side * 104.f - 58.f, -14.f, 116.f, 92.f, 18.f, palette::row(0.95f));
        r.sign("pad", side * 104.f, 32.f + 3.f * std::sin(r.pen.time * 3.f + side), 62.f, side < 0.f ? CardsChrome::accent(1.f) : nxui::Color{0.95f, 0.52f, 0.46f, 1.f});
    }
    for (int i = 0; i < 5; ++i) { // what goes between the two
        const float p = std::fmod(r.pen.time * 0.45f + static_cast<float>(i) * 0.2f, 1.f);
        r.circle(mix(-40.f, 40.f, p), 32.f, 4.f, white(std::sin(p * kPi)));
    }
}

void sceneFolder(const Room& r) {
    const nxui::Color back{0.86f, 0.62f, 0.24f, 1.f}, front{0.98f, 0.76f, 0.36f, 1.f};
    r.rounded(-96.f, -40.f, 82.f, 40.f, 10.f, back);
    r.rounded(-96.f, -26.f, 192.f, 112.f, 12.f, back);
    for (int i = 0; i < 3; ++i) {
        const float p = std::fmod(r.pen.time / 2.7f + static_cast<float>(i) / 3.f, 1.f), a = std::min(1.f, p * 6.f);
        if (p < 0.75f) r.game(-52.f + 52.f * static_cast<float>(i), mix(-92.f, 12.f, p / 0.75f * p / 0.75f), 40.f, i * 3 + 1, a);
    }
    r.rounded(-96.f, 2.f, 192.f, 84.f, 12.f, front);
    r.rounded(-96.f, 2.f, 192.f, 30.f, 12.f, white(0.14f));
}

void sceneVita(const Room& r) {
    r.rounded(-150.f, -66.f, 300.f, 132.f, 60.f, kInk);
    r.outline(-150.f, -66.f, 300.f, 132.f, 60.f, white(0.4f));
    const nxui::Rect in = r.box(-92.f, -52.f, 184.f, 104.f);
    r.pen.ren.drawGradientRect(in, {0.16f, 0.32f, 0.66f, r.pen.alpha}, {0.34f, 0.62f, 0.90f, r.pen.alpha});
    r.picture("../consoles/psvita", 0.f, -24.f, 32.f);
    for (int i = 0; i < 4; ++i) {
        const float up = std::max(0.f, std::sin(r.pen.time * 2.f - static_cast<float>(i) * 0.7f));
        r.game(-57.f + 38.f * static_cast<float>(i), 22.f - 4.f * up, 29.f, i * 3 + 2);
    }
    r.line(-121.f, -10.f, -121.f, 10.f, white(0.8f), 7.f);
    r.line(-131.f, 0.f, -111.f, 0.f, white(0.8f), 7.f);
    for (const auto& [px, py] : {std::pair{121.f, -10.f}, std::pair{121.f, 10.f}, std::pair{111.f, 0.f}, std::pair{131.f, 0.f}}) r.circle(px, py, 4.f, white(0.8f));
}

void sceneLook(const Room& r) {
    static const nxui::Color kSets[4][2] = {{{0.10f, 0.22f, 0.46f, 1.f}, {0.04f, 0.08f, 0.20f, 1.f}}, {{0.46f, 0.20f, 0.34f, 1.f}, {0.16f, 0.06f, 0.16f, 1.f}},
                                            {{0.12f, 0.40f, 0.36f, 1.f}, {0.04f, 0.14f, 0.16f, 1.f}}, {{0.36f, 0.26f, 0.60f, 1.f}, {0.12f, 0.08f, 0.24f, 1.f}}};
    const float at = r.pen.time / 2.2f, k = ramp(std::fmod(at, 1.f), 0.f, 0.35f), a = r.pen.alpha;
    const int now = static_cast<int>(at) % 4, was = (now + 3) % 4;
    const nxui::Rect in = r.box(-150.f, -88.f, 300.f, 170.f);
    r.rounded(-158.f, -96.f, 316.f, 186.f, 18.f, kInk);
    r.pen.ren.drawGradientRect(in, kSets[was][0].withAlpha(a), kSets[was][1].withAlpha(a));
    r.pen.ren.drawGradientRect(in, kSets[now][0].withAlpha(a * k), kSets[now][1].withAlpha(a * k));
    for (int i = 0; i < 4; ++i) {
        const float side = i == 0 ? 78.f : 54.f, px = i == 0 ? -94.f : -20.f + 62.f * static_cast<float>(i - 1);
        r.game(px, -62.f + side * 0.5f, side, was * 3 + i, 1.f - k);
        r.game(px, -62.f + side * 0.5f, side, now * 3 + i, k);
    }
    r.rounded(-133.f, 42.f, 74.f, 20.f, 10.f, white(0.92f));
    r.rounded(-52.f, 42.f, 58.f, 20.f, 10.f, white(0.20f));
    r.outline(-158.f, -96.f, 316.f, 186.f, 18.f, white(0.4f));
}

void scenePads(const Room& r) {
    static const char* const kSigns[3] = {"pad", "bolt", "lock"};
    const int now = static_cast<int>(r.pen.time / 1.4f) % 3;
    for (int i = 0; i < 3; ++i) {
        const float px = -112.f + 112.f * static_cast<float>(i), lift = i == now ? 6.f * std::sin(std::fmod(r.pen.time, 1.4f) / 1.4f * kPi) : 0.f;
        r.rounded(px - 48.f, -48.f - lift, 96.f, 96.f, 22.f, i == now ? CardsChrome::accent(0.85f) : palette::row(0.95f));
        r.sign(kSigns[i], px, -lift, 50.f, white(i == now ? 1.f : 0.75f));
    }
}
} // namespace

float mix(float a, float b, float t) { return a + (b - a) * t; }

float ramp(float t, float from, float lasts) {
    t = std::clamp((t - from) / lasts, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float pop(float t, float from) {
    t = std::clamp((t - from) / 0.45f, 0.f, 1.f);
    const float k = t - 1.f;
    return t <= 0.f ? 0.f : 1.f + 2.2f * k * k * k + 1.2f * k * k;
}

void plate(nxui::Renderer& ren, const nxui::Rect& r, float radius, bool lit, float alpha) {
    ren.drawRoundedRect(r, palette::ground(0.66f * alpha), radius);
    if (lit) ren.drawRoundedRect(r, CardsChrome::accent(0.16f * alpha), radius);
    ren.drawRoundedRectOutline(r, lit ? CardsChrome::accent(0.85f * alpha) : white(0.12f * alpha), radius, lit ? 2.f : 1.f);
}

void tile(Pen pen, const nxui::Rect& r, int kind, float a) {
    static const nxui::Color kTones[] = {{0.95f, 0.42f, 0.38f, 1.f}, {0.27f, 0.62f, 0.96f, 1.f}, {0.40f, 0.76f, 0.46f, 1.f}, {0.96f, 0.68f, 0.26f, 1.f},
                                         {0.62f, 0.47f, 0.94f, 1.f}, {0.22f, 0.74f, 0.76f, 1.f}, {0.93f, 0.46f, 0.70f, 1.f}, {0.50f, 0.56f, 0.70f, 1.f}};
    static const char* const kSigns[] = {"pad", "bolt", "heart_fill", "sun", "moon", "music", "play", "gear"};
    const std::size_t k = static_cast<std::size_t>(kind) % std::size(kTones);
    const float round = r.width * 0.16f;
    pen.ren.drawRoundedRect({r.x, r.y + r.height * 0.04f, r.width, r.height * 1.02f}, {0.f, 0.f, 0.f, 0.28f * a}, round);
    pen.ren.drawRoundedRect(r, kTones[k].withAlpha(a), round);
    pen.ren.drawRoundedRect({r.x, r.y, r.width, r.height * 0.52f}, white(0.10f * a), round);
    pen.chrome.icon(pen.ren, kSigns[k], r.x + r.width * 0.5f, r.y + r.height * 0.5f, r.width * 0.46f, white(0.94f * a));
}

void tick(nxui::Renderer& ren, float x, float y, float r, float k, float a) {
    if (k <= 0.f) return;
    ren.drawCircle({x, y}, r * k, kGood.withAlpha(a), 40);
    const nxui::Color ink{0.04f, 0.16f, 0.10f, a};
    const float u = r * k;
    ren.drawLine({x - 0.42f * u, y + 0.02f * u}, {x - 0.10f * u, y + 0.34f * u}, ink, 0.17f * u);
    ren.drawLine({x - 0.13f * u, y + 0.34f * u}, {x + 0.44f * u, y - 0.32f * u}, ink, 0.17f * u);
}

// ── Prisma's panels over a game ─────────────────────────────────────────────
void drawOver(Pen pen, Over what, const nxui::Rect& w, bool noticesTop) {
    auto& ren = pen.ren;
    const float a = pen.alpha, s = w.width / 1280.f, t = pen.time, rim = std::min(12.f, w.width * 0.024f);
    const auto at = [&](float x, float y, float ww, float h) { return nxui::Rect{w.x + x * s, w.y + y * s, ww * s, h * s}; };
    const auto rounded = [&](float x, float y, float ww, float h, float r, const nxui::Color& c) { ren.drawRoundedRect(at(x, y, ww, h), c.withAlpha(c.a * a), r * s); };
    const auto sign = [&](const char* n, float x, float y, float size, const nxui::Color& c) { pen.chrome.icon(ren, n, w.x + x * s, w.y + y * s, size * s, c.withAlpha(c.a * a)); };
    // At the size it would have there: the small font is 18 or so on the whole screen.
    const auto words = [&](const std::string& text, float x, float y, float px, float ink) {
        auto& f = pen.chrome.smallFont();
        const float k = px * s / 18.f;
        ren.drawText(text, {w.x + x * s, w.y + y * s - f.measure(text).y * 0.5f * k}, &f, white(ink * a), k);
    };
    const auto bar = [&](float x, float y, float ww, float part, float h) {
        rounded(x, y - h * 0.5f, ww, h, h * 0.5f, white(0.22f));
        rounded(x, y - h * 0.5f, std::max(h, ww * part), h, h * 0.5f, white(1.f));
    };

    ren.drawRoundedRect(w.expanded(rim), kInk.withAlpha(0.95f * a), rim * 2.f);
    ren.pushClipRect(w);
    // The game: a road that goes by.
    ren.drawGradientRect(w, {0.30f, 0.56f, 0.90f, a}, {0.78f, 0.89f, 0.98f, a});
    ren.drawCircle({w.x + 860.f * s, w.y + 170.f * s}, 74.f * s, {1.f, 0.93f, 0.62f, a}, 48);
    const float run = t * 26.f;
    for (int i = -1; i < 5; ++i)
        ren.drawCircle({w.x + (380.f * static_cast<float>(i) - std::fmod(run, 380.f) + 380.f) * s, w.bottom() + 90.f * s}, 330.f * s, {0.36f, 0.72f, 0.50f, a}, 64);
    ren.drawRect({w.x, w.bottom() - 146.f * s, w.width, 146.f * s}, {0.22f, 0.52f, 0.36f, a});
    for (int i = 0; i < 8; ++i) rounded(220.f * static_cast<float>(i) - std::fmod(run * 2.2f, 220.f), 600.f, 100.f, 16.f, 8.f, white(0.22f));

    const float in = ramp(t, 0.25f, 0.45f);
    const nxui::Color panel{0.06f, 0.07f, 0.10f, 1.f}, black{0.f, 0.f, 0.f, 1.f};
    if (what == Over::Panel) {
        ren.drawRect(w, {0.f, 0.f, 0.f, 0.38f * in * a});
        const float x = 1280.f - 420.f * in;
        rounded(x, 0.f, 424.f, 720.f, 0.f, panel);
        words("10:44", x + 28.f, 38.f, 34.f, 1.f);
        words("5 GHz", x + 322.f, 72.f, 17.f, 0.85f);
        sign("wifi", x + 306.f, 72.f, 24.f, white(0.95f));
        words("87 %", x + 340.f, 40.f, 20.f, 1.f);
        ren.drawRoundedRectOutline(at(x + 292.f, 31.f, 36.f, 18.f), white(0.6f * a), 5.f * s, 1.2f);
        rounded(x + 296.f, 35.f, 26.f, 10.f, 3.f, kGood);
        static const char* const kTiles[8] = {"airplane", "gauge", "bell_off", "moon", "download", "music", "pad", "gear"};
        for (int i = 0; i < 8; ++i) {
            const float tx = x + 16.f + 99.f * static_cast<float>(i % 4), ty = 110.f + 92.f * static_cast<float>(i / 4);
            const bool on = i == 1 && t > 1.6f;
            rounded(tx, ty, 91.f, 84.f, 20.f, on ? CardsChrome::accent(1.f) : white(0.08f));
            sign(kTiles[i], tx + 45.f, ty + 42.f, 36.f, on ? nxui::Color{0.04f, 0.06f, 0.12f, 1.f} : white(1.f));
        }
        sign("sun", x + 46.f, 333.f, 30.f, white(1.f));
        bar(x + 74.f, 333.f, 250.f, 0.45f + 0.30f * ramp(t, 1.f, 0.8f), 9.f);
        sign("speaker", x + 46.f, 387.f, 26.f, white(1.f));
        bar(x + 74.f, 387.f, 250.f, 0.60f, 9.f);
        for (int i = 0; i < 2; ++i) {
            rounded(x + 16.f + 132.f * static_cast<float>(i), 572.f, 124.f, 92.f, 20.f, white(0.07f));
            sign("pad", x + 78.f + 132.f * static_cast<float>(i), 612.f, 46.f, i ? nxui::Color{0.95f, 0.52f, 0.46f, 1.f} : CardsChrome::accent(1.f));
        }
    } else if (what == Over::Power) {
        ren.drawRect(w, {0.f, 0.f, 0.f, 0.5f * in * a});
        const float ww = mix(110.f, 480.f, in), h = mix(34.f, 264.f, ramp(t, 0.45f, 0.4f)), ink = ramp(t, 0.75f, 0.25f);
        rounded(640.f - ww * 0.5f, 12.f, ww, h, 26.f, panel);
        static const char* const kTiles[3] = {"moon", "restart", "power"};
        static const nxui::Color kTones[3] = {{0.33f, 0.48f, 0.94f, 1.f}, {0.20f, 0.72f, 0.58f, 1.f}, {0.92f, 0.34f, 0.34f, 1.f}};
        for (int i = 0; i < 3 && ink > 0.f; ++i) {
            const float x = 640.f + 148.f * static_cast<float>(i - 1);
            rounded(x - 66.f, 74.f, 132.f, 132.f, 22.f, white((i == 0 ? 0.16f : 0.07f) * ink));
            ren.drawCircle({w.x + x * s, w.y + 134.f * s}, 34.f * s, kTones[i].withAlpha(ink * a), 40);
            sign(kTiles[i], x, 134.f, 34.f, white(ink));
        }
    } else {
        // The volume always comes from the top; a notice, from there or from beside its button.
        const bool shot = what == Over::Shot, top = what == Over::Volume || noticesTop;
        const float open = ramp(t, 0.55f, 0.35f), full = what == Over::Volume ? 380.f : 330.f;
        const float ww = mix(what == Over::Volume || top ? 110.f : 88.f, full, open), h = mix(34.f, what == Over::Volume ? 56.f : 64.f, open);
        const float y = top ? mix(-70.f, 12.f, in) : 543.f - h * 0.5f;
        const float x = top ? 640.f - ww * 0.5f : shot ? mix(-ww, 16.f, in) : mix(1280.f, 1264.f - ww, in);
        if (!top) rounded(shot ? -30.f : x + ww - 40.f, 543.f - 22.f, shot ? x + 70.f : 1310.f - x - ww + 40.f, 44.f, 16.f, black); // joined to the edge
        if (!top && !shot) ren.drawRoundedRect(at(x - 7.f, y - 7.f, ww + 14.f, h + 14.f), nxui::Color{0.30f, 0.62f, 1.f, 0.35f * in * a}, (h * 0.5f + 7.f) * s); // the light of HOME
        rounded(x, y, ww, h, h * 0.5f, black);
        const float ink = ramp(t, 0.85f, 0.2f), cy = y + h * 0.5f, x0 = top ? 640.f - full * 0.5f : shot ? 16.f : 1264.f - full;
        if (ink > 0.f && what == Over::Volume) {
            sign("speaker", x0 + 36.f, cy, 26.f, white(ink));
            bar(x0 + 64.f, cy, full - 128.f, 0.35f + 0.30f * ramp(t, 1.1f, 0.6f), 7.f);
        } else if (ink > 0.f) {
            if (shot) {
                ren.drawGradientRect(at(x0 + 22.f, cy - 21.f, 74.f, 42.f), {0.30f, 0.56f, 0.90f, ink * a}, {0.36f, 0.72f, 0.50f, ink * a});
            } else {
                sign("pad", x0 + 58.f, cy, 40.f, nxui::Color{0.95f, 0.52f, 0.46f, ink});
            }
            rounded(x0 + 116.f, cy - 11.f, 150.f, 9.f, 4.5f, white(0.95f * ink));
            rounded(x0 + 116.f, cy + 6.f, 92.f, 7.f, 3.5f, white(0.5f * ink));
        }
    }
    ren.popClipRect();
    ren.drawRoundedRectOutline(w.expanded(rim), white(0.24f * a), rim * 2.f, 1.5f);
}

Scene sceneOf(const std::string& name) {
    static const std::pair<const char*, Scene> kNames[] = {
        {"cart", Scene::Cart}, {"phone", Scene::Phone}, {"consoles", Scene::Consoles}, {"drive", Scene::Drive}, {"tv", Scene::Tv}, {"music", Scene::Music},
        {"gallery", Scene::Gallery}, {"ds", Scene::Ds}, {"classic", Scene::Classic}, {"folder", Scene::Folder}, {"vita", Scene::Vita}, {"look", Scene::Look},
        {"pads", Scene::Pads}, {"panel", Scene::Panel}, {"notices", Scene::Notices}, {"power", Scene::Power}};
    for (const auto& [n, s] : kNames)
        if (name == n) return s;
    return Scene::Folder;
}

void draw(Pen pen, Scene scene, float cx, float cy, float scale) {
    const Room r{pen, cx, cy, scale};
    const auto over = [&](Over what, bool top) {
        Pen p = pen;
        p.time = std::fmod(pen.time, 4.f);
        drawOver(p, what, r.box(-160.f, -90.f, 320.f, 180.f), top);
    };
    switch (scene) {
    case Scene::Cart: sceneCart(r); break;
    case Scene::Phone: scenePhone(r); break;
    case Scene::Consoles: sceneConsoles(r); break;
    case Scene::Drive: sceneDrive(r); break;
    case Scene::Tv: sceneTv(r); break;
    case Scene::Music: sceneMusic(r); break;
    case Scene::Gallery: sceneGallery(r); break;
    case Scene::Ds: sceneDs(r); break;
    case Scene::Classic: sceneClassic(r); break;
    case Scene::Folder: sceneFolder(r); break;
    case Scene::Vita: sceneVita(r); break;
    case Scene::Look: sceneLook(r); break;
    case Scene::Pads: scenePads(r); break;
    case Scene::Panel: over(Over::Panel, false); break;
    case Scene::Notices: { // beside the button, and then from the top
        const int now = static_cast<int>(pen.time / 4.f) % 3;
        over(now == 1 ? Over::Pad : Over::Shot, now == 2);
        break;
    }
    case Scene::Power: over(Over::Power, false); break;
    }
}

} // namespace cards::drawings
