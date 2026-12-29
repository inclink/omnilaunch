// Prisma overlay (Ronda 80): the volume island and the power menu. See ui.hpp.
#include "ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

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
        t.wired = "Con cable";
        t.change = "Cambiar";
        t.player = "Jugador";
        t.tileAirplane = "Modo avión";
        t.tileSleep = "Suspender";
        t.tileSleepAgain = "Confirmar";
        t.tileBoost = "Boost";
        t.tileReceive = "Recibir";
        t.tileMusic = "Música";
        t.tileQuiet = "No molestar";
        t.tileSettings = "Ajustes";
        t.turnOn = "Activar";
        t.turnOff = "Desactivar";
        t.openIt = "Abrir";
        const char* lv[5] = {"Boost", "Bajo", "Medio", "Alto", "Manual"};
        for (int i = 0; i < 5; ++i) t.boostLevel[i] = lv[i];
        t.boostNext = "Cambiar nivel";
        t.boostAdjust = "Opciones";
        t.boostTurnOn = "Activar Boost";
        t.boostTurnOff = "Desactivar Boost";
        t.boostIsOff = "Desactivado";
        t.boostNormal = "Sin Boost";
        t.boostAuto = "Automático";
        t.boostBattery = "Con batería, la GPU está limitada a {n} MHz.";
        t.boostCharger = "Con el cargador conectado, la GPU puede alcanzar 768 MHz.";
        t.boostDocked = "En la base, la consola administra la GPU y la RAM.";
        t.boostAbout = "Boost aumenta el consumo de batería y la temperatura. Se desactiva al reiniciar la consola.";
        t.tilePads = "Mandos";
        t.noNetwork = "Sin conexión";
        t.cable = "Cable de red";
        t.driveIn = "Almacenamiento externo conectado";
        t.driveHow = "Para retirarlo: mantén HOME › Expulsar";
        t.eject = "Expulsar almacenamiento externo";
        t.ejecting = "Expulsando...";
        t.ejected = "Ya puedes desconectarlo";
        t.ejectBusy = "Cierra el juego para expulsarlo";
        t.ejectCopying = "Hay una copia en curso";
        t.ejectFailed = "No se pudo expulsar";
        t.noticeBattery = "Batería baja";
        t.noticeShot = "Captura guardada";
        t.noticeVideo = "Video guardado";
        t.noticeArrived = "conectado";
        t.noticeLeft = "desconectado";
        t.noticeDownload = "Descarga completa";
        const char* pn[9] = {"Mando Pro", "Joy-Con", "Joy-Con (izquierdo)", "Joy-Con (derecho)", "Mando NES",
                             "Mando SNES", "Mando N64", "Mando Mega Drive", "Mando"};
        for (int i = 0; i < 9; ++i) t.padNames[i] = pn[i];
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
        t.wired = "Wired";
        t.change = "Change";
        t.player = "Player";
        t.tileAirplane = "Airplane";
        t.tileSleep = "Sleep";
        t.tileSleepAgain = "Confirm";
        t.tileBoost = "Boost";
        t.tileReceive = "Receive";
        t.tileMusic = "Music";
        t.tileQuiet = "Quiet";
        t.tileSettings = "Settings";
        t.turnOn = "Turn on";
        t.turnOff = "Turn off";
        t.openIt = "Open";
        const char* lv[5] = {"Boost", "Low", "Medium", "High", "Manual"};
        for (int i = 0; i < 5; ++i) t.boostLevel[i] = lv[i];
        t.boostNext = "Change level";
        t.boostAdjust = "Options";
        t.boostTurnOn = "Turn On Boost";
        t.boostTurnOff = "Turn Off Boost";
        t.boostIsOff = "Off";
        t.boostNormal = "No Boost";
        t.boostAuto = "Automatic";
        t.boostBattery = "On battery, the GPU is limited to {n} MHz.";
        t.boostCharger = "With the charger connected, the GPU can reach 768 MHz.";
        t.boostDocked = "In the dock, the console manages the GPU and the RAM.";
        t.boostAbout = "Boost increases battery use and temperature. It turns off when the console restarts.";
        t.tilePads = "Controllers";
        t.noNetwork = "Not connected";
        t.cable = "Wired network";
        t.driveIn = "External storage connected";
        t.driveHow = "To remove it: hold HOME › Eject";
        t.eject = "Eject external storage";
        t.ejecting = "Ejecting...";
        t.ejected = "You can unplug it now";
        t.ejectBusy = "Close the game to eject it";
        t.ejectCopying = "A copy is in progress";
        t.ejectFailed = "It could not be ejected";
        t.noticeBattery = "Low battery";
        t.noticeShot = "Screenshot saved";
        t.noticeVideo = "Video saved";
        t.noticeArrived = "connected";
        t.noticeLeft = "disconnected";
        t.noticeDownload = "Download complete";
        const char* pn[9] = {"Pro Controller", "Joy-Con", "Joy-Con (left)", "Joy-Con (right)", "NES controller",
                             "SNES controller", "N64 controller", "Genesis controller", "Controller"};
        for (int i = 0; i < 9; ++i) t.padNames[i] = pn[i];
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
    const float open = ease::outCubic(std::clamp(tin * 1.4f - 0.3f, 0.f, 1.f)) *
                       (1.f - ease::outCubic(std::min(1.f, tout * 1.6f)));
    const float cw = kPillW + (kIslandW - kPillW) * open;
    const float chh = kPillH + (kIslandH - kPillH) * std::clamp(open, 0.f, 1.f);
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
    m_dim0 = dim(now);
    m_p0 = progress(now);
    m_t0 = now;
    m_open = false;
}

bool PowerMenu::visible(float now) const { return m_open || progress(now) > 0.f; }

// In: quick. Out (Ronda 82): evenly with the card, until it is gone; it used to
// wait and then drop all at once.
float PowerMenu::dim(float now) const {
    const float p = progress(now);
    if (m_open)
        return kDim * ease::outCubic(part(p, 0.f, 0.6f));
    return m_p0 > 0.f ? m_dim0 * p / m_p0 : 0.f;
}

// One timeline, played forward to open and backward to close: the pill drops,
// opens wide, grows down, and the content fades in.
PowerMenu::Shape PowerMenu::shape(float now) const {
    const float p = progress(now);
    const float drop = ease::outCubic(part(p, 0.f, 0.3f));
    const float wide = ease::outCubic(part(p, 0.1f, 0.45f));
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
// 2.9: the tiles, the sliders right under them, and the controllers last, at
// the bottom of the panel.
constexpr float kRowH = 50.f, kRowGap = 4.f, kPadsBottom = 672.f;
constexpr int kPadsAcross = 3;
constexpr float kTileY = kHeadH + 14.f, kTileH = 84.f, kQuickGap = 8.f;
constexpr float kTileW = (kPanelW - 32.f - static_cast<float>(kTilesAcross - 1) * kQuickGap) / static_cast<float>(kTilesAcross);
constexpr float kEjectH = 46.f; // the row of Eject
constexpr float kPadCardH = 92.f, kPadHead = 44.f; // a controller, and the line over them
constexpr float kHintsY = 700.f;
// How dark the game gets beside the panel, on the layer's own steps.
constexpr float kPanelDim = 6.f / 15.f;
constexpr float kSleepAskDim = 13.f / 15.f; // Suspender pressed once
const Color kPanelColor{0.06f, 0.07f, 0.10f, 1.f};
constexpr float kTileRadius = 20.f;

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

// The controllers apart from the console: the ones on its sides need no card.
void onlyApart(std::vector<PadInfo>& pads) {
    std::erase_if(pads, [](const PadInfo& p) { return p.slot == 8; });
}

Rect grow(Rect r, float by) { return {r.x - by, r.y - by, r.w + by * 2.f, r.h + by * 2.f}; }
} // namespace

std::string bandOf(int channel) {
    return channel < 1 || channel > 233 ? std::string() : channel <= 14 ? "2.4 GHz" : "5 GHz";
}

Rect HomeMenu::panel() { return {kPanelX, 0.f, kPanelW, 720.f}; }
Rect HomeMenu::header() { return {kPanelX, 0.f, kPanelW, kHeadH}; }
Rect HomeMenu::hints() { return {kPanelX, kHintsY - 20.f, kPanelW, 40.f}; }
Rect HomeMenu::padsArea() const { // wherever they start: fewer or more of them
    const float top = rowY() + 2.f * kRowH + kRowGap + 7.f;
    return {kPanelX, top, kPanelW, kPadsBottom + 4.f - top};
}

// Over a game, nothing here leaves it: the second row (Recibir, Música,
// Mandos, Ajustes) is about Prisma's HOME. The first is the same in both.
const std::vector<HomeTile>& homeTiles(bool inGame, bool drive) {
    using T = HomeTile;
    static const std::vector<T> game{T::Airplane, T::Boost, T::Quiet, T::Sleep};
    static const std::vector<T> home{T::Airplane, T::Boost, T::Quiet, T::Sleep,
                                     T::Receive, T::Music, T::Pads, T::Settings};
    static const auto with = [](std::vector<T> v) { v.push_back(T::Eject); return v; };
    static const std::vector<T> gameDrive = with(game), homeDrive = with(home);
    return drive ? (inGame ? gameDrive : homeDrive) : inGame ? game : home;
}

float HomeMenu::rowY() const {
    const float rows = static_cast<float>((gridCount() + kTilesAcross - 1) / kTilesAcross);
    return kTileY + rows * kTileH + (rows - 1.f) * kQuickGap + 14.f + (hasDrive() ? kEjectH + kQuickGap : 0.f);
}

int HomeMenu::padRows() const {
    const float top = rowY() + 2.f * kRowH + kRowGap + 16.f;
    return static_cast<int>((kPadsBottom - (top + kPadHead) + kQuickGap) / (kPadCardH + kQuickGap));
}

float HomeMenu::padsY() const {
    const int shown = std::min(static_cast<int>(m_st.pads.size()), padRows() * kPadsAcross);
    const float rows = static_cast<float>(std::max(1, (shown + kPadsAcross - 1) / kPadsAcross));
    return kPadsBottom - rows * kPadCardH - (rows - 1.f) * kQuickGap - kPadHead;
}

int boostCpuStep(const BoostState& b) {
    static constexpr int kLevel[4] = {0, 2, 5, 7}; // 1020, 1224, 1581, 1785 MHz
    return std::clamp(b.level == 4 ? b.cpu : kLevel[std::clamp(b.level, 0, 3)], 0, kCpuSteps - 1);
}

int boostGpuStep(const BoostState& b) {
    static constexpr int kBattery[4] = {0, 2, 3, 4}; // 307, 460, 537, 614 MHz
    static constexpr int kPower[4] = {0, 2, 4, 6};   // with a good charger: 460, 614, 768
    const int i = std::clamp(b.level, 0, 3);
    const int want = b.docked ? kGpu768 : b.level == 4 ? b.gpu : b.charging ? kPower[i] : kBattery[i];
    return std::clamp(want, 0, b.gpuMax);
}

int boostMemStep(const BoostState& b) {
    return std::clamp(b.docked || (b.level >= 1 && b.level <= 3) ? 1 : b.level == 4 ? b.mem : 0, 0, kMemSteps - 1);
}

Rect HomeMenu::row(int i) const {
    return {kPanelX + 16.f, rowY() + static_cast<float>(i) * (kRowH + kRowGap), kPanelW - 32.f, kRowH};
}

Rect HomeMenu::bar(int i) const {
    // Its number has the room of "100 %" and the knob before it (2.9).
    const Rect r = row(i);
    return {r.x + 58.f, r.y + r.h * 0.5f - 4.f, r.w - 58.f - 104.f, 8.f};
}

Rect HomeMenu::tile(int i) const {
    const int r = i / kTilesAcross, c = i % kTilesAcross;
    if (i >= gridCount()) // Eject: a row for itself
        return {kPanelX + 16.f, kTileY + static_cast<float>(gridCount() / kTilesAcross) * (kTileH + kQuickGap), kPanelW - 32.f, kEjectH};
    return {kPanelX + 16.f + static_cast<float>(c) * (kTileW + kQuickGap), kTileY + static_cast<float>(r) * (kTileH + kQuickGap),
            kTileW, kTileH};
}

Rect HomeMenu::focusRect(int sel) const { return sel >= kTile0 ? tile(sel - kTile0) : row(sel); }

// The controllers side by side from the left, all the same size however many
// there are (2.9: one alone took the whole width).
Rect HomeMenu::padCard(int i) const {
    const float w = (kPanelW - 32.f - static_cast<float>(kPadsAcross - 1) * kQuickGap) / static_cast<float>(kPadsAcross);
    return {kPanelX + 16.f + static_cast<float>(i % kPadsAcross) * (w + kQuickGap),
            padsY() + kPadHead + static_cast<float>(i / kPadsAcross) * (kPadCardH + kQuickGap), w, kPadCardH};
}

float HomeMenu::progress(float now) const {
    if (m_open)
        return std::min(1.f, m_p0 + std::max(0.f, now - m_t0) / kIn);
    return std::max(0.f, m_p0 - std::max(0.f, now - m_t0) / kOut);
}

void HomeMenu::open(float now, const HomeStatus& st, bool inGame) {
    if (m_open)
        return;
    // Opening again while it closes continues from where it is.
    m_p0 = 1.f - std::cbrt(1.f - std::clamp(shownPart(now), 0.f, 1.f));
    m_t0 = now;
    m_open = true;
    m_inGame = inGame;
    m_sel = kBright;
    m_col = 0;
    m_dragging = -1;
    m_boostPage = false;
    m_boostDrag = -1;
    m_boostTouchAt = -1.f;
    m_st = st;
    onlyApart(m_st.pads);
    m_brightAt = m_volumeAt = -100.f;
    m_sleepAsk = false;
    m_sleepAt = -100.f;
    m_allDirty = true;
}

void HomeMenu::close(float now) {
    if (!m_open)
        return;
    m_from = shownPart(now);
    m_p0 = 1.f;
    m_t0 = now;
    m_open = false;
    m_dragging = m_boostDrag = -1;
    m_boostTouchAt = -1.f;
}

// In: eases out (fast, then settles). Out (Ronda 82): starts and ends softly.
// The panel and the darkening both follow it, so they leave together.
float HomeMenu::shownPart(float now) const {
    const float p = progress(now);
    return m_open ? ease::outCubic(p) : m_from * p * p * (3.f - 2.f * p);
}

bool HomeMenu::visible(float now) const { return m_open || progress(now) > 0.f; }

bool HomeMenu::animating(float now) const {
    const float p = progress(now);
    return m_open ? p < 1.f : p > 0.f;
}

int HomeMenu::panelX(float now) const {
    return 1280 - static_cast<int>(std::lround(kPanelW * shownPart(now)));
}

// Every step the layer has (it was three, to save drawing: leaving, the steps
// were seen. renderFrame rounds it to the layer's own sixteen).
float HomeMenu::dim(float now) const {
    const float t = std::clamp((now - m_sleepAt) / kSleepDim, 0.f, 1.f), k = m_sleepAsk ? t : m_sleepAt > 0.f ? 1.f - t : 0.f;
    return shownPart(now) * (kPanelDim + (kSleepAskDim - kPanelDim) * k);
}

void HomeMenu::askSleep(bool on, float now) {
    if (m_sleepAsk == on)
        return;
    m_sleepAsk = on;
    m_sleepAt = now;
    m_allDirty = true;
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
    if (old.drive != st.drive) { // its row comes or goes, and what is under it moves
        if (old.drive != Drive::None && st.drive == Drive::None && m_sel == kTile0 + gridCount())
            m_sel = kTile0 + gridCount() - kTilesAcross + m_col;
        m_allDirty = true;
    }
    const bool keepBright = m_dragging == kBright || now - m_brightAt < 1.f;
    const bool keepVol = m_dragging == kVolume || now - m_volumeAt < 1.f;
    m_st = st;
    onlyApart(m_st.pads);
    if (keepBright) {
        m_st.brightness = old.brightness;
        m_st.autoBrightness = old.autoBrightness;
    }
    if (keepVol)
        m_st.volume = old.volume;
    if (old.hour != m_st.hour || old.minute != m_st.minute || old.day != m_st.day || old.battery != m_st.battery ||
        old.charging != m_st.charging || old.timeKnown != m_st.timeKnown || old.use12Hour != m_st.use12Hour ||
        !(old.net == m_st.net))
        dirty(header());
    if (std::fabs(old.brightness - m_st.brightness) > 0.001f || old.autoBrightness != m_st.autoBrightness ||
        old.brightnessKnown != m_st.brightnessKnown)
        dirty(grow(row(kBright), 6.f));
    if (old.volume != m_st.volume || old.volumeKnown != m_st.volumeKnown || old.volumeMax != m_st.volumeMax)
        dirty(grow(row(kVolume), 6.f));
    bool padsSame = old.pads.size() == m_st.pads.size();
    for (std::size_t i = 0; padsSame && i < old.pads.size(); ++i) {
        const PadInfo &p = old.pads[i], &q = m_st.pads[i];
        padsSame = p.slot == q.slot && p.kind == q.kind && p.bars == q.bars && p.charging == q.charging && p.wired == q.wired &&
                   p.body.r == q.body.r && p.body.g == q.body.g && p.body.b == q.body.b;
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
        c.text(as.font, fit(as.font, dateText(t), kSmall, pn.w - 56.f), kSmall, tx, 72.f, Color{0.80f, 0.83f, 0.90f, 0.85f});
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
    drawNetwork(c, as);
    c.fillRect({pn.x + 24.f, kHeadH, pn.w - 48.f, 1.f}, kWhite.withAlpha(0.10f));
    if (m_boostPage) {
        drawBoost(c, as);
        drawHints(c, as);
        return;
    }

    // The focus: a light box and the accent around it.
    {
        const Rect f = focusRect(m_sel);
        const bool onTile = m_sel >= kTile0;
        const float rad = onTile ? (selectedTile() == HomeTile::Eject ? kEjectH * 0.5f : kTileRadius) : std::min(f.h * 0.5f, 18.f);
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
        c.text(as.font, num, 20.f, std::round(r.right() - 16.f - as.font.measure(num, 20.f)), cy, kWhite.withAlpha(on));
        if (i == kBright && known && m_st.autoBrightness)
            textCentered(c, as.font, "AUTO", 11.f, r.right() - 34.f, cy + 18.f, as.accent);
    }
    // The tiles: on = the accent, off = a light box.
    const auto drawTile = [&](int i) {
        const Rect r = tile(i);
        const HomeTile k = tiles()[static_cast<std::size_t>(i)];
        if (k == HomeTile::Eject) { // one line: its picture and what it does, or how it goes
            const Drive d = m_st.drive;
            const std::string& says = d == Drive::Ejecting ? t.ejecting : d == Drive::Ejected ? t.ejected : d == Drive::Busy ? t.ejectBusy
                                    : d == Drive::Copying ? t.ejectCopying : d == Drive::Failed ? t.ejectFailed : t.eject;
            const float px = 15.f, w = as.font.measure(says, px) + 34.f, x = r.x + (r.w - w) * 0.5f, cy = r.y + r.h * 0.5f;
            c.fillRoundRect(r, kEjectH * 0.5f, kWhite.withAlpha(i + kTile0 == m_sel ? 0.13f : 0.07f));
            c.image(as.drive, x + 12.f, cy, 26.f, kWhite.withAlpha(d == Drive::Ejecting ? 0.5f : 1.f));
            c.text(as.font, says, px, std::round(x + 34.f), cy, d == Drive::Ejected ? Color{0.30f, 0.86f, 0.47f, 1.f} : kWhite.withAlpha(0.9f));
            return;
        }
        const bool on = k == HomeTile::Boost ? m_boost.on() : homeTileSwitch(k) && tileOn(k);
        c.fillRoundRect(r, kTileRadius, on ? as.accent : kWhite.withAlpha(i + kTile0 == m_sel ? 0.13f : 0.07f));
        const Image* icon = nullptr;
        const std::string* label = nullptr;
        float size = 28.f; // the pictures are loaded at these sizes (main.cpp)
        switch (k) {
        case HomeTile::Airplane: icon = &as.airplane; label = &t.tileAirplane; size = 30.f; break;
        case HomeTile::Boost: icon = &as.gauge; label = &t.boostLevel[std::clamp(m_boost.level, 0, 4)]; size = 30.f; break;
        case HomeTile::Quiet: icon = &as.bellOff; label = &t.tileQuiet; size = 30.f; break;
        case HomeTile::Sleep: icon = &as.moonTile; label = m_sleepAsk ? &t.tileSleepAgain : &t.tileSleep; break;
        case HomeTile::Receive: icon = &as.download; label = &t.tileReceive; break;
        case HomeTile::Music: icon = &as.music; label = &t.tileMusic; break;
        case HomeTile::Pads: icon = &as.padTile; label = &t.tilePads; size = 32.f; break;
        case HomeTile::Settings: icon = &as.gear; label = &t.tileSettings; break;
        case HomeTile::Eject: break; // above
        }
        const Color ink = on ? Color{0.04f, 0.06f, 0.12f, 1.f} : kWhite;
        const float cx = r.x + r.w * 0.5f, cy = r.y + 33.f;
        const bool boost = k == HomeTile::Boost;
        if (icon && icon->valid())
            c.image(*icon, boost ? cx - 13.f : cx, cy, size, ink);
        const float px = 13.f;
        textCentered(c, as.font, fit(as.font, *label, px, r.w - 6.f), px, cx, r.y + 65.f, ink.withAlpha(on ? 1.f : 0.9f));
        // Boost: three small bars beside its picture, one more lit per level.
        if (boost)
            for (int b = 0; b < 3; ++b) {
                const float h = 8.f + 6.f * static_cast<float>(b);
                const bool lit = m_boost.level == 4 || b < m_boost.level;
                c.fillRoundRect({cx + 9.f + 8.f * static_cast<float>(b), cy + 11.f - h, 5.f, h}, 2.f, ink.withAlpha(lit ? 1.f : 0.28f));
            }
    };
    for (int i = 0; i < tileCount(); ++i)
        drawTile(i);
    // Its page, with X: on the corner of the tile, clear of the picture (3.2).
    for (int i = 0; i < tileCount(); ++i)
        if (tiles()[static_cast<std::size_t>(i)] == HomeTile::Boost && i + kTile0 == m_sel) {
            const float x = tile(i).right() - 5.f, y = tile(i).y + 5.f;
            c.fillCircle(x, y, 11.f, kPanelColor);
            c.fillCircle(x, y, 9.f, kWhite);
            textCentered(c, as.font, "X", 11.f, x, y, Color{0.05f, 0.06f, 0.09f, 1.f});
        }
    drawPads(c, as);
    if (m_sleepAsk) { // only its tile stays lit, and what A and B do now
        c.fillRect(pn, Color{0.f, 0.f, 0.f, 0.78f});
        const Rect f = grow(focusRect(m_sel), 2.f);
        c.fillRoundRect(f, kTileRadius + 2.f, kPanelColor);
        c.strokeRoundRect(f, kTileRadius + 2.f, 2.5f, as.accent);
        drawTile(m_sel - kTile0);
    }
    drawHints(c, as);
}

// The network, at the right of the date: its bars, its name if there is room and
// the band it uses.
void HomeMenu::drawNetwork(Canvas& c, const Assets& as) const {
    using K = NetInfo::Kind;
    const NetInfo& n = m_st.net;
    if (n.kind == K::Unknown)
        return;
    const Color soft{0.80f, 0.83f, 0.90f, 0.85f};
    constexpr float kIcon = 30.f, kPx = 17.f, cy = 72.f; // the size of the panel's other pictures (4.2)
    const float right = kPanelX + kPanelW - 28.f, room = kPanelW - 56.f - dateWidth(as) - 22.f - kIcon - 6.f;
    const std::string& last = n.kind == K::None ? as.text.noNetwork : n.kind == K::Cable ? as.text.cable : n.ghz;
    std::string text = last;
    if (n.kind == K::Wifi && !n.name.empty()) {
        const std::string dot = last.empty() ? "" : "  ·  ";
        const float left = room - as.font.measure(dot + last, kPx);
        if (left >= 46.f)
            text = fit(as.font, n.name, kPx, left) + dot + last;
    }
    const float w = as.font.measure(text, kPx);
    c.text(as.font, text, kPx, std::round(right - w), cy, soft);
    const Image& icon = n.kind == K::Wifi ? as.wifi[std::clamp(n.bars, 0, 3)] : as.wifiOff;
    if (n.kind != K::Cable)
        c.image(icon, std::round(right - w - (text.empty() ? 0.f : 6.f) - kIcon * 0.5f), cy - 1.f, kIcon, kWhite.withAlpha(n.kind == K::Wifi ? 0.95f : 0.6f));
}

std::string HomeMenu::dateText(const Texts& t) const {
    if (!m_st.timeKnown)
        return {};
    const std::string& day = t.days[std::clamp(m_st.weekday, 0, 6)];
    const std::string& month = t.months[std::clamp(m_st.month, 0, 11)];
    return t.spanish ? day + ", " + std::to_string(m_st.day) + " de " + month : day + ", " + month + " " + std::to_string(m_st.day);
}

float HomeMenu::dateWidth(const Assets& as) const { return as.font.measure(dateText(as.text), kSmall); }

// The controllers: each one drawn with its colours, who plays with it and
// its battery (version 1.1; it was a list).
void HomeMenu::drawPads(Canvas& c, const Assets& as) const {
    const Texts& t = as.text;
    const int all = static_cast<int>(m_st.pads.size());
    if (all == 0)
        return;
    const float cy = padsY() + 18.f;
    const Color soft{0.80f, 0.83f, 0.90f, 0.85f};
    c.fillRect({kPanelX + 24.f, padsY() - 8.f, kPanelW - 48.f, 1.f}, kWhite.withAlpha(0.10f));
    c.image(as.pad, kPanelX + 34.f, cy, 24.f, kWhite);
    c.text(as.font, t.pads, 19.f, kPanelX + 56.f, cy, kWhite);
    const int room = padRows() * kPadsAcross;
    const int cards = std::min(all, room);
    for (int i = 0; i < cards; ++i) {
        const Rect r = padCard(i);
        const float mid = r.x + r.w * 0.5f;
        c.fillRoundRect(r, kTileRadius, kWhite.withAlpha(0.06f));
        if (all > room && i == cards - 1) { // no room for the rest: how many more
            textCentered(c, as.font, "+" + std::to_string(all - cards + 1), kLabel, mid, r.y + r.h * 0.5f, soft);
            break;
        }
        const PadInfo& p = m_st.pads[static_cast<std::size_t>(i)];
        c.text(as.font, t.player + " " + std::to_string(p.slot + 1), 14.f, r.x + 12.f, r.y + 16.f, as.accent);
        drawPadArt(c, as, p.kind, p.body, p.bodyR, mid, r.y + 45.f, 1.f);
        const std::string text = p.wired ? t.wired : std::to_string(std::clamp(p.bars, 0, 4) * 25) + " %";
        const float by = r.y + r.h - 15.f, bolt = p.charging ? 15.f : 0.f;
        const float w = as.font.measure(text, 14.f) + bolt;
        const float x = std::round(mid - w * 0.5f);
        if (p.charging)
            c.image(as.bolt, x + 6.f, by, 14.f, Color{0.30f, 0.86f, 0.47f, 1.f});
        const bool low = p.bars <= 1 && !p.charging && !p.wired;
        c.text(as.font, text, 14.f, x + bolt, by, low ? Color{1.f, 0.45f, 0.42f, 1.f} : soft);
    }
}

// What the buttons do on this row, at the bottom of the panel.
void HomeMenu::drawHints(Canvas& c, const Assets& as) const {
    const Rect pn = panel();
    const Texts& t = as.text;
    {
        std::vector<std::pair<std::string, const std::string*>> hs;
        if (m_boostPage) {
            if (m_boostSel == 3)
                hs.push_back({"A", m_boost.on() ? &t.turnOff : &t.turnOn});
            else if (!boostFixed(m_boostSel))
                hs.push_back({"\u25C0\u25B6", &t.change});
        } else {
            // The same words wherever the focus is (2.6): they changed with
            // every step, and the eye went to them.
            hs.push_back({"A", m_sleepAsk ? &t.sleep : &t.select});
        }
        hs.push_back({"B", m_sleepAsk ? &t.cancel : &t.back});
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
    if (i >= kTile0 && i - kTile0 < gridCount()) // Eject takes all of its row: the column stays
        m_col = (i - kTile0) % kTilesAcross;
    m_sel = i;
}

void HomeMenu::dirtyTile(HomeTile t) const {
    for (int i = 0; i < tileCount(); ++i)
        if (tiles()[static_cast<std::size_t>(i)] == t) {
            dirty(grow(tile(i), 6.f));
        }
}

void HomeMenu::setTileOn(HomeTile t, bool on) {
    const int i = static_cast<int>(t);
    if (i < 0 || i >= kHomeTiles || m_tileOn[i] == on)
        return;
    m_tileOn[i] = on;
    dirtyTile(t);
}

void HomeMenu::setBoost(const BoostState& b) {
    if (b == m_boost)
        return;
    m_boost = b;
    if (m_boostPage)
        m_allDirty = true;
    else
        dirtyTile(HomeTile::Boost);
}

void HomeMenu::openBoost(bool on) {
    m_boostPage = on;
    m_boostSel = 0;
    m_boostDrag = -1;
    m_boostTouchAt = -1.f;
    m_allDirty = true;
}

// A switch turns over in the panel at once; main.cpp does it (parte 4).
// Boost goes up a level with each press, and off after the third.
HomeAction HomeMenu::pressTile(int i, float now) {
    m_lastTile = tiles()[static_cast<std::size_t>(i)];
    if (m_lastTile == HomeTile::Sleep && !m_sleepAsk) { // by mistake more than once (4.2)
        askSleep(true, now);
        return HomeAction::None;
    }
    if (m_lastTile == HomeTile::Boost) {
        m_boost.level = m_boost.level >= 3 ? 0 : m_boost.level + 1;
        if (m_boost.on())
            m_boostLast = m_boost.level;
        dirtyTile(m_lastTile);
        return HomeAction::Boost;
    }
    if (homeTileSwitch(m_lastTile)) {
        bool& on = m_tileOn[static_cast<int>(m_lastTile)];
        on = !on;
        dirtyTile(m_lastTile);
    }
    return HomeAction::Tile;
}

// ── Boost's page (Ronda 82) ────────────────────────────────────────────────
namespace {
// Words into lines of `width`.
std::vector<std::string> wrap(const Font& f, const std::string& s, float px, float width) {
    std::vector<std::string> out(1);
    std::size_t at = 0;
    while (at < s.size()) {
        std::size_t end = s.find(' ', at);
        if (end == std::string::npos)
            end = s.size();
        const std::string word = s.substr(at, end - at);
        const std::string longer = out.back().empty() ? word : out.back() + " " + word;
        if (!out.back().empty() && f.measure(longer, px) > width)
            out.push_back(word);
        else
            out.back() = longer;
        at = end + 1;
    }
    return out;
}
constexpr float kBoostY = 148.f, kBoostRowH = 70.f, kBoostStep = kBoostRowH + 6.f;
constexpr float kModesY = 452.f, kModeH = 25.f; // the table of the modes
} // namespace

Rect HomeMenu::boostRow(int i) {
    return {kPanelX + 16.f, kBoostY + static_cast<float>(i) * kBoostStep, kPanelW - 32.f, kBoostRowH};
}
Rect HomeMenu::boostBar(int i) {
    const Rect r = boostRow(i);
    return {r.x + 26.f, r.y + 47.f, r.w - 52.f, 8.f};
}
Rect HomeMenu::boostButton() { return {kPanelX + 16.f, kBoostY + 3.f * kBoostStep + 2.f, kPanelW - 32.f, 44.f}; }

int HomeMenu::boostStep(int i) const { return i == 0 ? boostCpuStep(m_boost) : i == 1 ? boostGpuStep(m_boost) : boostMemStep(m_boost); }
int HomeMenu::boostTop(int i) const { return i == 0 ? kCpuSteps - 1 : i == 1 ? m_boost.gpuMax : kMemSteps - 1; }

void HomeMenu::drawBoost(Canvas& c, const Assets& as) const {
    const Texts& t = as.text;
    const float ty = 124.f;
    c.text(as.font, "\u2039", 28.f, kPanelX + 26.f, ty - 2.f, kWhite.withAlpha(0.7f));
    c.text(as.font, t.tileBoost, 24.f, kPanelX + 48.f, ty, kWhite);
    const std::string state = m_boost.on() ? t.boostLevel[std::clamp(m_boost.level, 0, 4)] : t.boostIsOff;
    c.text(as.font, state, kSmall, std::round(1280.f - 28.f - as.font.measure(state, kSmall)), ty,
           m_boost.on() ? as.accent : kWhite.withAlpha(0.6f));
    static const char* const kNames[3] = {"CPU", "GPU", "RAM"};
    static constexpr int kLast[3] = {kCpuSteps - 1, kGpuSteps - 1, kMemSteps - 1};
    for (int i = 0; i < 3; ++i) {
        const Rect r = boostRow(i);
        const bool fixed = boostFixed(i);
        const float k = fixed ? 0.45f : 1.f;
        c.fillRoundRect(r, 18.f, kWhite.withAlpha(i == m_boostSel ? 0.12f : 0.06f));
        if (i == m_boostSel)
            c.strokeRoundRect(grow(r, 2.f), 20.f, 2.5f, as.accent);
        const int step = boostStep(i), last = kLast[i], top = boostTop(i);
        c.text(as.font, kNames[i], 19.f, r.x + 24.f, r.y + 23.f, kWhite.withAlpha(k));
        const std::uint32_t hz = i == 0 ? kCpuHz[step] : i == 1 ? kGpuHz[step] : kMemHz[step];
        const std::string value = step == 0 ? t.boostAuto : std::to_string(hz / 1000000u) + " MHz";
        c.text(as.font, value, 18.f, std::round(r.right() - 24.f - as.font.measure(value, 18.f)), r.y + 23.f,
               kWhite.withAlpha(0.8f * k));
        // The bar; past the limit of now it is fainter, with a mark there.
        const Rect b = boostBar(i);
        const float topX = b.w * static_cast<float>(top) / static_cast<float>(last);
        const float x = b.w * static_cast<float>(step) / static_cast<float>(last);
        c.fillRoundRect(b, 4.f, kWhite.withAlpha(0.09f));
        if (topX >= b.h)
            c.fillRoundRect({b.x, b.y, topX, b.h}, 4.f, kWhite.withAlpha(0.16f * k));
        if (x >= b.h)
            c.fillRoundRect({b.x, b.y, x, b.h}, 4.f, as.accent.withAlpha(k));
        if (top < last)
            c.fillRect({b.x + topX - 1.f, b.y - 5.f, 2.f, b.h + 10.f}, kWhite.withAlpha(0.45f));
        c.fillCircle(b.x + x, b.y + b.h * 0.5f, i == m_boostSel ? 11.f : 9.f, kWhite.withAlpha(k));
    }
    const Rect bt = boostButton();
    c.fillRoundRect(bt, 18.f, m_boost.on() ? kWhite.withAlpha(m_boostSel == 3 ? 0.12f : 0.06f) : as.accent);
    if (m_boostSel == 3)
        c.strokeRoundRect(grow(bt, 2.f), 20.f, 2.5f, m_boost.on() ? as.accent : kWhite);
    textCentered(c, as.font, m_boost.on() ? t.boostTurnOff : t.boostTurnOn, 19.f, bt.x + bt.w * 0.5f, bt.y + bt.h * 0.5f,
                 m_boost.on() ? kWhite : Color{0.04f, 0.06f, 0.12f, 1.f});
    // What each mode gives now, side by side (3.2): the speeds that main.cpp
    // asks for, from the same steps; without Boost, the console's own.
    {
        const Color soft{0.80f, 0.83f, 0.90f, 0.62f};
        const float right[3] = {kPanelX + 218.f, kPanelX + 308.f, 1280.f - 34.f};
        const auto cell = [&](const std::string& s, int col, float y, const Color& k) {
            c.text(as.font, s, 15.f, std::round(right[col] - as.font.measure(s, 15.f)), y, k);
        };
        c.text(as.font, "MHz", 14.f, kPanelX + 34.f, kModesY, soft);
        for (int i = 0; i < 3; ++i)
            cell(kNames[i], i, kModesY, soft);
        c.fillRect({kPanelX + 28.f, kModesY + 14.f, kPanelW - 56.f, 1.f}, kWhite.withAlpha(0.12f));
        for (int lv = 0; lv < 4; ++lv) {
            const float y = kModesY + 28.f + kModeH * static_cast<float>(lv);
            const bool now = m_boost.level == lv;
            if (now)
                c.fillRoundRect({kPanelX + 20.f, y - kModeH * 0.5f, kPanelW - 40.f, kModeH}, 9.f, as.accent.withAlpha(0.26f));
            const Color ink = kWhite.withAlpha(now ? 1.f : 0.78f);
            BoostState b = m_boost;
            b.level = lv;
            const auto mhz = [](std::uint32_t hz) { return std::to_string(hz / 1000000u); };
            c.text(as.font, lv == 0 ? t.boostNormal : t.boostLevel[lv], 15.f, kPanelX + 34.f, y, ink);
            cell(mhz(kCpuHz[boostCpuStep(b)]), 0, y, ink);
            cell(lv == 0 && !b.docked ? mhz(kGpuHz[0]) + "–" + mhz(kGpuHz[kGpu460]) : mhz(kGpuHz[boostGpuStep(b)]), 1, y, ink);
            cell(mhz(kMemHz[boostMemStep(b)]), 2, y, ink);
        }
    }
    std::string limit = m_boost.docked ? t.boostDocked : m_boost.charging ? t.boostCharger : t.boostBattery;
    if (const std::size_t at = limit.find("{n}"); at != std::string::npos)
        limit.replace(at, 3, std::to_string(kGpuHz[m_boost.gpuMax] / 1000000u));
    float y = kModesY + 28.f + 4.f * kModeH + 12.f;
    for (const std::string* text : std::initializer_list<const std::string*>{&limit, &t.boostAbout}) {
        for (const auto& l : wrap(as.font, *text, kSmall - 3.f, kPanelW - 64.f)) {
            c.text(as.font, l, kSmall - 3.f, kPanelX + 32.f, y, Color{0.80f, 0.83f, 0.90f, 0.7f});
            y += 19.f;
        }
        y += 4.f;
    }
}

void HomeMenu::setBoostStep(int i, int step) {
    const BoostState now = m_boost;
    // Docked, the graphics and the memory are the dock's: what was chosen by
    // hand for them stays.
    m_boost.cpu = boostCpuStep(now);
    m_boost.gpu = now.docked ? (now.level == 4 ? now.gpu : 0) : boostGpuStep(now);
    m_boost.mem = now.docked ? (now.level == 4 ? now.mem : 0) : boostMemStep(now);
    (i == 0 ? m_boost.cpu : i == 1 ? m_boost.gpu : m_boost.mem) = std::clamp(step, 0, boostTop(i));
    m_boost.level = m_boost.cpu == 0 && m_boost.gpu == 0 && m_boost.mem == 0 ? 0 : 4;
    if (m_boost.on())
        m_boostLast = 4;
    m_allDirty = true;
}

// Off, or back to the level (or the speeds) it had.
HomeAction HomeMenu::switchBoost() {
    if (m_boost.on()) {
        m_boostLast = m_boost.level;
        m_boost.level = 0;
    } else {
        const bool empty = m_boost.cpu == 0 && m_boost.gpu == 0 && m_boost.mem == 0;
        m_boost.level = m_boostLast == 4 && empty ? 2 : m_boostLast;
    }
    m_allDirty = true;
    return HomeAction::Boost;
}

HomeAction HomeMenu::boostInput(const PadInput& in) {
    auto inside = [&](const Rect& r) { return in.tx >= r.x && in.tx < r.right() && in.ty >= r.y && in.ty < r.bottom(); };
    const BoostState before = m_boost;
    auto toFinger = [&](int i) {
        const Rect b = boostBar(i);
        const int last = (i == 0 ? kCpuSteps : i == 1 ? kGpuSteps : kMemSteps) - 1;
        const int step = std::min(boostTop(i), static_cast<int>(std::lround(std::clamp((in.tx - b.x) / b.w, 0.f, 1.f) * static_cast<float>(last))));
        if (step != boostStep(i))
            setBoostStep(i, step);
        return m_boost == before ? HomeAction::None : HomeAction::Boost;
    };
    if (m_boostDrag >= 0) {
        if (in.touching)
            return toFinger(m_boostDrag);
        m_boostDrag = -1;
        return HomeAction::None;
    }
    if (in.touchDown) {
        for (int i = 0; i < 3; ++i)
            if (inside(boostRow(i))) {
                m_boostSel = i;
                m_allDirty = true;
                if (boostFixed(i))
                    return HomeAction::None;
                m_boostDrag = i;
                return toFinger(i);
            }
        if (inside(boostButton())) {
            m_boostSel = 3;
            return switchBoost();
        }
        if (inside({kPanelX, kHeadH, kPanelW, kBoostY - kHeadH - 8.f}))
            openBoost(false);
        return inside(panel()) ? HomeAction::None : HomeAction::Close;
    }
    if (in.b) {
        openBoost(false);
        return HomeAction::None;
    }
    const int to = std::clamp(m_boostSel + (in.down ? 1 : 0) - (in.up ? 1 : 0), 0, 3);
    if (to != m_boostSel) {
        m_boostSel = to;
        m_allDirty = true;
    }
    if (m_boostSel == 3)
        return in.a ? switchBoost() : HomeAction::None;
    if ((in.left || in.right) && !boostFixed(m_boostSel)) {
        const int now = boostStep(m_boostSel);
        const int want = std::clamp(now + (in.right ? 1 : -1), 0, boostTop(m_boostSel));
        if (want != now) {
            setBoostStep(m_boostSel, want);
            return HomeAction::Boost;
        }
    }
    return HomeAction::None;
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
    if (m_boostPage)
        return boostInput(in);
    if (m_sleepAsk) {
        const Rect r = focusRect(m_sel);
        const bool on = in.tx >= r.x && in.tx < r.right() && in.ty >= r.y && in.ty < r.bottom();
        if (in.touchDown ? on : in.a)
            return pressTile(m_sel - kTile0, now);
        if (in.touchDown || in.b || in.x || in.left || in.right || in.up || in.down || now - m_sleepAt > kSleepWait)
            askSleep(false, now);
        return HomeAction::None;
    }
    // A finger on Boost: let go = the next level, held = its own page.
    if (m_boostTouchAt >= 0.f) {
        if (!in.touching) {
            m_boostTouchAt = -1.f;
            return pressTile(m_sel - kTile0, now);
        }
        if (now - m_boostTouchAt > 0.45f)
            openBoost(true);
        return HomeAction::None;
    }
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
        for (int i = 0; i < tileCount(); ++i) {
            if (inside(tile(i))) {
                select(kTile0 + i);
                if (selectedTile() == HomeTile::Boost) {
                    m_boostTouchAt = now;
                    return HomeAction::None;
                }
                return pressTile(i, now);
            }
        }
        return inside(panel()) ? HomeAction::None : HomeAction::Close;
    }
    // Up and down: the rows of tiles (same column), then the sliders.
    if (in.up || in.down) {
        int next = m_sel;
        const int grid = gridCount(), lastRow = (grid - 1) / kTilesAcross * kTilesAcross, last = kTile0 + std::min(lastRow + m_col, grid - 1);
        const int eject = kTile0 + grid; // if there is one
        if (m_sel == kBright)
            next = in.down ? kVolume : hasDrive() ? eject : last;
        else if (m_sel == kVolume)
            next = in.down ? kVolume : kBright;
        else if (m_sel == eject)
            next = in.up ? last : static_cast<int>(kBright);
        else if (in.up)
            next = m_sel - kTile0 < kTilesAcross ? m_sel : m_sel - kTilesAcross;
        else
            next = m_sel - kTile0 + kTilesAcross < grid ? m_sel + kTilesAcross : hasDrive() ? eject : static_cast<int>(kBright);
        select(next);
    }
    if (in.b) return HomeAction::Close;
    if (m_sel >= kTile0) {
        const int i = m_sel - kTile0, c = i % kTilesAcross;
        if (in.left && c > 0 && i < gridCount()) select(m_sel - 1);
        if (in.right && c < kTilesAcross - 1 && i < gridCount()) select(m_sel + 1);
        if (in.x && selectedTile() == HomeTile::Boost) {
            openBoost(true);
            return HomeAction::None;
        }
        return in.a ? pressTile(m_sel - kTile0, now) : HomeAction::None;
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
// ── Notices (Ronda 83) ─────────────────────────────────────────────────────
void drawPadArt(Canvas& c, const Assets& as, PadKind kind, Color body, Color bodyR, float cx, float cy, float alpha,
                float scale) {
    auto art = [&](int which, float x, const Color& color) {
        const float size = static_cast<float>(padArtSize(which)) * scale;
        c.image(as.padBody[which], x, cy, size, color.withAlpha(color.a * alpha));
        c.image(as.padTop[which], x, cy, size, kWhite.withAlpha(alpha));
    };
    switch (kind) {
    case PadKind::Pair:
        art(ArtLeft, cx - 12.f * scale, body);
        art(ArtRight, cx + 12.f * scale, bodyR);
        break;
    case PadKind::Left: art(ArtLeft, cx, body); break;
    case PadKind::Right: art(ArtRight, cx, body); break;
    case PadKind::Nes: art(ArtNes, cx, body); break;
    case PadKind::Snes: art(ArtSnes, cx, body); break;
    case PadKind::N64: art(ArtN64, cx, body); break;
    case PadKind::Genesis: art(ArtGenesis, cx, body); break;
    default: art(ArtPro, cx, body); break;
    }
}

namespace {
namespace blob = switchu::blob; // the drop they are, shared with the menu
constexpr float kNoticeText = 20.f, kNoticeMaxW = 560.f, kNoticePicture = 78.f;
constexpr float kNoticeGlow = 16.f; // how far the light reaches around it
float noticeIcon(const Notice& n) { return n.icon == Notice::Icon::Picture && n.picture.valid() ? kNoticePicture : 46.f; }
} // namespace

void NoticeIsland::push(Notice n) {
    if (n.icon == Notice::Icon::Picture) {
        if (!m_next.empty() && m_next.front().icon == Notice::Icon::Picture)
            m_next.front() = std::move(n); // only the last one counts
        else
            m_next.insert(m_next.begin(), std::move(n));
        if (m_next.size() > 5)
            m_next.pop_back();
        return;
    }
    if (m_next.size() < 4)
        m_next.push_back(std::move(n));
}

void NoticeIsland::show(Notice n, const Assets& as, float widest) {
    m_now = std::move(n);
    const float room = kNoticeMaxW - noticeIcon(m_now) - 58.f;
    m_now.text = fit(as.font, m_now.text, kNoticeText, room);
    m_width = std::max(widest, std::round(noticeIcon(m_now) + 58.f + as.font.measure(m_now.text, kNoticeText)));
    m_height = kIslandH;
}

void NoticeIsland::step(float now, const Assets& as, bool free) {
    if (m_next.empty() || !free)
        return;
    if (visible(now)) {
        if (m_next.front().icon != Notice::Icon::Picture)
            return;
        const float t = now - m_at, rest = blob::kIn + kHold;
        if (m_now.icon != Notice::Icon::Picture) {
            if (t >= blob::kIn && t < rest)
                m_at = now - rest; // the other one goes back now
            return;
        }
        // In the same drop: it stays open, or opens again from where it was.
        show(std::move(m_next.front()), as, m_width);
        m_next.erase(m_next.begin());
        m_popAt = now;
        if (t >= rest) {
            const blob::Motion was = blob::motion(t, kHold);
            float best = 0.f, off = 10.f;
            for (float at = 0.f; at <= blob::kIn; at += 0.01f) {
                const blob::Motion m = blob::motion(at, kHold);
                const float d = std::fabs(m.out - was.out) + std::fabs(m.open - was.open);
                if (d < off) off = d, best = at;
            }
            m_at = now - best;
        } else if (t >= blob::kIn) {
            m_at = now - blob::kIn;
        }
        return;
    }
    show(std::move(m_next.front()), as, 0.f);
    m_next.erase(m_next.begin());
    m_popAt = -100.f;
    m_at = now;
}

bool NoticeIsland::visible(float now) const { return now >= m_at && now <= m_at + blob::kIn + kHold + blob::kOut; }

Region NoticeIsland::region() const {
    if (m_top) {
        const int w = static_cast<int>(std::max(m_width, kPillW)) + 12;
        return {640 - w / 2, 0, w, 96};
    }
    const float size = static_cast<float>(switchu::blob::kSize);
    const int w = static_cast<int>(std::max(m_width, size) + blob::gapOf(size) + kNoticeGlow) + 4;
    const int tall = static_cast<int>(std::max(m_height, size) * 0.5f + size * 0.74f + 4.f);
    return {m_now.icon == Notice::Icon::Picture ? 0 : 1280 - w, switchu::blob::kHeight - tall, w, tall * 2};
}

void NoticeIsland::draw(Canvas& c, const Assets& as, float now) const {
    if (!visible(now))
        return;
    if (m_top) {
        drawTop(c, as, now);
        return;
    }
    const bool capture = m_now.icon == Notice::Icon::Picture;
    const blob::Motion mo = blob::motion(now - m_at, kHold);
    const blob::Shape sh = blob::shape(mo, static_cast<float>(switchu::blob::kSize), m_width, m_height);
    const float mid = static_cast<float>(switchu::blob::kHeight);
    // Black, and around the one of HOME the light of its button: a line on the
    // edge and a glow that grows with it. The capture button has no light.
    const float light = capture ? 0.f : blob::homeLight(now - m_at, blob::kIn + kHold);
    const blob::Tint tint = blob::lightTint(light);
    const Color rim{tint.r, tint.g, tint.b, 1.f}, black{0.f, 0.f, 0.f, 1.f};
    const float glow = light > 0.01f ? 7.f + (kNoticeGlow - 7.f) * light : 0.f;
    const float high = sh.halfAt(0.f);
    c.field(sh.reach() + glow + 2.f, sh.tall() + 2.f, mid, capture, std::max(sh.join, sh.d0 + sh.radius) + 2.f, sh.d1 - sh.radius - 2.f, [&](float d, float y) -> Color {
        const float rough = sh.at(d, y);
        if (rough < -3.f)
            return black;
        if (rough > glow + 1.f)
            return {0.f, 0.f, 0.f, 0.f};
        const float at = sh.distance(d, y);
        const float in = std::clamp(0.5f - at, 0.f, 1.f);
        if (glow <= 0.f)
            return black.withAlpha(in);
        const float line = std::clamp(1.6f - std::fabs(at + 0.9f), 0.f, 1.f) * light;
        const float far = std::clamp(1.f - at / glow, 0.f, 1.f);
        // Less of it along the bare edge of the screen.
        const float shine = std::max(line, (1.f - in) * far * far * 0.55f * light) * sh.light(y, high);
        const float a = in + (1.f - in) * shine;
        if (a <= 0.f)
            return {0.f, 0.f, 0.f, 0.f};
        const float k = std::min(1.f, shine / a);
        return {rim.r * k, rim.g * k, rim.b * k, a};
    });
    const float open = mo.open;
    const float ta = std::clamp((open - 0.6f) / 0.4f, 0.f, 1.f);
    if (ta <= 0.f)
        return;
    const float h = sh.half * 2.f;
    const Rect box{capture ? sh.d0 : 1280.f - sh.d1, mid - sh.half, sh.d1 - sh.d0, h};
    const float cy = box.y + h * 0.5f;
    const float gap = blob::gapOf(static_cast<float>(switchu::blob::kSize));
    const float left = (capture ? gap : 1280.f - gap - m_width) + 22.f;
    c.clip({box.x + 6.f, box.y, box.w - 12.f, box.h});
    drawContent(c, as, now, left, cy, ta);
    c.unclip();
}

// From the top (4.1): the island of the volume, as wide as its text. It keeps the
// times of the drop, so nothing else has to know which of the two it is.
void NoticeIsland::drawTop(Canvas& c, const Assets& as, float now) const {
    const blob::Motion mo = blob::motion(now - m_at, kHold);
    const float w = kPillW + (std::max(m_width, kPillW) - kPillW) * mo.open, h = kPillH + (kIslandH - kPillH) * mo.open;
    const Rect box{640.f - w * 0.5f, -h - 8.f + (h + 20.f) * mo.out, w, h};
    if (box.bottom() <= 0.f)
        return;
    const float rad = std::min(h, 46.f) * 0.5f;
    c.fillRoundRect(box, rad, {0.f, 0.f, 0.f, 1.f});
    const float ta = std::clamp((mo.open - 0.6f) / 0.4f, 0.f, 1.f);
    if (ta <= 0.f)
        return;
    c.clip({box.x + 6.f, box.y, box.w - 12.f, box.h});
    drawContent(c, as, now, 640.f - m_width * 0.5f + 22.f, box.y + h * 0.5f, ta);
    c.unclip();
}

// The drawing and its line of text, laid out for the whole island.
void NoticeIsland::drawContent(Canvas& c, const Assets& as, float now, float left, float cy, float ta) const {
    const float iw = noticeIcon(m_now);
    if (m_now.icon == Notice::Icon::Picture && m_now.picture.valid()) {
        // Another one: it comes in a little smaller, out of a flash.
        const float pop = std::clamp((now - m_popAt) / 0.22f, 0.f, 1.f);
        c.image(m_now.picture, left + iw * 0.5f, cy, (iw - 6.f) * (0.80f + 0.20f * blob::outCubic(pop)), kWhite.withAlpha(ta));
        if (pop < 1.f) {
            const float w = iw - 6.f, tall = w * 54.f / 96.f;
            c.fillRoundRect({left + (iw - w) * 0.5f, cy - tall * 0.5f, w, tall}, 4.f, kWhite.withAlpha(ta * 0.85f * (1.f - pop)));
        }
    } else if (m_now.icon == Notice::Icon::Picture) {
        // A camera: the picture could not be read.
        const float x = left + iw * 0.5f;
        c.fillRoundRect({x - 7.f, cy - 12.f, 14.f, 8.f}, 3.f, kWhite.withAlpha(ta));
        c.fillRoundRect({x - 15.f, cy - 8.f, 30.f, 20.f}, 5.f, kWhite.withAlpha(ta));
        c.fillCircle(x, cy + 2.f, 6.f, {0.f, 0.f, 0.f, ta});
    } else if (m_now.icon == Notice::Icon::Download) {
        c.image(as.download, left + iw * 0.5f, cy, 28.f, kWhite.withAlpha(ta));
    } else if (m_now.icon == Notice::Icon::Drive) {
        c.image(as.drive, left + iw * 0.5f, cy, 28.f, kWhite.withAlpha(ta));
    } else if (m_now.icon == Notice::Icon::Battery) {
        drawBattery(c, left + (iw - 36.f) * 0.5f, cy, m_now.percent, false, ta);
    } else {
        drawPadArt(c, as, m_now.pad, m_now.body, m_now.bodyR, left + iw * 0.5f, cy, ta, 0.8f);
    }
    c.text(as.font, m_now.text, kNoticeText, left + iw + 12.f, cy, kWhite.withAlpha(ta));
}

bool renderFrame(std::uint16_t* fb, int stride, Canvas& canvas, const Assets& assets, const VolumeIsland& volume,
                 const PowerMenu& power, const HomeMenu& home, float now, FrameState& state,
                 const NoticeIsland* notice) {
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
        try {
            state.panel16.assign(static_cast<std::size_t>(HomeMenu::kWidth) * 720, 0);
        } catch (...) {
            state.panel16.clear(); // converted every frame instead, slower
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
        const int left = static_cast<int>(pn.x), dx = px - left;
        const bool ready16 = !state.panel16.empty();
        // Its picture in 16 bits: only what was drawn again.
        if (ready16) {
            if (all)
                parts.assign(1, pn);
            for (const Rect& r : parts) {
                const int x0 = std::max(left, static_cast<int>(std::floor(r.x))), y0 = std::max(0, static_cast<int>(std::floor(r.y)));
                const int x1 = std::min(1280, static_cast<int>(std::ceil(r.right())) + 1), y1 = std::min(720, static_cast<int>(std::ceil(r.bottom())) + 1);
                copyTo4444Shifted(pc, state.panel16.data(), HomeMenu::kWidth, HomeMenu::kWidth, 720, -left, x0, y0, x1 - x0, y1 - y0);
            }
        }
        if (all || dimChanged || px != state.panelX) {
            if (ready16) {
                for (int y = 0; y < 720; ++y)
                    std::memcpy(fb + static_cast<std::size_t>(y) * stride + px,
                                state.panel16.data() + static_cast<std::size_t>(y) * HomeMenu::kWidth,
                                static_cast<std::size_t>(1280 - px) * sizeof(std::uint16_t));
            } else {
                copyTo4444Shifted(pc, fb, stride, 1280, 720, dx, left, 0, HomeMenu::kWidth, 720);
            }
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
    if (notice && notice->visible(now))
        regions.push_back(notice->region());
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
            if (notice)
                notice->draw(canvas, assets, now);
            copyTo4444(canvas, fb, stride, 1280, 720);
        }
        state.dirty.push_back({x, y, w, h});
    }
    return panelShown || !regions.empty() || dim.a > 0.f;
}

} // namespace ovl
