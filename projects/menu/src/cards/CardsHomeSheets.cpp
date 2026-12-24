// CardsHomeActivity: what opens over the HOME (music, news, quick settings,
// notifications, achievements, text entry) and saving the configuration.
// Same class, same thread (main) rules as CardsHomeActivity.cpp.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsAchievements.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "bluetooth/BluetoothManager.hpp"
#include "core/PlayTime.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/ProgressDialog.hpp"
#include "core/SysClk.hpp"
#ifdef SWITCHU_MENU
#include <switchu/sd_commit.hpp>
#endif
#include <nxui/Application.hpp>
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

bool CardsHomeActivity::overlayActive(bool ignoreFetch) const {
    return (m_userSelect && m_userSelect->isActive()) || (m_text && m_text->isActive()) ||
           (m_profiles && m_profiles->isActive()) ||
           (m_quick && m_quick->isActive()) || (m_deleteProgress && m_deleteProgress->isActive()) ||
           (!ignoreFetch && m_fetchProgress && m_fetchProgress->isActive()) ||
           (m_picker && m_picker->isActive()) || (m_padTest && m_padTest->isActive()) || m_installDlgOpen || m_send.open ||
           m_recv.open || storageOpen() || wifiOpen() || screenOpen();
}

namespace {
// Success is logged too: without it a settings test on hardware cannot tell
// which rows actually wrote the configuration.
bool writeConfig(const AppConfig& config, const char* why) {
    const bool ok = config.save();
    if (!ok)
        DebugLog::log("[cards] config save failed (%s)", why);
    else
        DebugLog::log("[cards] config saved (%s)", why);
#ifdef SWITCHU_MENU
    switchu::commitSdCard(why);
#endif
    return ok;
}
} // namespace

bool CardsHomeActivity::configSaveRunning() const {
    return m_configSaveFuture.valid() &&
           m_configSaveFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

// `why` must be a string literal: queued saves keep only the pointer.
// The JSON write, its backup and the card commit took whole frames on the
// render thread (a volume step, the daily update check), so they run on the
// pool. One save is queued at a time; a change made meanwhile is written,
// with the latest values, once it finishes (pollConfigSave).
void CardsHomeActivity::saveConfig(const char* why) {
    m_core.config().cards.normalize();
    m_configSaveWhy = why;
    if (configSaveRunning()) {
        m_configSaveDirty = true;
        return;
    }
    collectConfigSave();
    startConfigSave(why);
}

void CardsHomeActivity::startConfigSave(const char* why) {
    m_configSaveDirty = false;
    std::uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> lk(m_configWriter->mutex);
        generation = ++m_configWriter->generation;
    }
    if (m_core.threadPool().acceptingTasks()) {
        try {
            m_configSaveFuture = m_core.threadPool().submit(
                [writer = m_configWriter, generation, config = m_core.config().snapshotForSave(), why]() {
                    // A later synchronous save (launch, flush) already wrote
                    // newer values: this older snapshot must not land after it.
                    std::lock_guard<std::mutex> lk(writer->mutex);
                    if (writer->generation != generation)
                        return;
                    writeConfig(config, why);
                });
            return;
        } catch (...) {
            m_configSaveFuture = {};
        }
    }
    saveConfigNow(why);
}

void CardsHomeActivity::pollConfigSave() {
    if (!m_configSaveFuture.valid() || configSaveRunning())
        return;
    collectConfigSave();
    if (m_configSaveDirty)
        startConfigSave(m_configSaveWhy);
}

// Collects a finished save. A task the pool refused (shutting down) wrote
// nothing, so its values are still pending.
void CardsHomeActivity::collectConfigSave() {
    if (!m_configSaveFuture.valid())
        return;
    try {
        m_configSaveFuture.get();
    } catch (...) {
        DebugLog::log("[cards] config save task not run; kept pending");
        m_configSaveDirty = true;
    }
}

// Writes the current values now, on this thread. Waits at most for a write
// already in progress, never for queued pool work; a queued older snapshot
// then skips itself.
bool CardsHomeActivity::saveConfigNow(const char* why) {
    m_configSaveDirty = false;
    std::lock_guard<std::mutex> lk(m_configWriter->mutex);
    ++m_configWriter->generation;
    return writeConfig(m_core.config(), why);
}

// Launch, power actions, frontend switch and teardown: nothing may stay pending.
void CardsHomeActivity::flushConfigSave(const char* why) {
    if (m_configSaveFuture.valid() && !configSaveRunning())
        collectConfigSave();
    if (m_configSaveDirty || configSaveRunning())
        saveConfigNow(why);
}

// ── Top bar (E3/E5) ─────────────────────────────────────────────────────────
void CardsHomeActivity::activateTop() {
    auto& i18n = nxui::I18n::instance();
    switch (static_cast<TopButton>(m_topIndex)) {
    case TopButton::Menu: openDotsMenu(); return;
    case TopButton::Sort: openSortSheet(); return;
    case TopButton::User: return; // decorative now: who is using the console (OmniLaunch-Mod)
    case TopButton::Bell: openNotificationsSheet(); return;
    case TopButton::Settings: openSettingsSheet(); return;
    case TopButton::Power:
        openPowerMenu();
        return;
    case TopButton::Music:
        openMusicSheet();
        return;
    default:
        break;
    }
}

void CardsHomeActivity::openMusicSheet() {
    // The service worker publishes its library and queue before the sheet reads.
    m_core.audioServices().waitForLoad();
    // A song paused earlier is the one this player shows, ready to go on.
    if (m_audioStarted)
        m_core.audioServices().unpark(m_core.config(), false);
    m_audio.playSfx(Sfx::ModalShow);
    // Songs downloaded or deleted since the list was built (YouTube store,
    // MTP) appear here; the playing song keeps playing.
    if (m_audioStarted)
        m_core.audioServices().reloadMusicTracks(m_core.config(), {});
    // Shuffle and repeat flipped in the sheet only change the config in
    // memory; write it once on close when either one changed.
    const bool shuffleAtOpen = m_core.config().customBgmShuffle;
    const bool repeatAtOpen = m_core.config().bgmRepeat;
    m_musicSheet.onClosed([this, shuffleAtOpen, repeatAtOpen]() {
        const auto& c = m_core.config();
        if (c.customBgmShuffle != shuffleAtOpen || c.bgmRepeat != repeatAtOpen)
            saveConfig("cards music sheet");
    });
    m_musicSheet.onDeleted([this]() {
        m_core.audioServices().reloadMusicTracks(m_core.config(), {});
    });
    m_musicSheet.onSfx([this](Sfx s) { m_audio.playSfx(s); });
    m_musicSheet.onSave([this]() { saveConfig("cards music player"); });
    m_musicSheet.onMenuTracks([this]() {
        // The menu's background songs changed: rebuild that queue now (it
        // plays again only when the owner's own music is not on).
        auto& svc = m_core.audioServices();
        if (svc.queue == home::HomeAudio::Queue::Home) {
            svc.reloadMusicTracks(m_core.config(), {});
            if (m_core.config().musicEnabled && !m_audio.isPlaying())
                m_audio.play();
        }
    });
    m_musicSheet.onShare([this](const std::vector<std::string>& paths) { openMusicShare(paths); });
    m_musicSheet.setLibrary(&m_songs); // tags, lengths and small covers (Ronda 78)
    m_musicSheet.open(m_core.audioServices(), m_core.config(), &m_core.threadPool());
}

void CardsHomeActivity::openNewsSheet() {
    m_audio.playSfx(Sfx::ModalShow);
    m_newsSheet.open(m_core, m_chrome, m_time);
}

void CardsHomeActivity::openSystemTile(std::uint64_t id, bool nintendo) {
    using T = pages::SystemTile;
    const T tile = pages::systemTileOf(id);
    if (tile == T::News) {
        openNewsSheet();
        return;
    }
    // OmniLaunch-Mod tiles that open sheets of this menu.
    if (tile == T::Library) { openLibrary(); return; }
    if (tile == T::Album) { openShare(true); return; }
    if (tile == T::Music) { openMusicSheet(); return; }
    if (tile == T::Updates) { openUpdates(true); return; }
    if (tile == T::QuickSettings) { openQuickSettings(); return; }
    if (tile == T::Receive) { toggleReceive(); return; } // OmniLaunch-Mod: no screen, just on / off
    if (tile == T::Controllers) { openPads(); return; }
    if (tile == T::Internet && !nintendo) { openWifi(false); return; }
    if (tile == T::LiveTv) { openLiveTv(); return; }
    if (tile == T::Users) {
        openUsersSheet();
        return;
    }
    if (tile == T::HomeSettings) {
        openSettingsSheet();
        return;
    }
    if (tile == T::Eshop || tile == T::SwitchOnline || tile == T::Friends) {
        auto& i18n = nxui::I18n::instance();
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(
            i18n.tr("cards.safe_blocked_title", "Online service unavailable"),
            i18n.tr("cards.safe_blocked_desc",
                    "Blocked to protect the console from bans."),
            {{i18n.tr("button.ok", "OK"), []() {}, true}}, 0, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
#ifdef SWITCHU_MENU
    if (m_core.launcher().suspendedTitleId() != 0) {
        // An applet over suspended software needs the daemon's applet queue
        // (todo F1); refuse, as the launch path does.
        showSuspendedCloseDialog();
        return;
    }
    if (m_launching || m_leaving)
        return;
    m_audio.playSfx(Sfx::Activate);
    DebugLog::log("[cards] system tile %d", static_cast<int>(tile));
    // Save the leave frame first so the applet returns to this page and tile
    // (console run 2026-11-09: it came back to the Games page).
    m_launching = true;
    m_launchElapsed = 0.f;
    scheduleLeaveCapture([this, tile]() {
        auto& launcher = m_core.launcher();
        switch (tile) {
        case T::Album: launcher.launchAlbum(); break;
        case T::Controllers: launcher.launchControllerPairing(); break;
        case T::MiiEditor: launcher.launchMiiEditor(); break;
        case T::Internet: launcher.launchNetConnect(); break;
        default: m_launching = false; break;
        }
    });
#endif
}

void CardsHomeActivity::requestText(const std::string& title, const std::string& guide, const std::string& initial,
                                    std::function<void(const std::string&)> onAccept, int maxLength) {
    if (!m_text)
        return;
    TextEntryScreen::Request req;
    req.title = title;
    req.guide = guide;
    req.initial = initial;
    req.maxLength = maxLength;
    m_text->onAccept([onAccept](const std::string& v) {
        if (onAccept)
            onAccept(v);
    });
    m_text->onCancel([]() {});
    m_text->show(req);
    m_overlayLatch = true;
    focusManager().setFocus(m_text.get());
}

void CardsHomeActivity::renameSelected() {
    if (m_selected < 0 || m_selected >= m_catalog.count())
        return;
    auto& i18n = nxui::I18n::instance();
    const std::uint64_t titleId = m_catalog.at(m_selected).app.titleId;
    requestText(i18n.tr("dialog.details_rename", "Rename"),
                i18n.tr("dialog.details_rename_guide", "Enter a name. Leave it empty to use the original."),
                m_catalog.at(m_selected).app.title, [this, titleId](const std::string& value) {
                    // Classic's store (customTitles): both frontends show the same name.
                    std::size_t a = value.find_first_not_of(" \t");
                    std::size_t b = value.find_last_not_of(" \t");
                    const std::string v = a == std::string::npos ? std::string() : value.substr(a, b - a + 1);
                    m_core.config().setCustomTitle(titleId, v);
                    saveConfig("cards rename");
                    m_catalog.rebuild(m_core.config());
                    m_selected = std::max(0, m_catalog.indexOf(titleId));
                    m_scroll = static_cast<float>(m_selected);
                });
}

// ── Users (E5 safe part, C-UI-10) and notifications (C-UI-11) ───────────────
void CardsHomeActivity::openUsersSheet() {
    m_sheet.close();
#ifdef SWITCHU_MENU
    // HomeNX's account picker (the one Classic uses): a row of avatar tiles,
    // a name bubble, the details panel and the "+" tile.
    if (!m_profiles) {
        m_profiles = std::make_shared<ProfileCarouselScreen>();
        m_profiles->setFont(&m_font);
        m_profiles->setSmallFont(&m_fontSmall);
        m_profiles->setTheme(&m_overlayTheme);
        m_profiles->onNavigateSfx([this]() { m_audio.playSfx(Sfx::Navigate); });
        m_profiles->onLockSfx([this]() { m_audio.playSfx(Sfx::ConfirmPositive); });
        m_profiles->onCloseSfx([this]() { m_audio.playSfx(Sfx::ModalHide); });
        m_profiles->onLockProfile([](std::optional<AccountUid>) {});
        m_profiles->onOpenProfile([this](AccountUid uid) {
            m_profiles->hide();
            m_core.launcher().launchUserPage(uid);
        });
        m_profiles->onAddUser([this]() {
            m_profiles->hide();
            m_core.launcher().launchUserCreator();
        });
        m_profiles->onClosed([this]() { m_overlayLatch = true; });
    }
    std::vector<HomeProfile> list;
    AccountUid uids[8] = {};
    s32 count = 0;
    if (R_SUCCEEDED(accountListAllUsers(uids, 8, &count))) {
        for (int i = 0; i < count; ++i) {
            AccountProfile profile{};
            if (R_FAILED(accountGetProfile(&profile, uids[i]))) continue;
            AccountProfileBase base{};
            AccountUserData userData{};
            if (R_SUCCEEDED(accountProfileGet(&profile, &userData, &base))) {
                HomeProfile p;
                p.uid = uids[i];
                p.nickname = base.nickname;
                u32 imgSize = 0;
                if (R_SUCCEEDED(accountProfileGetImageSize(&profile, &imgSize)) && imgSize > 0) {
                    std::vector<std::uint8_t> buf(imgSize);
                    u32 real = 0;
                    if (R_SUCCEEDED(accountProfileLoadImage(&profile, buf.data(), imgSize, &real)) && real > 0) {
                        auto tex = std::make_shared<nxui::Texture>();
                        if (tex->loadFromMemory(app().gpu(), app().renderer(), buf.data(), real))
                            p.avatar = std::move(tex);
                    }
                }
                list.push_back(std::move(p));
            }
            accountProfileClose(&profile);
        }
    }
    const bool canAdd = list.size() < 8;
    m_profiles->setProfiles(std::move(list), canAdd);
    m_audio.playSfx(Sfx::ModalShow);
    m_profiles->show();
    focusManager().setFocus(m_profiles.get());
#endif
}

void CardsHomeActivity::openNotificationsSheet() {
    auto& i18n = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    std::vector<CardsSheet::Row> rows;
#ifdef SWITCHU_MENU
    // Local sources first (Discord is Part H): low controller batteries.
    auto lowBattery = [&rows, &i18n](const std::string& who, const HidPowerInfo& info) {
        if (info.battery_level > 1 || info.is_charging)
            return;
        CardsSheet::Row r;
        r.label = i18n.tr("cards.notify_battery", "Controller battery low") + " (" + who + ")";
        r.detail = std::to_string(static_cast<int>(info.battery_level) * 25) + "%";
        rows.push_back(std::move(r));
    };
    if (hidGetNpadStyleSet(HidNpadIdType_Handheld) != 0) {
        HidPowerInfo l{}, r{};
        hidGetNpadPowerInfoSplit(HidNpadIdType_Handheld, &l, &r);
        lowBattery("L", l);
        lowBattery("R", r);
    }
    for (int player = 0; player < 8; ++player) {
        const auto id = static_cast<HidNpadIdType>(HidNpadIdType_No1 + player);
        const u32 style = hidGetNpadStyleSet(id);
        if (style == 0 || (style & HidNpadStyleTag_NpadHandheld))
            continue;
        const std::string who = "P" + std::to_string(player + 1);
        if (style & HidNpadStyleTag_NpadJoyDual) {
            HidPowerInfo l{}, r{};
            hidGetNpadPowerInfoSplit(id, &l, &r);
            lowBattery(who + " L", l);
            lowBattery(who + " R", r);
        } else {
            HidPowerInfo info{};
            hidGetNpadPowerInfoSingle(id, &info);
            lowBattery(who, info);
        }
    }
#endif
    if (rows.empty()) {
        CardsSheet::Row r;
        r.label = i18n.tr("cards.notify_empty", "All caught up");
        r.enabled = false;
        rows.push_back(std::move(r));
    }
    m_sheet.open(i18n.tr("cards.menu_notifications", "Notifications"), {{std::string(), std::move(rows)}});
}

// ── Achievements (E11, C-UI-5) ──────────────────────────────────────────────
void CardsHomeActivity::openAchievementsSheet(std::uint64_t titleId) {
    if (m_achievementsCancel) m_achievementsCancel->store(true);
    auto cancelled = std::make_shared<std::atomic<bool>>(false);
    m_achievementsCancel = cancelled;
    auto& i18n = nxui::I18n::instance();
    namespace ach = achievements;
    m_audio.playSfx(Sfx::ModalShow);
    // Play time: the cached pdm figure (ns). Launch count: one pdm query on
    // the pool; the rows show "..." until it lands.
    struct State {
        ach::Play play;               // written by the worker before `ready`
        std::atomic<bool> ready{false};
        std::atomic<bool> saveFailed{false};
        std::atomic<bool> queryFailed{false};
    };
    auto st = std::make_shared<State>();
    // Achievements are historically console-wide; do not mix a selected
    // profile's cache into their existing shared, monotonic milestone file.
    // No game chosen (menu on the Nintendo page): only the overall set.
    if (titleId != 0) try {
        // Launch count, then load -> record -> save as one serialized
        // transaction (CardsAchievements recordAndSave), all off the UI thread.
        m_core.threadPool().submit([st, titleId, cancelled]() {
#ifdef SWITCHU_MENU
            if (auto seconds = switchu::menu::playtime::query(titleId))
                st->play.seconds = *seconds / 1000000000ULL;
            else st->queryFailed.store(true);
            if (auto n = switchu::menu::playtime::queryLaunches(titleId))
                st->play.launches = *n;
            else st->queryFailed.store(true);
#endif
            if (cancelled->load()) return;
            bool ok = true;
            std::vector<const ach::Milestone*> fresh;
            try { fresh = ach::recordAndSave(ach::kPath, titleId, st->play,
                                                  static_cast<std::int64_t>(std::time(nullptr)), ok); }
            catch (...) { ok = false; }
            if (!ok) {
                st->saveFailed.store(true);
                DebugLog::log("[cards] achievements save failed (%zu new kept in memory)", fresh.size());
            }
            st->ready.store(true);
        });
    } catch (...) {
        st->queryFailed.store(true);
        st->ready.store(true);
    }
    std::vector<CardsSheet::Row> rows;
    if (titleId != 0) for (const auto& m : ach::kPerGame) {
        const ach::Milestone* mp = &m;
        CardsSheet::Row r;
        r.label = i18n.tr(m.key, m.name);
        r.detail = m.about;
        r.progress = [st, mp]() { return st->ready.load() ? ach::progress(*mp, st->play) : 0.f; };
        r.value = [st, mp]() -> std::string {
            if (!st->ready.load())
                return "...";
            if (st->saveFailed.load()) return nxui::I18n::instance().tr("cards.save_failed", "Save failed");
            if (!mp->hours && st->queryFailed.load()) return nxui::I18n::instance().tr("cards.query_failed", "Unavailable");
            const float f = ach::progress(*mp, st->play);
            if (f >= 1.f)
                return nxui::I18n::instance().tr("cards.ach_done", "Earned");
            // As build 185: "0.4 / 10 h", "6 / 10".
            char buf[48];
            if (mp->hours)
                std::snprintf(buf, sizeof(buf), "%.1f / %u h", static_cast<double>(st->play.seconds) / 3600.0, mp->goal);
            else
                std::snprintf(buf, sizeof(buf), "%u / %u", st->play.launches, mp->goal);
            return buf;
        };
        rows.push_back(std::move(r));
    }    const int idx = m_catalog.indexOf(titleId);
    const std::string title = idx >= 0 ? m_catalog.at(idx).app.title : std::string();

    // Overall milestones retain their console-wide ownership. Never sum the
    // selected profile's possibly partial sort cache into the shared awards.
    struct OverallState {
        ach::Play play;
        std::atomic<bool> ready{false}, failed{false};
    };
    auto overall = std::make_shared<OverallState>();
    std::vector<std::uint64_t> overallIds;
    for (const auto& entry : m_catalog.all()) {
        const auto id = entry.titleId;
        if (entry.isApplication() && id && !pages::isSystemId(id) && !pages::isHomebrewId(id))
            overallIds.push_back(id);
    }
    try {
        m_core.threadPool().submit([overall, cancelled, ids = std::move(overallIds)]() {
            ach::Play play;
#ifdef SWITCHU_MENU
            const auto totals = switchu::menu::playtime::queryAll(ids, cancelled.get());
            if (cancelled->load() || totals.size() != ids.size()) {
                overall->failed.store(true);
                overall->ready.store(true);
                return; // no partial aggregate is written as complete
            }
            for (const auto& [id, ns] : totals) {
                if (!ns) continue;
                ++play.launches;
                play.seconds += ns / 1000000000ULL;
            }
#endif
            if (cancelled->load()) return;
            bool ok = true;
            try { ach::recordOverallAndSave(ach::kPath, play, static_cast<std::int64_t>(std::time(nullptr)), ok); }
            catch (...) { ok = false; }
            overall->play = play;
            overall->failed.store(!ok);
            overall->ready.store(true); // release publishes play before UI reads
        });
    } catch (...) {
        overall->failed.store(true);
        overall->ready.store(true);
    }
    std::vector<CardsSheet::Row> allRows;
    for (const auto& m : ach::kOverall) {
        const ach::Milestone* mp = &m;
        CardsSheet::Row r;
        r.label = i18n.tr(m.key, m.name);
        r.detail = m.about;
        r.progress = [overall, mp]() { return overall->ready.load() ? ach::progress(*mp, overall->play) : 0.f; };
        r.value = [overall, mp]() -> std::string {
            if (!overall->ready.load()) return "...";
            if (overall->failed.load()) return nxui::I18n::instance().tr("cards.query_failed", "Unavailable");
            const float f = ach::progress(*mp, overall->play);
            if (f >= 1.f) return nxui::I18n::instance().tr("cards.ach_done", "Earned");
            char buf[48];
            if (mp->hours)
                std::snprintf(buf, sizeof(buf), "%.1f / %u h", static_cast<double>(overall->play.seconds) / 3600.0, mp->goal);
            else
                std::snprintf(buf, sizeof(buf), "%u / %u", overall->play.launches, mp->goal);
            return buf;
        };
        allRows.push_back(std::move(r));
    }
    std::vector<CardsSheet::Section> sections;
    if (titleId != 0)
        sections.push_back({title.empty() ? i18n.tr("cards.ach_this_game", "This game") : title, std::move(rows)});
    sections.push_back({i18n.tr("cards.ach_overall", "All games"), std::move(allRows)});
    m_sheet.open(i18n.tr("cards.menu_achievements", "Achievements"), std::move(sections));
}

// ── Quick settings (E6, C-UI-8) ─────────────────────────────────────────────
void CardsHomeActivity::openQuickSettings() {
    if (!m_quick) {
        m_quick = std::make_shared<QuickSettingsOverlay>();
        m_quick->setFont(&m_font);
        m_quick->setSmallFont(&m_fontSmall);
        m_quick->setIconFont(&m_fontIcons);
        m_quick->setTheme(&m_overlayTheme);
        m_quick->setInput(&app().input());
        QuickSettingsOverlay::Callbacks cbs;
        // "Music": the volume of whatever plays now (menu music or the player).
        cbs.onBgmVolumeChanged = [this](float v) {
            m_audio.setVolume(v);
            if (m_core.audioServices().queue == home::HomeAudio::Queue::Home)
                m_core.config().musicVolume = v;
            else
                m_core.config().playerVolume = v;
        };
        // Performance (OmniLaunch-Mod): sys-clk presets, never past the
        // console's official clocks.
        cbs.perfLabel = [this]() {
            auto& t = nxui::I18n::instance();
            static const char* kKeys[] = {"quicksettings.perf_auto", "quicksettings.perf_saver",
                                          "quicksettings.perf_balanced", "quicksettings.perf_max"};
            static const char* kFallback[] = {"Automatic", "Battery saver", "Balanced", "Maximum"};
            const int p = std::clamp(m_core.config().clockPreset, 0, 3);
            return t.tr(kKeys[p], kFallback[p]);
        };
        cbs.perfDetail = [this]() {
            auto& t = nxui::I18n::instance();
            if (!m_sysclkAvailable)
                return t.tr("quicksettings.perf_missing", "Needs sys-clk");
            int cpu = 0, gpu = 0;
            sysclk::presetMhz(m_core.config().clockPreset, cpu, gpu);
            if (cpu == 0)
                return t.tr("quicksettings.perf_auto_desc", "The game decides");
            return "CPU " + std::to_string(cpu) + " · GPU " + std::to_string(gpu) + " MHz";
        };
        cbs.onPerfStep = [this](int d) {
            m_sysclkAvailable = sysclk::available();
            if (!m_sysclkAvailable) {
                showToast(nxui::I18n::instance().tr("quicksettings.perf_missing_toast",
                                                    "Install sys-clk to change the performance"));
                return;
            }
            auto& c = m_core.config();
            const int next = (c.clockPreset + d + sysclk::kPresetCount) % sysclk::kPresetCount;
            if (!sysclk::applyPreset(next)) {
                showToast(nxui::I18n::instance().tr("quicksettings.perf_failed", "sys-clk did not accept the change"));
                return;
            }
            c.clockPreset = next;
            saveConfig("clock preset");
        };
        cbs.onSfxVolumeChanged = [this](float v) {
            m_core.config().sfxVolume = v;
            m_audio.setSfxVolume(m_core.config().cards.sounds ? v : 0.f);
        };
        // Every power action asks first (OmniLaunch-Mod).
        cbs.onSleepRequested = [this]() { closeQuickSettings(); confirmPowerAction(0); };
        cbs.onRebootRequested = [this]() { closeQuickSettings(); confirmPowerAction(1); };
        cbs.onShutdownRequested = [this]() { closeQuickSettings(); confirmPowerAction(2); };
        cbs.onActivityLogRequested = [this]() {
            closeQuickSettings();
            showToast(nxui::I18n::instance().tr("cards.coming_soon", "Coming in a later update"));
        };
        cbs.onClose = [this]() { closeQuickSettings(); };
        // E6 (C-UI-8): mini player, Bluetooth toggle and the Hekate tile.
        cbs.bluetoothEnabled = []() { return bluetooth::IsAvailable() && bluetooth::IsRadioEnabled(); };
        cbs.onBluetoothToggled = [this](bool on) {
            m_core.startBluetooth();
            if (R_FAILED(bluetooth::SetRadioEnabled(on)))
                showToast(nxui::I18n::instance().tr("cards.bluetooth_failed", "Bluetooth change failed"));
        };
        cbs.musicTitle = [this]() {
            const auto song = m_core.audioServices().song(); // the owner's, paused or not, before the menu's
            return song.any ? song.title : m_audio.isPlaying() ? m_audio.currentTrackTitle() : std::string();
        };
        cbs.musicPlaying = [this]() {
            return !m_core.audioServices().hasParked() && m_audio.isPlaying() && !m_audio.isPaused();
        };
        cbs.onMusicToggle = [this]() {
            if (m_core.audioServices().hasParked()) {
                m_core.audioServices().unpark(m_core.config(), true);
                return;
            }
            if (!m_audio.isPlaying()) {
                m_core.config().musicEnabled = true;
                m_audio.play();
            } else {
                m_audio.togglePlayPause();
            }
        };
        cbs.onMusicSkip = [this](int dir) {
            if (m_core.audioServices().hasParked())
                m_core.audioServices().unpark(m_core.config(), true);
            if (dir < 0) m_audio.previousTrack();
            else m_audio.nextTrack();
        };
        cbs.onHekateRequested = [this]() { closeQuickSettings(); confirmPowerAction(3); };
        cbs.onNavigateSfx = [this]() { m_audio.playSfx(Sfx::Navigate); };
        cbs.onActivateSfx = [this]() { m_audio.playSfx(Sfx::Activate); };
        cbs.onToggleOffSfx = [this]() { m_audio.playSfx(Sfx::ToggleOff); };
        m_quick->setCallbacks(cbs);
        m_quick->setExtended(true);
    }
    if (m_quick->isActive())
        return;
    m_sysclkAvailable = sysclk::available();
    m_quick->setInitialValues(0.5f, wantedMusicVolume(), m_core.config().sfxVolume, false, true);
    m_quick->setBatteryStatus(m_status.batteryPercent, m_status.charging);
    m_quick->setChargeColor(CardsChrome::chargeColor());
    m_quick->show();
    m_overlayLatch = true;
    focusManager().setFocus(m_quick.get());
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::closeQuickSettings() {
    if (!m_quick || !m_quick->isActive())
        return;
    m_quick->hide();
    saveConfig("cards quick settings");
}

// ── Welcome tour ───────────────────────────────────────────────────────────
// OmniLaunch-Mod: the welcome tour was removed. These stay as no-ops so the
// tutorial state in CardsHomeActivity (always 0) needs no other changes.
void CardsHomeActivity::maybeShowTutorial() {}

void CardsHomeActivity::drawTutorial(nxui::Renderer&) {}

} // namespace cards
