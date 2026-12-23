#include "cards/CardsChrome.hpp"
#include "widgets/BatteryIcon.hpp"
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
    m_bolt = std::make_unique<nxui::Texture>();
    if (!m_bolt->loadFromFile(gpu, ren, m_iconRoot + "bolt.png", 0))
        DebugLog::log("[cards] icon missing: bolt");
    battery_icon::g_bolt = m_bolt.get();
    const std::string font = assetsRoot + "/fonts/DejaVuSans.ttf";
    const bool ok = m_pill.load(gpu, ren, font, 20) && m_title.load(gpu, ren, font, 30) &&
                    m_label.load(gpu, ren, font, 22) && m_small.load(gpu, ren, font, 17) &&
                    m_glyphs.load(gpu, ren, assetsRoot + "/fonts/switch_icons.ttf", 24);
    if (!ok)
        DebugLog::log("[cards] chrome font load failed: %s", font.c_str());
    return ok;
}

void CardsChrome::release() {
    battery_icon::g_bolt = nullptr;
    m_bolt.reset();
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
                          float panY, const nxui::Texture* blur, float dim) {
    if (!tex || !tex->valid() || alpha <= 0.f)
        return;
    const nxui::Rect screen{0.f, 0.f, 1280.f, 720.f};
    const float aspect = static_cast<float>(tex->width()) / static_cast<float>(tex->height());
    // Landscape art of any width (16:9 key art, 3:1 SteamGridDB heroes): fill
    // the whole screen, cropping the sides, like the PS5 and the Steam library
    // do. Heroes are composed for that crop. (OmniLaunch-Mod)
    if (aspect >= 1.3f) {
        drawCover(r, tex, screen, 0.f, {dim, dim, dim, alpha}, zoom, panX, panY);
        return;
    }
    // Portrait or square (e.g. a 600x900 cover): a blurred, dimmed copy fills
    // the screen and the art itself sits whole and sharp on the right.
    if (blur && blur->valid())
        drawCover(r, blur, screen, 0.f, nxui::Color(0.62f * dim, 0.62f * dim, 0.66f * dim, alpha), zoom, 0.f, 0.f);
    else
        drawCover(r, tex, screen, 0.f, nxui::Color(0.22f * dim, 0.22f * dim, 0.25f * dim, alpha), 1.f, 0.f, 0.f);
    const float h = 720.f * zoom;
    const float w = h * aspect;
    const nxui::Rect dst{1280.f - w, (720.f - h) * 0.5f, w, h};
    r.drawTexture(tex, dst, {dim, dim, dim, alpha});
    // Soft left edge so the sharp art melts into the blur.
    constexpr int kStrips = 24;
    const float fadeW = std::min(160.f, w * 0.35f);
    const nxui::Color shade{0.05f, 0.06f, 0.09f, 1.f};
    for (int i = 0; i < kStrips; ++i) {
        const float a = 0.55f * alpha * (1.f - static_cast<float>(i) / kStrips);
        r.drawRect({dst.x + fadeW * i / kStrips, dst.y, fadeW / kStrips + 1.f, dst.height}, shade.withAlpha(a));
    }
}

const nxui::Texture* CardsChrome::iconTexture(const char* name) {
    if (!name || !*name)
        return nullptr; // a circle with no glyph (e.g. a picture drawn over it)
    auto it = m_icons.find(name);
    if (it == m_icons.end()) {
        auto tex = std::make_unique<nxui::Texture>();
        const auto clock = std::chrono::steady_clock::now();
        if (clock < m_iconRetry)
            return nullptr;
        if (!m_gpu || !tex->loadFromFile(*m_gpu, *m_ren, m_iconRoot + name + ".png", 0)) {
            if (m_gpu && nxui::isResourcePressure(tex->lastLoadStatus())) {
                m_iconRetry = clock + std::chrono::milliseconds(300); // no room now: not missing
                return nullptr;
            }
            DebugLog::log("[cards] icon missing: %s", name);
            tex.reset();
        }
        it = m_icons.emplace(name, std::move(tex)).first;
    }
    return it->second && it->second->valid() ? it->second.get() : nullptr;
}

void CardsChrome::icon(nxui::Renderer& r, const char* name, float cx, float cy, float size, const nxui::Color& tint) {
    if (const nxui::Texture* tex = iconTexture(name))
        r.drawTexture(tex, {cx - size * 0.5f, cy - size * 0.5f, size, size}, tint);
}

void CardsChrome::iconWide(nxui::Renderer& r, const char* name, float cx, float cy, float h, const nxui::Color& tint) {
    const nxui::Texture* tex = iconTexture(name);
    if (!tex || tex->height() <= 0)
        return;
    const float w = h * static_cast<float>(tex->width()) / static_cast<float>(tex->height());
    r.drawTexture(tex, {cx - w * 0.5f, cy - h * 0.5f, w, h}, tint);
}

void CardsChrome::textWords(nxui::Renderer& r, nxui::Font& f, const std::string& s, float x, float cy,
                            const nxui::Color& c, float scale) {
    const float space = f.measure("a a").x - 2.f * f.measure("a").x;
    for (std::size_t i = 0; i < s.size();) {
        if (s[i] == ' ') {
            x += space * scale;
            ++i;
            continue;
        }
        const std::size_t end = std::min(s.find(' ', i), s.size());
        const std::string word = s.substr(i, end - i);
        const nxui::Vec2 m = f.measure(word);
        r.drawText(word, {x, cy - m.y * scale * 0.5f}, &f, c, scale);
        x += m.x * scale;
        i = end;
    }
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

// --- Homebrew tab background (Ronda 77) ---
// A light sky and a few wide, soft ribbons that wave and drift slowly to the
// left. Each ribbon is a strip of thin bands whose opacity rises to its middle
// and falls again, so the edges look soft without blending per pixel. About
// 3000 vertices a frame, no circles (they cost fill rate).
void CardsChrome::drawHomebrewBackground(nxui::Renderer& r, float time, bool motion, float alpha) {
    if (s_defaultPicture && s_defaultPicture->valid()) {
        drawDefaultBackground(r, time, motion, alpha); // the owner's own picture wins
        return;
    }
    const nxui::Rect screen{0.f, 0.f, 1280.f, 720.f};
    r.drawGradientRect(screen, {0.93f, 0.95f, 0.975f, alpha}, {0.78f, 0.84f, 0.90f, alpha});
    const float t = motion ? time : 0.f;
    struct Ribbon {
        float y, amp, wave, speed, thick, phase;
        nxui::Color color;
    };
    static const Ribbon kRibbons[] = {
        {250.f, 34.f, 1150.f, 0.16f, 120.f, 0.0f, {0.58f, 0.70f, 0.86f, 0.40f}},
        {330.f, 26.f, 900.f, 0.22f, 70.f, 2.1f, {0.70f, 0.79f, 0.90f, 0.44f}},
        {430.f, 40.f, 1350.f, 0.12f, 150.f, 4.0f, {0.52f, 0.64f, 0.80f, 0.34f}},
        {520.f, 22.f, 780.f, 0.27f, 60.f, 1.2f, {0.84f, 0.89f, 0.95f, 0.55f}},
        {610.f, 30.f, 1050.f, 0.18f, 110.f, 5.3f, {0.60f, 0.70f, 0.84f, 0.36f}},
    };
    constexpr int kBands = 5;
    constexpr float kStep = 48.f;
    constexpr int kPoints = static_cast<int>(1392.f / kStep) + 1; // -40 .. 1352
    constexpr float kTau = 6.2831853f;
    for (const auto& rb : kRibbons) {
        // Middle line of the ribbon at each x: a long wave plus a shorter one.
        float mid[kPoints];
        for (int i = 0; i < kPoints; ++i) {
            const float x = -40.f + kStep * static_cast<float>(i);
            mid[i] = rb.y + rb.amp * std::sin(kTau * x / rb.wave + rb.phase + t * rb.speed) +
                     rb.amp * 0.35f * std::sin(kTau * x / (rb.wave * 0.47f) - rb.phase * 0.7f - t * rb.speed * 0.6f);
        }
        // The ribbon breathes a little: thicker and thinner over time.
        const float thick = rb.thick * (0.85f + 0.15f * std::sin(t * rb.speed * 0.8f + rb.phase));
        for (int b = 0; b < kBands; ++b) {
            const float k0 = static_cast<float>(b) / kBands - 0.5f;
            const float k1 = static_cast<float>(b + 1) / kBands - 0.5f;
            const float a = rb.color.a * std::sin(3.1415927f * (static_cast<float>(b) + 0.5f) / kBands) * alpha;
            const nxui::Color c{rb.color.r, rb.color.g, rb.color.b, a};
            for (int i = 0; i + 1 < kPoints; ++i) {
                const float x0 = -40.f + kStep * static_cast<float>(i), x1 = x0 + kStep;
                const nxui::Vec2 tl{x0, mid[i] + thick * k0}, bl{x0, mid[i] + thick * k1};
                const nxui::Vec2 tr{x1, mid[i + 1] + thick * k0}, br{x1, mid[i + 1] + thick * k1};
                r.drawTriangle(tl, tr, br, c);
                r.drawTriangle(tl, br, bl, c);
            }
        }
    }
    // A slightly darker veil at the bottom, under the name and the buttons
    // (the HOME's own scrims do the top).
    r.drawGradientRect({0.f, 470.f, 1280.f, 250.f}, {0.10f, 0.16f, 0.26f, 0.f}, {0.10f, 0.16f, 0.26f, 0.30f * alpha});
}
// --- end of the Homebrew tab background ---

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
    // Textures have no mipmaps: the small sizes use a picture already reduced.
    icon(r, h < 30.f ? "microsd_small" : "microsd", cx, cy, h, kWhite.withAlpha(a));
}

void CardsChrome::drawCopyPlace(nxui::Renderer& r, CopyPlace place, float cx, float cy, float scale, float fill,
                                float a) {
    switch (place) {
    case CopyPlace::GameCard: icon(r, "gamecard", cx, cy, 26.f * scale, kWhite.withAlpha(a)); break;
    case CopyPlace::MicroSd: drawMicroSdIcon(r, cx, cy, 25.f * scale, a); break;
    case CopyPlace::External: icon(r, "usb", cx, cy, 25.f * scale, kWhite.withAlpha(a)); break;
    case CopyPlace::Captures: {
        // A photo: white border, sky, a sun and two hills.
        const float w = 25.f * scale, h = 19.f * scale;
        const nxui::Rect out{cx - w * 0.5f, cy - h * 0.5f, w, h};
        const nxui::Rect in = out.expanded(-2.f * scale);
        r.drawRoundedRect(out, kWhite.withAlpha(a), 3.f * scale);
        r.drawRect(in, {0.16f, 0.38f, 0.62f, a});
        r.drawCircle({in.x + in.width * 0.26f, in.y + in.height * 0.32f}, 2.2f * scale, {1.f, 0.85f, 0.35f, a}, 14);
        const float b = in.bottom();
        r.drawTriangle({in.x, b}, {in.x + in.width * 0.62f, b}, {in.x + in.width * 0.31f, b - in.height * 0.45f},
                       {0.75f, 0.88f, 1.f, a});
        r.drawTriangle({in.x + in.width * 0.34f, b}, {in.right(), b}, {in.x + in.width * 0.68f, b - in.height * 0.68f},
                       {0.92f, 0.96f, 1.f, a});
        break;
    }
    case CopyPlace::Console:
    case CopyPlace::None: drawConsoleIcon(r, cx, cy, 15.f * scale, fill, a); break;
    }
}

void CardsChrome::drawCopyRoute(nxui::Renderer& r, const StatusSnapshot& st, const nxui::Rect& box, float cy,
                                float time, float a) {
    const float both = std::clamp((box.width - 66.f) / 30.f, 0.f, 1.f); // room for the origin too
    auto half = [](CopyPlace p) { return p == CopyPlace::Console || p == CopyPlace::None ? 19.f : 12.f; };
    const float fromX = box.x + 10.f + half(st.installFrom);
    const float toX = box.x + box.width * 0.5f + (box.width * 0.5f - 10.f - half(st.installTo)) * both;
    const float x0 = (fromX + half(st.installFrom)) * both + (box.x - 4.f) * (1.f - both);
    const float x1 = toX - half(st.installTo) * 0.55f;
    // The way between them: a line of faint dots, two bars while it waits.
    const float g0 = fromX + half(st.installFrom) + 7.f, g1 = toX - half(st.installTo) - 7.f;
    const float gapMid = (g0 + g1) * 0.5f;
    if (st.installPaused) {
        for (int i = -1; i <= 1; i += 2)
            r.drawRoundedRect({gapMid + i * 3.5f - 1.5f, cy - 5.f, 3.f, 10.f}, kWhite.withAlpha(0.8f * a * both), 1.5f);
    } else {
        const int dots = std::clamp(static_cast<int>((g1 - g0) / 8.f) + 1, 3, 7);
        for (int i = 0; i < dots; ++i)
            r.drawCircle({g0 + (g1 - g0) * static_cast<float>(i) / static_cast<float>(dots - 1), cy}, 1.3f,
                         kWhite.withAlpha(0.24f * a * both), 10);
    }
    const float dim = st.installPaused ? 0.6f : 1.f;
    // What is on the way, evenly apart; the origin dips a little as each one
    // leaves and the destination swells as it gets in.
    constexpr float kCycle = 2.1f, kTravel = 0.72f;
    const bool photos = st.installFrom == CopyPlace::Captures;
    const int pieces = photos || g1 - g0 < 40.f ? 2 : 3;
    float left = 0.f, landed = 0.f;
    const auto pieceAt = [&](int i) { return std::fmod(time / kCycle + static_cast<float>(i) / static_cast<float>(pieces), 1.f); };
    if (!st.installPaused)
        for (int i = 0; i < pieces; ++i) {
            const float t = pieceAt(i);
            if (t < 0.18f) left = std::max(left, std::sin(t / 0.18f * 3.14159f));
            if (t > kTravel - 0.10f && t < kTravel + 0.16f)
                landed = std::max(landed, std::sin((t - kTravel + 0.10f) / 0.26f * 3.14159f));
        }
    if (both > 0.01f)
        drawCopyPlace(r, st.installFrom, fromX, cy, 1.f - 0.05f * left, 0.f, a * both * dim);
    const float swell = (1.f + 0.08f * landed) * (1.f + 0.25f * (1.f - both));
    drawCopyPlace(r, st.installTo, toX, cy, swell, std::clamp(st.installProgress, 0.f, 1.f), a * dim);
    if (st.installPaused)
        return;
    for (int i = 0; i < pieces; ++i) {
        const float t = pieceAt(i) / kTravel;
        if (t >= 1.f)
            continue;
        const auto place = [&](float k) {
            const float e = k * k * (3.f - 2.f * k);
            return nxui::Vec2{x0 + (x1 - x0) * e, cy - 7.f * std::sin(e * 3.14159f)};
        };
        const float fa = a * std::clamp(t / 0.16f, 0.f, 1.f) * std::clamp((1.f - t) / 0.16f, 0.f, 1.f);
        if (photos) {
            const nxui::Vec2 at = place(t);
            drawCopyPlace(r, CopyPlace::Captures, at.x, at.y, 0.46f * (1.f - 0.35f * t), 0.f, fa);
            continue;
        }
        for (int k = 2; k >= 0; --k) { // its trail, then itself
            const nxui::Vec2 at = place(std::max(0.f, t - 0.055f * static_cast<float>(k)));
            const float d = 7.5f - 1.7f * static_cast<float>(k);
            r.drawRoundedRect({at.x - d * 0.5f, at.y - d * 0.5f, d, d},
                              kInstallInk.withAlpha(fa * (k == 0 ? 1.f : 0.40f / static_cast<float>(k))), d * 0.3f);
        }
    }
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

// One title's art as the background (OmniLaunch-Mod): the slow drift when
// motion is on, the owner's framing ("Adjust background": pan -0.5..0.5,
// zoom 1..2.5), "Darken background" in the art's own colour, and an extra
// zoom for the launch push. Used by the HOME, the lock screen and the launch,
// so a framed art looks the same in all three.
void CardsChrome::drawFramedArt(nxui::Renderer& r, const nxui::Texture* tex, const nxui::Texture* blur, float alpha,
                                const float* frame, float time, int hazePercent, bool bgMotion, float extraZoom) {
    const float zoom = (bgMotion ? (1.02f + 0.015f * std::sin(time * 0.11f)) : 1.f) * extraZoom;
    const float panX = bgMotion ? 0.25f * std::sin(time * 0.07f) : 0.f;
    const float panY = bgMotion ? 0.2f * std::cos(time * 0.05f) : 0.f;
    const float artDim = 1.f - std::clamp(hazePercent, 0, 90) * 0.01f;
    const float fz = frame ? std::clamp(frame[2], 1.f, 2.5f) : 1.f;
    const float fx = frame ? frame[0] : 0.f, fy = frame ? frame[1] : 0.f;
    drawArt(r, tex, alpha, zoom * fz, std::clamp(fx + panX * 0.1f, -0.5f, 0.5f),
            std::clamp(fy + panY * 0.1f, -0.5f, 0.5f), blur, artDim);
}

// The shades that keep the top bar and the lower text readable over any art.
void CardsChrome::drawBackgroundScrims(nxui::Renderer& r) {
    r.drawGradientRect({0.f, 0.f, 1280.f, 120.f}, {0.02f, 0.03f, 0.06f, 0.55f}, {0.02f, 0.03f, 0.06f, 0.f});
    r.drawGradientRect({0.f, 340.f, 1280.f, 380.f}, {0.02f, 0.03f, 0.06f, 0.f}, {0.02f, 0.03f, 0.06f, 0.66f});
}

void CardsChrome::drawBackground(nxui::Renderer& r, const nxui::Texture* current, float currentAlpha,
                                 const nxui::Texture* previous, float time, int hazePercent, bool bgMotion,
                                 const nxui::Texture* currentBlur, const nxui::Texture* previousBlur,
                                 float previousAlpha, const float* currentFrame, const float* previousFrame) {
    if (!(current && current->valid() && currentAlpha >= 0.999f))
        drawDefaultBackground(r, time, bgMotion);
    if (previous && currentAlpha < 1.f)
        drawFramedArt(r, previous, previousBlur, previousAlpha, previousFrame, time, hazePercent, bgMotion);
    if (current)
        drawFramedArt(r, current, currentBlur, currentAlpha, currentFrame, time, hazePercent, bgMotion);
    drawBackgroundScrims(r);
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
    // The install badge keeps room for where the copy comes from and where it
    // goes; with no room left for both, only for where it goes.
    // Two consoles are the widest drawings: more room, or they touch.
    const bool consoles = st.installFrom == CopyPlace::Console && st.installTo == CopyPlace::Console;
    const float kInstallBadge = consoles ? 156.f : 116.f;
    constexpr float kInstallSmall = 60.f;
    auto minW = [&](int i) { return i == kInstall ? kInstallBadge : kBadge; };
    // Right to left from the clock: USB (small, fixed), a game card being
    // installed, the transfer, then the song, which gives up width first (its
    // title is cut) so nothing is ever pushed over the page tabs.
    static const int kOrder[4] = {kUsb, kInstall, kReceive, kMusic};
    // The install capsule is as wide as its text needs (never cut).
    // Wide (percentage and bar) only for a while after a page change; the
    // rest of the time a small badge with the console filling up.
    const float installFull = st.installProgress < 0.f ? 0.f
        : st.installExpanded ? std::clamp(m_pill.measure(st.installLabel + " 100%" + st.installSpeed).x * 0.8f + kInstallBadge + 24.f, 224.f, 440.f)
                             : kInstallBadge; // compact: origin and destination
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
                for (int i : {kInstall, kReceive, kUsb}) // the install's text goes first
                    if (want[i] && target[i] > minW(i)) {
                        fixed -= target[i] - minW(i);
                        target[i] = minW(i);
                    }
            target[kMusic] = std::clamp(room - fixed - gaps, kBadge, kFull[kMusic]);
        }
        // Still too wide: the transfer and USB become round badges.
        float total = gaps;
        for (int i = 0; i < 4; ++i) total += target[i];
        for (int i : {kInstall, kReceive, kUsb}) {
            if (total <= room || !want[i] || target[i] <= minW(i)) continue;
            total -= target[i] - minW(i);
            target[i] = minW(i);
        }
        if (want[kMusic] && total > room) {
            total -= target[kMusic] - kBadge;
            target[kMusic] = kBadge;
        }
        if (total > room && want[kInstall])
            target[kInstall] = std::min(target[kInstall], kInstallSmall);
    }
    // Each width follows a spring without overshoot (the owner does not want a
    // bounce): a new island opens from a dot, a leaving one shrinks into it.
    for (int i = 0; i < 4; ++i) {
        constexpr float kK = 220.f, kD = 30.f;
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
            // From where to where (OmniLaunch-Mod): the game card, the console,
            // the micro SD card, the external storage or the captures, each
            // with its own drawing, and small pieces going from one to the other.
            const float p = std::clamp(st.installProgress, 0.f, 1.f);
            const float badgeW = std::min(w, kInstallBadge);
            const bool wide = m_islandW[kInstall] > kInstallBadge + 20.f;
            drawCopyRoute(r, st, {cap.x, cap.y, badgeW, cap.height}, wide ? y : y - 3.f, time, a);
            if (!wide && badgeW > 40.f) { // its text has a bar of its own
                const nxui::Rect bar{cap.x + 16.f, cap.bottom() - 6.f, badgeW - 32.f, 3.f};
                r.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.22f * a}, 1.5f);
                if (p > 0.f)
                    r.drawRoundedRect({bar.x, bar.y, std::max(3.f, bar.width * p), 3.f}, kInstallInk.withAlpha(a), 1.5f);
            }
            if (wide) {
                const std::string text = st.installLabel + " " + std::to_string(static_cast<int>(p * 100.f)) + "%" + st.installSpeed;
                const float ts = 0.8f;
                textWords(r, m_pill, text, cap.x + kInstallBadge, y - 4.f, kWhite.withAlpha(a), ts);
                const float iw = m_islandW[kInstall];
                const nxui::Rect bar{cap.x + kInstallBadge, y + 9.f, iw - kInstallBadge - 18.f, 3.f};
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
    // Battery (OmniLaunch-Mod): iPhone style, widgets/BatteryIcon.hpp.
    // One height for the three (OmniLaunch-Mod): Wi-Fi, clock and battery
    // all read about 22 px tall, all white.
    constexpr float kClockScale = 1.36f;
    const nxui::Vec2 clockSz = m_pill.measure(st.clock);
    const float wClock = clockSz.x * kClockScale;
    const float width = face + 14.f + wifiW + 8.f + wClock + gap + battery_icon::kWidth +
                        battery_icon::kNub;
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
    m_batteryRect = battery_icon::draw(r, x, y, st.batteryPercent, st.charging, chargeColor(), &m_pill);

    // Power and Settings live next to Play now (OmniLaunch-Mod): the top bar
    // keeps its room for the status islands.
    (void)topIcon;
}

} // namespace cards
