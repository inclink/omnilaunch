#include "cards/CardsChrome.hpp"
#include "cards/CardsLayout.hpp"
#include "core/DebugLog.hpp"
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace cards {

using namespace layout;

const nxui::Color CardsChrome::kWhite{1.f, 1.f, 1.f, 1.f};
const nxui::Color CardsChrome::kGlassEdge{1.f, 1.f, 1.f, 0.20f};
const nxui::Color CardsChrome::kGreen{0.204f, 0.78f, 0.349f, 1.f};

const CardsChrome::AccentDef CardsChrome::kAccents[kAccentCount] = {
    {"White",  nxui::Color(1.f, 1.f, 1.f, 1.f)},
    {"Blue",   nxui::Color(0.36f, 0.68f, 1.f, 1.f)},
    {"Green",  nxui::Color(0.30f, 0.86f, 0.47f, 1.f)},
    {"Pink",   nxui::Color(1.f, 0.46f, 0.72f, 1.f)},
    {"Orange", nxui::Color(1.f, 0.63f, 0.26f, 1.f)},
    {"Purple", nxui::Color(0.72f, 0.55f, 1.f, 1.f)},
    {"Gold",   nxui::Color(1.f, 0.84f, 0.36f, 1.f)},
};
const char* const CardsChrome::kGlassNames[3] = {"Clear", "Frosted", "Dark"};

namespace {
// Top bar positions (CardsNX build 185) live in CardsLayout.hpp: touch uses them too.
int s_accentIndex = 1;
int s_glassStyle = 1;
} // namespace

void CardsChrome::setStyle(int accentIndex, int glassStyle) {
    s_accentIndex = std::clamp(accentIndex, 0, kAccentCount - 1);
    s_glassStyle = std::clamp(glassStyle, 0, 2);
}

int CardsChrome::currentAccent() { return s_accentIndex; }
int CardsChrome::currentGlass() { return s_glassStyle; }

nxui::Color CardsChrome::glassTint(float a) {
    switch (s_glassStyle) {
    case 0: return {0.20f, 0.23f, 0.30f, 0.16f * a}; // Clear
    case 2: return {0.05f, 0.06f, 0.09f, 0.55f * a}; // Dark
    default: return {0.17f, 0.20f, 0.27f, 0.30f * a}; // Frosted
    }
}

nxui::Color CardsChrome::accent(float a) {
    return kAccents[s_accentIndex].color.withAlpha(a);
}

bool CardsChrome::load(nxui::GpuDevice& gpu, nxui::Renderer& ren, const std::string& assetsRoot) {
    m_gpu = &gpu;
    m_ren = &ren;
    m_iconRoot = assetsRoot + "/icons/cards/";
    const std::string font = assetsRoot + "/fonts/DejaVuSans.ttf";
    const bool ok = m_pill.load(gpu, ren, font, 20) && m_title.load(gpu, ren, font, 30) &&
                    m_label.load(gpu, ren, font, 22) && m_small.load(gpu, ren, font, 17) &&
                    m_glyphs.load(gpu, ren, assetsRoot + "/fonts/switch_icons.ttf", 24);
    if (!ok)
        DebugLog::log("[cards] chrome font load failed: %s", font.c_str());
    return ok;
}

void CardsChrome::release() {
    m_icons.clear();
}

void CardsChrome::drawCover(nxui::Renderer& r, const nxui::Texture* tex, const nxui::Rect& dst, float radius,
                            const nxui::Color& tint, float zoom, float panX, float panY) {
    if (!tex || !tex->valid())
        return;
    const float tw = static_cast<float>(tex->width());
    const float th = static_cast<float>(tex->height());
    const float scale = std::max(dst.width / tw, dst.height / th) * zoom;
    const float sw = dst.width / scale, sh = dst.height / scale;
    const nxui::Rect src{(tw - sw) * (0.5f + panX), (th - sh) * (0.5f + panY), sw, sh};
    if (radius > 0.f)
        r.drawTextureSubRounded(tex, src, dst, radius, tint);
    else
        r.drawTextureSub(tex, src, dst, tint);
}

void CardsChrome::drawArt(nxui::Renderer& r, const nxui::Texture* tex, float alpha, float zoom, float panX,
                          float panY, const nxui::Texture* blur) {
    if (!tex || !tex->valid() || alpha <= 0.f)
        return;
    const nxui::Rect screen{0.f, 0.f, 1280.f, 720.f};
    const float aspect = static_cast<float>(tex->width()) / static_cast<float>(tex->height());
    // Landscape art of any width (16:9 key art, 3:1 SteamGridDB heroes): fill
    // the whole screen, cropping the sides, like the PS5 and the Steam library
    // do. Heroes are composed for that crop. (OmniLaunch-Mod)
    if (aspect >= 1.3f) {
        drawCover(r, tex, screen, 0.f, kWhite.withAlpha(alpha), zoom, panX, panY);
        return;
    }
    // Portrait or square (e.g. a 600x900 cover): a blurred, dimmed copy fills
    // the screen and the art itself sits whole and sharp on the right.
    if (blur && blur->valid())
        drawCover(r, blur, screen, 0.f, nxui::Color(0.62f, 0.62f, 0.66f, alpha), zoom, 0.f, 0.f);
    else
        drawCover(r, tex, screen, 0.f, nxui::Color(0.22f, 0.22f, 0.25f, alpha), 1.f, 0.f, 0.f);
    const float h = 720.f * zoom;
    const float w = h * aspect;
    const nxui::Rect dst{1280.f - w, (720.f - h) * 0.5f, w, h};
    r.drawTexture(tex, dst, kWhite.withAlpha(alpha));
    // Soft left edge so the sharp art melts into the blur.
    constexpr int kStrips = 24;
    const float fadeW = std::min(160.f, w * 0.35f);
    const nxui::Color shade{0.05f, 0.06f, 0.09f, 1.f};
    for (int i = 0; i < kStrips; ++i) {
        const float a = 0.55f * alpha * (1.f - static_cast<float>(i) / kStrips);
        r.drawRect({dst.x + fadeW * i / kStrips, dst.y, fadeW / kStrips + 1.f, dst.height}, shade.withAlpha(a));
    }
}

void CardsChrome::icon(nxui::Renderer& r, const char* name, float cx, float cy, float size, const nxui::Color& tint) {
    if (!name || !*name)
        return; // a circle with no glyph (e.g. a picture drawn over it)
    auto it = m_icons.find(name);
    if (it == m_icons.end()) {
        auto tex = std::make_unique<nxui::Texture>();
        if (!m_gpu || !tex->loadFromFile(*m_gpu, *m_ren, m_iconRoot + name + ".png", 0)) {
            DebugLog::log("[cards] icon missing: %s", name);
            tex.reset();
        }
        it = m_icons.emplace(name, std::move(tex)).first;
    }
    if (it->second && it->second->valid())
        r.drawTexture(it->second.get(), {cx - size * 0.5f, cy - size * 0.5f, size, size}, tint);
}

void CardsChrome::textMid(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float cy,
                          const nxui::Color& c) {
    if (s.empty())
        return;
    const nxui::Vec2 m = f.measure(s);
    r.drawText(s, {x, cy - m.y * 0.5f}, &f, c);
}

std::string CardsChrome::fit(nxui::Font& f, const std::string& s, float maxWidth) {
    if (f.measure(s).x <= maxWidth)
        return s;
    std::string out = s;
    while (!out.empty() && f.measure(out + "...").x > maxWidth) {
        out.pop_back();
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80)
            out.pop_back();
        if (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0xC0)
            out.pop_back();
    }
    return out + "...";
}

std::vector<std::string> CardsChrome::wrap(nxui::Font& f, const std::string& s, float maxWidth, int maxLines) {
    std::vector<std::string> lines;
    if (s.empty() || maxLines <= 0)
        return lines;
    std::vector<std::string> words;
    std::size_t at = 0;
    while (at < s.size()) {
        while (at < s.size() && s[at] == ' ') ++at;
        const std::size_t end = s.find(' ', at);
        if (at < s.size())
            words.push_back(s.substr(at, end == std::string::npos ? std::string::npos : end - at));
        at = end == std::string::npos ? s.size() : end;
    }
    std::string current;
    std::size_t w = 0;
    for (; w < words.size(); ++w) {
        const std::string candidate = current.empty() ? words[w] : current + " " + words[w];
        if (current.empty() || f.measure(candidate).x <= maxWidth) {
            current = candidate;
            continue;
        }
        if (static_cast<int>(lines.size()) + 1 == maxLines)
            break;
        lines.push_back(current);
        current = words[w];
    }
    if (w < words.size()) {
        // Out of lines with words left: mark the cut on the last line.
        for (std::size_t r = w; r < words.size(); ++r) current += " " + words[r];
        lines.push_back(fit(f, current, maxWidth));
    } else if (!current.empty()) {
        lines.push_back(f.measure(current).x <= maxWidth ? current : fit(f, current, maxWidth));
    }
    return lines;
}

void CardsChrome::glassCircle(nxui::Renderer& r, float cx, float cy, float d, bool focused, const char* name,
                              float iconSize, float time) {
    const nxui::Rect box{cx - d * 0.5f, cy - d * 0.5f, d, d};
    r.drawRoundedRect(box, focused ? nxui::Color(1.f, 1.f, 1.f, 0.22f) : glassTint(1.f), d * 0.5f);
    const float pulse = 0.8f + 0.2f * std::sin(time * 5.f);
    r.drawRoundedRectOutline(box, focused ? accent(pulse) : kGlassEdge, d * 0.5f, focused ? 3.f : 1.5f);
    icon(r, name, cx, cy, iconSize, kWhite);
}

// Default background (OmniLaunch-Mod), for titles without art and behind art
// that is still loading: deep blue with two soft, slowly drifting glows, a
// PS5-like look from a gradient and a few translucent circles (no textures).
void CardsChrome::drawDefaultBackground(nxui::Renderer& r, float time, bool motion, float alpha) {
    const nxui::Rect screen{0.f, 0.f, 1280.f, 720.f};
    r.drawGradientRect(screen, {0.05f, 0.09f, 0.21f, alpha}, {0.01f, 0.02f, 0.07f, alpha});
    const float t = motion ? time : 0.f;
    auto glow = [&](float cx, float cy, float radius, nxui::Color c) {
        constexpr int kLayers = 12;
        for (int i = 0; i < kLayers; ++i) {
            const float k = 1.f - static_cast<float>(i) / kLayers;
            r.drawCircle({cx, cy}, radius * k, c.withAlpha(c.a * alpha), 64);
        }
    };
    glow(960.f + 60.f * std::sin(t * 0.045f), 150.f + 30.f * std::cos(t * 0.06f), 520.f,
         nxui::Color(0.10f, 0.42f, 0.78f, 0.032f));
    glow(260.f + 50.f * std::cos(t * 0.05f), 640.f + 25.f * std::sin(t * 0.04f), 460.f,
         nxui::Color(0.30f, 0.22f, 0.70f, 0.030f));
}

void CardsChrome::drawBackground(nxui::Renderer& r, const nxui::Texture* current, float currentAlpha,
                                 const nxui::Texture* previous, float time, int hazePercent, bool bgMotion,
                                 const nxui::Texture* currentBlur, const nxui::Texture* previousBlur,
                                 float previousAlpha) {
    const nxui::Rect screen{0.f, 0.f, 1280.f, 720.f};
    drawDefaultBackground(r, time, bgMotion);
    // A very slight zoom only when motion is on: any zoom enlarges the art and
    // softens it (OmniLaunch-Mod).
    const float zoom = bgMotion ? (1.02f + 0.015f * std::sin(time * 0.11f)) : 1.f;
    const float panX = bgMotion ? 0.25f * std::sin(time * 0.07f) : 0.f;
    const float panY = bgMotion ? 0.2f * std::cos(time * 0.05f) : 0.f;
    if (previous && currentAlpha < 1.f)
        drawArt(r, previous, previousAlpha, zoom, panX * 0.1f, panY * 0.1f, previousBlur);
    if (current)
        drawArt(r, current, currentAlpha, zoom, panX * 0.1f, panY * 0.1f, currentBlur);
    // Haze (0..80 %): softened to 40 % of the setting so the art reads
    // clearly (PS5 look). Legibility comes from the scrims instead: a dark band
    // behind the top bar and a deep fade over the lower part of the screen,
    // where the title, info and Play button sit.
    // OmniLaunch-Mod: "Darken background" (0..90 %) is a real dimming now, so
    // the icons stand out from bright art.
    const float haze = std::clamp(hazePercent, 0, 90) * 0.01f;
    if (haze > 0.001f && (current || previous))
        r.drawRect(screen, {0.01f, 0.015f, 0.03f, haze});
    r.drawGradientRect({0.f, 0.f, 1280.f, 120.f}, {0.02f, 0.03f, 0.06f, 0.55f}, {0.02f, 0.03f, 0.06f, 0.f});
    r.drawGradientRect({0.f, 280.f, 1280.f, 440.f}, {0.02f, 0.03f, 0.06f, 0.f}, {0.02f, 0.03f, 0.06f, 0.82f});
}

void CardsChrome::drawTopBar(nxui::Renderer& r, const StatusSnapshot& st, TopButton focused, bool topZone,
                             float time) {
    // PS5-style top bar: plain white icons on the right (no glass circles);
    // only the focused one gets a soft circle and the accent ring. The left
    // side is left free for the page tabs drawn by CardsHomeActivity.
    const float y = kTopY;
    auto on = [&](TopButton b) { return topZone && focused == b; };
    const float pulse = 0.8f + 0.2f * std::sin(time * 5.f);
    auto topIcon = [&](float cx, const char* name, bool focus, float size) {
        if (focus) {
            r.drawCircle({cx, y}, kCircle * 0.5f, {1.f, 1.f, 1.f, 0.22f}, 32);
            r.drawRoundedRectOutline({cx - kCircle * 0.5f, y - kCircle * 0.5f, kCircle, kCircle}, accent(pulse),
                                     kCircle * 0.5f, 2.5f);
        }
        icon(r, name, cx, y, size, focus ? kWhite : kWhite.withAlpha(0.88f));
    };
    // OmniLaunch-Mod: no "..." menu, Sort or notifications icons any more.

    // Compact status: avatar, clock, battery. Temperature and free space are
    // left out to keep the bar clean.
    const float face = 30.f, gap = 12.f;
    // Battery (OmniLaunch-Mod): an icon with the percentage inside, as on the
    // lock screen; green while charging (bolt beside it), red when low.
    const float bw = 44.f, bh = 21.f;
    const float wClock = m_pill.measure(st.clock).x;
    const float bolt = st.charging ? 14.f : 0.f;
    const float width = face + 12.f + wClock + gap + bolt + bw + 4.f;
    float x = kPillRight - width;
    // Mini player (OmniLaunch-Mod), where the "..." and Sort icons were: only
    // while the owner's own song plays. A opens the Music player.
    m_musicHit = nxui::Rect();
    if (!st.localSong.empty()) {
        const float mw = 270.f, mh = 40.f;
        const nxui::Rect mp{x - 22.f - mw, y - mh * 0.5f, mw, mh};
        m_musicHit = mp;
        const bool focus = on(TopButton::Music);
        r.drawRoundedRect(mp, {1.f, 1.f, 1.f, focus ? 0.24f : 0.12f}, mh * 0.5f);
        if (focus)
            r.drawRoundedRectOutline(mp.expanded(3.f), accent(pulse), mh * 0.5f + 3.f, 2.5f);
        // Equalizer bars (still when paused).
        for (int i = 0; i < 3; ++i) {
            const float hgt = st.localPaused ? 5.f
                : 4.f + 9.f * (0.5f + 0.5f * std::sin(time * (5.f + i * 1.7f) + i));
            r.drawRoundedRect({mp.x + 16.f + i * 6.f, y + 7.f - hgt, 4.f, hgt}, kGreen, 2.f);
        }
        const float tx = mp.x + 44.f;
        const float ts = 0.8f;
        const std::string title = fit(m_pill, st.localSong, (mp.width - 60.f) / ts);
        const nxui::Vec2 tsz = m_pill.measure(title);
        r.pushClipRect({tx, mp.y, mp.width - 56.f, mp.height});
        r.drawText(title, {tx, y - tsz.y * ts * 0.5f}, &m_pill, kWhite.withAlpha(0.92f), ts);
        r.popClipRect();
    }
    // Receiving files (LocalSend) in the same status area, left of the player.
    if (st.receiveProgress >= 0.f) {
        const float rw = 150.f, rh = 40.f;
        const float right = m_musicHit.width > 0.f ? m_musicHit.x - 12.f : x - 22.f;
        const nxui::Rect rc{right - rw, y - rh * 0.5f, rw, rh};
        r.drawRoundedRect(rc, {1.f, 1.f, 1.f, 0.12f}, rh * 0.5f);
        // Arrow down into a tray.
        const float ax = rc.x + 22.f;
        r.drawRect({ax - 1.5f, y - 10.f, 3.f, 12.f}, kWhite);
        r.drawTriangle({ax - 7.f, y + 1.f}, {ax + 7.f, y + 1.f}, {ax, y + 8.f}, kWhite);
        r.drawRect({ax - 9.f, y + 10.f, 18.f, 2.f}, kWhite.withAlpha(0.8f));
        const std::string pct = std::to_string(static_cast<int>(st.receiveProgress * 100.f)) + "%";
        textMid(r, m_pill, pct, rc.x + 44.f, y - 3.f, kWhite);
        const nxui::Rect bar{rc.x + 44.f, y + 9.f, rw - 62.f, 3.f};
        r.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.25f}, 1.5f);
        r.drawRoundedRect({bar.x, bar.y, bar.width * std::clamp(st.receiveProgress, 0.f, 1.f), 3.f}, kGreen, 1.5f);
    }
    const nxui::Rect faceRect{x, y - face * 0.5f, face, face};
    m_userHit = faceRect.expanded(8.f);
    m_playersHit = nxui::Rect();
    if (st.avatar && st.avatar->valid())
        r.drawTextureRounded(st.avatar, faceRect, face * 0.5f, kWhite);
    else
        r.drawCircle({x + face * 0.5f, y}, face * 0.5f, {1.f, 1.f, 1.f, 0.3f}, 32);
    if (on(TopButton::User))
        r.drawRoundedRectOutline({faceRect.x - 5.f, faceRect.y - 5.f, face + 10.f, face + 10.f}, accent(pulse),
                                 face * 0.5f + 5.f, 2.5f);
    x += face + 12.f;
    textMid(r, m_pill, st.clock, x, y, kWhite);
    x += wClock + gap;
    if (st.charging) {
        r.drawTriangle({x + 6.f, y - 9.f}, {x - 1.f, y + 2.f}, {x + 5.f, y + 1.f}, kGreen);
        r.drawTriangle({x + 4.f, y - 1.f}, {x + 10.f, y - 2.f}, {x + 3.f, y + 9.f}, kGreen);
        x += bolt;
    }
    const nxui::Rect body{x, y - bh * 0.5f, bw, bh};
    r.drawRoundedRect(body, {1.f, 1.f, 1.f, 0.28f}, 6.f);
    if (st.batteryPercent >= 0) {
        const float lvl = std::clamp(st.batteryPercent / 100.f, 0.f, 1.f);
        const nxui::Color fill = st.batteryPercent <= 15 ? nxui::Color(1.f, 0.36f, 0.32f, 1.f)
                               : st.charging ? kGreen : nxui::Color(1.f, 1.f, 1.f, 0.95f);
        if (lvl > 0.f) {
            r.pushClipRect({body.x, body.y, body.width * lvl, body.height});
            r.drawRoundedRect(body, fill, 6.f);
            r.popClipRect();
        }
        const std::string pct = std::to_string(st.batteryPercent);
        const float ts = 0.72f;
        const nxui::Vec2 sz = m_pill.measure(pct);
        r.drawText(pct, {body.x + (bw - sz.x * ts) * 0.5f, y - sz.y * ts * 0.5f}, &m_pill,
                   {0.06f, 0.07f, 0.10f, 0.92f}, ts);
    }
    r.drawRoundedRect({body.right() + 1.5f, y - 4.f, 3.f, 8.f}, {1.f, 1.f, 1.f, 0.45f}, 1.5f);

    topIcon(kPowerX, "power", on(TopButton::Power), kTopIcon);
    topIcon(kGearX, "gear", on(TopButton::Settings), kTopIcon + 2.f);
}

} // namespace cards
