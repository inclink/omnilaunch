// CardsHomeActivity, the games of a USB drive coming and going: they drop into
// the row from the top like cartridges, one right after another, with a small
// sound once the last one is in; out, they lift away the same way.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsLayout.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include <nxui/core/Animation.hpp>
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace cards {

namespace {
constexpr int kMaxFront = 8;        // a drive's games that go to the front of the row
constexpr float kOpenGap = 0.16f;   // the row makes room first
constexpr float kDropStep = 0.085f; // between one and the next
constexpr float kDropTime = 0.46f;  // one fall, with its click into place
constexpr float kFall = 0.78f;      // the part of it spent falling
constexpr float kLeaveStep = 0.06f;
constexpr float kLeaveTime = 0.32f;

bool has(const std::vector<std::uint64_t>& v, std::uint64_t id) {
    return std::find(v.begin(), v.end(), id) != v.end();
}
} // namespace

// Called after each reload of the list, with the row as it was before it.
void CardsHomeActivity::trackUsbGames(bool firstLoad, const std::vector<std::uint64_t>& rowBefore,
                                      float scrollBefore) {
    std::vector<std::uint64_t> titles, usb, arrived;
    titles.reserve(m_catalog.all().size());
    for (const auto& a : m_catalog.all())
        titles.push_back(a.titleId);
    for (const auto& a : m_catalog.all()) {
        // The list of USB games may be being rewritten right now: one seen on
        // the drive stays so while it is in the menu.
        if (!a.isUsbGame() && !has(m_usbGames, a.titleId))
            continue;
        usb.push_back(a.titleId);
        if (!firstLoad && !has(m_titlesSeen, a.titleId))
            arrived.push_back(a.titleId);
    }
    std::vector<std::uint64_t> left;
    if (!firstLoad)
        for (auto id : m_usbGames)
            if (!has(titles, id))
                left.push_back(id);
    m_titlesSeen = std::move(titles);
    m_usbGames = std::move(usb);
    for (auto id : left) {
        std::erase(m_usbWaiting, id);
        std::erase_if(m_usbDrop, [id](const UsbDrop& d) { return d.id == id; });
    }

    const bool motion = m_core.config().cards.motion;
    if (!left.empty() && motion && !m_libraryOpen) {
        // The ones that were on screen, left to right.
        float at = m_time;
        for (const auto& g : m_usbGhosts)
            at = std::max(at, g.at + kLeaveStep);
        bool any = false;
        for (std::size_t i = 0; i < rowBefore.size(); ++i) {
            if (!has(left, rowBefore[i]))
                continue;
            nxui::Rect r;
            float chosen = 0.f;
            if (!layout::cardRect(static_cast<int>(i), scrollBefore, r, chosen))
                continue;
            m_usbGhosts.push_back({rowBefore[i], r, at});
            at += kLeaveStep;
            any = true;
        }
        if (any) {
            // The others keep their places until these are out, then close up.
            m_reflowAt = at - kLeaveStep + kLeaveTime * 0.7f;
            m_reflowShift = m_scroll - scrollBefore;
            const std::uint64_t now = m_selected >= 0 && m_selected < m_catalog.count()
                ? m_catalog.at(m_selected).app.titleId : 0;
            const int before = static_cast<int>(std::lround(scrollBefore));
            if (before < 0 || before >= static_cast<int>(rowBefore.size()) ||
                rowBefore[static_cast<std::size_t>(before)] != now)
                m_reflowGrow = now;
        }
        DebugLog::log("[usb] %d game(s) left with the drive", static_cast<int>(left.size()));
    }

    if (arrived.empty())
        return;
    DebugLog::log("[usb] %d game(s) arrived with a drive", static_cast<int>(arrived.size()));
    // As a game card does: they take the first places once, the last played
    // first. With a full drive only a few; the rest keep theirs in the library.
    auto& config = m_core.config();
    const std::unordered_map<std::uint64_t, std::uint64_t> opened(config.lastOpened.begin(), config.lastOpened.end());
    std::stable_sort(arrived.begin(), arrived.end(), [&opened](std::uint64_t a, std::uint64_t b) {
        const auto ia = opened.find(a), ib = opened.find(b);
        return (ia == opened.end() ? 0 : ia->second) > (ib == opened.end() ? 0 : ib->second);
    });
    if (arrived.size() > kMaxFront)
        arrived.resize(kMaxFront);
    for (auto it = arrived.rbegin(); it != arrived.rend(); ++it)
        config.noteOpened(*it, config.nextLastOpenedAt());
    m_configSaveDirty = true;
    for (auto id : arrived)
        if (!has(m_usbWaiting, id))
            m_usbWaiting.push_back(id);
    m_usbRowBefore = rowBefore;
    m_usbScrollBefore = scrollBefore;
    m_usbRowAt = m_time;
}

// Once HOME is free: its Games row, and the games falling into it.
void CardsHomeActivity::startUsbArrival() {
    if (!m_usbDrop.empty() && m_usbLandsAt >= 0.f && m_time >= m_usbLandsAt) {
        m_usbLandsAt = -1.f;
        m_usbDrop.clear();
        if (!m_lock.isLocked() && !m_launching && !m_leaving)
            m_audio.playSfx(Sfx::ModalShow);
    }
    if (m_usbWaiting.empty() || m_lock.isLocked() || m_launching || m_leaving || m_catalog.loading())
        return;
    if (overlayActive() || m_sheet.isOpen() || m_musicSheet.isOpen() || m_newsSheet.isOpen() || m_moving)
        return;
    const bool wasHere = m_page == AppConfig::CardsPrefs::kGames && !m_libraryOpen; // the row was on screen
    if (m_receiveOpen)
        closeReceive();
    if (m_libraryOpen)
        closeLibrary();
    if (m_page != AppConfig::CardsPrefs::kGames)
        goToPage(AppConfig::CardsPrefs::kGames, -1);
    m_topZone = false;
    m_panelZone = false;

    // Where the others are on screen: as before the reload when this is the
    // same frame; later, the row as it is (with gaps for the ones waiting).
    const bool sameFrame = m_usbRowAt == m_time;
    const auto before = sameFrame ? m_usbRowBefore : m_catalog.pageIds();
    const float scrollBefore = sameFrame ? m_usbScrollBefore : m_scroll;
    m_catalog.rebuild(m_core.config()); // in their new places
    int first = -1;
    std::vector<std::uint64_t> order;
    for (int i = 0; i < m_catalog.count(); ++i) {
        const std::uint64_t id = m_catalog.at(i).app.titleId;
        if (!has(m_usbWaiting, id))
            continue;
        if (first < 0)
            first = i;
        order.push_back(id);
    }
    m_usbWaiting.clear();
    if (first < 0) {
        m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
        return; // moved to another tab, or only in the library
    }
    m_selected = first;
    m_detailChangedAt = m_time;
    m_scroll = static_cast<float>(first);
    if (!m_core.config().cards.motion) {
        m_audio.playSfx(Sfx::ModalShow);
        return;
    }
    m_reflowOff.clear();
    m_reflowNew.clear();
    m_reflowShift = 0.f;
    m_reflowGrow = 0;
    if (wasHere) {
        beginReflow(before);
        m_reflowAt = m_time;
        m_reflowShift = m_scroll - scrollBefore;
    }
    // Any still falling from an earlier notice go on; these follow them.
    float at = m_time + kOpenGap;
    for (const auto& d : m_usbDrop)
        at = std::max(at, d.at + kDropStep);
    for (auto id : order) {
        m_usbDrop.push_back({id, at});
        m_usbLandsAt = at + kDropTime;
        at += kDropStep;
    }
}

bool CardsHomeActivity::usbCardRect(std::uint64_t id, nxui::Rect& r) const {
    for (const auto& d : m_usbDrop) {
        if (d.id != id)
            continue;
        const float t = (m_time - d.at) / kDropTime;
        if (t <= 0.f)
            return false;
        if (t < kFall)
            r.y -= (r.y + r.height + 30.f) * (1.f - nxui::Easing::outCubic(t / kFall));
        else if (t < 1.f)
            r.y += 7.f * std::sin((t - kFall) / (1.f - kFall) * 3.14159f); // pushed in, and back
        return true;
    }
    return false; // waiting for its turn
}

void CardsHomeActivity::drawUsbLeaving(nxui::Renderer& ren) {
    std::erase_if(m_usbGhosts, [this](const UsbGhost& g) { return m_time - g.at >= kLeaveTime; });
    if (m_libraryOpen)
        return;
    for (const auto& g : m_usbGhosts) {
        const float t = std::clamp((m_time - g.at) / kLeaveTime, 0.f, 1.f);
        nxui::Rect r = g.rect;
        r.y -= (r.y + r.height + 30.f) * t * t * t;
        ren.drawRoundedRect({r.x - 2.f, r.y + 4.f, r.width + 4.f, r.height + 4.f}, {0.f, 0.f, 0.f, 0.3f},
                            layout::kCardRadius + 2.f);
        const nxui::Texture* icon = m_catalog.parkedIcon(g.id);
        if (icon && icon->valid())
            ren.drawTextureRounded(icon, r, layout::kCardRadius, CardsChrome::kWhite);
        else
            ren.drawRoundedRect(r, {0.20f, 0.23f, 0.31f, 0.88f}, layout::kCardRadius);
    }
}

} // namespace cards
