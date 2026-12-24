// The notice's drop, in triangles: its outline is worked out from the shape and
// everything hangs from it (the black, its soft edge, the line of light and the
// glow). See CardsNoticeBlob.hpp.

#include "cards/CardsNoticeBlob.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace cards {

void drawNoticeBlob(nxui::Renderer& ren, const switchu::blob::Shape& s, float midY, bool left, float light, float alpha) {
    const float reach = s.reach();
    if (reach < 0.5f || alpha <= 0.f)
        return;
    // The upper half of its outline, from the edge of the screen to the front.
    struct Point { float d, y, nd, ny, body; };
    const float high = s.halfAt(0.f); // how far along the bare edge it climbs
    std::vector<Point> line;
    line.reserve(64);
    auto add = [&](float d, float y) {
        float gd = s.at(d + 0.4f, y) - s.at(d - 0.4f, y), gy = s.at(d, y + 0.4f) - s.at(d, y - 0.4f);
        const float len = std::sqrt(gd * gd + gy * gy);
        if (len < 1e-5f) { gd = 0.f; gy = 1.f; } else { gd /= len; gy /= len; }
        line.push_back({d, y, gd, gy, s.light(y, high)});
    };
    // Closer together at both ends, where it turns.
    const float cap = std::min(reach, std::max(s.radius, 8.f)), from = reach - cap, foot = std::min(from, std::max(s.join, s.d0 + s.radius));
    constexpr int kFoot = 20, kCap = 20;
    if (foot > 0.f)
        for (int i = 0; i <= kFoot; ++i) {
            const float k = static_cast<float>(i) / kFoot;
            const float d = foot * k * k;
            add(d, s.halfAt(d));
        }
    for (int i = 0; i < kCap; ++i) {
        const float d = from + cap * std::sin(1.5707963f * static_cast<float>(i) / kCap);
        add(d, s.halfAt(d));
    }
    line.push_back({reach, 0.f, 1.f, 0.f, 1.f});

    std::vector<nxui::Vec2> pts;
    std::vector<nxui::Color> cols;
    pts.reserve(line.size() * 72);
    cols.reserve(line.size() * 72);
    // `side` -1 above, 1 below; `off` pixels out of the outline.
    auto at = [&](const Point& p, float side, float off) {
        const float d = p.d + p.nd * off, y = midY + side * (p.y + p.ny * off);
        return nxui::Vec2{left ? d : 1280.f - d, y};
    };
    auto quad = [&](const nxui::Vec2& a, const nxui::Color& ca, const nxui::Vec2& b, const nxui::Color& cb,
                    const nxui::Vec2& c, const nxui::Color& cc, const nxui::Vec2& d, const nxui::Color& cd) {
        for (const auto& v : {a, b, c, a, c, d}) pts.push_back(v);
        for (const auto& v : {ca, cb, cc, ca, cc, cd}) cols.push_back(v);
    };
    auto reachOf = [&](const Point& p) { return 0.35f + 0.65f * switchu::blob::smooth(p.d / (s.join * 1.1f)); };
    // A band along the outline between two distances, both sides.
    auto band = [&](float in, float out, const nxui::Color& cin, const nxui::Color& cout, bool thins, bool shortens = false) {
        for (std::size_t i = 0; i + 1 < line.size(); ++i) {
            const Point &p = line[i], &q = line[i + 1];
            const float kp = thins ? p.body : 1.f, kq = thins ? q.body : 1.f;
            // Shorter in the neck, where it would run into itself.
            const float lp = shortens ? reachOf(p) : 1.f, lq = shortens ? reachOf(q) : 1.f;
            for (const float side : {-1.f, 1.f})
                quad(at(p, side, in * lp), cin.withAlpha(cin.a * kp), at(p, side, out * lp), cout.withAlpha(cout.a * kp),
                     at(q, side, out * lq), cout.withAlpha(cout.a * kq), at(q, side, in * lq), cin.withAlpha(cin.a * kq));
        }
    };
    const nxui::Color black{0.f, 0.f, 0.f, alpha}, clear{0.f, 0.f, 0.f, 0.f};
    const bool lit = light > 0.01f;
    const switchu::blob::Tint tint = switchu::blob::lightTint(light);
    const nxui::Color glow{tint.r, tint.g, tint.b, 1.f};
    if (lit) {
        // It reaches further the brighter it is, fading as a square.
        const float far = 8.f + 14.f * light, a = 0.55f * light * alpha;
        band(0.f, far * 0.33f, glow.withAlpha(a), glow.withAlpha(a * 0.45f), true, true);
        band(far * 0.33f, far * 0.66f, glow.withAlpha(a * 0.45f), glow.withAlpha(a * 0.12f), true, true);
        band(far * 0.66f, far, glow.withAlpha(a * 0.12f), glow.withAlpha(0.f), true, true);
    } else {
        band(0.f, 6.f, {0.f, 0.f, 0.f, 0.22f * alpha}, clear, true, true); // a soft shadow
    }
    // The black, up to half a pixel inside, and its soft edge.
    for (std::size_t i = 0; i + 1 < line.size(); ++i)
        quad(at(line[i], -1.f, -0.5f), black, at(line[i + 1], -1.f, -0.5f), black, at(line[i + 1], 1.f, -0.5f), black,
             at(line[i], 1.f, -0.5f), black);
    band(-0.5f, 0.5f, black, clear, false);
    if (lit) {
        const nxui::Color on = glow.withAlpha(0.95f * light * alpha), off = glow.withAlpha(0.f);
        band(-2.6f, -1.6f, off, on, true);
        band(-1.6f, -0.2f, on, on, true);
        band(-0.2f, 0.8f, on, off, true);
    }
    ren.drawMesh(pts.data(), cols.data(), static_cast<int>(pts.size()));
}

} // namespace cards
