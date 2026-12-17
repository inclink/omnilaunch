// CardsHomeActivity, the games of a USB drive coming and going: they drop into
// the row from the top like cartridges, one right after another, with a small
// sound once the last one is in; out, they lift away the same way.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsLayout.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/Animation.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace cards {

namespace {
constexpr int kMaxFront = 8;        // a drive's games that go to the front of the row
constexpr float kOpenGap = 0.16f;   // the row makes room first
constexpr float kDropStep = 0.09f;  // between one and the next
constexpr float kDropTime = 0.62f;  // one fall, settling included
constexpr float kLeaveStep = 0.07f;
constexpr float kLeaveTime = 0.44f;
constexpr float kLeaveWait = 0.06f; // past the frame that reloads the row
constexpr float kIconWait = 1.5f;   // at most, for the icons before they fall

// Slows down into its place, a little past it and back, in one movement.
float settle(float t) {
    constexpr float s = 0.55f;
    const float u = t - 1.f;
    return 1.f + (s + 1.f) * u * u * u + s * u * u;
}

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
        float at = m_time + kLeaveWait;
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
            m_usbBusyUntil = m_reflowAt + 0.5f;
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
    if (m_usbHoldUntil >= 0.f && !m_usbDrop.empty()) {
        // Their icons first: none falls as an empty card. Everything planned
        // moves along with the wait.
        const bool missing = std::any_of(m_usbDrop.begin(), m_usbDrop.end(), [this](const UsbDrop& d) {
            const int i = m_catalog.indexOf(d.id);
            return i >= 0 && !m_catalog.at(i).icon && !m_catalog.at(i).iconFailed;
        });
        if (missing && m_time < m_usbHoldUntil) {
            const float late = m_time + kOpenGap - m_usbDrop.front().at;
            for (auto& d : m_usbDrop)
                d.at += late;
            m_usbLandsAt += late;
            m_usbBusyUntil += late;
            if (m_reflowAt >= m_time - 0.1f)
                m_reflowAt = m_time + 0.001f;
        } else {
            m_usbHoldUntil = -1.f;
        }
    }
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
        // Only the ones on screen fall; the rest are already there when the
        // row moves on to them.
        nxui::Rect r;
        float chosen = 0.f;
        if (layout::cardRect(i, static_cast<float>(first), r, chosen))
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
    m_usbHoldUntil = m_time + kIconWait;
    m_usbBusyUntil = m_usbLandsAt + 0.1f;
}

bool CardsHomeActivity::usbCardRect(std::uint64_t id, nxui::Rect& r) const {
    for (const auto& d : m_usbDrop) {
        if (d.id != id)
            continue;
        const float t = (m_time - d.at) / kDropTime;
        if (t <= 0.f)
            return false;
        if (t < 1.f)
            r.y -= (r.y + r.height + 30.f) * (1.f - settle(t));
        return true;
    }
    return false; // waiting for its turn
}

void CardsHomeActivity::drawUsbLeaving(nxui::Renderer& ren) {
    std::erase_if(m_usbGhosts, [this](const UsbGhost& g) { return m_time - g.at >= kLeaveTime; });
    if (m_libraryOpen)
        return;
    for (const auto& g : m_usbGhosts) {
        // Gathers speed gently, the first ones ahead.
        const float t = std::clamp((m_time - g.at) / kLeaveTime, 0.f, 1.f);
        nxui::Rect r = g.rect;
        r.y -= (r.y + r.height + 30.f) * t * t * (0.4f + 0.6f * t);
        ren.drawRoundedRect({r.x - 2.f, r.y + 4.f, r.width + 4.f, r.height + 4.f}, {0.f, 0.f, 0.f, 0.3f},
                            layout::kCardRadius + 2.f);
        const nxui::Texture* icon = m_catalog.parkedIcon(g.id);
        if (icon && icon->valid())
            ren.drawTextureRounded(icon, r, layout::kCardRadius, CardsChrome::kWhite);
        else
            ren.drawRoundedRect(r, {0.20f, 0.23f, 0.31f, 0.88f}, layout::kCardRadius);
    }
}

// ── From the console to the drive, and letting go of it ─────────────────────
// The daemon does both (cart_install.cpp there) and says in drive.txt whether
// there is a drive that can take a game.
namespace {
constexpr const char* kDriveFile = "sdmc:/config/OmniLaunch/cart_install/drive.txt";
constexpr const char* kEjectFile = "sdmc:/config/OmniLaunch/cart_install/eject.txt";
constexpr const char* kRequestFile = "sdmc:/config/OmniLaunch/cart_install/request.txt";
constexpr float kEjectTimeout = 45.f; // a hard drive takes a while to stop
} // namespace

CardsHomeActivity::UsbDrive CardsHomeActivity::usbDrive() {
    UsbDrive d;
    if (FILE* f = std::fopen(kDriveFile, "r")) {
        if (std::fscanf(f, "%d %lld %lld", &d.count, &d.free, &d.size) != 3)
            d = {};
        std::fclose(f);
    }
    return d;
}

void CardsHomeActivity::askMoveToUsb(std::uint64_t titleId, const std::string& title) {
    auto& i18n = nxui::I18n::instance();
    if (cartInstallActive()) {
        showToast(i18n.tr("cards.install_busy", "A game is already being installed"));
        return;
    }
    if (!m_userSelect)
        return;
    char free[48];
    std::snprintf(free, sizeof(free), "%.1f GB", static_cast<double>(usbDrive().free) / (1024.0 * 1024.0 * 1024.0));
    m_audio.playSfx(Sfx::ModalShow);
    std::vector<OverlayDialog::ButtonDef> options;
    options.push_back({i18n.tr("button.cancel", "Cancel"), []() {}, true});
    options.push_back({i18n.tr("cards.usb_move_go", "Copy"), [this, titleId, title]() {
        requestDaemonCopy(titleId, title, 0, 2);
    }, true});
    m_userSelect->show(i18n.tr("cards.usb_move_opt", "Move to the USB drive"),
                       title + "\n\n" +
                           i18n.tr("cards.usb_move_body", "It is copied and checked in the background. Do not unplug the drive. "
                                                          "When it ends you choose whether to delete it from the console.") +
                           "\n\n" + i18n.tr("cards.usb_free", "Free on the drive") + ": " + free,
                       std::move(options), 1, {});
    focusManager().setFocus(m_userSelect.get());
}

// The copy is on the drive and was read back: only now can the console's go.
void CardsHomeActivity::askRemoveFromConsole(std::uint64_t titleId, const std::string& title) {
    if (!m_userSelect)
        return;
    auto& i18n = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ConfirmPositive);
    std::vector<OverlayDialog::ButtonDef> options;
    options.push_back({i18n.tr("cards.usb_keep_both", "Keep it here too"), []() {}, true});
    options.push_back({i18n.tr("cards.usb_free_console", "Delete from the console"), [this, titleId, title]() {
#ifdef SWITCHU_MENU
        if (isRunningCard(titleId)) {
            showToast(nxui::I18n::instance().tr("cards.usb_close_first", "Close the game first"));
            return;
        }
#endif
        requestDaemonCopy(titleId, title, 0, 3);
    }, true});
    m_userSelect->show(i18n.tr("cards.usb_on_drive", "It is on the USB drive"),
                       title + "\n\n" +
                           i18n.tr("cards.usb_on_drive_body", "The copy was checked and is complete. Delete it from the console to free its space? "
                                                              "Your saved games stay."),
                       std::move(options), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::ejectUsb() {
    auto& i18n = nxui::I18n::instance();
    if (cartInstallActive()) {
        showToast(i18n.tr("cards.usb_eject_copying", "Wait until the copy ends"), "usb");
        return;
    }
    if (m_ejectAskedAt >= 0.f)
        return;
    std::remove(kEjectFile);
    FILE* f = std::fopen(kRequestFile, "w");
    if (!f)
        return;
    std::fputs("0 0 4\n", f);
    std::fclose(f);
    m_ejectAskedAt = m_ejectPolledAt = m_time;
    m_audio.playSfx(Sfx::ConfirmPositive);
    showToast(i18n.tr("cards.usb_ejecting", "Ejecting the USB drive..."), "usb");
}

void CardsHomeActivity::pollEjectUsb() {
    if (m_ejectAskedAt < 0.f || m_time - m_ejectPolledAt < 0.3f)
        return;
    m_ejectPolledAt = m_time;
    char said[16] = {};
    if (FILE* f = std::fopen(kEjectFile, "r")) {
        if (std::fscanf(f, "%15s", said) != 1)
            said[0] = 0;
        std::fclose(f);
    }
    if (!said[0] && m_time - m_ejectAskedAt < kEjectTimeout)
        return;
    m_ejectAskedAt = -1.f;
    std::remove(kEjectFile);
    auto& i18n = nxui::I18n::instance();
    DebugLog::log("[usb] eject: %s", said[0] ? said : "no answer");
    if (!std::strcmp(said, "ok"))
        showToast(i18n.tr("cards.usb_ejected", "You can unplug the USB drive now"), "usb");
    else if (!std::strcmp(said, "busy"))
        showToast(i18n.tr("cards.usb_eject_busy", "Close the game that is open from the drive first"), "usb");
    else if (!std::strcmp(said, "none"))
        showToast(i18n.tr("cards.usb_not_there", "The USB drive is not connected."), "usb");
    else
        showToast(i18n.tr("cards.usb_eject_failed", "The drive could not be ejected. Turn the console off before unplugging it"), "usb");
}

} // namespace cards
