// CardsHomeActivity: the last game, and game cards that come in and go out.
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "localsend/LocalSendServer.hpp"
#include "usb/Mtp.hpp"
#include "core/SysClk.hpp"
#include "core/NsService.hpp"
#include "bluetooth/BluetoothManager.hpp"
#include "cards/CardsPages.hpp"
#include "video/VideoPlayer.hpp"
#include "core/DebugLog.hpp"
#include "core/FrameProbe.hpp"
#include "core/PlayTime.hpp"
#include "home/HomeCore.hpp"
#include "cards/CardsLayout.hpp"
#include "widgets/BatteryIcon.hpp"
#include "home/HomeFrontend.hpp"
#include "themeshop/ThemeHttp.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/ProgressDialog.hpp"
#include "launcher/HekateReboot.hpp"
#ifdef SWITCHU_MENU
#include "smi_commands.hpp"
#endif
#include <sys/stat.h>
#include <cstring>
#include <nxui/Application.hpp>
#include <algorithm>
#include <cmath>
#include <switch.h>
#include <sys/statvfs.h>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace cards {

bool CardsHomeActivity::atLastGame() const {
#ifdef SWITCHU_MENU
    // Something open (a game, an app, the TV, a ROM): "there" is its card,
    // on whichever page it lives (OmniLaunch-Mod).
    if (const std::uint64_t rid = runningCardId(); rid != 0)
        return !m_topZone && !m_panelZone && m_selected >= 0 && m_selected < m_catalog.count() &&
               m_catalog.at(m_selected).app.titleId == rid;
#endif
    // Nothing open: "there" is the first card of the page you are on (the
    // last one used there).
    return !m_libraryOpen && m_selected == 0 && !m_topZone && !m_panelZone;
}

void CardsHomeActivity::goToLastGame() {
#ifdef SWITCHU_MENU
    if (const std::uint64_t rid = runningCardId(); rid != 0) {
        // HOME goes to the card of what is open, on its own page; pressed
        // again there, it goes back into that game.
        const auto& cards = m_core.config().cards;
        if (m_catalog.loading()) { // the list is still coming, and it goes there by itself
            m_waitRelease = true;
            return;
        }
        int idx = m_catalog.indexOf(rid);
        if (idx < 0) {
            std::vector<int> where;
            if (const int mp = cards.movedPage(rid); mp >= 0) where.push_back(mp);
            if (rid == pages::systemId(pages::SystemTile::LiveTv) || cards.isMedia(rid))
                where.push_back(AppConfig::CardsPrefs::kMedia);
            if (vita::isId(rid)) where.push_back(AppConfig::CardsPrefs::kPsVita);
            if (retro::isRomId(rid)) {
                const int rp = retro::pageOfRomPath(retro::romPathOf(rid));
                if (rp >= 0) where.push_back(rp);
            }
            if (pages::isHomebrewId(rid)) {
                const int pp = retro::portPage(m_core.launcher().runningHomebrew());
                if (pp >= 0) where.push_back(pp);
                const std::string runningPath = m_core.launcher().runningHomebrew();
                const std::string& romsBase = m_core.config().romsBasePath;
                if (pages::isThreeDsPath(runningPath, romsBase))
                    where.push_back(AppConfig::CardsPrefs::k3ds);
                else if (pages::isPsVitaPath(runningPath, romsBase) ||
                         pages::isPsVitaName(std::filesystem::path(runningPath).stem().string()))
                    where.push_back(AppConfig::CardsPrefs::kPsVita);
                where.push_back(AppConfig::CardsPrefs::kHomebrew);
            }
            if (!pages::isHomebrewId(rid) && !retro::isRomId(rid))
                for (const auto& app : m_catalog.all())
                    if (app.titleId == rid && pages::isPsVitaTitle(rid, app.title, app.englishTitle)) {
                        where.push_back(AppConfig::CardsPrefs::kPsVita);
                        break;
                    }
            where.push_back(pages::isForwarderId(rid) && !pages::isHomebrewId(rid) ? AppConfig::CardsPrefs::kHomebrew
                                                                                     : AppConfig::CardsPrefs::kGames);
            for (int p : where) {
                if (cards.pageHidden(p)) continue;
                if (m_libraryOpen) closeLibrary();
                if (p != m_page) goToPage(p, -1);
                idx = findCard(rid);
                if (idx >= 0) break;
            }
        }
        m_topZone = false;
        m_panelZone = false;
        if (idx >= 0) {
            if (m_selected != idx) {
                m_selected = idx;
                m_detailChangedAt = m_time;
            }
        } else {
            m_deferredPageFocus = rid; // its page is still filling in
        }
        m_audio.playSfx(Sfx::Navigate);
        m_waitRelease = true;
        return;
    }
#endif
    // Nothing open: the first card of this page (OmniLaunch-Mod: the page
    // stays; before, HOME always went back to the Games page).
    if (m_libraryOpen)
        closeLibrary();
    m_topZone = false;
    m_panelZone = false;
    if (m_catalog.count() > 0 && m_selected != 0) {
        m_selected = 0;
        m_detailChangedAt = m_time;
    }
    m_audio.playSfx(Sfx::Navigate);
    m_waitRelease = true;
}

// A game card just went in (OmniLaunch-Mod): HOME shows it at once.
void CardsHomeActivity::focusInsertedGameCard() {
    if (!m_gameCardFocus || m_lock.isLocked() || m_launching || m_leaving || m_catalog.loading())
        return;
    if (overlayActive() || m_sheet.isOpen() || m_musicSheet.isOpen() || m_newsSheet.isOpen() || m_moving)
        return;
    const std::uint64_t id = m_gameCardFocus;
    m_gameCardFocus = 0;
    if (m_libraryOpen)
        closeLibrary();
    if (m_page != AppConfig::CardsPrefs::kGames)
        goToPage(AppConfig::CardsPrefs::kGames, -1);
    m_topZone = false;
    m_panelZone = false;
    const int index = findCard(id); // in the library when it is not a recent one
    if (index < 0)
        return;
    m_selected = index;
    m_detailChangedAt = m_time;
    DebugLog::log("[cards] game card inserted: %016llX", static_cast<unsigned long long>(id));
}

// Inserted game cards now, against the last look: a new one is focused.
void CardsHomeActivity::beginReflow(const std::vector<std::uint64_t>& before) {
    const auto after = m_catalog.pageIds();
    if (after == before || before.empty())
        return;
    m_reflowOff.clear();
    m_reflowNew.clear();
    m_reflowShift = 0.f;
    m_reflowGrow = 0;
    for (std::size_t i = 0; i < after.size(); ++i) {
        const auto it = std::find(before.begin(), before.end(), after[i]);
        if (it == before.end())
            m_reflowNew.push_back(after[i]);
        else if (static_cast<std::size_t>(it - before.begin()) != i)
            m_reflowOff[after[i]] = static_cast<float>(it - before.begin()) - static_cast<float>(i);
    }
    m_reflowAt = m_time;
}

void CardsHomeActivity::trackGameCards(bool firstLoad) {
    std::vector<std::uint64_t> now;
    for (const auto& a : m_catalog.all())
        if (a.isGameCardInserted())
            now.push_back(a.titleId);
    bool bumped = false;
    if (!firstLoad)
        for (auto id : now)
            if (std::find(m_insertedCards.begin(), m_insertedCards.end(), id) == m_insertedCards.end()) {
                m_gameCardFocus = id;
                m_cardSeats[id] = CardSeat{false, 0.f, -10.f}; // also the first time it is seen: it comes in
                // Put in again: its pictures may be gone since (deleted with
                // the game); allow another automatic try.
                m_autoArtTried.erase(std::remove(m_autoArtTried.begin(), m_autoArtTried.end(), id),
                                     m_autoArtTried.end());
                // Put in the slot: it takes the first place once, as if just
                // played; later games push it along like any other.
                auto& config = m_core.config();
                config.noteOpened(id, config.nextLastOpenedAt());
                bumped = true;
            }
    // Taken out: one sound, also for a card with several games. Not when the
    // copy of that card just ended, which changes its record.
    const bool out = !firstLoad && std::any_of(m_insertedCards.begin(), m_insertedCards.end(), [&now](std::uint64_t id) {
        return std::find(now.begin(), now.end(), id) == now.end();
    });
    if (out || m_gameCardFocus)
        for (const auto& a : m_catalog.all())
            if (a.isGameCard())
                DebugLog::log("[cards] game card %016llX flags=%08X in=%d opens=%d", static_cast<unsigned long long>(a.titleId),
                              a.viewFlags, a.isGameCardInserted(), a.canLaunch());
    const bool pulled = out && !cartInstallActive() && m_time - m_cartInstalledAt > 15.f;
    if (pulled) // it springs out of its tile, with the sound
        for (auto id : m_insertedCards)
            if (std::find(now.begin(), now.end(), id) == now.end()) {
                startEject(id);
                break;
            }
    if (pulled && m_time - m_usbLeftSoundAt > 3.f &&
        !m_lock.isLocked() && !m_launching && !m_leaving) {
        m_usbLeftSoundAt = m_time;
        playCartSound(false);
    }
    // Any game card with no pictures yet (put in now, or while the menu was
    // closed): fetched quietly, a small bar under its card shows it.
    for (auto id : now)
        queueAutoArt(id);
    m_insertedCards = std::move(now);
    if (bumped) {
        m_configSaveDirty = true;
        if (m_page == AppConfig::CardsPrefs::kGames && !m_libraryOpen)
            m_catalog.rebuild(m_core.config());
    }
}

// A game card pulled out (3.1), as from the console's own slot: a push in, the
// spring lets it go, it stands half out for a moment and is taken away.
void CardsHomeActivity::startEject(std::uint64_t id) {
    if (!m_core.config().cards.motion || (m_eject.id == id && m_calm - m_eject.at < 3.f))
        return;
    m_eject = {};
    m_eject.id = id;
    m_eject.at = m_calm;
    DebugLog::log("[cards] game card out: %016llX, in the row %d", static_cast<unsigned long long>(id), m_catalog.indexOf(id));
}

void CardsHomeActivity::drawEject(nxui::Renderer& ren) {
    constexpr float kPush = 0.12f, kPop = 0.50f, kRest = 0.92f, kEnd = 1.40f;
    if (m_eject.id == 0)
        return;
    const float s = m_calm - m_eject.at;
    if (s >= kEnd) {
        m_eject.id = 0;
        return;
    }
    if (s < kPush)
        return;
    // From the top edge of its tile, if that is on screen now; else the bottom of the screen.
    const bool seen = m_eject.tileAt == m_time && m_eject.tile.x > -20.f && m_eject.tile.right() < 1300.f;
    const float side = seen ? std::clamp(m_eject.tile.width, 100.f, 170.f) : 170.f;
    const float cx = seen ? m_eject.tile.x + m_eject.tile.width * 0.5f : 1140.f;
    const float slot = seen ? m_eject.tile.y + 1.f : 720.f;
    const float w = side * 0.74f, h = w * 1.20f;
    const float out = std::min(0.74f, (slot - 14.f) / h); // whole on screen while it stands there
    float up = out, ink = 1.f;
    if (s < kPop) {
        up = out * nxui::Easing::outBack((s - kPush) / (kPop - kPush));
    } else if (s > kRest) {
        const float t = (s - kRest) / (kEnd - kRest);
        up = out + 1.5f * t * t;
        ink = 1.f - t * t;
    }
    const nxui::Rect body{cx - w * 0.5f, slot - h * up, w, h};
    ren.pushClipRect({0.f, 0.f, 1280.f, slot}); // the rest is still inside
    ren.drawRoundedRect({body.x - 3.f, body.y + 4.f, body.width + 6.f, body.height + 4.f}, {0.f, 0.f, 0.f, 0.34f * ink}, w * 0.10f);
    ren.drawRoundedRect(body, {0.17f, 0.18f, 0.21f, ink}, w * 0.085f);
    ren.drawRoundedRectOutline(body, {1.f, 1.f, 1.f, 0.28f * ink}, w * 0.085f, 1.5f);
    // The grip at its top, and the label: the game's own icon.
    for (int k = 0; k < 3; ++k)
        ren.drawRoundedRect({cx - w * 0.16f, body.y + h * (0.030f + 0.028f * static_cast<float>(k)), w * 0.32f, 1.5f}, {1.f, 1.f, 1.f, 0.22f * ink}, 0.7f);
    const float label = w * 0.88f;
    const nxui::Rect art{cx - label * 0.5f, body.y + h * 0.125f, label, label};
    const int at = m_catalog.indexOf(m_eject.id);
    const nxui::Texture* icon = at >= 0 && m_catalog.at(at).icon ? m_catalog.at(at).icon.get() : m_catalog.parkedIcon(m_eject.id);
    if (icon && icon->valid()) {
        ren.drawTextureRounded(icon, art, w * 0.05f, CardsChrome::kWhite.withAlpha(ink));
    } else {
        ren.drawRoundedRect(art, {0.30f, 0.33f, 0.42f, ink}, w * 0.05f);
        m_chrome.icon(ren, "gamecard", art.x + label * 0.5f, art.y + label * 0.5f, label * 0.5f, CardsChrome::kWhite.withAlpha(ink));
    }
    // Dark where it goes into the slot, while it is still in it.
    if (body.bottom() > slot)
        ren.drawGradientRect({body.x, slot - 14.f, body.width, 14.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.55f * ink});
    ren.popClipRect();
    // The slot lights up as the spring lets go.
    if (const float k = (s - kPush) / 0.55f; k < 1.f) {
        const float half = w * (0.42f + 0.34f * nxui::Easing::outCubic(k)), a = (1.f - k) * (1.f - k);
        const float y = std::min(slot, 718.f);
        ren.drawRoundedRect({cx - half, y - 2.f, half * 2.f, 4.f}, {1.f, 1.f, 1.f, 0.95f * a}, 2.f);
        ren.drawRoundedRect({cx - half - 6.f, y - 7.f, half * 2.f + 12.f, 14.f}, {1.f, 1.f, 1.f, 0.22f * a}, 7.f);
    }
}

} // namespace cards
