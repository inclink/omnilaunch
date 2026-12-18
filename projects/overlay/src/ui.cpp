// Prisma overlay (Ronda 80): the volume island and the power menu. See ui.hpp.
#include "ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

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

// Ronda 81: a compact card that hangs from the island at the top (the tiles
// and their colors are the menu's, CardsHomePower.cpp).
constexpr float kCardW = 480.f, kCardH = 262.f, kCardY = 12.f;
constexpr float kTile = 124.f, kTileGap = 14.f;
const Color kTileColor[3] = {{0.38f, 0.56f, 1.f, 1.f}, {0.25f, 0.82f, 0.68f, 1.f}, {1.f, 0.38f, 0.38f, 1.f}};
constexpr float kAskFade = 0.2f;
// How dark the game gets behind the open menu (was 0.55: "un poquito más").
constexpr float kDim = 0.68f;
// The island it starts from: the same pill as the volume's.
constexpr float kStartW = 110.f, kStartH = 34.f;
float lerp(float a, float b, float t) { return a + (b - a) * t; }
float part(float p, float from, float len) { return std::clamp((p - from) / len, 0.f, 1.f); }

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
        t.brightness = "Brillo";
        t.volume = "Volumen";
        t.autoBrightness = "Automático";
        t.pads = "Mandos";
        t.find = "Buscar";
        t.nobody = "No hay mandos conectados";
        t.wired = "Con cable";
        t.change = "Cambiar";
        t.player = "J";
        t.onConsole = "En la consola";
        t.padPro = "Mando Pro";
        t.padPair = "Joy-Con (par)";
        t.padLeft = "Joy-Con (izquierdo)";
        t.padRight = "Joy-Con (derecho)";
        t.padNes = "Mando de NES";
        t.padSnes = "Mando de SNES";
        t.padN64 = "Mando de N64";
        t.padGenesis = "Mando de Genesis";
        t.padOther = "Mando";
        const char* d[7] = {"domingo", "lunes", "martes", "miércoles", "jueves", "viernes", "sábado"};
        const char* m[12] = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio",
                             "agosto", "septiembre", "octubre", "noviembre", "diciembre"};
        for (int i = 0; i < 7; ++i) t.days[i] = d[i];
        for (int i = 0; i < 12; ++i) t.months[i] = m[i];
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
        t.brightness = "Brightness";
        t.volume = "Volume";
        t.autoBrightness = "Automatic";
        t.pads = "Controllers";
        t.find = "Find";
        t.nobody = "No controllers connected";
        t.wired = "Wired";
        t.change = "Change";
        t.player = "P";
        t.onConsole = "On the console";
        t.padPro = "Pro Controller";
        t.padPair = "Joy-Con (pair)";
        t.padLeft = "Joy-Con (left)";
        t.padRight = "Joy-Con (right)";
        t.padNes = "NES controller";
        t.padSnes = "SNES controller";
        t.padN64 = "N64 controller";
        t.padGenesis = "Genesis controller";
        t.padOther = "Controller";
        const char* d[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
        const char* m[12] = {"January", "February", "March", "April", "May", "June", "July",
                             "August", "September", "October", "November", "December"};
        for (int i = 0; i < 7; ++i) t.days[i] = d[i];
        for (int i = 0; i < 12; ++i) t.months[i] = m[i];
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
    c.clip({box.x - 2.f, box.bottom() - rad, box.w + 4.f, rad + 8.f});
    c.fillRoundRect({box.x, box.y + 6.f, box.w, box.h}, rad, {0.f, 0.f, 0.f, 0.30f});
    c.unclip();
    // Solid black: at 0.97 the 4-bit layer mixed two levels and it looked
    // like a texture (Ronda 81, parte 3).
    c.fillRoundRect(box, rad, {0.f, 0.f, 0.f, 1.f});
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
float PowerMenu::progress(float now) const {
    if (m_open)
        return std::min(1.f, m_p0 + std::max(0.f, now - m_t0) / kGrow);
    return std::max(0.f, m_p0 - std::max(0.f, now - m_t0) / kShrink);
}

void PowerMenu::open(float now) {
    if (m_open)
        return;
    // Opening again while it closes continues from where it is.
    m_p0 = progress(now);
    m_t0 = now;
    m_open = true;
    m_sel = 0;
    m_ask = -1;
    m_askAt = -100.f;
    m_selAt = now;
}

void PowerMenu::close(float now) {
    if (!m_open)
        return;
    m_p0 = progress(now);
    m_t0 = now;
    m_open = false;
}

bool PowerMenu::visible(float now) const { return m_open || progress(now) > 0.f; }

float PowerMenu::dim(float now) const { return kDim * ease::outCubic(part(progress(now), 0.f, 0.6f)); }

// One timeline, played forward to open and backward to close: the pill drops,
// opens wide (with a little overshoot), grows down, and the content fades in.
PowerMenu::Shape PowerMenu::shape(float now) const {
    const float p = progress(now);
    const float drop = ease::outCubic(part(p, 0.f, 0.3f));
    const float wide = ease::outBack(part(p, 0.1f, 0.45f));
    const float tall = ease::outCubic(part(p, 0.32f, 0.48f));
    Shape s;
    const float w = lerp(kStartW, kCardW, wide), h = lerp(kStartH, kCardH, tall);
    s.box = {640.f - w * 0.5f, lerp(-h - 8.f, kCardY, drop), w, h};
    s.radius = std::min(h * 0.5f, 30.f);
    s.grown = tall;
    s.content = ease::outCubic(part(p, 0.68f, 0.32f));
    return s;
}

Rect PowerMenu::card() { return {640.f - kCardW * 0.5f, kCardY, kCardW, kCardH}; }

Rect PowerMenu::tile(int i) {
    const float total = kTile * 3.f + kTileGap * 2.f;
    return {640.f - total * 0.5f + static_cast<float>(i) * (kTile + kTileGap), kCardY + 64.f, kTile, kTile};
}

Rect PowerMenu::button(int i) {
    const float w = 180.f, h = 52.f, gap = 16.f;
    return {640.f - w - gap * 0.5f + static_cast<float>(i) * (w + gap), kCardY + 166.f, w, h};
}

std::vector<Region> PowerMenu::regions(float now) const {
    std::vector<Region> out;
    if (!visible(now))
        return out;
    // The card as it is now (with its shadow), not its final size: while it
    // grows, far less is drawn and copied each frame (Ronda 81, parte 3).
    const Rect b = shape(now).box;
    const int x0 = static_cast<int>(std::floor(b.x)) - 4, x1 = static_cast<int>(std::ceil(b.right())) + 4;
    out.push_back({x0, 0, x1 - x0, std::max(1, static_cast<int>(std::ceil(b.bottom())) + 12)});
    if (shape(now).content > 0.f)
        out.push_back({1240 - 360, 696 - 18, 372, 36});
    return out;
}

void PowerMenu::draw(Canvas& c, const Assets& as, float now) const {
    if (!visible(now))
        return;
    const Shape sh = shape(now);
    if (sh.box.bottom() <= 0.f)
        return;
    // The island's black turns into the card's dark blue as it grows.
    const float g = sh.grown;
    // The shadow only where it shows: under the card's lower edge.
    c.clip({sh.box.x - 2.f, sh.box.bottom() - sh.radius, sh.box.w + 4.f, sh.radius + 8.f});
    c.fillRoundRect({sh.box.x, sh.box.y + 6.f, sh.box.w, sh.box.h}, sh.radius, {0.f, 0.f, 0.f, 0.30f});
    c.unclip();
    c.fillRoundRect(sh.box, sh.radius, {lerp(0.f, 0.06f, g), lerp(0.f, 0.07f, g), lerp(0.f, 0.10f, g), lerp(0.97f, 0.95f, g)});
    if (g > 0.f) {
        c.strokeRoundRect(sh.box, sh.radius, 1.5f, kWhite.withAlpha(0.14f * g));
        c.gradientRect({sh.box.x + 2.f, sh.box.y + 2.f, sh.box.w - 4.f, std::min(80.f, sh.box.h - 4.f)},
                       std::max(0.f, sh.radius - 2.f), kWhite.withAlpha(0.05f * g), kWhite.withAlpha(0.f));
    }
    const float a = sh.content;
    if (a <= 0.f)
        return;
    // The content settles down a few pixels as it fades in.
    Rect cd = card();
    const float slide = (1.f - a) * -8.f;
    cd.y += slide;

    const bool asking = m_ask >= 0;
    const float k = asking ? ease::outCubic((now - m_askAt) / kAskFade)
                           : 1.f - ease::outCubic((now - m_askAt) / kAskFade);
    const int askOf = asking ? m_ask : (m_sel >= 1 ? m_sel : 1);
    const std::string* names[3] = {&as.text.sleep, &as.text.reboot, &as.text.off};
    const std::string* abouts[3] = {&as.text.sleepAbout, &as.text.rebootAbout, &as.text.offAbout};
    const Image* icons[3] = {&as.moon, &as.restart, &as.powerTile};

    // Title row: the power sign and the menu's title, or the question.
    c.image(as.power, cd.x + 36.f, cd.y + 36.f, 22.f, kWhite.withAlpha(a));
    const float ta = a * (1.f - k), qa = a * k;
    if (ta > 0.f)
        c.text(as.font, as.text.powerTitle, kLabel, cd.x + 58.f, cd.y + 36.f, kWhite.withAlpha(ta));
    if (qa > 0.f)
        c.text(as.font, as.text.ask(*names[askOf]), kLabel, cd.x + 58.f, cd.y + 36.f, kWhite.withAlpha(qa));

    if (ta > 0.f) {
        const float pulse = 0.8f + 0.2f * std::sin(now * 5.f);
        for (int i = 0; i < 3; ++i) {
            const bool sel = i == m_sel;
            Rect r = tile(i);
            r.y += slide;
            c.fillRoundRect(r, 22.f, kWhite.withAlpha((sel ? 0.18f : 0.06f) * ta));
            if (sel)
                c.strokeRoundRect({r.x - 3.f, r.y - 3.f, r.w + 6.f, r.h + 6.f}, 25.f, 2.5f,
                                  as.accent.withAlpha(pulse * ta));
            const float icx = r.x + r.w * 0.5f, icy = r.y + 50.f;
            if (sel)
                c.fillCircle(icx, icy, 31.f, kTileColor[i].withAlpha(0.25f * ta));
            c.fillCircle(icx, icy, 25.f, kTileColor[i].withAlpha(0.92f * ta));
            c.image(*icons[i], icx, icy, 26.f, kWhite.withAlpha(ta));
            const std::string name = fit(as.font, *names[i], kSmall, r.w - 16.f);
            textCentered(c, as.font, name, kSmall, icx, r.bottom() - 22.f, kWhite.withAlpha((sel ? 1.f : 0.8f) * ta));
        }
        const std::string about = fit(as.font, *abouts[m_sel], kSmall, cd.w - 60.f);
        textCentered(c, as.font, about, kSmall, 640.f, cd.bottom() - 30.f, Color{0.80f, 0.83f, 0.90f, 0.85f * ta});
    }
    if (qa > 0.f) {
        textCentered(c, as.font, as.text.gamesClose, kLabel - 2.f, 640.f, cd.y + 110.f, kWhite.withAlpha(0.85f * qa));
        const std::string* labels[2] = {&as.text.cancel, names[askOf]};
        for (int i = 0; i < 2; ++i) {
            const bool sel = asking && i == m_askSel;
            Rect r = button(i);
            r.y += slide;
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
    if (!m_open || progress(now) < 0.85f)
        return PowerAction::None;
    const Rect cd = card();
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
                if (inside(button(i)))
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
            if (inside(tile(i)))
                return choose(i);
        return inside(cd) ? PowerAction::None : PowerAction::Close;
    }
    if (in.left && m_sel > 0) { --m_sel; m_selAt = now; }
    if (in.right && m_sel < 2) { ++m_sel; m_selAt = now; }
    if (in.a) return choose(m_sel);
    if (in.b) return PowerAction::Close;
    return PowerAction::None;
}

// ── The menu of holding HOME (Ronda 81, parte 2) ──────────────────────────
namespace {
constexpr float kHomeW = 600.f, kHomeY = 12.f;
constexpr float kHeadH = 92.f;                   // the time, the date and the battery
constexpr float kRowY = 100.f, kRowH = 54.f, kRowGap = 8.f;
constexpr float kPadsY = 2.f * (kRowH + kRowGap) + kRowY + 6.f; // the "Controllers" line
constexpr float kChipsY = kPadsY + 52.f, kChipH = 42.f, kChipGap = 8.f;
constexpr float kSlide = 0.16f;                  // the highlight moving between rows

int chipRows(std::size_t pads) { return std::max<int>(1, static_cast<int>((pads + 1) / 2)); }

std::string padName(const Texts& t, PadKind k) {
    switch (k) {
    case PadKind::Pro: return t.padPro;
    case PadKind::Pair: return t.padPair;
    case PadKind::Left: return t.padLeft;
    case PadKind::Right: return t.padRight;
    case PadKind::Nes: return t.padNes;
    case PadKind::Snes: return t.padSnes;
    case PadKind::N64: return t.padN64;
    case PadKind::Genesis: return t.padGenesis;
    default: return t.padOther;
    }
}

std::string two(int v) {
    char b[8];
    std::snprintf(b, sizeof(b), "%02d", std::clamp(v, 0, 99));
    return b;
}

// A battery drawn with shapes: outline, level and the little cap.
void drawBattery(Canvas& c, float x, float cy, int percent, bool charging, float a) {
    const float w = 34.f, h = 17.f;
    const Rect body{x, cy - h * 0.5f, w, h};
    c.strokeRoundRect(body, 5.f, 1.6f, kWhite.withAlpha(0.55f * a));
    c.fillRoundRect({body.right() + 2.f, cy - 3.5f, 3.f, 7.f}, 1.5f, kWhite.withAlpha(0.55f * a));
    const float frac = std::clamp(percent / 100.f, 0.f, 1.f);
    const Color fill = charging ? Color{0.30f, 0.86f, 0.47f, a}
                     : percent <= 15 ? Color{1.f, 0.38f, 0.38f, a} : kWhite.withAlpha(a);
    if (frac > 0.f)
        c.fillRoundRect({body.x + 3.f, body.y + 3.f, std::max(4.f, (w - 6.f) * frac), h - 6.f}, 2.5f, fill);
}
} // namespace

float HomeMenu::progress(float now) const {
    if (m_open)
        return std::min(1.f, m_p0 + std::max(0.f, now - m_t0) / kGrow);
    return std::max(0.f, m_p0 - std::max(0.f, now - m_t0) / kShrink);
}

void HomeMenu::open(float now, const HomeStatus& st) {
    if (m_open)
        return;
    m_p0 = progress(now);
    m_t0 = now;
    m_open = true;
    m_sel = m_selFrom = kBright;
    m_selAt = -100.f;
    m_dragging = -1;
    m_st = st;
    m_brightAt = m_volumeAt = -100.f;
}

void HomeMenu::close(float now) {
    if (!m_open)
        return;
    m_p0 = progress(now);
    m_t0 = now;
    m_open = false;
    m_dragging = -1;
}

bool HomeMenu::visible(float now) const { return m_open || progress(now) > 0.f; }

float HomeMenu::dim(float now) const { return kDim * ease::outCubic(part(progress(now), 0.f, 0.6f)); }

bool HomeMenu::animating(float now) const {
    const float p = progress(now);
    if (m_open ? p < 1.f : p > 0.f)
        return true;
    return now - m_selAt < kSlide + 0.05f || m_dragging >= 0;
}

void HomeMenu::update(const HomeStatus& st, float now) {
    // What the owner moves keeps his value for a moment (the console may
    // answer with the old one right after).
    const float bright = m_st.brightness;
    const int vol = m_st.volume;
    const bool keepBright = m_dragging == kBright || now - m_brightAt < 1.f;
    const bool keepVol = m_dragging == kVolume || now - m_volumeAt < 1.f;
    m_st = st;
    if (keepBright)
        m_st.brightness = bright;
    if (keepVol)
        m_st.volume = vol;
}

float HomeMenu::cardH() const {
    const int rows = chipRows(m_st.pads.size());
    return kChipsY + static_cast<float>(rows) * (kChipH + kChipGap) - kChipGap + 22.f;
}

Rect HomeMenu::card() const { return {640.f - kHomeW * 0.5f, kHomeY, kHomeW, cardH()}; }

Rect HomeMenu::row(int i) const {
    return {640.f - kHomeW * 0.5f + 16.f, kHomeY + kRowY + static_cast<float>(i) * (kRowH + kRowGap), kHomeW - 32.f, kRowH};
}

Rect HomeMenu::bar(int i) const {
    const Rect r = row(i);
    return {r.x + 62.f, r.y + r.h * 0.5f - 4.f, r.w - 62.f - 84.f, 8.f};
}

Rect HomeMenu::findButton() const {
    const float w = 132.f, h = 40.f;
    return {640.f + kHomeW * 0.5f - 16.f - w, kHomeY + kPadsY + 2.f, w, h};
}

Rect HomeMenu::chip(int i) const {
    const float w = (kHomeW - 32.f - kChipGap) * 0.5f;
    const int col = i % 2, line = i / 2;
    return {640.f - kHomeW * 0.5f + 16.f + static_cast<float>(col) * (w + kChipGap),
            kHomeY + kChipsY + static_cast<float>(line) * (kChipH + kChipGap), w, kChipH};
}

HomeMenu::Shape HomeMenu::shape(float now) const {
    const float p = progress(now);
    const float drop = ease::outCubic(part(p, 0.f, 0.3f));
    const float wide = ease::outBack(part(p, 0.1f, 0.45f));
    const float tall = ease::outCubic(part(p, 0.32f, 0.48f));
    Shape s;
    const float w = lerp(kStartW, kHomeW, wide), h = lerp(kStartH, cardH(), tall);
    s.box = {640.f - w * 0.5f, lerp(-h - 8.f, kHomeY, drop), w, h};
    s.radius = std::min(h * 0.5f, 30.f);
    s.grown = tall;
    s.content = ease::outCubic(part(p, 0.68f, 0.32f));
    return s;
}

std::vector<Region> HomeMenu::regions(float now) const {
    std::vector<Region> out;
    if (!visible(now))
        return out;
    const Rect b = shape(now).box; // as it is now (see PowerMenu::regions)
    const int x0 = static_cast<int>(std::floor(b.x)) - 4, x1 = static_cast<int>(std::ceil(b.right())) + 4;
    out.push_back({x0, 0, x1 - x0, std::max(1, static_cast<int>(std::ceil(b.bottom())) + 12)});
    if (shape(now).content > 0.f)
        out.push_back({1240 - 480, 696 - 18, 492, 36});
    return out;
}

void HomeMenu::draw(Canvas& c, const Assets& as, float now) const {
    if (!visible(now))
        return;
    const Shape sh = shape(now);
    if (sh.box.bottom() <= 0.f)
        return;
    const float g = sh.grown;
    // The shadow only where it shows: under the card's lower edge.
    c.clip({sh.box.x - 2.f, sh.box.bottom() - sh.radius, sh.box.w + 4.f, sh.radius + 8.f});
    c.fillRoundRect({sh.box.x, sh.box.y + 6.f, sh.box.w, sh.box.h}, sh.radius, {0.f, 0.f, 0.f, 0.30f});
    c.unclip();
    c.fillRoundRect(sh.box, sh.radius, {lerp(0.f, 0.06f, g), lerp(0.f, 0.07f, g), lerp(0.f, 0.10f, g), lerp(0.97f, 0.95f, g)});
    if (g > 0.f) {
        c.strokeRoundRect(sh.box, sh.radius, 1.5f, kWhite.withAlpha(0.14f * g));
        c.gradientRect({sh.box.x + 2.f, sh.box.y + 2.f, sh.box.w - 4.f, std::min(80.f, sh.box.h - 4.f)},
                       std::max(0.f, sh.radius - 2.f), kWhite.withAlpha(0.05f * g), kWhite.withAlpha(0.f));
    }
    const float a = sh.content;
    if (a <= 0.f)
        return;
    const float slide = (1.f - a) * -8.f;
    const Rect cd = card();
    const Texts& t = as.text;

    // The time, the date and the battery.
    if (m_st.timeKnown) {
        std::string time;
        if (m_st.use12Hour) {
            const int h = m_st.hour % 12 == 0 ? 12 : m_st.hour % 12;
            time = std::to_string(h) + ":" + two(m_st.minute);
        } else {
            time = two(m_st.hour) + ":" + two(m_st.minute);
        }
        const float tx = cd.x + 28.f, ty = cd.y + 38.f + slide;
        c.text(as.font, time, 34.f, tx, ty, kWhite.withAlpha(a));
        if (m_st.use12Hour)
            c.text(as.font, t.spanish ? (m_st.hour < 12 ? "a. m." : "p. m.") : (m_st.hour < 12 ? "AM" : "PM"), kSmall, tx + as.font.measure(time, 34.f) + 8.f, ty + 4.f,
                   kWhite.withAlpha(0.7f * a));
        const std::string& day = t.days[std::clamp(m_st.weekday, 0, 6)];
        const std::string& month = t.months[std::clamp(m_st.month, 0, 11)];
        std::string date = t.spanish ? day + ", " + std::to_string(m_st.day) + " de " + month
                                     : day + ", " + month + " " + std::to_string(m_st.day);
        c.text(as.font, fit(as.font, date, kSmall, 340.f), kSmall, tx, cd.y + 72.f + slide, Color{0.80f, 0.83f, 0.90f, 0.85f * a});
    }
    if (m_st.battery >= 0) {
        const std::string pct = std::to_string(m_st.battery) + " %";
        const float right = cd.right() - 28.f, cy = cd.y + 40.f + slide;
        const float pw = as.font.measure(pct, kLabel);
        c.text(as.font, pct, kLabel, std::round(right - pw), cy, kWhite.withAlpha(a));
        float bx = right - pw - 12.f - 39.f;
        drawBattery(c, bx, cy, m_st.battery, m_st.charging, a);
        if (m_st.charging)
            c.image(as.bolt, bx - 16.f, cy, 20.f, Color{0.30f, 0.86f, 0.47f, a});
    }
    c.fillRect({cd.x + 24.f, cd.y + kHeadH + slide, cd.w - 48.f, 1.f}, kWhite.withAlpha(0.10f * a));

    // The highlight: slides from the row it was on.
    auto focusRect = [&](int i) { return i == kFind ? findButton() : row(i); };
    {
        const float k = ease::outCubic((now - m_selAt) / kSlide);
        const Rect f0 = focusRect(m_selFrom), f1 = focusRect(m_sel);
        const Rect f{lerp(f0.x, f1.x, k), lerp(f0.y, f1.y, k) + slide, lerp(f0.w, f1.w, k), lerp(f0.h, f1.h, k)};
        const float rad = std::min(f.h * 0.5f, 18.f);
        c.fillRoundRect(f, rad, kWhite.withAlpha(0.10f * a));
        c.strokeRoundRect({f.x - 2.f, f.y - 2.f, f.w + 4.f, f.h + 4.f}, rad + 2.f, 2.5f, as.accent.withAlpha(a));
    }

    // The two sliders.
    for (int i = 0; i < 2; ++i) {
        Rect r = row(i);
        r.y += slide;
        const bool known = i == kBright ? m_st.brightnessKnown : m_st.volumeKnown;
        const float on = known ? 1.f : 0.4f;
        const float cy = r.y + r.h * 0.5f;
        const Image& icon = i == kBright ? as.sun : as.speaker;
        const bool silent = i == kVolume && m_st.volume == 0;
        c.image(icon, r.x + 32.f, cy, i == kBright ? 30.f : 24.f, kWhite.withAlpha(a * on * (silent ? 0.45f : 1.f)));
        Rect b = bar(i);
        b.y += slide;
        const float frac = i == kBright ? std::clamp(m_st.brightness, 0.f, 1.f)
                                        : std::clamp(static_cast<float>(m_st.volume) / std::max(1, m_st.volumeMax), 0.f, 1.f);
        c.fillRoundRect(b, b.h * 0.5f, kWhite.withAlpha(0.20f * a * on));
        if (frac > 0.f)
            c.fillRoundRect({b.x, b.y, std::max(b.h, b.w * frac), b.h}, b.h * 0.5f, kWhite.withAlpha(a * on));
        if (i == m_sel && known)
            c.fillCircle(b.x + b.w * frac, cy, 10.f, kWhite.withAlpha(a));
        std::string num = i == kBright ? std::to_string(static_cast<int>(std::lround(frac * 100.f))) + " %"
                                       : std::to_string(m_st.volume);
        if (!known)
            num = "–";
        textCentered(c, as.font, num, 20.f, r.right() - 42.f, cy, kWhite.withAlpha(a * on));
        // Automatic brightness: a small mark under the number.
        if (i == kBright && known && m_st.autoBrightness)
            textCentered(c, as.font, "AUTO", 11.f, r.right() - 42.f, cy + 17.f, as.accent.withAlpha(a));
    }

    // The controllers.
    {
        const float cy = cd.y + kPadsY + 22.f + slide;
        c.image(as.pad, cd.x + 48.f, cy, 24.f, kWhite.withAlpha(a));
        c.text(as.font, t.pads, kLabel, cd.x + 74.f, cy, kWhite.withAlpha(a));
        Rect fb = findButton();
        fb.y += slide;
        if (m_sel != kFind)
            c.fillRoundRect(fb, fb.h * 0.5f, kWhite.withAlpha(0.08f * a));
        textCentered(c, as.font, t.find, kSmall + 1.f, fb.x + fb.w * 0.5f, fb.y + fb.h * 0.5f, kWhite.withAlpha(a));
        if (m_st.pads.empty()) {
            Rect r = chip(0);
            r.w = cd.w - 32.f;
            r.y += slide;
            c.fillRoundRect(r, 14.f, kWhite.withAlpha(0.05f * a));
            textCentered(c, as.font, t.nobody, kSmall, r.x + r.w * 0.5f, r.y + r.h * 0.5f, Color{0.80f, 0.83f, 0.90f, 0.8f * a});
        }
        for (std::size_t i = 0; i < m_st.pads.size() && i < 10; ++i) {
            const PadInfo& p = m_st.pads[i];
            Rect r = chip(static_cast<int>(i));
            r.y += slide;
            c.fillRoundRect(r, 14.f, kWhite.withAlpha(0.06f * a));
            const float mid = r.y + r.h * 0.5f;
            // The right side: battery or "Wired".
            std::string right;
            if (p.wired && p.slot != 8)
                right = t.wired;
            else
                right = std::to_string(std::clamp(p.bars, 0, 4) * 25) + " %";
            const float rw = as.font.measure(right, kSmall - 1.f);
            const float rx = r.right() - 14.f - rw;
            c.text(as.font, right, kSmall - 1.f, std::round(rx), mid, Color{0.80f, 0.83f, 0.90f, 0.85f * a});
            float leftEdge = rx;
            if (p.charging) {
                c.image(as.bolt, rx - 11.f, mid, 16.f, Color{0.30f, 0.86f, 0.47f, a});
                leftEdge -= 20.f;
            }
            const std::string who = p.slot == 8 ? t.onConsole : t.player + std::to_string(p.slot + 1);
            const float ww = as.font.measure(who, kSmall);
            c.text(as.font, who, kSmall, r.x + 14.f, mid, as.accent.withAlpha(a));
            const float nameX = r.x + 14.f + ww + 10.f;
            // On the console they are always Joy-Con: the short name fits.
            const std::string name = p.slot == 8 ? std::string("Joy-Con") : padName(t, p.kind);
            c.text(as.font, fit(as.font, name, kSmall, std::max(20.f, leftEdge - 10.f - nameX)), kSmall, nameX, mid,
                   kWhite.withAlpha(a));
        }
    }

    // The hint bar: what the buttons do on this row.
    {
        std::vector<std::pair<std::string, const std::string*>> hints;
        if (m_sel == kFind)
            hints.push_back({"A", &t.find});
        else {
            if (m_sel == kBright && m_st.brightnessKnown)
                hints.push_back({"A", &t.autoBrightness});
            hints.push_back({"\u25C0\u25B6", &t.change});
        }
        hints.push_back({"B", &t.back});
        float x = 1240.f;
        const float y = 696.f;
        for (int i = static_cast<int>(hints.size()) - 1; i >= 0; --i) {
            const std::string& label = *hints[static_cast<std::size_t>(i)].second;
            const std::string& key = hints[static_cast<std::size_t>(i)].first;
            const float tw = as.font.measure(label, kSmall);
            x -= tw;
            c.text(as.font, label, kSmall, std::round(x), y, kWhite.withAlpha(0.85f * a));
            if (key.size() == 1) {
                x -= 10.f + 13.f;
                c.fillCircle(x, y, 13.f, kWhite.withAlpha(0.92f * a));
                textCentered(c, as.font, key, 15.f, x, y, Color{0.05f, 0.06f, 0.09f, a});
                x -= 13.f + 26.f;
            } else {
                const float kw = as.font.measure(key, 14.f);
                x -= 8.f + kw;
                c.text(as.font, key, 14.f, std::round(x), y, kWhite.withAlpha(0.92f * a));
                x -= 26.f;
            }
        }
    }
}

void HomeMenu::setFromTouch(int i, float x) {
    const Rect b = bar(i);
    const float f = std::clamp((x - b.x) / b.w, 0.f, 1.f);
    if (i == kBright) {
        m_st.brightness = std::max(0.05f, f);
    } else {
        m_st.volume = static_cast<int>(std::lround(f * static_cast<float>(m_st.volumeMax)));
    }
}

HomeAction HomeMenu::input(const PadInput& in, float now) {
    if (!m_open || progress(now) < 0.85f)
        return HomeAction::None;
    auto inside = [&](const Rect& r) { return in.tx >= r.x && in.tx < r.right() && in.ty >= r.y && in.ty < r.bottom(); };
    auto select = [&](int i) {
        if (i == m_sel)
            return;
        m_selFrom = m_sel;
        m_sel = i;
        m_selAt = now;
    };
    // Touch: a slider follows the finger; Find; outside the card closes.
    if (m_dragging >= 0) {
        if (!in.touching) {
            m_dragging = -1;
            return HomeAction::None;
        }
        const float before = m_dragging == kBright ? m_st.brightness : static_cast<float>(m_st.volume);
        setFromTouch(m_dragging, in.tx);
        const float after = m_dragging == kBright ? m_st.brightness : static_cast<float>(m_st.volume);
        if (after == before)
            return HomeAction::None;
        if (m_dragging == kBright) {
            m_brightAt = now;
            return HomeAction::Brightness;
        }
        m_volumeAt = now;
        return HomeAction::Volume;
    }
    if (in.touchDown) {
        for (int i = 0; i < 2; ++i) {
            if (!inside(row(i)))
                continue;
            if (!(i == kBright ? m_st.brightnessKnown : m_st.volumeKnown))
                return HomeAction::None;
            select(i);
            m_dragging = i;
            setFromTouch(i, in.tx);
            if (i == kBright) {
                m_brightAt = now;
                return HomeAction::Brightness;
            }
            m_volumeAt = now;
            return HomeAction::Volume;
        }
        if (inside(findButton())) {
            select(kFind);
            return HomeAction::FindPads;
        }
        return inside(card()) ? HomeAction::None : HomeAction::Close;
    }
    if (in.up && m_sel > kBright) select(m_sel - 1);
    if (in.down && m_sel < kFind) select(m_sel + 1);
    if (in.b) return HomeAction::Close;
    if (m_sel == kFind) {
        if (in.a) return HomeAction::FindPads;
        return HomeAction::None;
    }
    if (m_sel == kBright) {
        if (!m_st.brightnessKnown)
            return HomeAction::None;
        if (in.a) {
            m_st.autoBrightness = !m_st.autoBrightness;
            m_brightAt = now;
            return HomeAction::AutoBrightness;
        }
        const float step = 0.1f;
        float v = m_st.brightness;
        if (in.left) v = std::max(0.05f, std::round((v - step) * 10.f) / 10.f);
        if (in.right) v = std::min(1.f, std::round((v + step) * 10.f) / 10.f);
        if (v != m_st.brightness) {
            m_st.brightness = std::max(0.05f, v);
            m_brightAt = now;
            return HomeAction::Brightness;
        }
        return HomeAction::None;
    }
    if (!m_st.volumeKnown)
        return HomeAction::None;
    int v = m_st.volume;
    if (in.left) v = std::max(0, v - 1);
    if (in.right) v = std::min(m_st.volumeMax, v + 1);
    if (v != m_st.volume) {
        m_st.volume = v;
        m_volumeAt = now;
        return HomeAction::Volume;
    }
    return HomeAction::None;
}

// ── A frame ────────────────────────────────────────────────────────────────
bool renderFrame(std::uint16_t* fb, int stride, Canvas& canvas, const Assets& assets, const VolumeIsland& volume,
                 const PowerMenu& power, const HomeMenu& home, float now, FrameState& state) {
    // The darkening on the layer's own 16 steps: no dithered texture over the
    // game, and the whole picture is filled again only when it moves a step
    // (it was every frame of the opening: Ronda 81, parte 3).
    const Color dim{0.f, 0.f, 0.f, std::round(std::max(power.dim(now), home.dim(now)) * 15.f) / 15.f};
    // The darkening changed: the whole picture again. Otherwise only where
    // something was drawn last frame (it may have moved or gone).
    if (std::fabs(dim.a - state.dim) > 0.001f) {
        fill4444(fb, stride, 1280, 720, dim);
        state.dim = dim.a;
    } else {
        for (const Region& r : state.drawn)
            fill4444(fb, stride, 1280, 720, r.x, r.y, r.w, r.h, dim);
    }
    std::vector<Region> regions = power.regions(now);
    for (const Region& r : home.regions(now))
        regions.push_back(r);
    if (volume.visible(now))
        regions.push_back(volume.region());
    state.drawn = regions;
    if (regions.empty())
        return dim.a > 0.f;
    for (const Region& r : regions) {
        // Each part is drawn whole and clipped to its own region; one bigger
        // than the canvas (the menu of holding HOME) goes in strips.
        const int x = std::max(0, r.x), y = std::max(0, r.y);
        const int w = std::min(1280, r.x + r.w) - x, h = std::min(720, r.y + r.h) - y;
        if (w <= 0 || h <= 0)
            continue;
        const int strip = std::max(1, canvas.capacity() / w);
        for (int sy = y; sy < y + h; sy += strip) {
            if (!canvas.begin(x, sy, w, std::min(strip, y + h - sy), dim))
                continue;
            power.draw(canvas, assets, now);
            home.draw(canvas, assets, now);
            volume.draw(canvas, assets, now);
            copyTo4444(canvas, fb, stride, 1280, 720);
        }
    }
    return true;
}

} // namespace ovl
