// CardsHomeActivity, the power menu.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "core/ButtonGlyph.hpp"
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
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(title + "?", t.tr(kAskKeys[sel], kAsks[sel]),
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
        m_core.launcher().reboot();
#endif
    } else if (sel == 2) {
#ifdef SWITCHU_MENU
        m_core.launcher().shutdown();
#endif
    } else if (sel == 3) {
        m_hekateQueued = true;
    }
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
    const bool up = in.isDown(B::DUp) || in.isDown(B::LStickU) || in.isDown(B::DLeft) || in.isDown(B::LStickL);
    const bool down = in.isDown(B::DDown) || in.isDown(B::LStickD) || in.isDown(B::DRight) || in.isDown(B::LStickR);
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
    bool glass = false;
#ifdef SWITCHU_MENU
    if (ren.gpu().offscreenReady()) {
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
    const float a = motion::step(m_powerIn, m_powerOpen);
    if (a <= 0.f)
        return;
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    auto& i18n = nxui::I18n::instance();

    (void)tf;
    const float rise = (1.f - a) * 20.f;
    nxui::Rect card = kPowerCard;
    card.y += rise;
    drawGlassCard(ren, card, 30.f, a);
    m_chrome.icon(ren, "power", card.x + 40.f, card.y + 40.f, 22.f, CardsChrome::kWhite.withAlpha(a));
    m_chrome.textMid(ren, lf, i18n.tr("cards.power_title", "Power options"), card.x + 62.f, card.y + 40.f,
                     CardsChrome::kWhite.withAlpha(a));

    struct Def { std::string name, about; const char* icon; nxui::Color color; };
    const Def defs[4] = {
        {i18n.tr("cards.power_sleep", "Sleep"), i18n.tr("cards.power_sleep_desc2", "Pick up right where you left off"),
         "moon", {0.38f, 0.56f, 1.f, 1.f}},
        {i18n.tr("cards.power_reboot", "Restart"), i18n.tr("cards.power_reboot_desc2", "Turn the console off and on again"),
         "restart", {0.25f, 0.82f, 0.68f, 1.f}},
        {i18n.tr("cards.power_off", "Turn off"), i18n.tr("cards.power_off_desc2", "Shut the console down completely"),
         "power", {1.f, 0.38f, 0.38f, 1.f}},
        {i18n.tr("cards.power_hekate_short", "Hekate"), i18n.tr("cards.power_hekate_desc2", "Open the Hekate boot menu"),
         "hekate", {0.70f, 0.50f, 1.f, 1.f}},
    };
    for (int i = 0; i < 4; ++i) {
        const bool sel = i == m_powerSel;
        nxui::Rect r = powerRow(i);
        r.y += rise;
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.18f : 0.06f) * a}, 24.f);
        if (sel) {
            const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
            ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent(pulse * a), 27.f, 2.5f);
        }
        const nxui::Vec2 ic{r.x + r.width * 0.5f, r.y + 54.f};
        if (sel)
            ren.drawCircle(ic, 33.f, defs[i].color.withAlpha(0.25f * a), 36);
        ren.drawCircle(ic, 27.f, defs[i].color.withAlpha(0.92f * a), 36);
        m_chrome.icon(ren, defs[i].icon, ic.x, ic.y, 26.f, CardsChrome::kWhite.withAlpha(a));
        const std::string name = m_chrome.fit(sf, defs[i].name, r.width - 16.f);
        const float nw = sf.measure(name).x;
        m_chrome.textMid(ren, sf, name, r.x + (r.width - nw) * 0.5f, r.bottom() - 26.f,
                         CardsChrome::kWhite.withAlpha((sel ? 1.f : 0.8f) * a));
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
