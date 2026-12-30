// CardsHomeActivity, moving a tab from HOME itself (4.5): ZL + ZR lift the one
// that is open over the others while the whole screen goes down a little to make
// room; ZL / ZR, the stick or the D-pad carry it and ZL + ZR (or A, or B) put it back
// in the row (4.6: the name itself goes up, with its line, and nothing around it).
// 4.7: the ones at its sides close in once it is up and leave the same small gap
// whatever its name is; it comes back pushing them apart. All of it settles as
// jelly. Two arrows at each side say where it can go; there are no words.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsPages.hpp"
#include "cards/RetroSystems.hpp"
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
// The same, but it goes a little past and comes back: jelly. `soft` 1 does not.
void jelly(float& x, float& v, float to, float w, float soft, float dt) {
    for (int i = 0; i < 4; ++i) {
        v += (w * w * (to - x) - 2.f * soft * w * v) * dt * 0.25f;
        x += v * dt * 0.25f;
    }
}
constexpr float kGap = 34.f; // what stays open in the row for the lifted one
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
            m.shakeAt = m_time;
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
            showToast(nxui::I18n::instance().tr("cards.tab_games_first", "The Games tab has a fixed place"), "lock");
            m.shakeAt = m_time;
        } else if (pages::shown(prefs).size() > 2) {
            m.on = true;
            m.changed = false;
            m.seats.clear();
            m.up = m.upV = 0.f;
            m.gap = -1.f;
            m.page = m_page;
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
            m.shakeAt = m_time;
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
    // Put down, it waits until the others have made most of its place.
    const bool up = m.on || (m.gap >= 0.f && m.gap < kGap + (m.width - kGap) * 0.62f && m.up > 0.5f);
    spring(m.k, m.v, up ? 1.f : 0.f, 14.f, m.dt);
    if (!up && m.k < 0.002f && std::abs(m.v) < 0.03f)
        m.k = m.v = 0.f;
    if (m.seats.empty())
        return;
    if (!m.on && m.page != m_page) { // already on another one: nothing left to put down
        m.up = m.upV = 0.f;
        m.gap = -1.f;
        m.seats.clear();
        return;
    }
    // The name goes on its own, livelier than the screen: up, and back into its place.
    jelly(m.up, m.upV, up ? 1.f : 0.f, up ? 17.f : 19.f, up ? 0.72f : 0.62f, m.dt);
    const bool rest = std::all_of(m.seats.begin(), m.seats.end(), [](const auto& e) { return std::abs(e.to - e.x) < 0.3f && std::abs(e.v) < 4.f; });
    if (!m.on && m.k == 0.f && rest && std::abs(m.up) < 0.006f && std::abs(m.upV) < 0.1f) {
        m.up = m.upV = 0.f;
        m.gap = -1.f;
        m.seats.clear();
    }
}

// How wide the open tab is in the row: its name, or the small gap it leaves
// while it is up. `eased`: the whole row's length follows without a jump.
float CardsHomeActivity::tabRoom(float width, bool eased) {
    auto& m = m_tabMove;
    if (!m.on && m.seats.empty())
        return width;
    const float to = m.on && (m.up > 0.42f || m.gap >= 0.f) ? std::min(kGap, width) : width; // first it goes up, then they close in
    if (m.gap < 0.f) {
        if (to == width) return width;
        m.gap = width;
        m.gapV = 0.f;
    }
    m.width = std::max(width, kGap);
    if (eased) spring(m.gap, m.gapV, to, m.on ? 15.f : 22.f, m.dt);
    return eased ? m.gap : to;
}

// A tab goes to its new place instead of jumping, while one is being moved, and
// the ones it pushes give a little. In the row's own measure: its scroll is
// another movement, and they do not add up.
float CardsHomeActivity::tabSeat(int page, float to) {
    auto& all = m_tabMove.seats;
    if (!m_tabMove.on && all.empty())
        return to;
    const auto it = std::find_if(all.begin(), all.end(), [page](const auto& e) { return e.page == page; });
    if (it == all.end()) {
        all.push_back({page, to, 0.f, to});
        return to;
    }
    it->to = to;
    jelly(it->x, it->v, to, 18.f, page == m_page ? 0.85f : 0.60f, m_tabMove.dt);
    return it->x;
}

// Said "no": side to side, and it dies away.
float CardsHomeActivity::tabShake() const {
    const float t = m_time - m_tabMove.shakeAt;
    return t < 0.f || t > 0.45f ? 0.f : 7.f * std::sin(t * 46.f) * (1.f - t / 0.45f) * (1.f - t / 0.45f);
}

// The lifted one: its name, a little bigger, and its line. x0, x1: the room of
// the tabs; `gap`: how wide its place is in the row now.
void CardsHomeActivity::drawTabMove(nxui::Renderer& ren, float x0, float x1, float scroll, float y, float gap) {
    if (m_tabMove.seats.empty())
        return;
    const float k = m_tabMove.up, much = std::clamp(k, 0.f, 1.f);
    auto& lf = m_chrome.labelFont();
    const std::string name = retro::pageName(m_page);
    const auto size = lf.measure(name);
    const auto it = std::find_if(m_tabMove.seats.begin(), m_tabMove.seats.end(), [this](const auto& e) { return e.page == m_page; });
    if (it == m_tabMove.seats.end())
        return;
    // Over the middle of its place; as it comes down it is its place.
    const float zoom = 1.f + 0.14f * k, half = size.x * zoom * 0.5f;
    const float mid = std::clamp(x0 + it->x - scroll + gap * 0.5f, x0 + half, std::max(x0 + half, x1 - half * (1.f - much) + half * much)) + tabShake();
    const float cy = y - 44.f * k;
    ren.drawText(name, {mid - half, cy - size.y * zoom * 0.5f}, &lf, CardsChrome::kWhite, zoom);
    ren.drawRoundedRect({mid - half, cy + 16.f + 2.f * k, half * 2.f, 3.f}, CardsChrome::kWhite, 1.5f);
    // Where it can go: two arrows at each side, their light running outwards.
    const float a = std::clamp((much - 0.55f) / 0.45f, 0.f, 1.f);
    if (a <= 0.f || !m_tabMove.on)
        return;
    const auto shown = pages::shown(m_core.config().cards);
    const int n = static_cast<int>(shown.size()), at = static_cast<int>(std::find(shown.begin(), shown.end(), m_page) - shown.begin());
    for (const int side : {-1, 1}) {
        if (side < 0 ? at <= 1 : at >= n - 1) // Games keeps the first place
            continue;
        for (int i = 0; i < 2; ++i) {
            float turn = m_time / 1.15f - 0.16f * static_cast<float>(i);
            turn -= std::floor(turn);
            const float light = turn < 0.6f ? std::sin(turn / 0.6f * 3.14159f) : 0.f;
            const float x = mid + static_cast<float>(side) * (half + 18.f + 11.f * static_cast<float>(i) + 4.f * light), d = 4.5f;
            const nxui::Color ink = CardsChrome::kWhite.withAlpha((0.22f + 0.73f * light) * a);
            ren.drawLine({x - static_cast<float>(side) * d * 0.5f, cy - d * 1.25f}, {x + static_cast<float>(side) * d * 0.5f, cy}, ink, 2.4f);
            ren.drawLine({x + static_cast<float>(side) * d * 0.5f, cy}, {x - static_cast<float>(side) * d * 0.5f, cy + d * 1.25f}, ink, 2.4f);
        }
    }
}

} // namespace cards
