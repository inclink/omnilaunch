#include "cards/CardsChrome.hpp"
#include "cards/CardsLayout.hpp"
#include "core/DebugLog.hpp"
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>

namespace cards {

using namespace layout;

const nxui::Color CardsChrome::kWhite{1.f, 1.f, 1.f, 1.f};
const nxui::Color CardsChrome::kGlassEdge{1.f, 1.f, 1.f, 0.20f};
const nxui::Color CardsChrome::kGreen{0.204f, 0.78f, 0.349f, 1.f};
const nxui::Color CardsChrome::kInstallInk{0.36f, 0.78f, 1.f, 1.f};

nxui::Color CardsChrome::chargeColor() {
    // A calmer green than kGreen (less saturated), or white.
    return s_chargeChoice == 1 ? nxui::Color(0.96f, 0.97f, 1.f, 1.f) : nxui::Color(0.47f, 0.84f, 0.58f, 1.f);
}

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

void CardsChrome::textMarquee(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float y, float maxW,
                              const nxui::Color& c, bool alignRight) {
    const float w = f.measure(s).x;
    if (w <= maxW || maxW <= 4.f) {
        textMid(r, f, s, alignRight ? x + maxW - w : x, y, c);
        return;
    }
    using clock = std::chrono::steady_clock;
    static const clock::time_point start = clock::now();
    const float now = std::chrono::duration<float>(clock::now() - start).count();
    const float travel = w - maxW + 8.f, speed = 28.f, move = travel / speed, rest = 1.6f;
    const float cycle = (rest + move) * 2.f;
    const float t = std::fmod(now, cycle);
    float off = 0.f;
    if (t < rest) off = 0.f;
    else if (t < rest + move) off = (t - rest) * speed;
    else if (t < rest * 2.f + move) off = travel;
    else off = travel - (t - rest * 2.f - move) * speed;
    const float h = f.measure("Ag").y + 8.f;
    r.pushClipRect({x, y - h * 0.5f, maxW, h});
    textMid(r, f, s, x - off, y, c);
    r.popClipRect();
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
namespace {
const nxui::Texture* s_defaultPicture = nullptr;
}

void CardsChrome::setDefaultPicture(const nxui::Texture* tex) { s_defaultPicture = tex; }

void CardsChrome::drawDefaultBackground(nxui::Renderer& r, float time, bool motion, float alpha) {
    const nxui::Rect screen{0.f, 0.f, 1280.f, 720.f};
    if (s_defaultPicture && s_defaultPicture->valid()) {
        // The owner's own picture (Settings > Default background).
        r.drawRect(screen, {0.02f, 0.03f, 0.06f, alpha});
        drawArt(r, s_defaultPicture, alpha);
        r.drawRect(screen, {0.f, 0.f, 0.f, 0.25f * alpha});
        return;
    }
    // Deep blue with depth: a far glow, two nearer ones that drift at
    // different speeds, light specks rising slowly (nearer = bigger, faster,
    // brighter) and a vignette. Gradients and translucent circles only.
    r.drawGradientRect(screen, {0.04f, 0.08f, 0.20f, alpha}, {0.01f, 0.015f, 0.05f, alpha});
    const float t = motion ? time : 0.f;
    // Few, small-ish layers: large translucent circles cost fill rate on
    // every frame, so this stays light (it was making the HOME slower).
    auto glow = [&](float cx, float cy, float radius, nxui::Color c) {
        constexpr int kLayers = 5;
        for (int i = 0; i < kLayers; ++i) {
            const float k = 1.f - static_cast<float>(i) / kLayers;
            r.drawCircle({cx, cy}, radius * k, c.withAlpha(c.a * alpha), 40);
        }
    };
    glow(980.f + 70.f * std::sin(t * 0.045f), 140.f + 35.f * std::cos(t * 0.06f), 420.f,
         nxui::Color(0.10f, 0.45f, 0.82f, 0.06f));
    glow(240.f + 60.f * std::cos(t * 0.05f), 660.f + 30.f * std::sin(t * 0.04f), 380.f,
         nxui::Color(0.34f, 0.22f, 0.74f, 0.06f));
    // Specks: three depths.
    for (int i = 0; i < 14; ++i) {
        const float h1 = std::fmod(static_cast<float>(i) * 0.6180339f, 1.f);
        const float h2 = std::fmod(static_cast<float>(i) * 0.4142135f + 0.3f, 1.f);
        const int depth = i % 3; // 0 far .. 2 near
        const float speed = 4.f + depth * 6.f;
        const float size = 1.2f + depth * 1.1f;
        const float px = h1 * 1280.f + 14.f * std::sin(t * 0.3f + i);
        const float py = 760.f - std::fmod(h2 * 760.f + t * speed, 780.f);
        const float tw = 0.5f + 0.5f * std::sin(t * (0.6f + depth * 0.3f) + i * 1.7f);
        r.drawCircle({px, py}, size, nxui::Color(0.75f, 0.85f, 1.f, (0.05f + 0.07f * depth) * tw * alpha), 12);
    }
    // Vignette.
    r.drawGradientRect({0.f, 0.f, 1280.f, 160.f}, {0.f, 0.f, 0.f, 0.35f * alpha}, {0.f, 0.f, 0.f, 0.f});
    r.drawGradientRect({0.f, 520.f, 1280.f, 200.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.40f * alpha});
}

// Music wave along the bottom of the HOME (OmniLaunch-Mod): one rounded bar
// per band, rising with the music, fading upward, with a soft base glow.
void CardsChrome::drawConsoleIcon(nxui::Renderer& r, float cx, float cy, float h, float fill, float a) {
    const float k = h / 17.f;
    const float jw = 7.f * k, bw = 27.f * k, rr = 3.5f * k;
    const float x0 = cx - (bw + jw * 2.f) * 0.5f, y0 = cy - h * 0.5f;
    const nxui::Rect body{x0 + jw, y0, bw, h};
    r.drawRoundedRect({x0, y0, jw + 3.f * k, h}, {0.f, 0.74f, 0.89f, a}, rr);
    r.drawRoundedRect({body.right() - 3.f * k, y0, jw + 3.f * k, h}, {1.f, 0.36f, 0.33f, a}, rr);
    r.drawCircle({x0 + 3.2f * k, y0 + 4.5f * k}, 1.5f * k, {0.f, 0.f, 0.f, 0.6f * a}, 10);
    r.drawCircle({body.right() + 2.8f * k, y0 + h - 4.5f * k}, 1.5f * k, {0.f, 0.f, 0.f, 0.6f * a}, 10);
    r.drawRect(body, {0.27f, 0.28f, 0.31f, a});
    r.drawRect({body.x + k, body.y + k, body.width - 2.f * k, body.height - 2.f * k}, {0.02f, 0.02f, 0.03f, a});
    const nxui::Rect screen{body.x + 3.f * k, body.y + 2.5f * k, body.width - 6.f * k, body.height - 5.f * k};
    r.drawRect(screen, {0.13f, 0.14f, 0.16f, a});
    if (fill > 0.f)
        r.drawRect({screen.x, screen.y, screen.width * std::min(1.f, fill), screen.height}, kInstallInk.withAlpha(0.9f * a));
}

void CardsChrome::drawMicroSdIcon(nxui::Renderer& r, float cx, float cy, float h, float a) {
    // A micro SD card: the step on the right side, gold contacts at the top.
    const float w = h * 0.74f;
    const float x = cx - w * 0.5f, y = cy - h * 0.5f;
    const nxui::Color body{0.92f, 0.93f, 0.95f, a};
    const float rr = h * 0.08f;
    r.drawRoundedRect({x, y, w * 0.80f, h * 0.48f}, body, rr);              // top, narrower
    r.drawRoundedRect({x, y + h * 0.40f, w, h * 0.60f}, body, rr);          // bottom, full width
    r.drawTriangle({x + w * 0.80f - 1.f, y + h * 0.30f}, {x + w * 0.80f - 1.f, y + h * 0.41f},
                   {x + w, y + h * 0.41f}, body);                           // the slant of the step
    for (int i = 0; i < 4; ++i)                                             // contacts
        r.drawRoundedRect({x + w * (0.10f + 0.17f * i), y + h * 0.06f, w * 0.11f, h * 0.22f},
                          {0.85f, 0.67f, 0.25f, a}, 1.f);
    r.drawRoundedRect({x + w * 0.18f, y + h * 0.62f, w * 0.64f, h * 0.22f}, {0.f, 0.f, 0.f, 0.18f * a}, 2.f); // label
}

void CardsChrome::drawWave(nxui::Renderer& r, const float* bands, const float* peaks, int count, float maxH,
                           const nxui::Color& color, int style, float vis, bool glow) {
    if (count <= 0 || vis <= 0.003f)
        return;
    const float step = 1280.f / static_cast<float>(count);
    const float opacity = color.a * vis;
    // Below this a band counts as silent: no 1-pixel line flickering along
    // the bottom while the music is quiet.
    auto level = [&](int i) {
        const float lv = std::clamp(bands[i], 0.f, 1.f);
        return lv < 0.03f ? 0.f : (lv - 0.03f) / 0.97f;
    };
    // A soft floor glow under every style.
    if (glow)
        r.drawGradientRect({0.f, 720.f - maxH * 0.45f, 1280.f, maxH * 0.45f}, color.withAlpha(0.f),
                           color.withAlpha(0.14f * opacity));
    auto hsv = [](float h, float sat, float val) {
        h = h - std::floor(h);
        const float k = h * 6.f;
        const int i = static_cast<int>(k) % 6;
        const float f = k - std::floor(k);
        const float p = val * (1.f - sat), q = val * (1.f - f * sat), t = val * (1.f - (1.f - f) * sat);
        switch (i) {
            case 0: return nxui::Color(val, t, p, 1.f);
            case 1: return nxui::Color(q, val, p, 1.f);
            case 2: return nxui::Color(p, val, t, 1.f);
            case 3: return nxui::Color(p, q, val, 1.f);
            case 4: return nxui::Color(t, p, val, 1.f);
            default: return nxui::Color(val, p, q, 1.f);
        }
    };
    if (style == 1 || style == 2) {
        // Blocks, as on the old hi-fi and media-player equalisers.
        const float bw = std::max(3.f, step - 5.f);
        constexpr float kBlock = 8.f, kGapY = 3.f;
        const int rows = std::max(1, static_cast<int>(maxH / (kBlock + kGapY)));
        for (int i = 0; i < count; ++i) {
            const float x = i * step + (step - bw) * 0.5f;
            const int lit = static_cast<int>(std::round(level(i) * rows));
            for (int k = 0; k < lit; ++k) {
                const float f = static_cast<float>(k) / static_cast<float>(std::max(1, rows - 1));
                nxui::Color c = style == 1
                    ? (f < 0.55f ? nxui::Color(0.25f, 0.92f, 0.35f, 1.f)
                       : f < 0.82f ? nxui::Color(0.98f, 0.85f, 0.20f, 1.f) : nxui::Color(1.f, 0.30f, 0.25f, 1.f))
                    : hsv(static_cast<float>(i) / static_cast<float>(count) + f * 0.08f, 0.75f, 1.f);
                const float yb = 720.f - (k + 1) * (kBlock + kGapY);
                r.drawRect({x, yb, bw, kBlock}, c.withAlpha(opacity * (0.55f + 0.45f * f)));
            }
            if (peaks) { // the cap that falls slowly after a beat
                const float pk = std::clamp(peaks[i], 0.f, 1.f);
                const int prow = static_cast<int>(std::round(pk * rows));
                if (prow > 0 && prow >= lit) {
                    const float yb = 720.f - prow * (kBlock + kGapY) - 1.f;
                    const nxui::Color c = style == 1 ? nxui::Color(1.f, 1.f, 1.f, 1.f)
                                                     : hsv(static_cast<float>(i) / static_cast<float>(count), 0.5f, 1.f);
                    r.drawRect({x, yb, bw, 3.f}, c.withAlpha(opacity));
                }
            }
        }
        return;
    }
    if (style == 3) {
        // Rounded pills, growing up and down from a line above the bottom.
        const float bw = std::max(4.f, step - 7.f);
        const float mid = 720.f - maxH * 0.5f - 8.f;
        for (int i = 0; i < count; ++i) {
            const float lv = level(i);
            if (lv <= 0.f) continue;
            const float h = std::max(bw, maxH * lv);
            const nxui::Rect b{i * step + (step - bw) * 0.5f, mid - h * 0.5f, bw, h};
            r.drawRoundedRect(b, color.withAlpha(opacity * (0.45f + 0.55f * lv)), bw * 0.5f);
        }
        return;
    }
    if (style == 4) {
        // Dots riding the level, with a faint stem.
        const float d = std::max(3.f, std::min(10.f, step * 0.55f));
        for (int i = 0; i < count; ++i) {
            const float lv = level(i);
            if (lv <= 0.f) continue;
            const float cx = i * step + step * 0.5f;
            const float cy = 720.f - 8.f - maxH * lv;
            r.drawRect({cx - 1.f, cy, 2.f, 720.f - cy}, color.withAlpha(opacity * 0.18f));
            r.drawCircle({cx, cy}, d * 0.5f, color.withAlpha(opacity * (0.6f + 0.4f * lv)), 12);
        }
        return;
    }
    // 0: gradient bars (the original).
    const float bw = std::max(2.f, step - 5.f);
    for (int i = 0; i < count; ++i) {
        const float lv = level(i);
        if (lv <= 0.f) continue;
        const float h = maxH * lv;
        const nxui::Rect b{i * step + (step - bw) * 0.5f, 720.f - h, bw, h};
        r.drawGradientRect(b, color.withAlpha(opacity * (0.25f + 0.35f * lv)), color.withAlpha(opacity));
    }
}

void CardsChrome::drawBackground(nxui::Renderer& r, const nxui::Texture* current, float currentAlpha,
                                 const nxui::Texture* previous, float time, int hazePercent, bool bgMotion,
                                 const nxui::Texture* currentBlur, const nxui::Texture* previousBlur,
                                 float previousAlpha, const float* currentFrame, const float* previousFrame) {
    const nxui::Rect screen{0.f, 0.f, 1280.f, 720.f};
    // Under art that already covers the screen it would never be seen.
    if (!(current && current->valid() && currentAlpha >= 0.999f))
        drawDefaultBackground(r, time, bgMotion);
    // A very slight zoom only when motion is on: any zoom enlarges the art and
    // softens it (OmniLaunch-Mod).
    const float zoom = bgMotion ? (1.02f + 0.015f * std::sin(time * 0.11f)) : 1.f;
    const float panX = bgMotion ? 0.25f * std::sin(time * 0.07f) : 0.f;
    const float panY = bgMotion ? 0.2f * std::cos(time * 0.05f) : 0.f;
    // The owner's framing of a title's art ("Adjust background"): pan
    // -0.5..0.5 and zoom 1..2.5, with the slow drift on top. (OmniLaunch-Mod)
    auto framed = [&](const nxui::Texture* tex, float alpha, const float* f, const nxui::Texture* blur) {
        const float fz = f ? std::clamp(f[2], 1.f, 2.5f) : 1.f;
        const float fx = f ? f[0] : 0.f, fy = f ? f[1] : 0.f;
        drawArt(r, tex, alpha, zoom * fz, std::clamp(fx + panX * 0.1f, -0.5f, 0.5f),
                std::clamp(fy + panY * 0.1f, -0.5f, 0.5f), blur);
    };
    if (previous && currentAlpha < 1.f)
        framed(previous, previousAlpha, previousFrame, previousBlur);
    if (current)
        framed(current, currentAlpha, currentFrame, currentBlur);
    // Haze (0..80 %): softened to 40 % of the setting so the art reads
    // clearly (PS5 look). Legibility comes from the scrims instead: a dark band
    // behind the top bar and a deep fade over the lower part of the screen,
    // where the title, info and Play button sit.
    // OmniLaunch-Mod: "Darken background" (0..90 %) is a real dimming now, so
    // the icons stand out from bright art.
    const float haze = std::clamp(hazePercent, 0, 90) * 0.01f;
    // The dimming follows the art in and out (it switched on and off at
    // once = a jump at the start and the end of a fade). OmniLaunch-Mod.
    const float artK = std::max(current ? currentAlpha : 0.f, (previous && currentAlpha < 1.f) ? previousAlpha : 0.f);
    if (haze > 0.001f && artK > 0.f)
        r.drawRect(screen, {0.01f, 0.015f, 0.03f, haze * std::min(1.f, artK)});
    r.drawGradientRect({0.f, 0.f, 1280.f, 120.f}, {0.02f, 0.03f, 0.06f, 0.55f}, {0.02f, 0.03f, 0.06f, 0.f});
    // The lower shade keeps the title, the info and Play readable; lighter
    // and lower than before.
    r.drawGradientRect({0.f, 340.f, 1280.f, 380.f}, {0.02f, 0.03f, 0.06f, 0.f}, {0.02f, 0.03f, 0.06f, 0.66f});
}

// Status capsules left of the clock (OmniLaunch-Mod), "Dynamic Island"
// style: your music, a transfer in progress, the computer on USB. Each one
// grows in and out smoothly; when they do not all fit at full size, all but
// the first shrink to round badges. Up to three.
void CardsChrome::drawIslands(nxui::Renderer& r, const StatusSnapshot& st, float right, float y, float time,
                              bool musicFocus, float pulse) {
    const float dt = std::clamp(time - m_islandTime, 0.f, 0.05f);
    m_islandTime = time;
    enum { kReceive = 0, kMusic = 1, kUsb = 2, kInstall = 3 };
    const bool want[4] = {st.receiveProgress >= 0.f || st.receiveListening, !st.localSong.empty(), st.usbConnected,
                          st.installProgress >= 0.f};
    const bool receiving = st.receiveProgress >= 0.f;
    constexpr float kBadge = 40.f, kGap = 10.f;
    // Right to left from the clock: USB (small, fixed), a game card being
    // installed, the transfer, then the song, which gives up width first (its
    // title is cut) so nothing is ever pushed over the page tabs.
    static const int kOrder[4] = {kUsb, kInstall, kReceive, kMusic};
    // The install capsule is as wide as its text needs (never cut).
    // Wide (percentage and bar) only for a while after a page change; the
    // rest of the time a small badge with the console filling up.
    const float installFull = st.installProgress < 0.f ? 0.f
        : st.installExpanded ? std::clamp(m_pill.measure(st.installLabel + " 100%").x * 0.8f + 84.f, 180.f, 310.f)
                             : 56.f; // compact: room for the console
    // USB: just wide enough for its trident and "PC" (OmniLaunch-Mod).
    const float usbFull = 40.f + m_pill.measure("PC").x + 18.f;
    const float kFull[4] = {150.f, 280.f, usbFull, installFull};
    const float room = std::max(0.f, right - m_islandsLeft);
    float target[4] = {0.f, 0.f, 0.f, 0.f};
    {
        int shown = 0;
        float fixed = 0.f;
        for (int i : {kUsb, kInstall, kReceive})
            if (want[i]) {
                // Receive files only listening: just its round icon.
                const float full = (i == kReceive && !receiving) ? kBadge : kFull[i];
                target[i] = full;
                fixed += full;
                ++shown;
            }
        if (want[kMusic]) ++shown;
        const float gaps = shown > 1 ? kGap * static_cast<float>(shown - 1) : 0.f;
        if (want[kMusic]) {
            // The song comes first: when it would be too short to read, the
            // transfer and USB give their width up (round badges) before it does.
            constexpr float kMusicMin = 210.f;
            if (room - fixed - gaps < kMusicMin)
                for (int i : {kReceive, kUsb, kInstall})
                    if (want[i] && target[i] > kBadge) {
                        fixed -= target[i] - kBadge;
                        target[i] = kBadge;
                    }
            target[kMusic] = std::clamp(room - fixed - gaps, kBadge, kFull[kMusic]);
        }
        // Still too wide: the transfer and USB become round badges.
        float total = gaps;
        for (int i = 0; i < 4; ++i) total += target[i];
        for (int i : {kReceive, kUsb, kInstall}) {
            if (total <= room || !want[i]) continue;
            total -= target[i] - kBadge;
            target[i] = kBadge;
        }
        if (want[kMusic] && total > room)
            target[kMusic] = kBadge;
    }
    // Each width follows a soft spring with a little overshoot: a new island
    // pops out of a dot and settles, a leaving one shrinks back into it.
    for (int i = 0; i < 4; ++i) {
        constexpr float kK = 220.f, kD = 22.f;
        const float acc = (target[i] - m_islandW[i]) * kK - m_islandV[i] * kD;
        m_islandV[i] += acc * dt;
        m_islandW[i] += m_islandV[i] * dt;
        if (target[i] == 0.f && m_islandW[i] < 1.f) { m_islandW[i] = 0.f; m_islandV[i] = 0.f; }
        if (std::abs(target[i] - m_islandW[i]) < 0.3f && std::abs(m_islandV[i]) < 2.f) {
            m_islandW[i] = target[i];
            m_islandV[i] = 0.f;
        }
    }
    m_musicHit = nxui::Rect();
    float xr = right;
    for (int i : kOrder) {
        const float w = std::max(0.f, m_islandW[i]);
        if (w < 2.f) continue;
        // Height grows with the width at first (a dot becomes a capsule).
        const float h = std::min(40.f, 12.f + w * 0.9f);
        const float a = std::clamp(w / kBadge, 0.f, 1.f);
        // Content fades in once the capsule is nearly open.
        const float content = std::clamp((w - kBadge * 0.7f) / (kBadge * 0.5f), 0.f, 1.f) * a;
        const nxui::Rect cap{xr - w, y - h * 0.5f, w, h};
        xr -= w + kGap * std::min(1.f, w / kBadge);
        const bool focus = i == kMusic && musicFocus;
        r.drawRoundedRect(cap, {0.f, 0.f, 0.f, 0.42f * a}, h * 0.5f);
        r.drawRoundedRect(cap, {1.f, 1.f, 1.f, (focus ? 0.22f : 0.10f) * a}, h * 0.5f);
        if (focus)
            r.drawRoundedRectOutline(cap.expanded(3.f), accent(pulse * a), h * 0.5f + 3.f, 2.5f);
        if (content <= 0.01f)
            continue;
        r.pushClipRect(cap);
        const float cx = cap.x + 20.f;
        {
        const float a = content; // the drawings inside fade with the opening
        if (i == kMusic) {
            m_musicHit = cap;
            for (int k = 0; k < 3; ++k) {
                const float hh = st.localPaused ? 5.f
                    : 4.f + 9.f * (0.5f + 0.5f * std::sin(time * (5.f + k * 1.7f) + k));
                r.drawRoundedRect({cx - 8.f + k * 6.f, y + 7.f - hh, 4.f, hh}, kGreen.withAlpha(a), 2.f);
            }
            if (w > kBadge + 20.f) {
                // The title glides slowly (with rests) when it does not fit.
                const float ts = 0.8f;
                const nxui::Vec2 tsz = m_pill.measure(st.localSong);
                const float avail = w - 58.f;
                const float tw = tsz.x * ts;
                float off = 0.f;
                if (tw > avail) {
                    const float travel = tw - avail, speed = 26.f, move = travel / speed;
                    const float cycle = 1.8f + move + 1.8f + move;
                    const float t = std::fmod(time, cycle);
                    off = t < 1.8f ? 0.f : t < 1.8f + move ? (t - 1.8f) * speed
                        : t < 3.6f + move ? travel : travel - (t - 3.6f - move) * speed;
                }
                r.pushClipRect({cap.x + 44.f, cap.y, avail, cap.height});
                r.drawText(st.localSong, {cap.x + 44.f - off, y - tsz.y * ts * 0.5f}, &m_pill,
                           kWhite.withAlpha(0.92f * a), ts);
                r.popClipRect();
            }
        } else if (i == kReceive) {
            // One icon for both states (OmniLaunch-Mod): a tray with an arrow.
            // Listening: it rests and breathes softly. Receiving: the arrow
            // keeps dropping into the tray, with the progress beside it.
            const float p = std::clamp(st.receiveProgress, 0.f, 1.f);
            const float breathe = receiving ? 1.f : 0.65f + 0.35f * (0.5f + 0.5f * std::sin(time * 2.2f));
            const nxui::Color ink = kWhite.withAlpha(a * breathe);
            const float drop = receiving ? std::fmod(time * 1.6f, 1.f) : 0.f;
            const float ay = y - 3.f + (receiving ? (drop * 7.f - 3.f) : 0.f);
            const float aa = receiving ? std::sin(drop * 3.14159f) : 1.f;
            r.drawRect({cx - 1.5f, ay - 8.f, 3.f, 9.f}, ink.withAlpha(ink.a * aa));
            r.drawTriangle({cx - 6.f, ay + 1.f}, {cx + 6.f, ay + 1.f}, {cx, ay + 7.f}, ink.withAlpha(ink.a * aa));
            // Tray (U).
            r.drawRect({cx - 9.f, y + 9.f, 18.f, 2.f}, ink);
            r.drawRect({cx - 9.f, y + 4.f, 2.f, 6.f}, ink);
            r.drawRect({cx + 7.f, y + 4.f, 2.f, 6.f}, ink);
            if (receiving && w > kBadge + 20.f) {
                const std::string pct = std::to_string(static_cast<int>(p * 100.f)) + "%";
                textMid(r, m_pill, pct, cap.x + 44.f, y - 3.f, kWhite.withAlpha(a));
                const nxui::Rect bar{cap.x + 44.f, y + 9.f, w - 62.f, 3.f};
                r.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.25f * a}, 1.5f);
                r.drawRoundedRect({bar.x, bar.y, bar.width * p, 3.f}, chargeColor().withAlpha(a), 1.5f);
            } else if (receiving) {
                r.drawRoundedRect({cap.x + 6.f, cap.bottom() - 6.f, (w - 12.f) * p, 3.f}, chargeColor().withAlpha(a), 1.5f);
            }
        } else if (i == kInstall) {
            // A game card going into a Switch (OmniLaunch-Mod), drawn small
            // and flat after the real thing: the tablet (black bezel, dark
            // screen that fills with the progress) between the two Joy-Con,
            // all the same height; the card (red label at the top, a small
            // arrow at the bottom) drops in bottom first through the top slot.
            const float p = std::clamp(st.installProgress, 0.f, 1.f);
            // A little bigger than the other badges (OmniLaunch-Mod).
            // Centred in the badge (it sat low), a size up (OmniLaunch-Mod).
            const float H = 19.f, jw = 7.8f, bw = 30.f;
            const float icx = cap.x + std::min(w, 56.f) * 0.5f;
            const float x0 = icx - (bw + jw * 2.f) * 0.5f, y0 = y - H * 0.5f + 3.f;
            const nxui::Rect body{x0 + jw, y0, bw, H};
            r.drawRoundedRect({x0, y0, jw + 3.f, H}, {0.f, 0.74f, 0.89f, a}, 3.5f);
            r.drawRoundedRect({body.right() - 3.f, y0, jw + 3.f, H}, {1.f, 0.36f, 0.33f, a}, 3.5f);
            r.drawCircle({x0 + 3.2f, y0 + 4.5f}, 1.5f, {0.f, 0.f, 0.f, 0.6f * a}, 10);         // left stick
            r.drawCircle({body.right() + 2.8f, y0 + H - 4.5f}, 1.5f, {0.f, 0.f, 0.f, 0.6f * a}, 10); // right stick
            r.drawRect(body, {0.27f, 0.28f, 0.31f, a});                                          // frame
            r.drawRect({body.x + 1.f, body.y + 1.f, body.width - 2.f, body.height - 2.f}, {0.02f, 0.02f, 0.03f, a});
            const nxui::Rect screen{body.x + 3.f, body.y + 2.5f, body.width - 6.f, body.height - 5.f};
            r.drawRect(screen, {0.13f, 0.14f, 0.16f, a});
            r.drawRect({screen.x, screen.y, screen.width * p, screen.height}, kInstallInk.withAlpha(0.9f * a));
            // The card, dropping in with a soft settle, then fading.
            const float cycle = 1.7f;
            const float t = std::fmod(time, cycle) / cycle;
            float k = std::clamp(t / 0.55f, 0.f, 1.f);
            const float c1 = 1.4f, c3 = c1 + 1.f; // ease out back
            k = 1.f + c3 * std::pow(k - 1.f, 3.f) + c1 * std::pow(k - 1.f, 2.f);
            const float fade = t < 0.75f ? 1.f : std::max(0.f, 1.f - (t - 0.75f) / 0.2f);
            const float cw = 11.f, ch = 14.f;
            const float startY = y - 26.f, endY = body.y - ch + 5.f; // its bottom ends inside the slot
            const float cy0 = startY + (endY - startY) * k;
            const float cx0 = icx - cw * 0.5f;
            r.pushClipRect({cap.x, cap.y, std::max(44.f, w), body.y - cap.y});
            const float fa = a * fade;
            r.drawRoundedRect({cx0, cy0, cw, ch}, {0.20f, 0.21f, 0.23f, fa}, 1.5f);              // shell
            r.drawRect({cx0 + 1.f, cy0 + 1.f, cw - 2.f, 3.f}, {0.90f, 0.10f, 0.12f, fa});       // red label
            r.drawRect({cx0 + 1.f, cy0 + 4.f, cw - 2.f, 5.f}, {1.f, 1.f, 1.f, fa});              // white label
            r.drawTriangle({icx - 1.6f, cy0 + ch - 2.2f}, {icx + 1.6f, cy0 + ch - 2.2f}, {icx, cy0 + ch - 0.6f},
                           {0.f, 0.f, 0.f, 0.7f * fa});                                         // arrow
            r.popClipRect();
            // A short glow along the slot as it goes in.
            const float glow = t > 0.42f && t < 0.75f ? std::sin((t - 0.42f) / 0.33f * 3.14159f) : 0.f;
            if (glow > 0.f)
                r.drawRoundedRect({body.x + 3.f, body.y - 1.5f, body.width - 6.f, 1.5f}, kInstallInk.withAlpha(a * glow), 0.75f);
            if (w > 0.f && m_islandW[kInstall] > 56.f + 20.f) {
                const std::string text = st.installLabel + " " + std::to_string(static_cast<int>(p * 100.f)) + "%";
                const float ts = 0.8f;
                const nxui::Vec2 tsz = m_pill.measure(text);
                r.drawText(text, {cap.x + 58.f, y - 4.f - tsz.y * ts * 0.5f}, &m_pill, kWhite.withAlpha(a), ts);
                const float iw = m_islandW[kInstall];
                const nxui::Rect bar{cap.x + 58.f, y + 9.f, iw - 76.f, 3.f};
                r.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.25f * a}, 1.5f);
                r.drawRoundedRect({bar.x, bar.y, std::max(3.f, bar.width * p), 3.f}, kInstallInk.withAlpha(a), 1.5f);
            }
        } else {
            // The USB trident: a stem with an arrow head, a branch ending in
            // a circle (left) and one ending in a square (right), a round base.
            const nxui::Color c = kWhite.withAlpha(a);
            const float top = y - 12.f, bottom = y + 8.f;
            r.drawRect({cx - 1.f, top + 4.f, 2.f, bottom - top - 4.f}, c);
            r.drawTriangle({cx - 4.f, top + 5.f}, {cx + 4.f, top + 5.f}, {cx, top - 1.f}, c);
            r.drawCircle({cx, bottom + 2.f}, 3.f, c, 16);
            // Left branch: up-left from the stem, to a circle.
            r.drawRect({cx - 7.f, y - 1.f, 7.f, 2.f}, c);
            r.drawRect({cx - 8.f, y - 6.f, 2.f, 6.f}, c);
            r.drawCircle({cx - 7.f, y - 7.5f}, 2.4f, c, 12);
            // Right branch: lower, to a square.
            r.drawRect({cx, y + 3.f, 7.f, 2.f}, c);
            r.drawRect({cx + 6.f, y - 1.f, 2.f, 5.f}, c);
            r.drawRect({cx + 4.8f, y - 4.f, 4.4f, 4.4f}, c);
            if (w > kBadge + 20.f)
                textMid(r, m_pill, "PC", cap.x + 40.f, y, kWhite.withAlpha(a));
        }
        }
        r.popClipRect();
    }
}

void CardsChrome::drawTopBar(nxui::Renderer& r, const StatusSnapshot& st, TopButton focused, bool topZone,
                             float time) {
    // PS5-style top bar: plain white icons on the right (no glass circles);
    // only the focused one gets a soft circle and the accent ring. The left
    // side is left free for the page tabs drawn by CardsHomeActivity.
    const float y = kTopY;
    auto on = [&](TopButton b) { return topZone && focused == b; };
    const float pulse = 0.8f + 0.2f * std::sin(time * 5.f);
    // Each icon sits in its own soft circle (OmniLaunch-Mod); the focused one
    // gets a brighter circle and the accent ring.
    auto topIcon = [&](float cx, const char* name, bool focus, float size) {
        const float rr = kCircle * 0.5f - 3.f;
        r.drawCircle({cx, y}, rr, {0.f, 0.f, 0.f, 0.28f}, 36);
        r.drawCircle({cx, y}, rr, {1.f, 1.f, 1.f, focus ? 0.26f : 0.10f}, 36);
        if (focus)
            r.drawRoundedRectOutline({cx - rr - 3.f, y - rr - 3.f, (rr + 3.f) * 2.f, (rr + 3.f) * 2.f}, accent(pulse),
                                     rr + 3.f, 2.5f);
        icon(r, name, cx, y, size * 0.82f, focus ? kWhite : kWhite.withAlpha(0.92f));
    };
    // OmniLaunch-Mod: no "..." menu, Sort or notifications icons any more.

    // Compact status: avatar, clock, battery. Temperature and free space are
    // left out to keep the bar clean.
    // OmniLaunch-Mod: everything a size up (it read small on the handheld).
    const float face = 40.f, gap = 16.f;
    const float wifiW = 34.f; // Wi-Fi mark between the avatar and the clock
    // Battery (OmniLaunch-Mod): an icon with the percentage inside, as on the
    // lock screen; green while charging (bolt beside it), red when low.
    // One height for the three (OmniLaunch-Mod): Wi-Fi, clock and battery
    // all read about 22 px tall, all white.
    const float bw = 54.f, bh = 25.f;
    constexpr float kClockScale = 1.36f;
    const nxui::Vec2 clockSz = m_pill.measure(st.clock);
    const float wClock = clockSz.x * kClockScale;
    const float bolt = st.charging ? 17.f : 0.f;
    const float width = face + 14.f + wifiW + 8.f + wClock + gap + bolt + bw + 5.f;
    float x = kPillRight - width;
    drawIslands(r, st, x - 22.f, y, time, on(TopButton::Music), pulse);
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
    x += face + 14.f;
    {
        // Wi-Fi (OmniLaunch-Mod): crisp drawn icons, lit up to the signal;
        // wired shows full; not connected shows the slashed one, dimmed.
        const int bars = st.wifiBars >= 4 ? 3 : st.wifiBars;
        const char* name = st.wifiBars == -1 ? "wifi_off" : st.wifiBars <= -2 ? "wifi0"
                         : bars == 3 ? "wifi3" : bars == 2 ? "wifi2" : bars == 1 ? "wifi1" : "wifi0";
        icon(r, name, x + wifiW * 0.5f, y - 2.f, wifiW,
             st.wifiBars < 0 ? kWhite.withAlpha(0.6f) : kWhite);
        x += wifiW + 8.f;
    }
    r.drawText(st.clock, {x, y - clockSz.y * kClockScale * 0.5f}, &m_pill, kWhite, kClockScale);
    x += wClock + gap;
    if (st.charging) {
        r.drawTriangle({x + 7.5f, y - 11.f}, {x - 1.f, y + 2.5f}, {x + 6.f, y + 1.f}, chargeColor());
        r.drawTriangle({x + 5.f, y - 1.f}, {x + 12.5f, y - 2.5f}, {x + 3.5f, y + 11.f}, chargeColor());
        x += bolt;
    }
    const nxui::Rect body{x, y - bh * 0.5f, bw, bh};
    m_batteryRect = body;
    r.drawRoundedRect(body, {1.f, 1.f, 1.f, 0.28f}, 7.f);
    if (st.batteryPercent >= 0 && !hideBatteryFill) {
        const float lvl = std::clamp(st.batteryPercent / 100.f, 0.f, 1.f);
        // Charging: the chosen colour; on battery at 20 % or less: red.
        const nxui::Color fill = st.charging ? chargeColor()
                               : st.batteryPercent <= 20 ? nxui::Color(1.f, 0.36f, 0.32f, 1.f)
                                                         : nxui::Color(1.f, 1.f, 1.f, 0.95f);
        if (lvl > 0.f) {
            r.pushClipRect({body.x, body.y, body.width * lvl, body.height});
            r.drawRoundedRect(body, fill, 7.f);
            r.popClipRect();
        }
        const std::string pct = std::to_string(st.batteryPercent);
        // Bigger and heavier digits (OmniLaunch-Mod): drawn twice, a hair
        // apart, so the thin font reads bold inside the small battery.
        const float ts = 1.0f;
        const nxui::Vec2 sz = m_pill.measure(pct);
        const nxui::Vec2 at{body.x + (bw - sz.x * ts) * 0.5f - 0.4f, y - sz.y * ts * 0.5f};
        const nxui::Color ink{0.04f, 0.05f, 0.07f, 0.95f};
        r.drawText(pct, at, &m_pill, ink, ts);
        r.drawText(pct, {at.x + 0.8f, at.y}, &m_pill, ink, ts);
    }
    r.drawRoundedRect({body.right() + 2.f, y - 5.f, 3.5f, 10.f}, {1.f, 1.f, 1.f, 0.45f}, 1.75f);

    // Power and Settings live next to Play now (OmniLaunch-Mod): the top bar
    // keeps its room for the status islands.
    (void)topIcon;
}

} // namespace cards
