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
        t.tileAirplane = "Modo avión";
        t.tileWifi = "Wi-Fi";
        t.tileSleep = "Suspender";
        t.tileBoost = "Boost";
        t.tileDockHand = "Base en mano";
        t.tileReceive = "Recibir";
        t.tileMusic = "Música";
        t.tileQuiet = "No molestar";
        t.tileSettings = "Ajustes";
        t.turnOn = "Activar";
        t.turnOff = "Desactivar";
        t.openIt = "Abrir";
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
        t.tileAirplane = "Airplane mode";
        t.tileWifi = "Wi-Fi";
        t.tileSleep = "Sleep";
        t.tileBoost = "Boost";
        t.tileDockHand = "Dock to go";
        t.tileReceive = "Receive";
        t.tileMusic = "Music";
        t.tileQuiet = "Do not disturb";
        t.tileSettings = "Settings";
        t.turnOn = "Turn on";
        t.turnOff = "Turn off";
        t.openIt = "Open";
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

// ── The menu of holding HOME (Ronda 81, partes 2 y 3) ─────────────────────
namespace {
constexpr float kPanelW = static_cast<float>(HomeMenu::kWidth);
constexpr float kPanelX = 1280.f - kPanelW;
// Ronda 81, parte 3: a shorter header and sliders, to make room for the tiles.
constexpr float kHeadH = 96.f;
constexpr float kRowY = 106.f, kRowH = 50.f, kRowGap = 4.f;
constexpr float kTileY = kRowY + 2.f * (kRowH + kRowGap) + 10.f, kTileH = 62.f, kQuickGap = 8.f;
constexpr float kTileW = (kPanelW - 32.f - 2.f * kQuickGap) / 3.f;
constexpr float kPadsY = kTileY + 3.f * kTileH + 2.f * kQuickGap + 20.f; // the "Controllers" line
constexpr float kPadRowY = kPadsY + 46.f, kPadRowH = 32.f, kPadRowGap = 4.f;
constexpr int kPadRows = 5; // more than this: the last row says how many more
constexpr float kHintsY = 700.f;
// How dark the game gets beside the panel, on the layer's own steps.
constexpr float kPanelDim = 6.f / 15.f;
const Color kPanelColor{0.06f, 0.07f, 0.10f, 1.f};
constexpr float kTileRadius = 16.f;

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

Rect grow(Rect r, float by) { return {r.x - by, r.y - by, r.w + by * 2.f, r.h + by * 2.f}; }
} // namespace

Rect HomeMenu::panel() { return {kPanelX, 0.f, kPanelW, 720.f}; }
Rect HomeMenu::header() { return {kPanelX, 0.f, kPanelW, kHeadH}; }
Rect HomeMenu::hints() { return {kPanelX, kHintsY - 20.f, kPanelW, 40.f}; }
Rect HomeMenu::padsArea() { return {kPanelX, kPadsY - 6.f, kPanelW, kHintsY - 24.f - (kPadsY - 6.f)}; }

Rect HomeMenu::row(int i) {
    return {kPanelX + 16.f, kRowY + static_cast<float>(i) * (kRowH + kRowGap), kPanelW - 32.f, kRowH};
}

Rect HomeMenu::bar(int i) {
    const Rect r = row(i);
    return {r.x + 58.f, r.y + r.h * 0.5f - 4.f, r.w - 58.f - 80.f, 8.f};
}

Rect HomeMenu::findButton() {
    const float w = 124.f, h = 36.f;
    return {1280.f - 16.f - w, kPadsY + 2.f, w, h};
}

Rect HomeMenu::tile(int i) {
    const int r = i / 3, c = i % 3;
    return {kPanelX + 16.f + static_cast<float>(c) * (kTileW + kQuickGap), kTileY + static_cast<float>(r) * (kTileH + kQuickGap),
            kTileW, kTileH};
}

Rect HomeMenu::focusRect(int sel) {
    if (sel == kFind)
        return findButton();
    if (sel >= kTile0)
        return tile(sel - kTile0);
    return row(sel);
}

Rect HomeMenu::padRow(int i) {
    return {kPanelX + 16.f, kPadRowY + static_cast<float>(i) * (kPadRowH + kPadRowGap), kPanelW - 32.f, kPadRowH};
}

float HomeMenu::progress(float now) const {
    if (m_open)
        return std::min(1.f, m_p0 + std::max(0.f, now - m_t0) / kIn);
    return std::max(0.f, m_p0 - std::max(0.f, now - m_t0) / kOut);
}

void HomeMenu::open(float now, const HomeStatus& st) {
    if (m_open)
        return;
    m_p0 = progress(now);
    m_t0 = now;
    m_open = true;
    m_sel = kBright;
    m_col = 0;
    m_dragging = -1;
    m_st = st;
    m_brightAt = m_volumeAt = -100.f;
    m_allDirty = true;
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

bool HomeMenu::animating(float now) const {
    const float p = progress(now);
    return m_open ? p < 1.f : p > 0.f;
}

// In: eases out (fast, then settles). Out: straight, quick to leave.
int HomeMenu::panelX(float now) const {
    const float p = progress(now);
    const float f = m_open ? ease::outCubic(p) : p;
    return 1280 - static_cast<int>(std::lround(kPanelW * f));
}

// Three steps only: each step fills the whole screen again.
float HomeMenu::dim(float now) const {
    const float p = progress(now);
    const float f = m_open ? ease::outCubic(p) : p;
    return std::round(f * 3.f) / 3.f * kPanelDim;
}

bool HomeMenu::takeDirty(std::vector<Rect>& parts) const {
    parts = m_dirty;
    m_dirty.clear();
    const bool all = m_allDirty;
    m_allDirty = false;
    return all;
}

void HomeMenu::update(const HomeStatus& st, float now) {
    const HomeStatus old = m_st;
    const bool keepBright = m_dragging == kBright || now - m_brightAt < 1.f;
    const bool keepVol = m_dragging == kVolume || now - m_volumeAt < 1.f;
    m_st = st;
    if (keepBright) {
        m_st.brightness = old.brightness;
        m_st.autoBrightness = old.autoBrightness;
    }
    if (keepVol)
        m_st.volume = old.volume;
    if (old.hour != m_st.hour || old.minute != m_st.minute || old.day != m_st.day || old.battery != m_st.battery ||
        old.charging != m_st.charging || old.timeKnown != m_st.timeKnown || old.use12Hour != m_st.use12Hour)
        dirty(header());
    if (std::fabs(old.brightness - m_st.brightness) > 0.001f || old.autoBrightness != m_st.autoBrightness ||
        old.brightnessKnown != m_st.brightnessKnown)
        dirty(grow(row(kBright), 6.f));
    if (old.volume != m_st.volume || old.volumeKnown != m_st.volumeKnown || old.volumeMax != m_st.volumeMax)
        dirty(grow(row(kVolume), 6.f));
    bool padsSame = old.pads.size() == m_st.pads.size();
    for (std::size_t i = 0; padsSame && i < old.pads.size(); ++i) {
        const PadInfo &p = old.pads[i], &q = m_st.pads[i];
        padsSame = p.slot == q.slot && p.kind == q.kind && p.bars == q.bars && p.charging == q.charging && p.wired == q.wired;
    }
    if (!padsSame)
        dirty(padsArea());
}

void HomeMenu::draw(Canvas& c, const Assets& as) const {
    const Rect pn = panel();
    const Texts& t = as.text;
    c.fillRect(pn, kPanelColor);
    c.gradientRect({pn.x, 0.f, pn.w, 90.f}, 0.f, kWhite.withAlpha(0.05f), kWhite.withAlpha(0.f));
    c.fillRect({pn.x, 0.f, 1.5f, 720.f}, kWhite.withAlpha(0.14f));

    // The time, the date and the battery.
    if (m_st.timeKnown) {
        std::string time;
        if (m_st.use12Hour) {
            const int h = m_st.hour % 12 == 0 ? 12 : m_st.hour % 12;
            time = std::to_string(h) + ":" + two(m_st.minute);
        } else {
            time = two(m_st.hour) + ":" + two(m_st.minute);
        }
        const float tx = pn.x + 28.f, ty = 38.f;
        c.text(as.font, time, 34.f, tx, ty, kWhite);
        if (m_st.use12Hour)
            c.text(as.font, t.spanish ? (m_st.hour < 12 ? "a. m." : "p. m.") : (m_st.hour < 12 ? "AM" : "PM"), kSmall,
                   tx + as.font.measure(time, 34.f) + 8.f, ty + 4.f, kWhite.withAlpha(0.7f));
        const std::string& day = t.days[std::clamp(m_st.weekday, 0, 6)];
        const std::string& month = t.months[std::clamp(m_st.month, 0, 11)];
        const std::string date = t.spanish ? day + ", " + std::to_string(m_st.day) + " de " + month
                                           : day + ", " + month + " " + std::to_string(m_st.day);
        c.text(as.font, fit(as.font, date, kSmall, pn.w - 56.f), kSmall, tx, 72.f, Color{0.80f, 0.83f, 0.90f, 0.85f});
    }
    if (m_st.battery >= 0) {
        const std::string pct = std::to_string(m_st.battery) + " %";
        const float right = pn.right() - 28.f, cy = 40.f;
        const float pw = as.font.measure(pct, kLabel);
        c.text(as.font, pct, kLabel, std::round(right - pw), cy, kWhite);
        const float bx = right - pw - 12.f - 39.f;
        drawBattery(c, bx, cy, m_st.battery, m_st.charging, 1.f);
        if (m_st.charging)
            c.image(as.bolt, bx - 16.f, cy, 20.f, Color{0.30f, 0.86f, 0.47f, 1.f});
    }
    c.fillRect({pn.x + 24.f, kHeadH, pn.w - 48.f, 1.f}, kWhite.withAlpha(0.10f));

    // The focus: a light box and the accent around it.
    {
        const Rect f = focusRect(m_sel);
        const bool onTile = m_sel >= kTile0 && m_sel < kFind;
        const float rad = onTile ? kTileRadius : std::min(f.h * 0.5f, 18.f);
        if (!onTile)
            c.fillRoundRect(f, rad, kWhite.withAlpha(0.10f));
        c.strokeRoundRect(grow(f, 2.f), rad + 2.f, 2.5f, as.accent);
    }

    // The two sliders.
    for (int i = 0; i < 2; ++i) {
        const Rect r = row(i);
        const bool known = i == kBright ? m_st.brightnessKnown : m_st.volumeKnown;
        const float on = known ? 1.f : 0.4f;
        const float cy = r.y + r.h * 0.5f;
        const Image& icon = i == kBright ? as.sun : as.speaker;
        const bool silent = i == kVolume && m_st.volume == 0;
        c.image(icon, r.x + 30.f, cy, i == kBright ? 30.f : 24.f, kWhite.withAlpha(on * (silent ? 0.45f : 1.f)));
        const Rect b = bar(i);
        const float frac = i == kBright ? std::clamp(m_st.brightness, 0.f, 1.f)
                                        : std::clamp(static_cast<float>(m_st.volume) / std::max(1, m_st.volumeMax), 0.f, 1.f);
        c.fillRoundRect(b, b.h * 0.5f, kWhite.withAlpha(0.20f * on));
        if (frac > 0.f)
            c.fillRoundRect({b.x, b.y, std::max(b.h, b.w * frac), b.h}, b.h * 0.5f, kWhite.withAlpha(on));
        if (i == m_sel && known)
            c.fillCircle(b.x + b.w * frac, cy, 10.f, kWhite);
        std::string num = i == kBright ? std::to_string(static_cast<int>(std::lround(frac * 100.f))) + " %"
                                       : std::to_string(m_st.volume);
        if (!known)
            num = "–";
        textCentered(c, as.font, num, 20.f, r.right() - 40.f, cy, kWhite.withAlpha(on));
        if (i == kBright && known && m_st.autoBrightness)
            textCentered(c, as.font, "AUTO", 11.f, r.right() - 40.f, cy + 18.f, as.accent);
    }
    // The tiles (Ronda 81, parte 3): on = the accent, off = a light box.
    for (int i = 0; i < kHomeTiles; ++i) {
        const Rect r = tile(i);
        const HomeTile k = static_cast<HomeTile>(i);
        const bool on = homeTileSwitch(k) && m_tileOn[i];
        c.fillRoundRect(r, kTileRadius, on ? as.accent : kWhite.withAlpha(i + kTile0 == m_sel ? 0.13f : 0.07f));
        const Image* icon = nullptr;
        const std::string* label = nullptr;
        float size = 30.f; // the pictures are loaded at these sizes (main.cpp)
        switch (k) {
        case HomeTile::Airplane: icon = &as.airplane; label = &t.tileAirplane; break;
        case HomeTile::Wifi: icon = &as.wifi; label = &t.tileWifi; size = 34.f; break;
        case HomeTile::Sleep: icon = &as.moonTile; label = &t.tileSleep; size = 28.f; break;
        case HomeTile::Boost: icon = &as.gauge; label = &t.tileBoost; break;
        case HomeTile::DockHand: icon = &as.dockHand; label = &t.tileDockHand; size = 32.f; break;
        case HomeTile::Receive: icon = &as.download; label = &t.tileReceive; size = 28.f; break;
        case HomeTile::Music: icon = &as.music; label = &t.tileMusic; size = 28.f; break;
        case HomeTile::Quiet: icon = &as.bellOff; label = &t.tileQuiet; break;
        case HomeTile::Settings: icon = &as.gear; label = &t.tileSettings; size = 28.f; break;
        }
        const Color ink = on ? Color{0.04f, 0.06f, 0.12f, 1.f} : kWhite;
        const float cx = r.x + r.w * 0.5f;
        if (icon && icon->valid())
            c.image(*icon, cx, r.y + 23.f, size, ink);
        const float px = 14.f;
        textCentered(c, as.font, fit(as.font, *label, px, r.w - 12.f), px, cx, r.y + 49.f, ink.withAlpha(on ? 1.f : 0.9f));
    }
    c.fillRect({pn.x + 24.f, kPadsY - 8.f, pn.w - 48.f, 1.f}, kWhite.withAlpha(0.10f));

    // The controllers.
    {
        const Rect fb = findButton();
        const float cy = fb.y + fb.h * 0.5f;
        c.image(as.pad, pn.x + 40.f, cy, 24.f, kWhite);
        c.text(as.font, t.pads, kLabel, pn.x + 64.f, cy, kWhite);
        if (m_sel != kFind)
            c.fillRoundRect(fb, fb.h * 0.5f, kWhite.withAlpha(0.08f));
        textCentered(c, as.font, t.find, kSmall + 1.f, fb.x + fb.w * 0.5f, cy, kWhite);
        if (m_st.pads.empty()) {
            const Rect r = padRow(0);
            c.fillRoundRect(r, 12.f, kWhite.withAlpha(0.05f));
            textCentered(c, as.font, t.nobody, kSmall, r.x + r.w * 0.5f, r.y + r.h * 0.5f, Color{0.80f, 0.83f, 0.90f, 0.8f});
        }
        const std::size_t shown = m_st.pads.size() > static_cast<std::size_t>(kPadRows) ? kPadRows - 1 : m_st.pads.size();
        if (shown < m_st.pads.size()) {
            const Rect r = padRow(kPadRows - 1);
            c.fillRoundRect(r, 12.f, kWhite.withAlpha(0.05f));
            const std::string more = "+" + std::to_string(m_st.pads.size() - shown);
            textCentered(c, as.font, more, kSmall, r.x + r.w * 0.5f, r.y + r.h * 0.5f, Color{0.80f, 0.83f, 0.90f, 0.8f});
        }
        for (std::size_t i = 0; i < shown; ++i) {
            const PadInfo& p = m_st.pads[i];
            const Rect r = padRow(static_cast<int>(i));
            c.fillRoundRect(r, 12.f, kWhite.withAlpha(0.06f));
            const float mid = r.y + r.h * 0.5f;
            const std::string right = p.wired && p.slot != 8 ? t.wired : std::to_string(std::clamp(p.bars, 0, 4) * 25) + " %";
            const float rw = as.font.measure(right, kSmall - 1.f);
            const float rx = r.right() - 14.f - rw;
            c.text(as.font, right, kSmall - 1.f, std::round(rx), mid, Color{0.80f, 0.83f, 0.90f, 0.85f});
            float leftEdge = rx;
            if (p.charging) {
                c.image(as.bolt, rx - 11.f, mid, 16.f, Color{0.30f, 0.86f, 0.47f, 1.f});
                leftEdge -= 20.f;
            }
            const std::string who = p.slot == 8 ? t.onConsole : t.player + std::to_string(p.slot + 1);
            const float ww = as.font.measure(who, kSmall);
            c.text(as.font, who, kSmall, r.x + 14.f, mid, as.accent);
            const float nameX = r.x + 14.f + ww + 10.f;
            const std::string name = p.slot == 8 ? std::string("Joy-Con") : padName(t, p.kind);
            c.text(as.font, fit(as.font, name, kSmall, std::max(20.f, leftEdge - 10.f - nameX)), kSmall, nameX, mid, kWhite);
        }
    }

    // What the buttons do on this row, at the bottom of the panel.
    {
        std::vector<std::pair<std::string, const std::string*>> hs;
        if (m_sel == kFind) {
            hs.push_back({"A", &t.find});
        } else if (m_sel >= kTile0) {
            const int i = m_sel - kTile0;
            const HomeTile k = static_cast<HomeTile>(i);
            if (k == HomeTile::Sleep)
                hs.push_back({"A", &t.tileSleep});
            else if (homeTileSwitch(k))
                hs.push_back({"A", m_tileOn[i] ? &t.turnOff : &t.turnOn});
            else
                hs.push_back({"A", &t.openIt});
        } else {
            if (m_sel == kBright && m_st.brightnessKnown)
                hs.push_back({"A", &t.autoBrightness});
            hs.push_back({"\u25C0\u25B6", &t.change});
        }
        hs.push_back({"B", &t.back});
        float x = pn.right() - 24.f;
        const float y = kHintsY;
        for (int i = static_cast<int>(hs.size()) - 1; i >= 0; --i) {
            const std::string& label = *hs[static_cast<std::size_t>(i)].second;
            const std::string& key = hs[static_cast<std::size_t>(i)].first;
            const float tw = as.font.measure(label, kSmall - 1.f);
            x -= tw;
            c.text(as.font, label, kSmall - 1.f, std::round(x), y, kWhite.withAlpha(0.85f));
            if (key.size() == 1) {
                x -= 8.f + 12.f;
                c.fillCircle(x, y, 12.f, kWhite.withAlpha(0.92f));
                textCentered(c, as.font, key, 14.f, x, y, Color{0.05f, 0.06f, 0.09f, 1.f});
                x -= 12.f + 20.f;
            } else {
                const float kw = as.font.measure(key, 13.f);
                x -= 6.f + kw;
                c.text(as.font, key, 13.f, std::round(x), y, kWhite.withAlpha(0.92f));
                x -= 20.f;
            }
        }
    }
}

void HomeMenu::select(int i) {
    if (i == m_sel)
        return;
    dirty(grow(focusRect(m_sel), 6.f));
    dirty(grow(focusRect(i), 6.f));
    if (i >= kTile0 && i < kFind)
        m_col = (i - kTile0) % 3;
    dirty(hints());
    m_sel = i;
}

void HomeMenu::setTileOn(HomeTile t, bool on) {
    const int i = static_cast<int>(t);
    if (i < 0 || i >= kHomeTiles || m_tileOn[i] == on)
        return;
    m_tileOn[i] = on;
    dirty(grow(tile(i), 6.f));
    if (m_sel == kTile0 + i)
        dirty(hints());
}

// A switch turns over in the panel at once; main.cpp does it (parte 4).
HomeAction HomeMenu::pressTile(int i) {
    m_lastTile = static_cast<HomeTile>(i);
    if (homeTileSwitch(m_lastTile)) {
        m_tileOn[i] = !m_tileOn[i];
        dirty(grow(tile(i), 6.f));
        dirty(hints());
    }
    return HomeAction::Tile;
}

void HomeMenu::setFromTouch(int i, float x) {
    const Rect b = bar(i);
    const float f = std::clamp((x - b.x) / b.w, 0.f, 1.f);
    if (i == kBright)
        m_st.brightness = std::max(0.05f, f);
    else
        m_st.volume = static_cast<int>(std::lround(f * static_cast<float>(m_st.volumeMax)));
    dirty(grow(row(i), 6.f));
}

HomeAction HomeMenu::input(const PadInput& in, float now) {
    if (!m_open || progress(now) < 0.6f)
        return HomeAction::None;
    auto inside = [&](const Rect& r) { return in.tx >= r.x && in.tx < r.right() && in.ty >= r.y && in.ty < r.bottom(); };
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
        for (int i = 0; i < kHomeTiles; ++i) {
            if (inside(tile(i))) {
                select(kTile0 + i);
                return pressTile(i);
            }
        }
        if (inside(findButton())) {
            select(kFind);
            return HomeAction::FindPads;
        }
        return inside(panel()) ? HomeAction::None : HomeAction::Close;
    }
    // Up and down: sliders, the three rows of tiles (same column), Find.
    if (in.up || in.down) {
        int next = m_sel;
        if (m_sel == kBright)
            next = in.down ? kVolume : kBright;
        else if (m_sel == kVolume)
            next = in.down ? kTile0 + m_col : kBright;
        else if (m_sel == kFind)
            next = in.up ? kTile0 + 6 + m_col : kFind;
        else {
            const int i = m_sel - kTile0, r = i / 3;
            if (in.up)
                next = r == 0 ? kVolume : m_sel - 3;
            else
                next = r == 2 ? kFind : m_sel + 3;
        }
        select(next);
    }
    if (in.b) return HomeAction::Close;
    if (m_sel == kFind)
        return in.a ? HomeAction::FindPads : HomeAction::None;
    if (m_sel >= kTile0) {
        const int i = m_sel - kTile0, c = i % 3;
        if (in.left && c > 0) select(m_sel - 1);
        if (in.right && c < 2) select(m_sel + 1);
        return in.a ? pressTile(m_sel - kTile0) : HomeAction::None;
    }
    if (m_sel == kBright) {
        if (!m_st.brightnessKnown)
            return HomeAction::None;
        if (in.a) {
            m_st.autoBrightness = !m_st.autoBrightness;
            m_brightAt = now;
            dirty(grow(row(kBright), 6.f));
            return HomeAction::AutoBrightness;
        }
        float v = m_st.brightness;
        if (in.left) v = std::max(0.05f, std::round((v - 0.1f) * 10.f) / 10.f);
        if (in.right) v = std::min(1.f, std::round((v + 0.1f) * 10.f) / 10.f);
        if (v != m_st.brightness) {
            m_st.brightness = std::max(0.05f, v);
            m_brightAt = now;
            dirty(grow(row(kBright), 6.f));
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
        dirty(grow(row(kVolume), 6.f));
        return HomeAction::Volume;
    }
    return HomeAction::None;
}

// ── A frame ────────────────────────────────────────────────────────────────
bool renderFrame(std::uint16_t* fb, int stride, Canvas& canvas, const Assets& assets, const VolumeIsland& volume,
                 const PowerMenu& power, const HomeMenu& home, float now, FrameState& state) {
    state.dirty.clear();
    // The darkening on the layer's own 16 steps: no dithered texture over the
    // game, and the whole picture is filled again only when it moves a step.
    const Color dim{0.f, 0.f, 0.f, std::round(std::max(power.dim(now), home.dim(now)) * 15.f) / 15.f};
    const bool dimChanged = std::fabs(dim.a - state.dim) > 0.001f;
    if (dimChanged) {
        fill4444(fb, stride, 1280, 720, dim);
        state.dim = dim.a;
        state.dirty.push_back({0, 0, 1280, 720});
    } else {
        for (const Region& r : state.drawn) {
            fill4444(fb, stride, 1280, 720, r.x, r.y, r.w, r.h, dim);
            state.dirty.push_back(r);
        }
    }

    // The HOME panel: its own picture, moved to where it is now.
    const int px = home.visible(now) ? home.panelX(now) : 1280;
    bool panelShown = px < 1280;
    if (home.visible(now) && !state.panel && !state.panelTried) {
        state.panelTried = true;
        try {
            state.panel = new Canvas(HomeMenu::kWidth * 720);
        } catch (...) {
            state.panel = nullptr;
        }
    }
    if (state.panel && home.visible(now)) {
        Canvas& pc = *state.panel;
        std::vector<Rect> parts;
        const bool all = home.takeDirty(parts) || pc.width() != HomeMenu::kWidth;
        const Rect pn = HomeMenu::panel();
        if (all) {
            pc.begin(static_cast<int>(pn.x), 0, HomeMenu::kWidth, 720, Color{0.f, 0.f, 0.f, 0.f});
            home.draw(pc, assets);
            parts.clear();
        } else {
            for (const Rect& r : parts) {
                pc.clear(r);
                pc.clip(r);
                home.draw(pc, assets);
                pc.unclip();
            }
        }
        // Where it was and is: the strip it left (closing) gets the darkening.
        if (state.panelX < px) {
            fill4444(fb, stride, 1280, 720, state.panelX, 0, px - state.panelX, 720, dim);
            state.dirty.push_back({state.panelX, 0, px - state.panelX, 720});
        }
        const int dx = px - static_cast<int>(pn.x);
        if (all || dimChanged || px != state.panelX) {
            copyTo4444Shifted(pc, fb, stride, 1280, 720, dx, static_cast<int>(pn.x), 0, HomeMenu::kWidth, 720);
            state.dirty.push_back({px, 0, 1280 - px, 720});
        } else {
            for (const Rect& r : parts) {
                const Region g{static_cast<int>(std::floor(r.x)), static_cast<int>(std::floor(r.y)),
                               static_cast<int>(std::ceil(r.w)) + 1, static_cast<int>(std::ceil(r.h)) + 1};
                copyTo4444Shifted(pc, fb, stride, 1280, 720, dx, g.x, g.y, g.w, g.h);
                state.dirty.push_back({g.x + dx, g.y, g.w, g.h});
            }
        }
        state.panelX = px;
    } else {
        if (state.panelX < 1280) {
            fill4444(fb, stride, 1280, 720, state.panelX, 0, 1280 - state.panelX, 720, dim);
            state.dirty.push_back({state.panelX, 0, 1280 - state.panelX, 720});
        }
        state.panelX = 1280;
        panelShown = false;
    }

    std::vector<Region> regions = power.regions(now);
    if (volume.visible(now))
        regions.push_back(volume.region());
    state.drawn = regions;
    for (const Region& r : regions) {
        // Each part is drawn whole and clipped to its own region; one bigger
        // than the canvas goes in strips.
        const int x = std::max(0, r.x), y = std::max(0, r.y);
        const int w = std::min(1280, r.x + r.w) - x, h = std::min(720, r.y + r.h) - y;
        if (w <= 0 || h <= 0)
            continue;
        const int strip = std::max(1, canvas.capacity() / w);
        for (int sy = y; sy < y + h; sy += strip) {
            if (!canvas.begin(x, sy, w, std::min(strip, y + h - sy), dim))
                continue;
            power.draw(canvas, assets, now);
            volume.draw(canvas, assets, now);
            copyTo4444(canvas, fb, stride, 1280, 720);
        }
        state.dirty.push_back({x, y, w, h});
    }
    return panelShown || !regions.empty() || dim.a > 0.f;
}

} // namespace ovl
