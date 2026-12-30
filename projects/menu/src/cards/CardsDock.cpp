// CardsHomeActivity, the row under the cards (4.9): Settings and Power, always
// together, and up to five icons that the owner leaves there. Y on any icon, or a
// finger that stays on it, lifts it over its place while another opens below, with
// arrows from one to the other that say where it can go. Moved past Settings and
// Power, those two go to the other side. Nothing shakes while it waits.
// What each one opens: the end of this file.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsLayout.hpp"
#include "cards/CardsMotion.hpp"
#include "cards/CardsPages.hpp"
#include "core/ButtonGlyph.hpp"
#include "home/HomeCore.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

namespace {
using Item = AppConfig::CardsPrefs::DockItem;
constexpr std::uint64_t kPair = 0, kClose = ~0ULL; // names of what is not an icon of the owner
constexpr float kHold = 0.42f;       // a finger that stays this long lifts it
constexpr float kStill = 14.f;       // and has not gone farther than this
constexpr float kNear = 478.f;       // from here down a finger is over the row
constexpr float kAway = 440.f;       // one of the row taken up to here is taken out
constexpr float kSide = layout::kBtnD, kRound = 16.f;

float ease(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
} // namespace

int CardsHomeActivity::pinCount() const { return static_cast<int>(m_core.config().cards.dock.size()); }

int CardsHomeActivity::pinAtPlace(int place) const {
    const int pair = m_core.config().cards.dockPair;
    if (place < 0 || place >= pinCount() + 2 || place == pair || place == pair + 1)
        return -1;
    return place < pair ? place : place - 2;
}

std::vector<std::uint64_t> CardsHomeActivity::dockUnits() const {
    const auto& c = m_core.config().cards;
    std::vector<std::uint64_t> out;
    for (std::size_t i = 0; i <= c.dock.size(); ++i) {
        if (static_cast<int>(i) == c.dockPair) out.push_back(kPair);
        if (i < c.dock.size()) out.push_back(c.dock[i].id);
    }
    return out;
}

// Where everything goes, by the middle of each: Settings stands for the pair.
// `gap`: the place that waits for the lifted one; `end`: where Close begins.
std::vector<std::pair<std::uint64_t, float>> CardsHomeActivity::dockPlaces(float* gap, float* end) const {
    const bool held = dockHeld();
    const auto units = held ? m_dock.units : dockUnits();
    std::vector<std::pair<std::uint64_t, float>> out;
    int place = 0;
    for (int i = 0; i <= static_cast<int>(units.size()); ++i) {
        if (held && i == m_dock.at) {
            if (gap) *gap = layout::dockCx(place);
            ++place;
        }
        if (i == static_cast<int>(units.size())) break;
        out.emplace_back(units[static_cast<std::size_t>(i)], layout::dockCx(place));
        place += units[static_cast<std::size_t>(i)] == kPair ? 2 : 1;
    }
    if (end) *end = layout::dockCx(place) - kSide * 0.5f;
    return out;
}

float CardsHomeActivity::dockSeat(std::uint64_t key, float to) const {
    const auto& all = m_dock.seats;
    const auto it = std::find_if(all.begin(), all.end(), [key](const auto& s) { return s.key == key; });
    return it == all.end() ? to : it->x;
}

float CardsHomeActivity::dockCloseX() const { return dockSeat(kClose, layout::closeX(pinCount())); }

/// Said "no": side to side, and it dies away.
float CardsHomeActivity::dockShake() const {
    const float t = m_time - std::max(m_dock.shakeAt, m_dock.fullAt);
    return t < 0.f || t > 0.42f ? 0.f : 7.f * std::sin(t * 46.f) * (1.f - t / 0.42f) * (1.f - t / 0.42f);
}

Item CardsHomeActivity::dockItemOf(const CardEntry& card) const {
    Item item;
    item.id = card.app.titleId;
    item.name = card.app.title;
    item.page = m_page;
    if (!card.iconFile.empty())
        item.icon = (card.system && !card.customIcon ? "tile:" : "file:") + card.iconFile;
    else if (!card.homebrewPath.empty())
        item.icon = "hb:" + card.homebrewPath;
    return item;
}

// ── Lifting one ─────────────────────────────────────────────────────────────

bool CardsHomeActivity::liftCard(int index, bool finger) {
    if (dockHeld() || index < 0 || index >= m_catalog.count())
        return false;
    const CardEntry& card = m_catalog.at(index);
    const std::uint64_t id = card.app.titleId;
    if (id == pages::libraryId() || id == m_catalog.incoming()) { // it has a fixed place, or is not here yet
        m_audio.playSfx(Sfx::ToggleOff);
        return false;
    }
    const auto& dock = m_core.config().cards.dock;
    if (const auto it = std::find_if(dock.begin(), dock.end(), [id](const Item& d) { return d.id == id; }); it != dock.end())
        return liftPin(static_cast<int>(it - dock.begin()), false); // it is there already: that one
    if (static_cast<int>(dock.size()) >= AppConfig::CardsPrefs::kDockMost) {
        m_dock.fullAt = m_time;
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(nxui::I18n::instance().tr("cards.dock_full", "Up to 5 icons fit here. Remove one first"), "home");
        return false;
    }
    nxui::Rect r;
    float chosen = 0.f;
    if (!layout::cardRect(index, m_scroll, r, chosen))
        return false;
    m_topZone = m_panelZone = false;
    if (finger) m_selected = index;
    liftDock(dockItemOf(card), {r.x, r.y, r.width, r.width}, -1, finger);
    return true;
}

bool CardsHomeActivity::liftPin(int pin, bool finger) {
    const auto& dock = m_core.config().cards.dock;
    if (dockHeld() || pin < 0 || pin >= static_cast<int>(dock.size()))
        return false;
    const auto units = dockUnits();
    const Item item = dock[static_cast<std::size_t>(pin)];
    const int was = static_cast<int>(std::find(units.begin(), units.end(), item.id) - units.begin());
    const int place = pin < m_core.config().cards.dockPair ? pin : pin + 2;
    liftDock(item, {layout::dockCx(place) - kSide * 0.5f, layout::kBtnTop, kSide, kSide}, was, finger);
    return true;
}

void CardsHomeActivity::liftDock(Item item, const nxui::Rect& from, int was, bool finger) {
    auto& d = m_dock;
    if (d.seats.empty()) { // from where each one is seen now
        float end = 0.f;
        for (const auto& [key, x] : dockPlaces(nullptr, &end)) d.seats.push_back({key, x, 0.f, x});
        d.seats.push_back({kClose, end, 0.f, end});
    }
    d.units = dockUnits();
    std::erase(d.units, item.id);
    std::erase_if(d.seats, [&](const auto& s) { return s.key == item.id; });
    d.item = std::move(item);
    d.was = was;
    d.at = was >= 0 ? was : static_cast<int>(d.units.size());
    d.finger = finger;
    d.travelled = d.out = false;
    d.home = from;
    d.x = from.x + from.width * 0.5f;
    d.y = from.y + from.height * 0.5f;
    d.side = from.width;
    d.vx = d.vy = d.vs = 0.f;
    d.landId = 0;
    d.phase = Dock::Phase::Held;
    d.phaseAt = m_time;
    m_audio.playSfx(Sfx::Activate);
}

void CardsHomeActivity::dropDock() {
    if (!dockHeld())
        return;
    auto& d = m_dock;
    auto& c = m_core.config().cards;
    auto units = d.units;
    units.insert(units.begin() + std::clamp(d.at, 0, static_cast<int>(units.size())), d.item.id);
    const bool changed = d.was < 0 || units != dockUnits();
    std::vector<Item> dock;
    for (const std::uint64_t id : units) {
        if (id == kPair) {
            c.dockPair = static_cast<int>(dock.size());
            continue;
        }
        const auto it = std::find_if(c.dock.begin(), c.dock.end(), [id](const Item& o) { return o.id == id; });
        if (id == d.item.id) dock.push_back(d.item);
        else if (it != c.dock.end()) dock.push_back(*it);
    }
    c.dock = std::move(dock);
    c.dockPair = std::clamp(c.dockPair, 0, pinCount());
    d.phase = Dock::Phase::Landing;
    d.phaseAt = m_time;
    d.landAt = -10.f;
    d.landId = d.item.id;
    if (d.was >= 0 && m_panelZone) // the focus stays on it
        for (int place = 0; place < pinCount() + 2; ++place)
            if (const int pin = pinAtPlace(place); pin >= 0 && c.dock[static_cast<std::size_t>(pin)].id == d.landId) m_panelIndex = 2 + place;
    m_audio.playSfx(changed ? Sfx::ConfirmPositive : Sfx::ModalHide);
    if (changed)
        saveConfig("cards dock");
}

void CardsHomeActivity::cancelDock() {
    if (!dockHeld())
        return;
    if (m_dock.was >= 0) {
        m_dock.at = m_dock.was;
        dropDock();
        return;
    }
    m_dock.phase = Dock::Phase::Back;
    m_dock.phaseAt = m_time;
    m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::removeDock() {
    if (!dockHeld() || m_dock.was < 0)
        return;
    pages::forgetDock(m_core.config().cards, m_dock.item.id);
    m_dock.phase = Dock::Phase::Gone;
    m_dock.phaseAt = m_time;
    if (m_panelZone && m_panelIndex > 3 + pinCount())
        m_panelIndex = 3 + pinCount();
    m_audio.playSfx(Sfx::ToggleOff);
    saveConfig("cards dock");
}

// ── Its buttons and the finger ──────────────────────────────────────────────

void CardsHomeActivity::handleDockInput() {
    auto& in = app().input();
    using B = nxui::Button;
    auto& d = m_dock;
    const int most = static_cast<int>(d.units.size());
    // The place nearest to a finger.
    const auto nearest = [&](float x) {
        int best = d.at;
        float dist = 1e9f;
        int place = 0;
        for (int i = 0; i <= most; ++i) {
            const float far = std::abs(layout::dockCx(place) - x);
            if (far < dist) { dist = far; best = i; }
            if (i < most) place += d.units[static_cast<std::size_t>(i)] == kPair ? 2 : 1;
        }
        return best;
    };
    if (d.finger) {
        const float x = in.touchX(), y = in.touchY();
        if (std::hypot(in.touchDeltaX(), in.touchDeltaY()) > 22.f) d.travelled = true;
        const int was = d.at;
        if (y > kNear) d.at = nearest(x);
        else if (d.was < 0) d.at = most;
        d.out = d.was >= 0 && y < kAway;
        if (d.at != was) m_audio.playSfx(Sfx::Navigate);
        if (in.isTouching() && !in.touchUp())
            return;
        d.finger = false;
        if (!d.travelled)
            return; // only lifted: it waits for where to go
        if (d.out) removeDock();
        else if (y > kNear || d.was >= 0) dropDock();
        else cancelDock();
        return;
    }
    if (in.touchDown()) {
        const float x = in.touchX(), y = in.touchY();
        if (std::abs(x - d.x) < d.side * 0.5f + 16.f && std::abs(y - d.y) < d.side * 0.5f + 16.f) {
            d.finger = true;
            d.travelled = false;
            return;
        }
        if (y > kNear && y < 660.f) {
            d.at = nearest(x);
            dropDock();
        } else {
            cancelDock();
        }
        m_waitRelease = true;
        return;
    }
    const bool left = in.isStep(B::DLeft) || in.isStep(B::LStickL), right = in.isStep(B::DRight) || in.isStep(B::LStickR);
    if (left != right) {
        const int to = d.at + (left ? -1 : 1);
        if (to >= 0 && to <= most) {
            d.at = to;
            m_audio.playSfx(Sfx::Navigate);
        } else if (!in.isRepeating()) {
            d.shakeAt = m_time;
            m_audio.playSfx(Sfx::ToggleOff);
        }
        return;
    }
    if (in.isDown(B::A) || in.isDown(B::Y) || in.isDown(B::DDown) || in.isDown(B::LStickD)) {
        dropDock();
    } else if (in.isDown(B::B)) {
        cancelDock();
    } else if (d.was >= 0 && in.isDown(B::X)) {
        removeDock();
    } else {
        return;
    }
    m_waitRelease = true;
}

// A finger put on an icon and left there. True: it has just been lifted.
bool CardsHomeActivity::watchDockFinger(const nxui::Input& in, int card, int place, bool still) {
    auto& d = m_dock;
    if (in.touchDown()) {
        d.pressCard = card;
        d.pressPlace = pinAtPlace(place) >= 0 ? place : -1;
        d.pressAt = card >= 0 || d.pressPlace >= 0 ? m_time : -1.f;
        return false;
    }
    if (d.pressAt < 0.f)
        return false;
    if (!in.isTouching() || in.touchUp() || !still || in.twoFingers() || std::hypot(in.touchDeltaX(), in.touchDeltaY()) > kStill) {
        d.pressAt = -1.f;
        return false;
    }
    if (m_time - d.pressAt < kHold)
        return false;
    d.pressAt = -1.f;
    if (d.pressPlace >= 0)
        liftPin(pinAtPlace(d.pressPlace), true);
    else
        liftCard(d.pressCard, true);
    m_waitRelease = !dockHeld(); // it could not be: letting go does nothing else
    return true;
}

// ── How it moves ────────────────────────────────────────────────────────────

void CardsHomeActivity::updateDock(float dt) {
    auto& d = m_dock;
    if (d.phase == Dock::Phase::Rest && d.seats.empty() && d.k == 0.f)
        return;
    if (dockHeld() && (!onBareHome() || m_launching || m_leaving || m_lock.isLocked()))
        cancelDock(); // something came over it
    dt = std::min(dt, 1.f / 30.f);
    motion::spring(d.k, d.kv, dockHeld() ? 1.f : 0.f, 15.f, dt);
    if (!dockHeld() && d.k < 0.003f)
        d.k = d.kv = 0.f;
    float gap = layout::dockCx(0), end = 0.f;
    const auto places = dockPlaces(&gap, &end);
    bool rest = true;
    const auto seat = [&](std::uint64_t key, float to) {
        auto it = std::find_if(d.seats.begin(), d.seats.end(), [key](const auto& s) { return s.key == key; });
        if (it == d.seats.end()) {
            if (d.seats.empty()) return;
            d.seats.push_back({key, to, 0.f, to});
            return;
        }
        it->to = to;
        motion::wobble(it->x, it->v, to, 18.f, 0.66f, dt);
        if (std::abs(to - it->x) > 0.3f || std::abs(it->v) > 4.f) rest = false;
    };
    float landX = gap;
    for (const auto& [key, x] : places) {
        seat(key, x);
        if (key == d.landId) landX = x;
    }
    seat(kClose, end);
    // The lifted one.
    float tx = d.x, ty = d.y, ts = d.side, w = 20.f, soft = 0.70f;
    const float since = m_time - d.phaseAt;
    switch (d.phase) {
    case Dock::Phase::Held:
        if (d.finger && (d.travelled || d.was >= 0)) {
            tx = app().input().touchX();
            ty = app().input().touchY() - 40.f; // seen over the finger
            ts = 92.f;
            w = 34.f;
            soft = 0.9f;
        } else if (d.was >= 0) {
            tx = gap;
            ty = layout::kBtnCy - 46.f;
            ts = 76.f;
        } else {
            tx = d.home.x + d.home.width * 0.5f;
            ty = d.home.y + d.home.height * 0.5f + 24.f + 6.f * std::sin((m_time - d.phaseAt) * 2.4f); // towards where it can go
            ts = d.home.width * 0.92f;
        }
        break;
    case Dock::Phase::Landing:
        tx = landX;
        ty = layout::kBtnCy;
        ts = kSide;
        w = 21.f;
        if (d.landAt < 0.f && std::abs(ty - d.y) < 8.f && std::abs(tx - d.x) < 12.f) d.landAt = m_time;
        if ((d.landAt > 0.f && m_time - d.landAt > 0.55f) || since > 1.6f) d.phase = Dock::Phase::Rest;
        break;
    case Dock::Phase::Back:
        tx = d.home.x + d.home.width * 0.5f;
        ty = d.home.y + d.home.height * 0.5f;
        ts = d.home.width;
        soft = 1.f;
        if (since > 0.32f) d.phase = Dock::Phase::Rest;
        break;
    case Dock::Phase::Gone:
        ty = d.y - 60.f;
        ts = 20.f;
        w = 9.f;
        soft = 1.f;
        if (since > 0.26f) d.phase = Dock::Phase::Rest;
        break;
    case Dock::Phase::Rest: break;
    }
    motion::wobble(d.x, d.vx, tx, w, soft, dt);
    motion::wobble(d.y, d.vy, ty, w, soft, dt);
    motion::wobble(d.side, d.vs, ts, w, soft, dt);
    if (d.phase == Dock::Phase::Rest) {
        d.landId = 0;
        if (rest) d.seats.clear();
    }
}

// ── How it looks ────────────────────────────────────────────────────────────

void CardsHomeActivity::drawDockIcon(nxui::Renderer& ren, const Item& item, const nxui::Rect& r, float a) {
    const float round = kRound * r.width / kSide;
    const nxui::Texture* pic = dockIcon(item);
    const bool drawing = item.icon.rfind("tile:", 0) == 0; // of an icon pack: with air around, as its card
    if (!pic || drawing) {
        ren.drawRoundedRect(r, {0.20f, 0.23f, 0.31f, 0.88f * a}, round);
        ren.drawRoundedRectOutline(r, {1.f, 1.f, 1.f, 0.14f * a}, round, 1.f);
    }
    if (pic)
        ren.drawTextureRounded(pic, drawing ? r.shrunk(r.width * 0.2f) : r, drawing ? 6.f : round, CardsChrome::kWhite.withAlpha(a));
}

void CardsHomeActivity::drawDock(nxui::Renderer& ren) {
    auto& d = m_dock;
    const auto& c = m_core.config().cards;
    const float cy = layout::kBtnCy, all = ren.opacity();
    if (d.k > 0.f) // the rest steps back while there is one in the air
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.01f, 0.02f, 0.05f, 0.42f * std::clamp(d.k, 0.f, 1.f)});
    float gap = 0.f, end = 0.f;
    const auto places = dockPlaces(&gap, &end);
    const bool full = m_time - d.fullAt < 0.42f;
    if (dockHeld()) {
        // The place that is open for it: its light grows and goes, and an arrow
        // comes down into it.
        const float k = ease(d.k * 1.2f), wave = 0.5f + 0.5f * std::sin(m_time * 4.2f), here = d.out ? 0.35f : 1.f;
        const float side = kSide * (0.55f + 0.45f * k);
        const nxui::Rect hole{gap + (d.was < 0 || d.finger ? dockShake() : 0.f) - side * 0.5f, cy - side * 0.5f, side, side};
        ren.drawRoundedRect(hole, {1.f, 1.f, 1.f, (0.07f + 0.07f * wave) * k * here}, kRound);
        ren.drawRoundedRectOutline(hole, {1.f, 1.f, 1.f, (0.55f + 0.40f * wave) * k * here}, kRound, 2.5f);
        const float ring = std::fmod(std::max(0.f, m_time - d.phaseAt), 1.5f) / 1.5f;
        ren.drawRoundedRectOutline(hole.expanded(14.f * ring), {1.f, 1.f, 1.f, 0.45f * (1.f - ring) * k * here}, kRound + 14.f * ring, 2.f);
    }
    for (const auto& [key, to] : places) {
        const float x = dockSeat(key, to) + (full ? dockShake() : 0.f);
        const int first = static_cast<int>(std::lround((to - layout::dockCx(0)) / layout::kDockPitch));
        const auto focused = [&](int place) { return m_panelZone && !dockHeld() && m_panelIndex == 2 + place; };
        if (key == kPair) {
            m_chrome.glassCircle(ren, x, cy, layout::kBtnD, focused(first), "gear", 36.f, m_time);
            m_chrome.glassCircle(ren, x + layout::kDockPitch, cy, layout::kBtnD, focused(first + 1), "power", 34.f, m_time);
            continue;
        }
        if (key == d.landId && d.phase == Dock::Phase::Landing)
            continue; // still in the air (drawDockLift)
        const auto it = std::find_if(c.dock.begin(), c.dock.end(), [key = key](const Item& o) { return o.id == key; });
        if (it == c.dock.end())
            continue;
        const bool focus = focused(first);
        const nxui::Rect r{x - kSide * 0.5f, cy - kSide * 0.5f, kSide, kSide};
        ren.drawRoundedRect({r.x - 1.f, r.y + 3.f, r.width + 2.f, r.height + 2.f}, {0.f, 0.f, 0.f, 0.28f}, kRound + 1.f);
        drawDockIcon(ren, *it, r, 1.f);
#ifdef SWITCHU_MENU
        if (isRunningCard(key)) // open: the same green light as its card
            for (int i = 0; i < 3; ++i)
                ren.drawRoundedRectOutline(r.expanded(3.f + 3.f * static_cast<float>(i)),
                                           CardsChrome::kGreen.withAlpha((0.55f - 0.15f * static_cast<float>(i)) * (0.6f + 0.4f * std::sin(driftTime() * 2.2f))),
                                           kRound + 3.f + 3.f * static_cast<float>(i), 3.f);
#endif
        if (!focus)
            continue;
        ren.drawRoundedRectOutline(r.expanded(5.f), CardsChrome::accent(0.8f + 0.2f * std::sin(m_time * 5.f)), kRound + 5.f, 3.f);
        // What it is, under it.
        auto& f = m_chrome.smallFont();
        const int at = m_catalog.indexOf(key);
        const std::string name = m_chrome.fit(f, at >= 0 ? m_catalog.at(at).app.title : it->name, 300.f);
        const float w = f.measure(name).x + 28.f, nx = std::clamp(x - w * 0.5f, 40.f, 1240.f - w);
        ren.drawRoundedRect({nx, cy + 43.f, w, 32.f}, {0.f, 0.f, 0.f, 0.46f}, 16.f);
        m_chrome.textMid(ren, f, name, nx + 14.f, cy + 59.f, CardsChrome::kWhite);
    }
    ren.setOpacity(all);
}

// The one in the air, the arrows to its place, and its buttons.
void CardsHomeActivity::drawDockLift(nxui::Renderer& ren) {
    auto& d = m_dock;
    if (d.phase == Dock::Phase::Rest)
        return;
    const float k = std::clamp(d.k, 0.f, 1.f);
    float gap = 0.f;
    (void)dockPlaces(&gap, nullptr);
    if (d.was < 0 && (d.phase == Dock::Phase::Held || d.phase == Dock::Phase::Back)) {
        // Where it was, empty meanwhile.
        ren.drawRoundedRect(d.home, {0.03f, 0.05f, 0.10f, 0.72f * k}, layout::kCardRadius);
        ren.drawRoundedRectOutline(d.home, {1.f, 1.f, 1.f, 0.20f * k}, layout::kCardRadius, 1.5f);
    }
    if (dockHeld() && d.was < 0) {
        // A light runs down from it to the place below, in an easy curve.
        const nxui::Vec2 a{d.x, d.y + d.side * 0.5f + 18.f}, z{gap, layout::kBtnTop - 24.f};
        const float tall = z.y - a.y;
        constexpr int kArrows = 6;
        for (int i = 0; tall > 60.f && i < kArrows; ++i) {
            const float t = (static_cast<float>(i) + 0.5f) / kArrows;
            const auto point = [&](float u) { return nxui::Vec2{a.x + (z.x - a.x) * ease(u), a.y + tall * u}; };
            const nxui::Vec2 p = point(t), q = point(t + 0.02f);
            const float len = std::max(0.001f, std::hypot(q.x - p.x, q.y - p.y));
            const nxui::Vec2 dir{(q.x - p.x) / len, (q.y - p.y) / len}, across{-dir.y, dir.x};
            float turn = m_time / 1.25f - t * 0.75f;
            turn -= std::floor(turn);
            const float light = turn < 0.5f ? std::sin(turn / 0.5f * 3.14159f) : 0.f;
            const float s = 15.f + 4.f * light;
            const nxui::Vec2 tip{p.x + dir.x * s * 0.55f, p.y + dir.y * s * 0.55f};
            const nxui::Color ink = CardsChrome::kWhite.withAlpha((0.16f + 0.80f * light) * k);
            for (const float side : {-1.f, 1.f})
                ren.drawLine({tip.x + (across.x * side - dir.x * 0.62f) * s, tip.y + (across.y * side - dir.y * 0.62f) * s}, tip, ink, 3.8f);
        }
    } else if (dockHeld() && !d.finger) {
        // One of the row: it goes along it.
        for (const int side : {-1, 1}) {
            if (side < 0 ? d.at <= 0 : d.at >= static_cast<int>(d.units.size())) continue;
            for (int i = 0; i < 2; ++i) {
                float turn = m_time / 1.15f - 0.16f * static_cast<float>(i);
                turn -= std::floor(turn);
                const float light = turn < 0.6f ? std::sin(turn / 0.6f * 3.14159f) : 0.f, s = static_cast<float>(side);
                const float x = d.x + s * (d.side * 0.5f + 16.f + 12.f * static_cast<float>(i) + 4.f * light);
                const nxui::Color ink = CardsChrome::kWhite.withAlpha((0.22f + 0.73f * light) * k);
                ren.drawLine({x - s * 3.f, d.y - 8.f}, {x + s * 3.f, d.y}, ink, 2.8f);
                ren.drawLine({x + s * 3.f, d.y}, {x - s * 3.f, d.y + 8.f}, ink, 2.8f);
            }
        }
    }
    const float left = d.phase == Dock::Phase::Gone ? 1.f - ease((m_time - d.phaseAt) / 0.24f) : 1.f;
    if (const float side = std::max(4.f, d.side); left > 0.f) {
        // Falling it stretches a little, and flattens as it touches.
        const float fast = d.phase == Dock::Phase::Landing ? std::clamp(d.vy / 5200.f, -0.10f, 0.10f) : 0.f;
        const float w = side * (1.f - fast), h = side * (1.f + fast);
        const nxui::Rect r{d.x - w * 0.5f + (d.was >= 0 && !d.finger ? dockShake() : 0.f), d.y - h * 0.5f, w, h};
        const float round = kRound * side / kSide;
        ren.drawRoundedRect({r.x - 4.f, r.y + 6.f + 8.f * k, r.width + 8.f, r.height + 6.f}, {0.f, 0.f, 0.f, 0.34f * left}, round + 4.f);
        drawDockIcon(ren, d.item, r, left * (d.out ? 0.55f : 1.f));
        if (dockHeld())
            ren.drawRoundedRectOutline(r.expanded(4.f), {1.f, 1.f, 1.f, 0.9f * k}, round + 4.f, 3.f);
    }
    if (const float t = (m_time - d.landAt) / 0.5f; d.phase == Dock::Phase::Landing && t >= 0.f && t < 1.f) {
        const float grow = 4.f + 22.f * nxui::Easing::outCubic(t); // in its place: a ring that spreads
        ren.drawRoundedRectOutline(nxui::Rect{d.x - kSide * 0.5f, layout::kBtnTop, kSide, kSide}.expanded(grow),
                                   {1.f, 1.f, 1.f, 0.85f * (1.f - t)}, kRound + grow, 3.f);
    }
    if (!dockHeld() || d.finger || k <= 0.f)
        return;
    using B = nxui::Button;
    auto& t = nxui::I18n::instance();
    std::vector<ui::glyph::ActionHint> hints{{ui::glyph::dpad(), t.tr("hint.move", "Move")}, {ui::glyph::button(B::A), t.tr("hint.place", "Place")}};
    if (d.was >= 0)
        hints.push_back({ui::glyph::button(B::X), t.tr("cards.dock_out", "Remove")});
    hints.push_back({ui::glyph::button(B::B), t.tr("button.cancel", "Cancel")});
    ui::glyph::drawHintBar(ren, m_fontIcons, m_chrome.smallFont(), hints, 1240.f, 696.f, k);
}

} // namespace cards
