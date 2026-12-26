// CardsHomeActivity, the power menu.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <algorithm>
#include <unordered_set>
#include <optional>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <ctime>
#include <sys/statvfs.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <switch.h>

namespace cards {

void CardsHomeActivity::openPowerMenu() {
    m_powerOpen = true;
    m_powerIn = 0.f;
    m_popupBackdropValid = false;
    m_powerSel = 0;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::closePowerMenu() {
    m_powerOpen = false;
    m_waitRelease = true;
    m_audio.playSfx(Sfx::ModalHide);
}

namespace {
// Power menu (OmniLaunch-Mod): a compact glass card with four square tiles
// in a row (icon over a short name); the chosen one's line shows below.
const nxui::Rect kPowerCard{640.f - 320.f, 216.f, 640.f, 292.f};
constexpr float kPowerTile = 132.f, kPowerTileGap = 16.f;
nxui::Rect powerRow(int i) {
    const float total = kPowerTile * 4.f + kPowerTileGap * 3.f;
    const float x0 = 640.f - total * 0.5f;
    return {x0 + static_cast<float>(i) * (kPowerTile + kPowerTileGap), kPowerCard.y + 76.f, kPowerTile, kPowerTile};
}
} // namespace

void CardsHomeActivity::runPowerAction(int sel) {
    closePowerMenu();
    confirmPowerAction(sel);
}

// OmniLaunch-Mod: every power action asks first (Cancel / the action), from
// the power menu and from the quick settings alike.
void CardsHomeActivity::confirmPowerAction(int sel) {
    if (sel < 0 || sel > 3)
        return;
    if (!m_userSelect) {
        doPowerAction(sel);
        return;
    }
    auto& t = nxui::I18n::instance();
    static const char* kTitleKeys[] = {"cards.power_sleep", "cards.power_reboot", "cards.power_off", "cards.power_hekate"};
    static const char* kTitles[] = {"Sleep", "Restart", "Turn off", "Restart to Hekate"};
    static const char* kAskKeys[] = {"cards.power_ask_sleep", "cards.power_ask_reboot", "cards.power_ask_off",
                                     "cards.power_ask_hekate"};
    static const char* kAsks[] = {"The console goes to sleep. Everything stays where it is.",
                                  "The console turns off and on again. A game that is open will close.",
                                  "The console turns off completely. A game that is open will close.",
                                  "The console restarts into Hekate's boot menu. A game that is open will close."};
    const std::string title = t.tr(kTitleKeys[sel], kTitles[sel]);
    std::string body = t.tr(kAskKeys[sel], kAsks[sel]);
    if (sel != 0 && usbBusy())
        body += "\n" + t.tr("cards.power_copy_stops", "The copy in progress will be canceled.");
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(title + "?", body,
                       {{t.tr("button.cancel", "Cancel"), []() {}, true},
                        {title, [this, sel]() { doPowerAction(sel); }, true}},
                       0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::doPowerAction(int sel) {
    m_audio.playSfx(Sfx::ConfirmPositive);
    if (sel == 0) {
#ifdef SWITCHU_MENU
        m_core.enterSleep();
#endif
    } else if (sel == 1) {
#ifdef SWITCHU_MENU
        startPowerOut(true, [this]() { m_core.launcher().reboot(); });
#endif
    } else if (sel == 2) {
#ifdef SWITCHU_MENU
        startPowerOut(false, [this]() { m_core.launcher().shutdown(); });
#endif
    } else if (sel == 3) {
        m_hekateQueued = true;
    }
}

// ── Off without a dry cut ────────────────────────────────────────────────────
// The daemon ejects the drive (request 8 in its cart_install.hpp): it also
// stops a copy that is running, and answers once everything is on the card.
namespace {
constexpr const char* kPowerRequest = "sdmc:/config/OmniLaunch/cart_install/request.txt";
constexpr const char* kPowerCancel = "sdmc:/config/OmniLaunch/cart_install/cancel";
constexpr const char* kPowerAnswer = "sdmc:/config/OmniLaunch/cart_install/eject.txt";
constexpr float kGameTimeout = 18.f;  // the daemon forces it at 15
constexpr float kDriveTimeout = 45.f; // a hard drive takes a while to stop
constexpr float kPowerSeen = 1.1f;    // long enough to be read
constexpr float kPowerFade = 0.55f;
constexpr float kGoneTimeout = 60.f;  // still on: give HOME back
} // namespace

void CardsHomeActivity::startPowerOut(bool restart, std::function<void()> go, std::function<void()> canceled) {
    if (poweringOut())
        return;
    using Step = PowerOut::Step;
    m_powerOut = {};
    m_powerOut.restart = restart;
    m_powerOut.go = std::move(go);
    m_powerOut.canceled = std::move(canceled);
    m_powerOut.startedAt = m_powerOut.stepAt = m_time;
    m_powerOut.step = Step::Game;
    m_afterClose = nullptr;
#ifdef SWITCHU_MENU
    if (m_core.launcher().suspendedTitleId() != 0)
        m_core.launcher().terminateApplication();
#endif
    DebugLog::log("[power] %s: closing up", restart ? "restart" : "off");
}

void CardsHomeActivity::endPowerOut() {
    m_powerOut = {};
    m_audio.setMusicFade(1.f);
    m_waitRelease = true;
}

void CardsHomeActivity::tickPowerOut() {
    using Step = PowerOut::Step;
    auto& p = m_powerOut;
    if (p.step == Step::None)
        return;
    const auto next = [&](Step s) { p.step = s; p.stepAt = m_time; };
    p.in = p.step == Step::Ask ? std::max(0.f, p.in - motion::kOutStep) : std::min(1.f, p.in + motion::kInStep);
    m_audio.setMusicFade(1.f - p.in);
    switch (p.step) {
    case Step::Game: {
#ifdef SWITCHU_MENU
        if (m_core.launcher().suspendedTitleId() != 0 && m_time - p.stepAt < kGameTimeout)
            return;
#endif
        const UsbDrive d = usbDrive();
        if (d.module == 0 && !usbBusy()) { // no module and no copy: nothing to wait for
            next(Step::Fade);
            return;
        }
        p.drive = d.count > 0 || d.needsFormat;
        std::remove(kPowerAnswer);
        if (FILE* f = std::fopen(kPowerCancel, "w"))
            std::fclose(f);
        // Whole at once: the daemon looks for it all the time.
        const std::string part = std::string(kPowerRequest) + ".tmp";
        FILE* f = std::fopen(part.c_str(), "w");
        bool asked = f && std::fputs("0 0 8\n", f) >= 0;
        if (f)
            asked = std::fclose(f) == 0 && asked;
        std::remove(kPowerRequest);
        asked = asked && std::rename(part.c_str(), kPowerRequest) == 0;
        m_ejectAskedAt = -1.f;
        if (!asked)
            DebugLog::log("[power] the drive could not be asked for");
        p.canceledAt = m_time;
        next(Step::Drive);
        return;
    }
    case Step::Drive: {
        if (m_time - p.polledAt < 0.2f)
            return;
        p.polledAt = m_time;
        char said[16] = {};
        if (FILE* f = std::fopen(kPowerAnswer, "r")) {
            if (std::fscanf(f, "%15s", said) != 1)
                said[0] = 0;
            std::fclose(f);
        }
        if (!said[0] && m_time - p.stepAt < kDriveTimeout) {
            // Still not picked up: a copy that began this very moment took
            // the order to stop with it.
            if (m_time - p.canceledAt > 3.f) {
                p.canceledAt = m_time;
                std::error_code ec;
                if (std::filesystem::exists(kPowerRequest, ec))
                    if (FILE* f = std::fopen(kPowerCancel, "w"))
                        std::fclose(f);
            }
            return;
        }
        std::remove(kPowerAnswer);
        DebugLog::log("[power] external storage: %s after %.1f s", said[0] ? said : "no answer", m_time - p.stepAt);
        if (!std::strcmp(said, "ok") || !std::strcmp(said, "none")) {
            next(Step::Fade);
            return;
        }
        if (!m_userSelect) {
            next(Step::Fade);
            return;
        }
        next(Step::Ask);
        auto& t = nxui::I18n::instance();
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(t.tr("cards.power_drive_title", "External storage in use"),
                           t.tr("cards.power_drive_body", "It could not be ejected. Its data could be damaged."),
                           {{t.tr("button.cancel", "Cancel"), [this]() {
                                 const auto canceled = std::move(m_powerOut.canceled);
                                 endPowerOut();
                                 if (canceled)
                                     canceled();
                             }, true},
                            {p.restart ? t.tr("cards.power_anyway_reboot", "Restart anyway")
                                       : t.tr("cards.power_anyway_off", "Turn off anyway"),
                             [this]() {
                                 m_powerOut.step = PowerOut::Step::Fade;
                                 m_powerOut.stepAt = m_time;
                             }, true}},
                           0, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
    case Step::Ask:
        // Closed with B: as Cancel.
        if (m_time - p.stepAt > 0.5f && !(m_userSelect && m_userSelect->isActive())) {
            const auto canceled = std::move(p.canceled);
            endPowerOut();
            if (canceled)
                canceled();
        }
        return;
    case Step::Fade:
        if (p.in < 1.f || m_time - p.startedAt < kPowerSeen) {
            p.stepAt = m_time;
            return;
        }
        p.black = std::min(1.f, (m_time - p.stepAt) / kPowerFade);
        // The black has to reach the screen: the next call does not return.
        if (p.black >= 1.f && ++p.blackFrames > 4)
            next(Step::Go);
        return;
    case Step::Go: {
        next(Step::Gone);
        const auto go = std::move(p.go);
        if (go)
            go();
        return;
    }
    case Step::Gone:
        if (m_time - p.stepAt > kGoneTimeout) {
            DebugLog::log("[power] the console is still on");
            endPowerOut();
        }
        return;
    case Step::None:
        return;
    }
}

void CardsHomeActivity::drawPowerOut(nxui::Renderer& ren) {
    const auto& p = m_powerOut;
    if (p.in <= 0.f && p.black <= 0.f)
        return;
    const float a = 1.f - (1.f - p.in) * (1.f - p.in);
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.88f * a});
    auto& i18n = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    // A ring of dots, one bright and its tail, around the icon.
    constexpr int kDots = 12;
    const float turn = m_time * 1.1f;
    for (int i = 0; i < kDots; ++i) {
        const float at = static_cast<float>(i) / kDots;
        const float behind = turn - at - std::floor(turn - at);
        const float angle = at * 6.2831853f;
        ren.drawCircle({640.f + std::cos(angle) * 44.f, 316.f + std::sin(angle) * 44.f}, 3.5f,
                       {1.f, 1.f, 1.f, (0.14f + 0.76f * (1.f - behind) * (1.f - behind)) * a}, 16);
    }
    m_chrome.icon(ren, p.restart ? "restart" : "power", 640.f, 316.f, 30.f, CardsChrome::kWhite.withAlpha(a));
    const std::string title = p.restart ? i18n.tr("cards.power_restarting", "Restarting...")
                                        : i18n.tr("cards.power_turning_off", "Turning off...");
    m_chrome.textMid(ren, lf, title, 640.f - lf.measure(title).x * 0.5f, 404.f, CardsChrome::kWhite.withAlpha(a));
    if (p.drive && p.step == PowerOut::Step::Drive) {
        const std::string line = i18n.tr("cards.power_ejecting", "Ejecting the external storage");
        const float in = std::clamp((m_time - p.stepAt) / 0.25f, 0.f, 1.f);
        m_chrome.textMid(ren, sf, line, 640.f - sf.measure(line).x * 0.5f, 440.f,
                         nxui::Color(0.80f, 0.83f, 0.90f, 0.85f * a * in));
    }
    if (p.black > 0.f)
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, p.black});
}

bool CardsHomeActivity::handlePowerInput(nxui::Input& in) {
    using B = nxui::Button;
    if (in.touchDown() || in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        for (int i = 0; i < 4; ++i)
            if (powerRow(i).contains(x, y)) {
                m_powerSel = i;
                if (in.touchUp())
                    runPowerAction(i);
                return true;
            }
        if (in.touchUp())
            closePowerMenu();
        return true;
    }
    if (in.isDown(B::B) || in.isDown(B::Plus)) {
        closePowerMenu();
        return true;
    }
    const bool up = in.isStep(B::DUp) || in.isStep(B::LStickU) || in.isStep(B::DLeft) || in.isStep(B::LStickL);
    const bool down = in.isStep(B::DDown) || in.isStep(B::LStickD) || in.isStep(B::DRight) || in.isStep(B::LStickR);
    if (up && m_powerSel > 0) {
        --m_powerSel;
        m_audio.playSfx(Sfx::Navigate);
        return true;
    }
    if (down && m_powerSel < 3) {
        ++m_powerSel;
        m_audio.playSfx(Sfx::Navigate);
        return true;
    }
    if (in.isDown(B::A))
        runPowerAction(m_powerSel);
    return true;
}

void CardsHomeActivity::drawGlassCard(nxui::Renderer& ren, const nxui::Rect& card, float radius, float a) {
    // Over Settings: solid. Its rows showing through made it hard to read (2.6).
    bool glass = m_sheet.inSettings();
    if (glass) {
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.60f * a});
        ren.drawRoundedRect(card, {0.105f, 0.118f, 0.160f, a}, radius);
    }
#ifdef SWITCHU_MENU
    if (!glass && ren.gpu().offscreenReady()) {
        if (!m_popupBackdropValid) {
            ren.captureToOffscreenSharp();
            ren.applyBlur(2.5f, 2);
            ren.copyOffscreen(nxui::GpuDevice::OFF_SHARP_A, nxui::GpuDevice::OFF_DIALOG);
            m_popupBackdropValid = true;
        }
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.45f * a});
        ren.drawLiquidGlass(nxui::GpuDevice::OFF_DIALOG, card, radius, CardsChrome::glassTint(1.f), a, 0.35f);
        ren.drawRoundedRect(card, {0.04f, 0.05f, 0.08f, 0.45f * a}, radius);
        glass = true;
    }
#endif
    if (!glass) {
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.55f * a});
        ren.drawRoundedRect(card, {0.08f, 0.09f, 0.13f, 0.86f * a}, radius);
    }
    ren.drawRoundedRectOutline(card, {1.f, 1.f, 1.f, 0.16f * a}, radius, 1.5f);
    ren.drawGradientRect({card.x + 2.f, card.y + 2.f, card.width - 4.f, 90.f}, {1.f, 1.f, 1.f, 0.05f * a},
                         {1.f, 1.f, 1.f, 0.f});
}

void CardsHomeActivity::drawPower(nxui::Renderer& ren) {
    // Ronda 81: softer than the shared rule (CardsMotion). It still comes up
    // from below, a little smaller; the tiles follow one after another. It
    // goes back down the same way, shrinking a little as it fades.
    constexpr float kInStep = 1.f / 19.f, kOutStep = 1.f / 14.f; // ~0.32 s in, ~0.23 s out
    m_powerIn = m_powerOpen ? std::min(1.f, m_powerIn + kInStep) : std::max(0.f, m_powerIn - kOutStep);
    const float t = m_powerIn;
    if (t <= 0.f)
        return;
    float a, rise, scale;
    if (m_powerOpen) {
        const float k = 1.f - t;
        const float e = 1.f - k * k * k * k; // fast start, long soft landing
        a = std::min(1.f, e * 1.15f);
        rise = (1.f - e) * 26.f;
        scale = 0.95f + 0.05f * e;
    } else {
        const float u = 1.f - t;
        const float e = u * u * (3.f - 2.f * u); // eases in and out
        a = 1.f - e;
        rise = 18.f * u * u;
        scale = 1.f - 0.04f * e;
    }
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    auto& i18n = nxui::I18n::instance();

    (void)tf;
    // Everything scales around the card's center and moves with it.
    const float cx = kPowerCard.x + kPowerCard.width * 0.5f, cy = kPowerCard.y + kPowerCard.height * 0.5f;
    auto place = [&](nxui::Rect r, float extra = 0.f) {
        return nxui::Rect{cx + (r.x - cx) * scale, cy + (r.y - cy) * scale + rise + extra, r.width * scale,
                          r.height * scale};
    };
    const nxui::Rect card = place(kPowerCard);
    drawGlassCard(ren, card, 30.f, a);
    m_chrome.icon(ren, "power", card.x + 40.f, card.y + 40.f, 22.f, CardsChrome::kWhite.withAlpha(a));
    m_chrome.textMid(ren, lf, i18n.tr("cards.power_title", "Power options"), card.x + 62.f, card.y + 40.f,
                     CardsChrome::kWhite.withAlpha(a));

    struct Def { std::string name, about; const char* icon; nxui::Color color; };
    const Def defs[4] = {
        {i18n.tr("cards.power_sleep", "Sleep"), i18n.tr("cards.power_sleep_desc2", "Continue where you left off"),
         "moon", {0.38f, 0.56f, 1.f, 1.f}},
        {i18n.tr("cards.power_reboot", "Restart"), i18n.tr("cards.power_reboot_desc2", "Turns the console off and on"),
         "restart", {0.25f, 0.82f, 0.68f, 1.f}},
        {i18n.tr("cards.power_off", "Turn off"), i18n.tr("cards.power_off_desc2", "Turns the console off"),
         "power", {1.f, 0.38f, 0.38f, 1.f}},
        {i18n.tr("cards.power_hekate_short", "Hekate"), i18n.tr("cards.power_hekate_desc2", "Boot menu"),
         "hekate", {0.70f, 0.50f, 1.f, 1.f}},
    };
    for (int i = 0; i < 4; ++i) {
        // Coming in, each tile starts a moment after the one before it.
        float ta = a, lift = 0.f;
        if (m_powerOpen) {
            const float local = std::clamp((t - 0.07f * static_cast<float>(i)) / 0.72f, 0.f, 1.f);
            const float k = 1.f - local;
            const float e = 1.f - k * k * k;
            ta = a * e;
            lift = (1.f - e) * 14.f;
        }
        if (ta <= 0.f)
            continue;
        const bool sel = i == m_powerSel;
        const nxui::Rect r = place(powerRow(i), lift);
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.18f : 0.06f) * ta}, 24.f);
        if (sel) {
            const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
            ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent(pulse * ta), 27.f, 2.5f);
        }
        const nxui::Vec2 ic{r.x + r.width * 0.5f, r.y + 54.f * scale};
        if (sel)
            ren.drawCircle(ic, 33.f * scale, defs[i].color.withAlpha(0.25f * ta), 36);
        ren.drawCircle(ic, 27.f * scale, defs[i].color.withAlpha(0.92f * ta), 36);
        m_chrome.icon(ren, defs[i].icon, ic.x, ic.y, 26.f, CardsChrome::kWhite.withAlpha(ta));
        const std::string name = m_chrome.fit(sf, defs[i].name, r.width - 16.f);
        const float nw = sf.measure(name).x;
        m_chrome.textMid(ren, sf, name, r.x + (r.width - nw) * 0.5f, r.bottom() - 26.f * scale,
                         CardsChrome::kWhite.withAlpha((sel ? 1.f : 0.8f) * ta));
    }
    // What the chosen one does, in one line under the tiles.
    if (m_powerSel >= 0 && m_powerSel < 4) {
        const std::string about = m_chrome.fit(sf, defs[m_powerSel].about, card.width - 60.f);
        const float aw = sf.measure(about).x;
        m_chrome.textMid(ren, sf, about, 640.f - aw * 0.5f, card.bottom() - 34.f,
                         nxui::Color(0.80f, 0.83f, 0.90f, 0.85f * a));
    }
    const std::vector<ui::glyph::ActionHint> hints = {
        {ui::glyph::button(nxui::Button::A), i18n.tr("hint.select", "Select")},
        {ui::glyph::button(nxui::Button::B), i18n.tr("hint.back", "Back")},
    };
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, 1240.f, 696.f, a);
}

} // namespace cards
