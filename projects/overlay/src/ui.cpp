// Prisma overlay (Ronda 80): the volume island and the power menu. See ui.hpp.
#include "ui.hpp"

#include <algorithm>
#include <cmath>

namespace ovl {

namespace ease {
float outCubic(float t) {
    t = std::clamp(t, 0.f, 1.f);
    const float u = 1.f - t;
    return 1.f - u * u * u;
}
float inCubic(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * t;
}
float outBack(float t) {
    t = std::clamp(t, 0.f, 1.f);
    const float c1 = 1.70158f, c3 = c1 + 1.f;
    const float u = t - 1.f;
    return 1.f + c3 * u * u * u + c1 * u * u;
}
} // namespace ease

namespace {
constexpr Color kWhite{1.f, 1.f, 1.f, 1.f};
constexpr float kLabel = 22.f, kSmall = 17.f; // the menu's label and small fonts

// Same as the menu (CardsHomePower.cpp): the card, the tiles and their colors.
constexpr float kCardW = 492.f, kCardH = 292.f, kCardY = 216.f;
constexpr float kTile = 132.f, kTileGap = 16.f;
const Color kTileColor[3] = {{0.38f, 0.56f, 1.f, 1.f}, {0.25f, 0.82f, 0.68f, 1.f}, {1.f, 0.38f, 0.38f, 1.f}};
constexpr float kOpen = 0.22f, kClose = 0.18f, kAskFade = 0.2f;

void textCentered(Canvas& c, const Font& f, const std::string& s, float px, float cx, float cy, Color col) {
    c.text(f, s, px, std::round(cx - f.measure(s, px) * 0.5f), cy, col);
}

// What a long text becomes when it does not fit: cut with an ellipsis.
std::string fit(const Font& f, const std::string& s, float px, float width) {
    if (f.measure(s, px) <= width)
        return s;
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        std::size_t j = i;
        nextCodepoint(s, j);
        const std::string next = out + s.substr(i, j - i);
        if (f.measure(next + "…", px) > width)
            break;
        out = next;
        i = j;
    }
    return out + "…";
}

// "A Select   B Back" at the bottom right, as the menu's hint bar.
void drawHints(Canvas& c, const Assets& as, float alpha) {
    const std::pair<const char*, const std::string*> hints[2] = {{"A", &as.text.select}, {"B", &as.text.back}};
    float x = 1240.f;
    const float y = 696.f;
    for (int i = 1; i >= 0; --i) {
        const float tw = as.font.measure(*hints[i].second, kSmall);
        x -= tw;
        c.text(as.font, *hints[i].second, kSmall, std::round(x), y, kWhite.withAlpha(0.85f * alpha));
        x -= 10.f + 13.f;
        c.fillCircle(x, y, 13.f, kWhite.withAlpha(0.92f * alpha));
        textCentered(c, as.font, hints[i].first, 15.f, x, y, Color{0.05f, 0.06f, 0.09f, alpha});
        x -= 13.f + 26.f;
    }
}
} // namespace

Texts textsFor(bool spanish) {
    // The menu's own words (romfs/i18n, cards.power_*): the same in both.
    Texts t;
    t.spanish = spanish;
    if (spanish) {
        t.powerTitle = "Apagar o reiniciar";
        t.sleep = "Suspender";
        t.reboot = "Reiniciar";
        t.off = "Apagar";
        t.sleepAbout = "Continúa donde te quedaste";
        t.rebootAbout = "Apaga y enciende la consola";
        t.offAbout = "Apaga la consola";
        t.gamesClose = "Los juegos abiertos se cerrarán.";
        t.cancel = "Cancelar";
        t.select = "Seleccionar";
        t.back = "Atrás";
    } else {
        t.powerTitle = "Turn off or restart";
        t.sleep = "Sleep";
        t.reboot = "Restart";
        t.off = "Turn off";
        t.sleepAbout = "Continue where you left off";
        t.rebootAbout = "Turns the console off and on";
        t.offAbout = "Turns the console off";
        t.gamesClose = "Open games will close.";
        t.cancel = "Cancel";
        t.select = "Select";
        t.back = "Back";
    }
    return t;
}

// ── Volume island ──────────────────────────────────────────────────────────
namespace {
constexpr float kIslandW = 380.f, kIslandH = 56.f, kPillW = 110.f, kPillH = 34.f;
constexpr float kIn = 0.45f, kOut = 0.38f;
} // namespace

void VolumeIsland::changed(float now, int level, int max) {
    const bool showing = visible(now) && now < m_until;
    const float shownLevel =
        m_changedAt > -50.f ? m_from + (static_cast<float>(m_level) - m_from) * ease::outCubic((now - m_changedAt) / 0.18f)
                            : static_cast<float>(level);
    if (!showing) {
        m_at = now;
        m_from = static_cast<float>(level);
    } else {
        m_from = shownLevel;
        // At either end, a press that changes nothing bounces the island.
        if (level == m_level)
            m_bumpAt = now;
    }
    m_changedAt = now;
    m_level = std::max(0, level);
    m_max = std::max(1, max);
    m_until = now + kHold;
}

bool VolumeIsland::visible(float now) const { return now >= m_at && now <= m_until + kOut; }

Region VolumeIsland::region() const {
    const int w = static_cast<int>(kIslandW) + 80;
    return {640 - w / 2, 0, w, 96};
}

void VolumeIsland::draw(Canvas& c, const Assets& as, float now) const {
    if (!visible(now))
        return;
    // As the menu's island (CardsHomeNotices::drawToast): it drops in as a
    // small pill and opens; at the end it closes and goes back up.
    const float tin = std::clamp((now - m_at) / kIn, 0.f, 1.f);
    const float tout = std::clamp((now - m_until) / kOut, 0.f, 1.f);
    const float drop = ease::outCubic(std::min(1.f, tin * 1.6f)) *
                       (1.f - ease::inCubic(std::clamp(tout * 1.6f - 0.6f, 0.f, 1.f)));
    const float open = ease::outBack(std::clamp(tin * 1.4f - 0.3f, 0.f, 1.f)) *
                       (1.f - ease::outCubic(std::min(1.f, tout * 1.6f)));
    const float bt = now - m_bumpAt;
    const float bump = bt >= 0.f && bt < 0.5f ? std::sin(bt / 0.5f * 3.14159f * 2.f) * (1.f - bt / 0.5f) : 0.f;
    const float cw = kPillW + (kIslandW - kPillW) * open + 26.f * bump;
    const float chh = kPillH + (kIslandH - kPillH) * std::clamp(open, 0.f, 1.f) + 6.f * bump;
    const Rect box{640.f - cw * 0.5f, -chh - 8.f + (chh + 8.f + 12.f) * drop, cw, chh};
    if (box.bottom() <= 0.f)
        return;
    const float rad = std::min(chh, 46.f) * 0.5f;
    c.fillRoundRect({box.x, box.y + 6.f, box.w, box.h}, rad, {0.f, 0.f, 0.f, 0.30f});
    c.fillRoundRect(box, rad, {0.f, 0.f, 0.f, 0.97f});
    const float ta = std::clamp((open - 0.5f) / 0.5f, 0.f, 1.f);
    if (ta <= 0.f)
        return;
    const float fx = 640.f - kIslandW * 0.5f;
    const float cy = box.y + chh * 0.5f;
    // Clipped by the island as it opens: nothing is drawn outside its width.
    const float clipL = box.x + 4.f, clipR = box.right() - 4.f;
    if (clipR - clipL < 60.f)
        return;
    const float level =
        m_from + (static_cast<float>(m_level) - m_from) * ease::outCubic((now - m_changedAt) / 0.18f);
    const float frac = std::clamp(level / static_cast<float>(m_max), 0.f, 1.f);
    // The speaker, dimmer when silent.
    c.image(as.speaker, fx + 34.f, cy, 22.f, kWhite.withAlpha(ta * (m_level == 0 ? 0.45f : 1.f)));
    // The bar.
    const float bx = fx + 62.f, bw = kIslandW - 62.f - 64.f, bh = 6.f;
    const Rect track{bx, cy - bh * 0.5f, bw, bh};
    c.fillRoundRect(track, bh * 0.5f, kWhite.withAlpha(0.22f * ta));
    if (frac > 0.f)
        c.fillRoundRect({bx, track.y, std::max(bh, bw * frac), bh}, bh * 0.5f, kWhite.withAlpha(ta));
    // The level, as a number (the battery shows its own the same way).
    const std::string num = std::to_string(m_level);
    textCentered(c, as.font, num, 20.f, fx + kIslandW - 36.f, cy, kWhite.withAlpha(ta));
}

// ── Power menu ─────────────────────────────────────────────────────────────
void PowerMenu::open(float now) {
    if (m_open)
        return;
    m_open = true;
    // Opening again while it closes continues from where it is.
    const float a = alpha(now);
    m_openedAt = now - a * kOpen;
    m_sel = 0;
    m_ask = -1;
    m_askAt = -100.f;
    m_selAt = now;
}

void PowerMenu::close(float now) {
    if (!m_open)
        return;
    const float a = alpha(now);
    m_open = false;
    m_closedAt = now - (1.f - a) * kClose;
}

float PowerMenu::alpha(float now) const {
    if (m_open)
        return ease::outCubic((now - m_openedAt) / kOpen);
    return 1.f - ease::outCubic((now - m_closedAt) / kClose);
}

bool PowerMenu::visible(float now) const { return m_open || alpha(now) > 0.f; }

float PowerMenu::dim(float now) const { return visible(now) ? 0.55f * alpha(now) : 0.f; }

Rect PowerMenu::card(float now) const {
    const float rise = (1.f - alpha(now)) * 20.f;
    return {640.f - kCardW * 0.5f, kCardY + rise, kCardW, kCardH};
}

Rect PowerMenu::tile(int i, const Rect& cd) const {
    const float total = kTile * 3.f + kTileGap * 2.f;
    return {640.f - total * 0.5f + static_cast<float>(i) * (kTile + kTileGap), cd.y + 76.f, kTile, kTile};
}

Rect PowerMenu::button(int i, const Rect& cd) const {
    const float w = 180.f, h = 52.f, gap = 16.f;
    return {640.f - w - gap * 0.5f + static_cast<float>(i) * (w + gap), cd.bottom() - 92.f, w, h};
}

std::vector<Region> PowerMenu::regions(float now) const {
    std::vector<Region> out;
    if (!visible(now))
        return out;
    // The card (with room for the rise and the outline) and the hint bar.
    out.push_back({static_cast<int>(640.f - kCardW * 0.5f) - 8, static_cast<int>(kCardY) - 8,
                   static_cast<int>(kCardW) + 16, static_cast<int>(kCardH) + 36});
    out.push_back({1240 - 360, 696 - 18, 372, 36});
    return out;
}

void PowerMenu::draw(Canvas& c, const Assets& as, float now) const {
    const float a = alpha(now);
    if (a <= 0.f)
        return;
    const Rect cd = card(now);
    // The menu's card without the glass (its fallback look, drawGlassCard).
    c.fillRoundRect(cd, 30.f, {0.08f, 0.09f, 0.13f, 0.86f * a});
    c.strokeRoundRect(cd, 30.f, 1.5f, kWhite.withAlpha(0.16f * a));
    c.gradientRect({cd.x + 2.f, cd.y + 2.f, cd.w - 4.f, 90.f}, 28.f, kWhite.withAlpha(0.05f * a), kWhite.withAlpha(0.f));

    const bool asking = m_ask >= 0;
    const float k = asking ? ease::outCubic((now - m_askAt) / kAskFade)
                           : 1.f - ease::outCubic((now - m_askAt) / kAskFade);
    const int askOf = asking ? m_ask : (m_sel >= 1 ? m_sel : 1);
    const std::string* names[3] = {&as.text.sleep, &as.text.reboot, &as.text.off};
    const std::string* abouts[3] = {&as.text.sleepAbout, &as.text.rebootAbout, &as.text.offAbout};
    const Image* icons[3] = {&as.moon, &as.restart, &as.powerTile};

    // Title row: the power sign and the menu's title, or the question.
    c.image(as.power, cd.x + 40.f, cd.y + 40.f, 22.f, kWhite.withAlpha(a));
    const float ta = a * (1.f - k), qa = a * k;
    if (ta > 0.f)
        c.text(as.font, as.text.powerTitle, kLabel, cd.x + 62.f, cd.y + 40.f, kWhite.withAlpha(ta));
    if (qa > 0.f)
        c.text(as.font, as.text.ask(*names[askOf]), kLabel, cd.x + 62.f, cd.y + 40.f, kWhite.withAlpha(qa));

    if (ta > 0.f) {
        const float pulse = 0.8f + 0.2f * std::sin(now * 5.f);
        for (int i = 0; i < 3; ++i) {
            const bool sel = i == m_sel;
            const Rect r = tile(i, cd);
            c.fillRoundRect(r, 24.f, kWhite.withAlpha((sel ? 0.18f : 0.06f) * ta));
            if (sel)
                c.strokeRoundRect({r.x - 3.f, r.y - 3.f, r.w + 6.f, r.h + 6.f}, 27.f, 2.5f,
                                  as.accent.withAlpha(pulse * ta));
            const float icx = r.x + r.w * 0.5f, icy = r.y + 54.f;
            if (sel)
                c.fillCircle(icx, icy, 33.f, kTileColor[i].withAlpha(0.25f * ta));
            c.fillCircle(icx, icy, 27.f, kTileColor[i].withAlpha(0.92f * ta));
            c.image(*icons[i], icx, icy, 26.f, kWhite.withAlpha(ta));
            const std::string name = fit(as.font, *names[i], kSmall, r.w - 16.f);
            textCentered(c, as.font, name, kSmall, icx, r.bottom() - 26.f, kWhite.withAlpha((sel ? 1.f : 0.8f) * ta));
        }
        const std::string about = fit(as.font, *abouts[m_sel], kSmall, cd.w - 60.f);
        textCentered(c, as.font, about, kSmall, 640.f, cd.bottom() - 34.f, Color{0.80f, 0.83f, 0.90f, 0.85f * ta});
    }
    if (qa > 0.f) {
        textCentered(c, as.font, as.text.gamesClose, kLabel - 2.f, 640.f, cd.y + 128.f, kWhite.withAlpha(0.85f * qa));
        const std::string* labels[2] = {&as.text.cancel, names[askOf]};
        for (int i = 0; i < 2; ++i) {
            const bool sel = asking && i == m_askSel;
            const Rect r = button(i, cd);
            c.fillRoundRect(r, r.h * 0.5f, kWhite.withAlpha((sel ? 0.18f : 0.08f) * qa));
            if (sel)
                c.strokeRoundRect({r.x - 3.f, r.y - 3.f, r.w + 6.f, r.h + 6.f}, r.h * 0.5f + 3.f, 2.5f,
                                  as.accent.withAlpha(qa));
            const Color tc = i == 1 ? Color{1.f, 0.55f, 0.55f, qa} : kWhite.withAlpha(qa);
            textCentered(c, as.font, fit(as.font, *labels[i], kLabel - 2.f, r.w - 20.f), kLabel - 2.f,
                         r.x + r.w * 0.5f, r.y + r.h * 0.5f, tc);
        }
    }
    drawHints(c, as, a);
}

PowerAction PowerMenu::input(const PadInput& in, float now) {
    if (!m_open || alpha(now) < 0.6f)
        return PowerAction::None;
    const Rect cd = card(now);
    auto inside = [&](const Rect& r) { return in.tx >= r.x && in.tx < r.right() && in.ty >= r.y && in.ty < r.bottom(); };
    auto choose = [&](int i) -> PowerAction {
        m_sel = i;
        if (i == 0)
            return PowerAction::Sleep;
        m_ask = i;
        m_askSel = 0; // Cancel first, as every question in the menu
        m_askAt = now;
        return PowerAction::None;
    };
    if (m_ask >= 0) {
        if (now - m_askAt < kAskFade * 0.5f)
            return PowerAction::None;
        auto answer = [&](int i) -> PowerAction {
            if (i == 1)
                return m_ask == 1 ? PowerAction::Reboot : PowerAction::Off;
            m_ask = -1;
            m_askAt = now;
            return PowerAction::None;
        };
        if (in.touchDown) {
            for (int i = 0; i < 2; ++i)
                if (inside(button(i, cd)))
                    return answer(i);
            if (!inside(cd)) {
                m_ask = -1;
                m_askAt = now;
            }
            return PowerAction::None;
        }
        if (in.left) m_askSel = 0;
        if (in.right) m_askSel = 1;
        if (in.a) return answer(m_askSel);
        if (in.b) {
            m_ask = -1;
            m_askAt = now;
        }
        return PowerAction::None;
    }
    if (in.touchDown) {
        for (int i = 0; i < 3; ++i)
            if (inside(tile(i, cd)))
                return choose(i);
        return inside(cd) ? PowerAction::None : PowerAction::Close;
    }
    if (in.left && m_sel > 0) { --m_sel; m_selAt = now; }
    if (in.right && m_sel < 2) { ++m_sel; m_selAt = now; }
    if (in.a) return choose(m_sel);
    if (in.b) return PowerAction::Close;
    return PowerAction::None;
}

// ── A frame ────────────────────────────────────────────────────────────────
bool renderFrame(std::uint16_t* fb, int stride, Canvas& canvas, const Assets& assets, const VolumeIsland& volume,
                 const PowerMenu& power, float now) {
    const Color dim{0.f, 0.f, 0.f, power.dim(now)};
    fill4444(fb, stride, 1280, 720, dim);
    std::vector<Region> regions = power.regions(now);
    if (volume.visible(now))
        regions.push_back(volume.region());
    if (regions.empty())
        return dim.a > 0.f;
    for (const Region& r : regions) {
        // Each part is drawn whole and clipped to its own region.
        const int x = std::max(0, r.x), y = std::max(0, r.y);
        const int w = std::min(1280, r.x + r.w) - x, h = std::min(720, r.y + r.h) - y;
        if (!canvas.begin(x, y, w, h, dim))
            continue;
        power.draw(canvas, assets, now);
        volume.draw(canvas, assets, now);
        copyTo4444(canvas, fb, stride, 1280, 720);
    }
    return true;
}

} // namespace ovl
