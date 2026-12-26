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
        int idx = m_catalog.indexOf(rid);
        if (idx < 0) {
            std::vector<int> where;
            if (const int mp = cards.movedPage(rid); mp >= 0) where.push_back(mp);
            if (rid == pages::systemId(pages::SystemTile::LiveTv) || cards.isMedia(rid))
                where.push_back(AppConfig::CardsPrefs::kMedia);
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
    if (pulled) // it pops out of its tile, with the sound (2.9)
        for (auto id : m_insertedCards)
            if (std::find(now.begin(), now.end(), id) == now.end())
                m_cardSeats.try_emplace(id, CardSeat{true, 1.f, -10.f}).first->second.outAt = m_calm;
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

} // namespace cards
