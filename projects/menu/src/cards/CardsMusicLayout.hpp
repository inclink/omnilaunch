#pragma once
// Where everything is in the Music app, and the small pieces its files share
// (CardsMusicSheet.cpp, CardsMusicInput.cpp, CardsMusicDraw.cpp). Only for them.
#include <nxui/core/Font.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Types.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

namespace cards::music {

// Ronda 78: the Music app in the style of Apple Music on iOS (once the
// CardsNX Music screen, HomeNX projects/cards/src/CardsActivity.cpp
// drawMusic/updateMusic @ 0448cd4, GPL-3.0, ad3333m; then an iPad player).
inline const nxui::Rect kCard{0.f, 0.f, 1280.f, 720.f};

// ── Now playing ──
// Two sizes of the same player (3.0): the wide one over the cover's colours,
// and a smaller one, split to both sides, that leaves the synthwave sun in view.
struct Player {
    nxui::Rect art;               // the cover while it plays
    float infoX, infoW;           // the column on the right
    float titleY, artistY, countY;
    nxui::Rect progress;
    float controlsY, step, size;  // step: play to previous / next; size: of the buttons
    nxui::Rect volume;
    float right() const { return infoX + infoW; }
    // The heart at the end of the title (Ronda 79).
    nxui::Vec2 heart() const { return {right() - 24.f, titleY}; }
    float controlX(int col) const {
        const float mid = infoX + infoW * 0.5f;
        switch (col) {
        case 0: return infoX + 22.f;   // shuffle
        case 1: return mid - step;     // previous
        case 2: return mid;            // play / pause
        case 3: return mid + step;     // next
        default: return right() - 22.f; // repeat
        }
    }
    float controlR(int col) const { return (col == 2 ? 44.f : (col == 1 || col == 3) ? 36.f : 26.f) * size; }
};
inline Player playerAt(float k) {
    const auto mix = [k](float wide, float small) { return wide + (small - wide) * k; };
    Player p;
    p.art = {mix(96.f, 72.f), mix(112.f, 158.f), mix(456.f, 336.f), mix(456.f, 336.f)};
    p.infoX = mix(640.f, 834.f);
    p.infoW = mix(544.f, 378.f);
    p.titleY = mix(214.f, 196.f);
    p.artistY = mix(254.f, 232.f);
    p.countY = mix(284.f, 260.f);
    p.progress = {p.infoX, mix(334.f, 300.f), p.infoW, 6.f};
    p.controlsY = mix(432.f, 384.f);
    p.step = mix(136.f, 88.f);
    p.size = mix(1.f, 0.82f);
    p.volume = {p.infoX + 40.f, mix(528.f, 460.f), p.infoW - 80.f, 6.f};
    return p;
}
// Ronda 79: one button at the bottom left that opens the library (the five
// tabs live only in the library, always at the top, so nothing moves under the
// owner's eyes). Beside it, the background (3.0).
inline const nxui::Rect kLibButton{96.f, 628.f, 196.f, 50.f};
inline const nxui::Rect kLookButton{306.f, 628.f, 50.f, 50.f};

// ── Library ──
inline constexpr float kLibX = 72.f, kLibW = 1136.f;
inline constexpr float kHeadY = 100.f;                       // the big title
inline constexpr float kListTop = 148.f, kListBottom = 612.f; // songs and grid
inline constexpr float kRowH = 64.f;
inline constexpr float kScrollSnap = -1.0e6f; // "go straight to the chosen row" (the list itself may sit a little below 0)
inline constexpr int kCols = 6;                               // albums grid
inline constexpr float kTile = 164.f, kTileH = 236.f;
inline constexpr float kTileText = 34.f; // from the cover to the middle of its name: clear of the chosen one's ring
inline constexpr float kTileGap = (kLibW - kCols * kTile) / (kCols - 1);
// The song that plays, in a compact bar at the bottom (Ronda 79: it was as
// wide as the screen, with only "next").
inline const nxui::Rect kBar{340.f, 626.f, 600.f, 72.f};
inline nxui::Vec2 barButton(int col) { // 1 previous, 2 play / pause, 3 next
    const float x = col == 1 ? 172.f : col == 2 ? 108.f : 44.f;
    return {kBar.right() - x, kBar.y + kBar.height * 0.5f};
}

// The five tabs, along the top of the library.
inline nxui::Rect tabRect(int i, float dy) {
    const float sw = kLibW / 5.f;
    return {kLibX + sw * static_cast<float>(i), 28.f + dy, sw, 40.f};
}
inline nxui::Rect rowRect(int i, float scroll) {
    return {kLibX, kListTop + static_cast<float>(i) * kRowH - scroll, kLibW, kRowH - 4.f};
}
inline nxui::Rect tileRect(int i, float scroll) {
    const int col = i % kCols, row = i / kCols;
    return {kLibX + static_cast<float>(col) * (kTile + kTileGap), kListTop + 6.f + static_cast<float>(row) * kTileH - scroll,
            kTile, kTile};
}
// Room to scroll: rows (or rows of tiles) past the visible height.
inline float maxScrollFor(int count, bool grid) {
    const float span = kListBottom - kListTop;
    const float total = grid ? static_cast<float>((count + kCols - 1) / kCols) * kTileH + 12.f
                             : static_cast<float>(count) * kRowH;
    return std::max(0.f, total - span);
}
// The row or tile under a point of the list, or -1.
inline int hitItem(float x, float y, float scroll, int count, bool grid) {
    if (x < kLibX || x > kLibX + kLibW || y < kListTop || y > kListBottom)
        return -1;
    if (grid) {
        for (int i = 0; i < count; ++i)
            if (tileRect(i, scroll).expanded(6.f).contains(x, y))
                return i;
        return -1;
    }
    const int row = static_cast<int>((y - kListTop + scroll) / kRowH);
    return row >= 0 && row < count ? row : -1;
}

inline std::string fmtTime(double sec) {
    if (sec < 0.0) sec = 0.0;
    int s = static_cast<int>(sec);
    int m = s / 60;
    s %= 60;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d:%02d", m, s);
    return buf;
}

inline std::string replaceAll(std::string s, const std::string& key, const std::string& value) {
    for (std::size_t at = s.find(key); at != std::string::npos; at = s.find(key, at + value.size()))
        s.replace(at, key.size(), value);
    return s;
}

inline std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline float easeOut(float t) { t = std::clamp(t, 0.f, 1.f); return 1.f - (1.f - t) * (1.f - t) * (1.f - t); }
inline float smooth(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }
inline float ease(float k, float target, float dt, float speed) {
    k += (target - k) * std::min(1.f, dt * speed);
    return std::abs(k - target) < 0.002f ? target : k;
}

// A title wider than its space scrolls left in a loop (pause, scroll, pause)
// instead of being cut with "...", clipped to [x, x + w]. `t` is the time the
// text has been shown, so each title starts at its beginning. `bold` draws it
// twice, a hair apart (the menu has one weight).
inline void drawMarquee(nxui::Renderer& ren, nxui::Font& f, const std::string& s, float x, float cy, float w,
                 const nxui::Color& c, float t, bool bold = false) {
    if (s.empty())
        return;
    const nxui::Vec2 m = f.measure(s);
    const float y = cy - m.y * 0.5f;
    auto text = [&](float tx) {
        ren.drawText(s, {tx, y}, &f, c);
        if (bold)
            ren.drawText(s, {tx + 0.8f, y}, &f, c);
    };
    if (m.x <= w) {
        text(x);
        return;
    }
    constexpr float kPause = 1.6f, kSpeed = 42.f, kGap = 56.f;
    const float span = m.x + kGap;
    const float period = kPause + span / kSpeed;
    const float phase = std::fmod(std::max(0.f, t), period);
    const float off = phase < kPause ? 0.f : (phase - kPause) * kSpeed;
    ren.pushClipRect({x, y - 4.f, w, m.y + 8.f});
    text(x - off);
    if (off > 0.f)
        text(x - off + span);
    ren.popClipRect();
}

} // namespace cards::music
