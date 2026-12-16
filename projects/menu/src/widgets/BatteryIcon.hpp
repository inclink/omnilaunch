#pragma once
// The battery of the whole menu (top bar, lock screen, quick panel), as on an
// iPhone: a short pill filled to its level with the number inside, the bolt
// next to the number while charging, red at 20 % or less. One drawing, so it
// always looks the same everywhere. (OmniLaunch-Mod)
#include <nxui/core/Font.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Texture.hpp>
#include <nxui/core/Types.hpp>
#include <algorithm>
#include <cmath>
#include <string>

namespace battery_icon {

inline constexpr float kWidth = 44.f;
inline constexpr float kHeight = 23.f;
inline constexpr float kNub = 5.f; // the terminal, right of the body

/// Settings > Screen > Battery percentage.
inline bool g_showNumber = true;

/// The bolt, a picture at twice its size (icons/cards/bolt.png, owned by
/// CardsChrome): triangles have no smoothed edges and lost their shape at 720p.
inline const nxui::Texture* g_bolt = nullptr;
inline constexpr float kBoltW = 12.f, kBoltH = 18.f;

/// Draws the body with its left edge at `x`, centred on `cy`; returns the body.
inline nxui::Rect draw(nxui::Renderer& r, float x, float cy, int percent, bool charging,
                       const nxui::Color& chargeColor, nxui::Font* font, float alpha = 1.f) {
    const nxui::Rect body{x, cy - kHeight * 0.5f, kWidth, kHeight};
    constexpr float kRadius = 7.5f;
    r.drawRoundedRect(body, nxui::Color(1.f, 1.f, 1.f, 0.34f * alpha), kRadius);
    r.drawRoundedRect({body.right() + 1.5f, cy - 4.f, 3.f, 8.f}, nxui::Color(1.f, 1.f, 1.f, 0.45f * alpha), 1.5f);
    if (percent < 0)
        return body;
    percent = std::min(percent, 100);
    const bool low = !charging && percent <= 20;
    const float fillW = body.width * static_cast<float>(percent) / 100.f;
    const nxui::Rect filled{body.x, body.y, fillW, body.height};
    const nxui::Rect empty{body.x + fillW, body.y, body.width - fillW, body.height};
    if (fillW > 0.f) {
        const nxui::Color fill = charging ? chargeColor.withAlpha(alpha)
                               : low ? nxui::Color(1.f, 0.27f, 0.23f, alpha)
                                     : nxui::Color(1.f, 1.f, 1.f, 0.97f * alpha);
        r.pushClipRect(filled);
        r.drawRoundedRect(body, fill, kRadius);
        r.popClipRect();
    }
    const bool number = g_showNumber && font;
    if (!number && !charging)
        return body;

    const std::string text = number ? std::to_string(percent) : std::string();
    const bool bolt = charging && g_bolt && g_bolt->valid();
    const float boltW = bolt ? kBoltW : 0.f;
    const float gap = number && bolt ? 0.5f : 0.f;
    nxui::Vec2 size{0.f, 0.f};
    float scale = 1.f;
    if (number) {
        size = font->measure(text);
        // As tall as the body allows, and "100" with the bolt still fits.
        scale = std::min(kHeight * 1.02f / std::max(1.f, size.y),
                         (kWidth - (bolt ? 5.f : 7.f) - boltW - gap) / std::max(1.f, size.x));
    }
    const float contentW = size.x * scale + gap + boltW;
    const float left = body.x + (body.width - contentW) * 0.5f;
    const auto content = [&](const nxui::Color& ink) {
        if (number) {
            // Twice, a hair apart: the thin face reads bold this small.
            const nxui::Vec2 at{left - 0.35f, cy - size.y * scale * 0.5f};
            r.drawText(text, at, font, ink, scale);
            r.drawText(text, {at.x + 0.7f, at.y}, font, ink, scale);
        }
    };
    // Dark over the filled part, white over the empty one: it reads at any level.
    const nxui::Color light{1.f, 1.f, 1.f, alpha};
    const nxui::Color dark{0.04f, 0.05f, 0.07f, 0.96f * alpha};
    if (low) {
        content(light);
        return body;
    }
    if (fillW > 0.f) {
        r.pushClipRect(filled);
        content(dark);
        r.popClipRect();
    }
    if (empty.width > 0.f) {
        r.pushClipRect(empty);
        content(light);
        r.popClipRect();
    }
    if (bolt) {
        // One tone, never cut in two by the level; on whole pixels, so it is sharp.
        const float bx = std::round(left + size.x * scale + gap);
        const bool onFill = bx + kBoltW * 0.5f < body.x + fillW;
        r.drawTexture(g_bolt, {bx, std::round(cy - kBoltH * 0.5f), kBoltW, kBoltH}, onFill ? dark : light);
    }
    return body;
}

} // namespace battery_icon
