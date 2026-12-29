// CardsHomeActivity, moving a tab from HOME itself (4.5): ZL + ZR lift the one
// that is open over the others while the whole screen goes down a little to make
// room; ZL / ZR, the stick or the D-pad carry it and ZL + ZR (or A, or B) put it back
// in the row (4.6: the name itself goes up, with its line, and nothing around it).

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

// Towards `to` and to a stop, without going past it.
void spring(float& x, float& v, float to, float w, float dt) {
    for (int i = 0; i < 2; ++i) {
        v += (w * w * (to - x) - 2.f * w * v) * dt * 0.5f;
        x += v * dt * 0.5f;
    }
}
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
            m.seats.clear();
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
    if (const int d = in.isStep(B::DLeft) || in.isStep(B::LStickL) ? -1 : in.isStep(B::DRight) || in.isStep(B::LStickR) ? 1 : 0; d != 0) {
        if (pages::moveShown(prefs, m_page, d)) {
            m.changed = true;
            m_audio.playSfx(Sfx::Navigate);
        } else if (!in.isRepeating()) {
            m_audio.playSfx(Sfx::ToggleOff);
        }
        return true;
    }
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
    // One soft movement down and one up, without a bounce; turned back half way,
    // it goes on from where it is and at the speed it had.
    m.dt = std::min(dt, 1.f / 30.f);
    spring(m.k, m.v, m.on ? 1.f : 0.f, 14.f, m.dt);
    if (!m.on && m.k < 0.002f && std::abs(m.v) < 0.03f) {
        m.k = m.v = 0.f;
        m.seats.clear();
    }
}

// A tab goes to its new place instead of jumping, while one is being moved. In
// the row's own measure: its scroll is another movement, and they do not add up.
float CardsHomeActivity::tabSeat(int page, float to) {
    auto& all = m_tabMove.seats;
    if (m_tabMove.k <= 0.f && !m_tabMove.on)
        return to;
    const auto it = std::find_if(all.begin(), all.end(), [page](const auto& e) { return e.page == page; });
    if (it == all.end()) {
        all.push_back({page, to, 0.f});
        return to;
    }
    spring(it->x, it->v, to, 19.f, m_tabMove.dt);
    return it->x;
}

// The lifted one: its name, a little bigger, and its line; where it would go, a
// quiet line in the row. x0, x1: the room of the tabs.
void CardsHomeActivity::drawTabMove(nxui::Renderer& ren, float x0, float x1, float scroll, float y) {
    const float k = std::clamp(m_tabMove.k, 0.f, 1.f);
    if (k <= 0.f)
        return;
    auto& lf = m_chrome.labelFont();
    const std::string name = retro::pageName(m_page);
    const auto size = lf.measure(name);
    const auto it = std::find_if(m_tabMove.seats.begin(), m_tabMove.seats.end(), [this](const auto& e) { return e.page == m_page; });
    if (it == m_tabMove.seats.end())
        return;
    const float zoom = 1.f + 0.14f * k, at = std::clamp(x0 + it->x - scroll, x0, std::max(x0, x1 - size.x));
    const float mid = std::max(x0 + size.x * zoom * 0.5f, at + size.x * 0.5f), cy = y - 44.f * k;
    const float quiet = std::clamp(1.f - std::abs(it->v) / 160.f, 0.f, 1.f); // not under the one that passes
    ren.drawRoundedRect({at, y + 16.f, size.x, 3.f}, CardsChrome::kWhite.withAlpha(0.22f * k * quiet), 1.5f);
    ren.drawText(name, {mid - size.x * zoom * 0.5f, cy - size.y * zoom * 0.5f}, &lf, CardsChrome::kWhite, zoom);
    ren.drawRoundedRect({mid - size.x * zoom * 0.5f, cy + 16.f + 2.f * k, size.x * zoom, 3.f}, CardsChrome::kWhite, 1.5f);
    // What the buttons do, in the room that opened at the right.
    const float a = std::clamp((k - 0.45f) / 0.55f, 0.f, 1.f);
    auto& t = nxui::I18n::instance();
    namespace g = ui::glyph;
    g::drawHintBar(ren, m_fontIcons, m_chrome.smallFont(), {{g::dpad(), t.tr("cards.tab_carry", "Move")}, {g::button(nxui::Button::A), t.tr("cards.tab_drop", "Place")}},
                   1220.f, cy + 18.f, a);
}

} // namespace cards
