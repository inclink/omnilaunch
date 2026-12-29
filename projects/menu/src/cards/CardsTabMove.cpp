// CardsHomeActivity, moving a tab from HOME itself (4.5): ZL + ZR lift the one
// that is open over the others while the whole screen goes down a little to make
// room; ZL / ZR carry it and ZL + ZR (or A, or B) put it back in the row.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsPages.hpp"
#include "cards/RetroSystems.hpp"
#include "core/ButtonGlyph.hpp"
#include "home/HomeCore.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

namespace {
// Nobody presses both at once to the frame: one alone waits this long...
constexpr float kBothWait = 0.07f;
// ...and if the other comes only this much later, what the first did is undone.
constexpr float kBothLate = 0.30f;
} // namespace

bool CardsHomeActivity::handleTabButtons() {
    auto& in = app().input();
    using B = nxui::Button;
    auto& m = m_tabMove;
    auto& prefs = m_core.config().cards;
    const bool zl = in.isDown(B::ZL), zr = in.isDown(B::ZR);
    const auto step = [&](int d) {
        m.doneAt = m_time;
        m.from = m_page;
        m.stepped = 0;
        if (!m.on) {
            goToPage(pages::step(prefs, m_page, d), d);
        } else if (pages::moveShown(prefs, m_page, d)) {
            m.stepped = d;
            m.changed = true;
            m_audio.playSfx(Sfx::Navigate);
        } else {
            m_audio.playSfx(Sfx::ToggleOff); // at the end of the row
        }
    };
    if ((zl && (zr || in.isHeld(B::ZR))) || (zr && in.isHeld(B::ZL))) {
        // Only if the first one is still down since then: a quick change of tab
        // and then both is not the same.
        const bool late = m.ask == 0 && zl != zr && m_time - m.doneAt < kBothLate;
        m.ask = 0;
        if (m.on) {
            if (late && m.stepped != 0) pages::moveShown(prefs, m_page, -m.stepped);
            dropTab();
            return true;
        }
        if (late && m.from >= 0 && m.from != m_page) { // back to the one that was open
            m_pageQuiet = true;
            goToPage(m.from, 0);
            m_pageQuiet = false;
        }
        m.doneAt = -10.f;
        if (m_page == AppConfig::CardsPrefs::kGames) {
            m_audio.playSfx(Sfx::ToggleOff);
            showToast(nxui::I18n::instance().tr("cards.tab_games_first", "Games is always the first tab"));
        } else if (pages::shown(prefs).size() > 2) {
            m.on = true;
            m.changed = false;
            m.x.clear();
            m_topZone = m_panelZone = false;
            m_audio.playSfx(Sfx::ModalShow);
        }
        return true;
    }
    if (zl || zr) {
        if (m.ask != 0) step(m.ask); // two quick ones: neither is lost
        m.ask = zr ? 1 : -1;
        m.askAt = m_time;
        return true;
    }
    if (m.ask != 0 && m_time - m.askAt >= kBothWait) {
        const int d = m.ask;
        m.ask = 0;
        step(d);
        return true;
    }
    if (!m.on)
        return false;
    if (in.isDown(B::A) || in.isDown(B::B) || in.touchDown()) {
        dropTab();
        m_waitRelease = true;
    }
    return true;
}

void CardsHomeActivity::dropTab() {
    auto& m = m_tabMove;
    if (!m.on)
        return;
    m.on = false;
    m.ask = 0;
    m.doneAt = -10.f;
    m_audio.playSfx(Sfx::ConfirmPositive);
    if (m.changed)
        saveConfig("cards tab moved");
}

void CardsHomeActivity::updateTabMove(float dt) {
    auto& m = m_tabMove;
    // A press that something else came over is forgotten.
    if (m.ask != 0 && m_time - m.askAt > 0.5f)
        m.ask = 0;
    // Down with a little spring, and up again without one.
    const float w = 17.f, damp = m.on ? 0.78f : 1.f, h = std::min(dt, 1.f / 30.f) * 0.5f;
    for (int i = 0; i < 2; ++i) {
        m.v += (w * w * ((m.on ? 1.f : 0.f) - m.k) - 2.f * damp * w * m.v) * h;
        m.k += m.v * h;
    }
    if (!m.on && m.k < 0.002f && std::abs(m.v) < 0.02f) {
        m.k = m.v = 0.f;
        m.x.clear();
    }
}

// A tab goes to its new place instead of jumping, while they are being moved.
float CardsHomeActivity::tabX(int page, float to) {
    auto& all = m_tabMove.x;
    if (m_tabMove.k <= 0.f && !m_tabMove.on)
        return to;
    const auto it = std::find_if(all.begin(), all.end(), [page](const auto& e) { return e.first == page; });
    if (it == all.end()) {
        all.emplace_back(page, to);
        return to;
    }
    it->second += (to - it->second) * 0.24f;
    return it->second;
}

// The lifted one, and how it is carried. x0, x1: the room of the tabs.
void CardsHomeActivity::drawTabMove(nxui::Renderer& ren, float x0, float x1, float y) {
    const float k = std::clamp(m_tabMove.k, 0.f, 1.2f), a = std::min(1.f, k * 1.6f);
    if (a <= 0.f)
        return;
    auto& lf = m_chrome.labelFont();
    const std::string name = retro::pageName(m_page);
    const float w = lf.measure(name).x;
    const auto it = std::find_if(m_tabMove.x.begin(), m_tabMove.x.end(), [this](const auto& e) { return e.first == m_page; });
    const float at = it == m_tabMove.x.end() ? x0 : std::clamp(it->second, x0, std::max(x0, x1 - w));
    const float cy = y - 46.f * k;
    const nxui::Rect box{at - 18.f, cy - 20.f, w + 36.f, 40.f};
    ren.drawRoundedRect({box.x + 1.f, box.y + 5.f, box.width - 2.f, box.height}, {0.f, 0.f, 0.f, 0.30f * a}, 20.f);
    ren.drawRoundedRect(box, CardsChrome::accent(0.92f * a), 20.f);
    m_chrome.textMid(ren, lf, name, at, cy, CardsChrome::kWhite.withAlpha(a));
    auto& t = nxui::I18n::instance();
    namespace g = ui::glyph;
    const std::string zl = g::button(nxui::Button::ZL), zr = g::button(nxui::Button::ZR);
    g::drawHintBar(ren, m_fontIcons, m_chrome.smallFont(),
                   {{zl + " " + zr, t.tr("cards.tab_carry", "Move")}, {zl + "+" + zr, t.tr("cards.tab_drop", "Place")}}, 1220.f, cy + 18.f, a);
}

} // namespace cards
