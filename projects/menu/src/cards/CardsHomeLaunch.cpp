// CardsHomeActivity, opening, resuming and closing games, homebrew and ROMs.

#include "cards/CardsHomeActivity.hpp"
#include "cards/RetroSystems.hpp"
#include "core/PrismaFolder.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#ifdef SWITCHU_MENU
#include <switchu/title_footprint.hpp>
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

namespace {
constexpr const char* kOnlineArgs = "sdmc:/config/OmniLaunch/retroarch_online.txt"; // read by projects/loader
constexpr const char* kRunningRomFile = "sdmc:/config/OmniLaunch/running_rom.txt";

#ifdef SWITCHU_MENU
// Same 32-hex-digit form Classic stores (WiiUMenuApp.cpp hexToAccountUid).
bool parseAccountUid(const std::string& s, AccountUid& out) {
    if (s.size() != 32)
        return false;
    for (int half = 0; half < 2; ++half) {
        u64 v = 0;
        for (int i = 0; i < 16; ++i) {
            const char ch = s[static_cast<std::size_t>(half * 16 + i)];
            int n = -1;
            if (ch >= '0' && ch <= '9') n = ch - '0';
            else if (ch >= 'a' && ch <= 'f') n = ch - 'a' + 10;
            else if (ch >= 'A' && ch <= 'F') n = ch - 'A' + 10;
            if (n < 0)
                return false;
            v = (v << 4) | static_cast<u64>(n);
        }
        out.uid[half] = v;
    }
    return accountUidIsValid(&out);
}
#endif

inline nxui::Rect lerpRect(const nxui::Rect& a, const nxui::Rect& b, float t) {
    return {
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.width + (b.width - a.width) * t,
        a.height + (b.height - a.height) * t,
    };
}
} // namespace

// Back at once from a game that lives on the external drive: it did not open.
// Nexus USB offers no way to ask whether the drive is there, so this goes by
// what happened instead of warning beforehand (and being wrong).
void CardsHomeActivity::noticeUsbDrive() {
#ifdef SWITCHU_MENU
    const auto why = m_core.transitionReason();
    const bool failed = why == switchu::smi::MenuTransitionReason::LaunchFailure;
    if (!m_returnOrigin.valid || (!failed && why != switchu::smi::MenuTransitionReason::ApplicationFinished))
        return;
    const int i = m_catalog.indexOf(m_returnOrigin.focusId);
    if (i < 0 || !m_catalog.at(i).app.isUsbGame())
        return;
    if (!failed) {
        // The file was written as the game was opened.
        struct stat st{};
        if (::stat("sdmc:/config/OmniLaunch/return_view.txt", &st) != 0)
            return;
        const double ago = std::difftime(std::time(nullptr), st.st_mtime);
        if (ago < 0.0 || ago > 15.0)
            return;
    }
    DebugLog::log("[usb] title %016llX came straight back (failed=%d)",
                  static_cast<unsigned long long>(m_returnOrigin.focusId), failed ? 1 : 0);
    showToast(nxui::I18n::instance().tr("cards.usb_not_opened", "The game could not be opened. Check the external storage"),
              "usb");
#endif
}

void CardsHomeActivity::activateSelected() {
    if (m_selected < 0 || m_selected >= m_catalog.count())
        return;
    if (m_catalog.at(m_selected).app.titleId == pages::libraryId()) {
        openLibrary();
        return;
    }
#ifdef SWITCHU_MENU
    if (openGift(m_catalog.at(m_selected).app.titleId))
        return; // first the ribbon comes off
#endif
    if (m_catalog.at(m_selected).system) {
        const std::uint64_t id = m_catalog.at(m_selected).app.titleId;
        noteUse(id);
        openSystemTile(id);
        return;
    }
    launchTitle(m_catalog.at(m_selected));
}

// Last use of a tile or homebrew (OmniLaunch-Mod): its page puts the last one
// used first the next time it is built (not under the cursor right now).
void CardsHomeActivity::noteUse(std::uint64_t id) {
    if (id == 0 || id == pages::libraryId())
        return;
    auto& config = m_core.config();
    config.noteOpened(id, config.nextLastOpenedAt());
    saveConfig("last used");
}

// Live TV (OmniLaunch-Mod): the menu has no video player of its own, so the
// tile opens an IPTV homebrew that is on the SD card (TsVitch, which comes
// with a list of free channels, or IPTV Player). Without one it says how to
// get it.
void CardsHomeActivity::openLiveTv() {
    static const char* kPlayers[] = {
        "sdmc:/switch/PrismaTV/PrismaTV.nro", // Prisma TV first (OmniLaunch-Mod)
        "sdmc:/switch/PrismaTV.nro",
        "sdmc:/switch/tsvitch.nro",
        "sdmc:/switch/tsvitch/tsvitch.nro",
        "sdmc:/switch/IptvPlayerSwitch.nro",
        "sdmc:/switch/IptvPlayerSwitch/IptvPlayerSwitch.nro",
    };
    std::string found;
    for (const char* p : kPlayers) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(p, ec)) { found = p; break; }
    }
    auto& t = nxui::I18n::instance();
    if (found.empty()) {
        if (!m_userSelect)
            return;
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(t.tr("cards.tv_missing_title", "Player not installed"),
                           t.tr("cards.tv_missing_body",
                                "Copy tsvitch.nro to the switch folder of the micro SD card."),
                           {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
#ifdef SWITCHU_MENU
    // The TV player left open behind HOME: straight back into it.
    if (m_core.launcher().suspendedTitleId() != 0) {
        std::string running = m_core.launcher().runningHomebrew();
        auto low = [](std::string v) {
            for (auto& ch : v) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return v;
        };
        if (!running.empty() && low(running) == low(found)) {
            resumeSuspended();
            return;
        }
        showSuspendedCloseDialog([this]() { openLiveTv(); },
                                 nxui::I18n::instance().tr("cards.tile_tv", "Live TV"));
        return;
    }
    startLaunchHomebrew(found);
#endif
}

void CardsHomeActivity::startLaunchHomebrew(const std::string& path) {
    if (m_launching || m_leaving)
        return;
    if ((retro::isCachalote(path) || retro::isToronja(path)) && m_leaveRomPath.empty()) { // alone, with its own list: no card of ours is what it has open
        std::error_code ec;
        std::filesystem::remove(kRunningRomFile, ec);
        retro::isToronja(path) ? retro::tellToronja() : retro::tellCachalote();
    }
    m_leaveHomebrewPath = path;
    m_leaving = true;
    m_leaveIsResume = false;
    m_leaveT = 0.f;
    m_leaveIndex = m_selected;
    m_leaveTitleId = (m_selected >= 0 && m_selected < m_catalog.count())
                         ? m_catalog.at(m_selected).app.titleId
                         : 0;
    m_leaveUid = {};
    m_leaveDur = m_core.config().cardsLaunchStyle == 1 ? 0.90f : 1.4f; // PS5 style: the art stays up longer
    playStartSound();
    m_returnSettled = false;
}

// The tab's own sound (Prisma HOME/Sonidos/Inicio): the art stays on screen
// until it ends, 10 seconds at most; A or B goes on at once. Without one, as
// always.
void CardsHomeActivity::playStartSound() {
    m_leaveHold = 0.f;
    if (m_time < m_bootSoundUntil) { m_bootSoundUntil = -1.f; m_audio.fadeOutStart(250); }
    const float length = m_audioStarted && m_startSoundPage == m_page ? m_audio.playStart(m_core.config().sfxVolume) : 0.f;
    m_leaveSound = length > 0.f;
    if (!m_leaveSound) {
        m_audio.playSfx(Sfx::LaunchGame);
        return;
    }
    m_leaveHold = std::clamp(length - m_leaveDur * 0.85f, 0.f, 10.f);
    DebugLog::log("[launch] tab %d, its sound: %.1f s", m_page, static_cast<double>(length));
}

// Decoded beforehand, off this thread: it has to sound the moment a game opens.
void CardsHomeActivity::watchStartSound() {
    if (!m_audioStarted || m_leaving || m_launching || m_startSoundPage == m_page || m_time < 1.f || !m_core.threadPool().acceptingTasks())
        return;
    const int page = m_startSoundPage = m_page;
    const unsigned ticket = m_audio.startSoundTicket();
    try {
        (void)m_core.threadPool().submit([&audio = m_audio, ticket, page]() {
            try {
                audio.loadStart(ticket, prisma::startSound(page));
            } catch (...) {}
        });
    } catch (...) {
        // Pool shutting down: no sound this time.
    }
}

// A ROM (OmniLaunch-Mod): its system's RetroArch core opens straight into it.
// A ROM whose file the console lists but does not find: its name has a letter
// it cannot read, and RetroArch or the other console would not find it either.
bool CardsHomeActivity::sayBadName(const CardEntry& card) {
    std::error_code ec;
    if (!card.isRom || std::filesystem::exists(card.romPath, ec) || !m_userSelect)
        return false;
    auto& t = nxui::I18n::instance();
    DebugLog::log("[roms] not there: %s", card.romPath.c_str());
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("cards.bad_name_title", "The file cannot be opened"),
                       t.tr("cards.bad_name_body", "It is not on the micro SD card, or its name has a letter the console cannot read. "
                                                   "Rename it on a computer, without accents or ñ:") +
                           "\n" + std::filesystem::path(card.romPath).filename().string(),
                       {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
    focusManager().setFocus(m_userSelect.get());
    return true;
}

// `online`: into a room (CardsOnlinePlay.cpp), with that room's emulator.
void CardsHomeActivity::launchRom(const CardEntry& card, const online::Start* online) {
    const retro::System* sys = retro::byPage(card.romPage);
    if (!sys)
        return;
    const std::string core = online ? online->core : retro::coreFor(*sys, card.romPath);
    auto& t = nxui::I18n::instance();
    if (core.empty()) { // the first game of its kind: the emulator is offered
        const retro::Wanted want = retro::wantedCore(*sys, card.romPath);
        if (!want.file.empty()) offerEmulator(card.app.titleId, retro::pageName(card.romPage), want.file);
        return;
    }
#ifdef SWITCHU_MENU
    if (isRunningCard(card.app.titleId)) { // this game, left open: back into it
        resumeSuspended();
        return;
    }
    if (m_core.launcher().suspendedTitleId() != 0) {
        showSuspendedCloseDialog(
            [this, id = card.app.titleId, path = card.romPath, room = online ? std::optional<online::Start>(*online) : std::nullopt]() {
                if (room) {
                    launchOnlineRom(id, path, *room);
                    return;
                }
                const int i = m_catalog.indexOf(id);
                if (i < 0) return;
                m_selected = i;
                launchTitle(m_catalog.at(i));
            },
            card.app.title);
        return;
    }
    if (m_launching || m_leaving)
        return;
    if (sayBadName(card))
        return;
    // RetroArch saves the game when HOME closes it, and loads it back the next
    // time (the loader appends this to its settings). OmniLaunch-Mod.
    // It also writes what it does to a file, one per start (retroarch.log in
    // that folder): "Failed to load content" says nothing about why.
    std::error_code logEc;
    std::filesystem::create_directories("sdmc:/config/OmniLaunch/retroarch", logEc);
    if (FILE* f = std::fopen("sdmc:/config/OmniLaunch/retroarch_resume.cfg", "w")) {
        // A room brings its own: each setting only once, RetroArch does not
        // say which of two it takes.
        std::fputs(online ? online->settings.c_str()
                          : "savestate_auto_save = \"true\"\nsavestate_auto_load = \"true\"\n", f);
        std::fputs("log_verbosity = \"true\"\nlog_to_file = \"true\"\nlog_to_file_timestamp = \"false\"\n"
                   "log_dir = \"/config/OmniLaunch/retroarch\"\nfrontend_log_level = \"1\"\nlibretro_log_level = \"1\"\n", f);
        std::fclose(f);
    }
    // For the loader, which reads it once and removes it.
    std::filesystem::remove(kOnlineArgs, logEc);
    if (online) {
        forgetGift(card.app.titleId);
        bool written = false;
        if (FILE* f = std::fopen(kOnlineArgs, "w")) {
            written = std::fputs(online->args.c_str(), f) >= 0;
            written = std::fclose(f) == 0 && written;
        }
        if (!written) {
            // Without it the ROM would open alone, as if nothing was wrong.
            std::filesystem::remove(kOnlineArgs, logEc);
            showToast(t.tr("launcher.launch_failed_title", "Could not open the software"));
            return;
        }
        DebugLog::log("[online] %s, core %s", online->args.rfind("--host", 0) == 0 ? "new room" : "joining", core.c_str());
    }
    if (retro::isCachalote(core)) retro::tellCachalote();
    if (retro::isToronja(core)) retro::tellToronja();
    m_leaveRomPath = card.romPath;
    startLaunchHomebrew(core);
    if (!m_leaving) {
        m_leaveRomPath.clear();
        return;
    }
    // Which ROM the core has open: its card glows and resumes it after HOME.
    if (FILE* f = std::fopen(kRunningRomFile, "w")) {
        std::fputs(card.romPath.c_str(), f);
        std::fclose(f);
    }
#endif
}

void CardsHomeActivity::launchTitle(const CardEntry& card) {
#ifdef SWITCHU_MENU
    forgetGift(card.app.titleId); // opened some other way
#endif
    if (card.isRom) {
        launchRom(card);
        return;
    }
#ifdef SWITCHU_MENU
    if (card.isVita) {
        launchVita(card);
        return;
    }
    if (card.app.titleId == m_catalog.vistaIcon() && m_core.launcher().suspendedTitleId() == 0)
        restoreVista(); // its own menu, not the last game
#endif
#ifdef SWITCHU_MENU
    if ((transferOnCard(card.app.titleId) && m_transfer.way == "receive") || m_catalog.incoming() == card.app.titleId) {
        showToast(nxui::I18n::instance().tr("cards.receive_wait", "The game is still arriving"), "download");
        return;
    }
#endif
    if (cartInstallActive() && m_cartInstall.id == card.app.titleId) {
        // Not while it is being copied from the game card (OmniLaunch-Mod):
        // both would read the card at once, and the game's record changes
        // at the end of the copy.
        showToast(nxui::I18n::instance().tr("cards.install_wait",
                                            "Installation in progress"));
        return;
    }
    if (card.needsDownload) {
        // Media app not on the SD card (TikTok, BrowseNX, as CardsNX).
        startAppFetch(card);
        return;
    }
    if (card.isHomebrew) {
#ifdef SWITCHU_MENU
        if (isRunningCard(card.app.titleId)) {
            // This homebrew is the one left open in its host game: go back to it.
            resumeSuspended();
            return;
        }
        if (m_core.launcher().suspendedTitleId() != 0) {
            showSuspendedCloseDialog(
            [this, id = card.app.titleId]() {
                const int i = m_catalog.indexOf(id);
                if (i < 0) return;
                m_selected = i;
                launchTitle(m_catalog.at(i));
            },
            card.app.title);
            return;
        }
        startLaunchHomebrew(card.homebrewPath);
#endif
        return;
    }
    launchEntry(card.app);
}

// An installed title.
void CardsHomeActivity::launchEntry(const AppEntry& entry) {
#ifdef SWITCHU_MENU
    if (isRunningCard(entry.titleId)) {
        resumeSuspended();
        return;
    }
    if (!entry.isLaunchable()) {
        m_audio.playSfx(Sfx::ModalShow);
        DebugLog::log("[cards] title %016llX not launchable (flags=%08X)",
                      static_cast<unsigned long long>(entry.titleId), entry.viewFlags);
        return;
    }
    if (m_core.launcher().suspendedTitleId() != 0) {
        // Another game is suspended; the stock HOME asks to close it first.
        DebugLog::log("[cards] launch: another title is suspended, asking to close it");
        showSuspendedCloseDialog(
            [this, id = entry.titleId]() {
                const int i = m_catalog.indexOf(id);
                if (i < 0) return;
                m_selected = i;
                launchTitle(m_catalog.at(i));
            },
            entry.title);
        return;
    }

    const std::uint64_t titleId = entry.titleId;
    if (entry.startupUserKnown && entry.startupUserAccount == 0) {
        startLaunch(titleId, AccountUid{});
        return;
    }
    // HomeNX D4: "Perguntar quem vai jogar" (cardsAskUser).
    if (m_core.config().cardsAskUser && m_userSelect) {
        s32 userCount = 0;
        AccountUid uids[8] = {};
        if (R_SUCCEEDED(accountListAllUsers(uids, 8, &userCount)) && userCount > 1) {
            if (m_userSelect->loadUsers(app().gpu(), app().renderer()))
                m_audio.playSfx(Sfx::ModalShow);
            m_userSelect->showUserSelect([this, titleId](AccountUid uid) { startLaunch(titleId, uid); });
            focusManager().setFocus(m_userSelect.get());
            return;
        }
    }
    if (m_core.config().defaultProfileEnabled) {
        AccountUid defaultUid{};
        if (parseAccountUid(m_core.config().defaultProfileUid, defaultUid)) {
            startLaunch(titleId, defaultUid);
            return;
        }
    }
    // Ask who's playing is off: start as the HOME user (the avatar in the
    // top bar: last opened account, else the first), as HomeNX does.
    if (!m_core.config().cardsAskUser) {
        AccountUid homeUid{};
        if (R_FAILED(accountGetLastOpenedUser(&homeUid)) || !accountUidIsValid(&homeUid)) {
            AccountUid uids[8]{};
            s32 count = 0;
            if (R_SUCCEEDED(accountListAllUsers(uids, 8, &count)) && count > 0)
                homeUid = uids[0];
        }
        if (accountUidIsValid(&homeUid)) {
            startLaunch(titleId, homeUid);
            return;
        }
    }
    AccountUid silentUid{};
    const bool networkRequired = entry.startupUserAccount == 2;
    if (R_SUCCEEDED(accountTrySelectUserWithoutInteraction(&silentUid, networkRequired)) &&
        accountUidIsValid(&silentUid)) {
        startLaunch(titleId, silentUid);
        return;
    }
    if (entry.startupUserKnown && !entry.userRequired) {
        startLaunch(titleId, AccountUid{});
        return;
    }
    if (m_userSelect) {
        if (m_userSelect->loadUsers(app().gpu(), app().renderer()))
            m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->showUserSelect([this, titleId](AccountUid uid) { startLaunch(titleId, uid); });
        focusManager().setFocus(m_userSelect.get());
    }
#else
    (void)entry;
#endif
}

void CardsHomeActivity::startLaunch(std::uint64_t titleId, AccountUid uid) {
#ifdef SWITCHU_MENU
    if (m_launching || m_leaving)
        return;
    finishTweaks(false); // the game reads them as it starts
    finishMods(titleId);
    m_leaving = true;
    m_leaveIsResume = false;
    m_leaveT = 0.f;
    m_leaveIndex = m_selected;
    // Vista, for one of its games: that game's card and its picture.
    const bool vitaGame = m_vitaCard != 0 && titleId == m_catalog.vistaIcon();
    m_leaveTitleId = vitaGame ? m_vitaCard : titleId;
    m_leaveAppId = vitaGame ? titleId : 0;
    m_vitaCard = 0;
    m_leaveUid = uid;
    const int style = m_core.config().cardsLaunchStyle;
    m_leaveDur = (style == 1) ? 0.60f : 1.4f; // 0: PS5-style launch, art held longer
    playStartSound();
    m_returnSettled = false;
#else
    (void)titleId;
    (void)uid;
#endif
}

#ifdef SWITCHU_MENU
std::uint64_t CardsHomeActivity::runningCardId() const {
    const std::uint64_t suspended = m_core.launcher().suspendedTitleId();
    if (suspended == 0)
        return 0;
    const std::string nro = m_core.launcher().runningHomebrew();
    if (nro.empty()) {
        // Vista, opened on one of its games: that game's card.
        if (suspended == m_catalog.vistaIcon()) {
            if (!m_vitaOpenRead) {
                m_vitaOpenRead = true;
                m_vitaOpen = vita::aimedAt();
            }
            if (!m_vitaOpen.empty()) {
                vita::Game g;
                g.titleId = m_vitaOpen;
                return g.id();
            }
        }
        return suspended;
    }
    // BrowseNX is the Media-page card keyed by its download path, wherever
    // the running copy lives, so its glow and X-to-close work.
    if (nro == home::kLegacyBrowserNro)
        return pages::homebrewId(home::kBrowserNro);
    // An emulator: the card is the ROM it was opened with (OmniLaunch-Mod).
    if (retro::isEmulator(nro)) {
        // Read once per menu (it changes only with a launch, which ends it).
        if (!m_runningRomRead) {
            m_runningRomRead = true;
            if (FILE* f = std::fopen(kRunningRomFile, "r")) {
                char buf[1024] = {};
                const std::size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
                std::fclose(f);
                if (n > 0)
                    m_runningRomId = retro::romId(std::string(buf, n));
            }
        }
        if (m_runningRomId)
            return m_runningRomId;
    }
    // The TV player is the Live TV tile on the Media page (OmniLaunch-Mod).
    {
        std::string low = nro;
        for (auto& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (low.find("prismatv") != std::string::npos || low.find("tsvitch") != std::string::npos ||
            low.find("iptvplayer") != std::string::npos)
            return pages::systemId(pages::SystemTile::LiveTv);
    }
    return pages::homebrewId(nro);
}

void CardsHomeActivity::showSuspendedCloseDialog(std::function<void()> then, const std::string& nextName) {
    const auto suspended = m_core.launcher().suspendedTitleId();
    if (!suspended || !m_userSelect)
        return;
    auto& i18n = nxui::I18n::instance();
    char id[17];
    std::snprintf(id, sizeof(id), "%016llX", static_cast<unsigned long long>(suspended));
    std::string hostName = id;
    for (const auto& entry : m_catalog.all()) {
        if (entry.titleId == suspended && !entry.title.empty()) {
            hostName = entry.title;
            break;
                             }
    }
    std::string initial = m_core.launcher().runningHomebrew();
    if (initial.empty()) {
        std::ifstream f("sdmc:/config/OmniLaunch/hbl_running.txt");
        if (f.is_open()) {
            std::getline(f, initial);
            while (!initial.empty() && (initial.back() == '\r' || initial.back() == '\n'))
                initial.pop_back();
        }
    }

    std::string hbName;
    if (!initial.empty()) {
        hbName = switchu::titles::readNroNacpTitle(initial);
        if (hbName.empty()) {
            std::string stem = std::filesystem::path(initial).stem().string();
            if (stem.size() > 3 && (stem.ends_with("-nx") || stem.ends_with("_nx")))
                stem.resize(stem.size() - 3);
            if (!stem.empty()) {
                stem[0] = static_cast<char>(std::toupper(stem[0]));
                for (size_t i = 1; i < stem.size(); ++i) {
                    if (stem[i - 1] == '-' || stem[i - 1] == '_')
                        stem[i] = static_cast<char>(std::toupper(stem[i]));
                }
                std::replace(stem.begin(), stem.end(), '-', ' ');
                std::replace(stem.begin(), stem.end(), '_', ' ');
            }
            hbName = stem;
        }
    }

    const bool isHb = !hbName.empty() || (suspended >> 56) == 0x05;
    std::string titleText = isHb ? i18n.tr("cards.suspended_hb_title", "Homebrew suspended")
                                 : i18n.tr("cards.suspended_title", "Software suspended");
    std::string body;
    if (isHb) {
        const std::string displayName = !hbName.empty() ? hbName : hostName;
        body = i18n.tr("suspended.homebrew", "Suspended homebrew: ") + displayName;
        if (!hostName.empty() && hostName != displayName && (suspended >> 56) != 0x05) {
            body += "\n" + i18n.tr("suspended.host_note", "(Host: ") + hostName + ")";
        }
    } else {
        body = i18n.tr("suspended.active", "Suspended software: ") + hostName;
    }
    if (then) {
        // OmniLaunch-Mod: say what opens after it.
        titleText = isHb ? i18n.tr("cards.running_hb_title", "An app is open")
                         : i18n.tr("cards.running_title", "A game is in progress");
        if (!nextName.empty())
            body += "\n\n" + i18n.tr("cards.close_then_open", "Close it and open") + " " + nextName + "?";
    }
    body += "\n" + i18n.tr("suspended.unsaved", "Unsaved progress will be lost if closed. Press HOME to resume instead.");

    m_audio.playSfx(Sfx::ModalShow);
    const std::string closeLabel = then ? i18n.tr("button.close_open", "Close and open") : i18n.tr("button.close", "Close");
    m_userSelect->show(titleText, body,
                       {{i18n.tr("button.cancel", "Cancel"), [this]() { m_afterClose = nullptr; }, true},
                        {closeLabel, [this, suspended, then]() {
                             if (m_core.launcher().suspendedTitleId() == suspended) {
                                 m_afterClose = then;
                                 m_afterCloseReady = false;
                                 m_afterCloseAt = m_time;
                                 m_core.launcher().terminateApplication();
                             }
                         }, true}}, 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::confirmCloseSuspended() {
    if (!m_userSelect)
        return;
    auto& i18n = nxui::I18n::instance();
    const std::string title = m_catalog.at(m_selected).app.title;
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(
        i18n.tr("game.close_title", "Close game"),
        i18n.tr("game.close_prefix", "Close") + std::string(" ") + title +
            i18n.tr("game.close_suffix", "?\nUnsaved progress will be lost."),
        {
            {i18n.tr("button.cancel", "Cancel"), []() {}, true},
            {i18n.tr("button.close", "Close"), [this]() {
                // The suspended state stays until the daemon sends
                // ApplicationExited.
                m_core.launcher().terminateApplication();
            }, true},
        },
        1, {});
    focusManager().setFocus(m_userSelect.get());
}
#endif

void CardsHomeActivity::resumeSuspended() {
#ifdef SWITCHU_MENU
    if (m_launching || m_leaving)
        return;
    const std::uint64_t suspendedId = m_core.launcher().suspendedTitleId();
    if (suspendedId == 0)
        return;
    m_leaving = true;
    m_leaveIsResume = true;
    m_leaveT = 0.f;
    m_leaveIndex = m_selected;
    m_leaveTitleId = suspendedId;
    m_leaveUid = {};
    m_leaveDur = 0.45f;
    m_leaveHold = 0.f;
    m_leaveSound = false;
    m_returnSettled = false;
    if (!m_resumeFromLock) // from the wake lock, the unlock sound already played
        m_audio.playSfx(Sfx::LaunchGame);
#endif
}

void CardsHomeActivity::drawLaunch(nxui::Renderer& ren) {
    const nxui::Rect screen{0.f, 0.f, 1280.f, 720.f};
    const int style = m_core.config().cardsLaunchStyle;
    if (m_launching && !m_leaving) {
        // Between the animation and the hand-off (OmniLaunch-Mod): keep the
        // game's art on screen, as it ended, until the system takes over.
        // The art has faded to black by now: the game comes in from black.
        ren.drawRect(screen, nxui::Color(0.f, 0.f, 0.f, 1.f));
        return;
    }
    if (!m_leaving)
        return;
    const float t = std::clamp(m_leaveT, 0.f, 1.f);

    if (m_leaveIsResume || style != 1) {
        // PS5-style launch / resume (OmniLaunch-Mod): the game's art rises over
        // the menu and slowly pushes in, and stays there for the hand-off.
        // Just the art: no logo or title on top of it.
        const bool resume = m_leaveIsResume;
        const float artIn = nxui::Easing::outQuad(std::clamp((t - 0.03f) / (resume ? 0.45f : 0.35f), 0.f, 1.f));
        const float push = nxui::Easing::inOutCubic(t);
        ren.drawRect(screen, nxui::Color(0.02f, 0.03f, 0.06f, artIn));
        if (const auto* bg = m_art.background(m_leaveTitleId)) {
            // As it is on the HOME (the owner's framing, the darkening, the
            // drift), then the push: it no longer jumps when a game starts.
            float frame[3];
            const bool framed = framedArtFrame(m_leaveTitleId, frame) > 0.f;
            // It starts as dark as on the HOME and brightens to the full art
            // as it pushes in, as the PS5 does.
            const float lift = nxui::Easing::inOutCubic(std::clamp(t / 0.5f, 0.f, 1.f));
            const int hazeNow = static_cast<int>(std::lround(static_cast<float>(background() == Bg::Covers ? m_core.config().cards.haze : 0) * (1.f - lift)));
            CardsChrome::drawFramedArt(ren, bg, m_art.backgroundBlur(m_leaveTitleId), artIn, framed ? frame : nullptr,
                                       driftTime(), hazeNow, m_core.config().cards.bgMotion, 1.f + 0.06f * push);
        }
        // At the end the art melts into black, so the game (or its logo)
        // comes in softly instead of replacing the art at once.
        const float melt = nxui::Easing::inOutCubic(std::clamp((t - 0.72f) / 0.28f, 0.f, 1.f));
        if (melt > 0.f) {
            ren.drawRect(screen, nxui::Color(0.f, 0.f, 0.f, melt));
        }
        return;
    }

    // Style 1: Card Zoom ("Salto do cartão")
    const float lift = nxui::Easing::outQuad(std::min(1.f, t / 0.22f));
    const float open = nxui::Easing::inOutCubic(std::clamp((t - 0.12f) / 0.68f, 0.f, 1.f));
    nxui::Rect from;
    float chosen = 1.f;
    if (!layout::cardRect(m_leaveIndex, m_scroll, from, chosen))
        (void)layout::cardRect(0, 0.f, from, chosen);
    from.y -= 14.f * lift;
    from.x -= 7.f * lift;
    from.width += 14.f * lift;
    from.height += 14.f * lift;
    const nxui::Rect rect = lerpRect(from, screen, open);
    const float radius = layout::kCardRadius * (1.f - open);
    if (open < 0.95f) {
        ren.drawRoundedRect({rect.x - 8.f, rect.y + 12.f, rect.width + 16.f, rect.height + 16.f},
                            nxui::Color(0.f, 0.f, 0.f, 0.35f * (1.f - open)), radius + 8.f);
    }
    const nxui::Texture* cover = m_art.cover(m_leaveTitleId);
    if (cover && cover->valid()) {
        CardsChrome::drawCover(ren, cover, rect, radius, CardsChrome::kWhite);
    } else if (m_leaveIndex >= 0 && m_leaveIndex < m_catalog.count()) {
        drawCard(ren, m_leaveIndex, rect, 1.f);
    }
    const float black = nxui::Easing::inQuad(std::clamp((t - 0.72f) / 0.28f, 0.f, 1.f));
    if (black > 0.f)
        ren.drawRect(screen, nxui::Color(0.f, 0.f, 0.f, black));
}

} // namespace cards
