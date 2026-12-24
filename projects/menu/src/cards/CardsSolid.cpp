// The game's box and the game card, with volume. There is no depth buffer: each
// one is a pile of thin slices of its outline (that gives the round corners
// their side, with soft edges), drawn from the far one to the near one, and the
// face that looks at us on top.

#include "cards/CardsSolid.hpp"
#include "cards/CardsChrome.hpp"
#include <algorithm>
#include <cmath>

namespace cards::solid {
namespace {

struct Placed {
    float cx, cy, cosY, sinY, cosP, sinP;
    Placed(float x, float y, Turn t) : cx(x), cy(y), cosY(std::cos(t.yaw)), sinY(std::sin(t.yaw)), cosP(std::cos(t.pitch)), sinP(std::sin(t.pitch)) {}
    bool facing() const { return cosY * cosP > 0.f; } // the front looks at us
    // A point of the thing (right, down, towards us) in the renderer's space,
    // seen as if it were in the middle of the screen: no lean from being aside.
    nxui::Vec3 at(float x, float y, float z) const {
        const float x1 = x * cosY + z * sinY, z1 = z * cosY - x * sinY;
        const float y1 = y * cosP + z1 * sinP, z2 = z1 * cosP - y * sinP;
        const float depth = nxui::Renderer::kFocal - z2, k = depth / nxui::Renderer::kFocal;
        return {(cx - 640.f) * k + x1, (360.f - cy) * k - y1, depth};
    }
};

void slab(nxui::Renderer& ren, const Placed& p, const nxui::Rect& r, float z, const nxui::Texture* tex, const nxui::Color& c,
          float aTop, float aBottom, const float* uv = nullptr, bool back = false, int strips = 6) {
    const float l = back ? r.right() : r.x, m = back ? r.x : r.right();
    const nxui::Vec3 corners[4] = {p.at(l, r.y, z), p.at(m, r.y, z), p.at(m, r.bottom(), z), p.at(l, r.bottom(), z)};
    ren.drawQuad3D(tex, corners, c, aTop, aBottom, false, strips, uv);
}

// The part of a picture that fills `w` x `h`, cropping what is left over.
void cropped(const nxui::Texture* t, float w, float h, float uv[4]) {
    const float have = static_cast<float>(t->width()) / static_cast<float>(std::max(1, static_cast<int>(t->height())));
    const float want = w / h;
    const float u = std::min(1.f, want / have), v = std::min(1.f, have / want);
    uv[0] = (1.f - u) * 0.5f; uv[1] = (1.f - v) * 0.5f;
    uv[2] = 1.f - uv[0]; uv[3] = 1.f - uv[1];
}

// Darker as it turns away; a little lighter when it leans back to the light.
float shade(Turn t) { return std::clamp(0.80f + 0.20f * std::fabs(std::cos(t.yaw)) - 0.18f * std::sin(t.pitch), 0.55f, 1.f); }

} // namespace

void drawCase(CardsChrome& chrome, nxui::Renderer& ren, const nxui::Texture* cover, const nxui::Rect& front, Turn turn, float a) {
    if (a <= 0.f)
        return;
    const Placed p(front.x + front.width * 0.5f, front.y + front.height * 0.5f, turn);
    const float w = front.width, h = front.height, deep = w * 0.095f;
    const nxui::Rect box{-w * 0.5f, -h * 0.5f, w, h};
    const nxui::Texture* shell = chrome.picture("solid/case");
    const float lit = shade(turn);
    // Clear plastic: light at its two lids, darker where they meet.
    constexpr int kSlices = 12;
    for (int i = 0; i <= kSlices; ++i) {
        const float k = static_cast<float>(i) / kSlices, z = (p.facing() ? k - 0.5f : 0.5f - k) * deep;
        const float seam = std::fabs(k - 0.5f) < 0.05f ? 0.24f : 0.46f + 0.30f * std::fabs(k - 0.5f) * 2.f;
        slab(ren, p, box, z, shell, {seam * lit, seam * lit, (seam + 0.03f) * lit, 1.f}, a, a, nullptr, false, 1); // plain colour: one strip
    }
    if (!p.facing())
        return;
    const nxui::Rect art{box.x + w * 0.022f, box.y + w * 0.022f, w * 0.956f, h - w * 0.044f};
    if (cover && cover->valid()) {
        float uv[4];
        cropped(cover, art.width, art.height, uv);
        slab(ren, p, art, deep * 0.5f + 0.3f, cover, {lit, lit, lit, 1.f}, a, a, uv);
    }
    // The light sliding over the plastic as it turns.
    const float at = std::clamp(0.5f + turn.yaw * 1.1f, 0.f, 1.f), wide = art.width * 0.34f;
    const float x = art.x - wide + (art.width + wide) * at;
    const float l = std::max(art.x, x), r = std::min(art.right(), x + wide);
    if (r > l)
        slab(ren, p, {l, art.y, r - l, art.height}, deep * 0.5f + 0.6f, nullptr, {1.f, 1.f, 1.f, 1.f}, 0.13f * a, 0.02f * a);
}

void drawGameCard(CardsChrome& chrome, nxui::Renderer& ren, const nxui::Texture* label, float cx, float cy, float h, Turn turn, float a) {
    if (a <= 0.f || h < 4.f)
        return;
    const Placed p(cx, cy, turn);
    const float w = h * 240.f / 354.f, deep = h * 0.095f;
    const nxui::Rect body{-w * 0.5f, -h * 0.5f, w, h};
    const nxui::Texture* edge = chrome.picture("solid/card_edge");
    const float lit = shade(turn);
    constexpr int kSlices = 10;
    for (int i = 0; i <= kSlices; ++i) {
        const float k = static_cast<float>(i) / kSlices, z = (p.facing() ? k - 0.5f : 0.5f - k) * deep;
        const float g = 0.15f + 0.12f * k; // the near ones catch the light
        slab(ren, p, body, z, edge, {g * lit, g * lit, (g + 0.015f) * lit, 1.f}, a, a, nullptr, false, 1);
    }
    const nxui::Color face{lit, lit, lit, 1.f};
    if (!p.facing()) {
        slab(ren, p, body, -deep * 0.5f - 0.2f, chrome.picture("solid/card_back"), face, a, a, nullptr, true);
        return;
    }
    slab(ren, p, body, deep * 0.5f + 0.2f, chrome.picture("solid/card_front"), face, a, a);
    // Its label, where tools/make_solid_art.py leaves the place.
    const nxui::Rect place{body.x + w * 0.100f, body.y + h * 0.085f, w * 0.800f, h * 0.690f};
    if (label && label->valid()) {
        float uv[4];
        cropped(label, place.width, place.height, uv);
        slab(ren, p, place, deep * 0.5f + 0.4f, label, face, a, a, uv);
    }
    slab(ren, p, place, deep * 0.5f + 0.6f, nullptr, {1.f, 1.f, 1.f, 1.f}, 0.12f * a, 0.f);
}

} // namespace cards::solid
