// CardsHomeActivity: what the top bar and the line under the cards say (clock,
// network, user, hours played).
#include "cards/CardsHomeActivity.hpp"
#include "core/FacePicture.hpp"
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

void CardsHomeActivity::pollPlaytime() {
#ifdef SWITCHU_MENU
    auto& playtime = m_core.playtime();
    auto& config = m_core.config();
    if (playtime.syncProfile(config)) {
        m_playtimeQueued = true;
        m_details = {};
        m_detailsWanted = 0;
    }
    if (playtime.running()) {
        const int changed = playtime.poll(config);
        if (changed > 0 && config.cardsSort == 2 && m_moving)
            m_playtimeSortDeferred = true;
        if (changed > 0 && config.cardsSort == 2 && m_page == AppConfig::CardsPrefs::kGames && !m_moving &&
            m_catalog.count() > 0) {
            const std::uint64_t keep = m_catalog.at(m_selected).app.titleId;
            m_catalog.sort(config);
            const int index = m_catalog.indexOf(keep);
            m_selected = index >= 0 ? index : 0;
            m_scroll = static_cast<float>(m_selected);
        }
        return;
    }
    if (!m_playtimeQueued || m_catalog.loading() || m_catalog.all().empty())
        return;
    m_playtimeQueued = false;
    // Same rule as Classic mode: titles with no figure, opened since the
    // cache was confirmed, or still suspended.
    const std::uint64_t suspended = m_core.launcher().suspendedTitleId();
    std::vector<std::uint64_t> ids;
    // Every installed title, whatever page is shown (E1).
    for (const auto& entry : m_catalog.all()) {
        const std::uint64_t id = entry.titleId;
        if (id == suspended || !config.hasPlaytime(id) ||
            config.lastOpenedAt(id) > config.playtimeCheckedSequence)
            ids.push_back(id);
    }
    // Nothing new, but the days were never read (2.7): one title brings them.
    if (ids.empty() && config.playDays.empty() && !m_playDaysAsked)
        ids.push_back(m_catalog.all().front().titleId);
    m_playDaysAsked = true;
    if (ids.empty())
        return;
    std::uint64_t confirms = config.lastOpenedSequence;
    if (suspended != 0) {
        const std::uint64_t openedAt = config.lastOpenedAt(suspended);
        if (openedAt != 0 && openedAt - 1 < confirms)
            confirms = openedAt - 1;
    }
    playtime.start(m_core.threadPool(), std::move(ids), confirms);
#endif
}

// NetService::state() asks nifm for the connection status (55-285 ms on the
// console, 2026-11-16) and starts the network runtime on first use (350 ms).
// Run on the render thread every second for Nextendo, it stalled the frame.
// A worker reads it at most once a second; the frame uses the last answer.
void CardsHomeActivity::pollNetState() {
    if (m_netStateFuture.valid()) {
        if (m_netStateFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try { m_netStateFuture.get(); } catch (...) {}
        m_netOnline = m_netStateResult && m_netStateResult->load(std::memory_order_acquire);
        if (m_netBarsResult)
            m_status.wifiBars = m_netBarsResult->load(std::memory_order_acquire);
        m_netStateNext = m_time + 2.f;
    }
    if (m_time < m_netStateNext || !m_core.threadPool().acceptingTasks())
        return;
    auto result = std::make_shared<std::atomic<bool>>(false);
    auto bars = std::make_shared<std::atomic<int>>(-1);
    net::NetService* service = &m_core.net();
    try {
        m_netStateFuture = m_core.threadPool().submit([service, result, bars] {
            result->store(service->online(), std::memory_order_release);
#ifdef SWITCHU_MENU
            // Wi-Fi signal for the top bar (OmniLaunch-Mod), off the UI thread.
            int b = -1;
            if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
                NifmInternetConnectionType type{};
                u32 strength = 0;
                NifmInternetConnectionStatus st{};
                if (R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &st)) &&
                    st == NifmInternetConnectionStatus_Connected)
                    b = type == NifmInternetConnectionType_WiFi ? static_cast<int>(std::min<u32>(strength, 3)) : 4;
                nifmExit();
            }
            bars->store(b, std::memory_order_release);
#endif
        });
        m_netStateResult = std::move(result);
        m_netBarsResult = std::move(bars);
    } catch (...) {
        m_netStateNext = m_time + 1.f;
    }
}

void CardsHomeActivity::updateStatus(float dt) {
    m_statusTimer -= dt;
    if (m_statusTimer > 0.f)
        return;
    m_statusTimer = 2.f;
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    char buf[16];
    if (m_core.config().clockUse12Hour) {
        const int h = local.tm_hour % 12 == 0 ? 12 : local.tm_hour % 12;
        std::snprintf(buf, sizeof(buf), "%d:%02d", h, local.tm_min);
    } else {
        std::snprintf(buf, sizeof(buf), "%02d:%02d", local.tm_hour, local.tm_min);
    }
    m_status.clock = buf;
#ifdef SWITCHU_MENU
    m_status.usbConnected = switchu::usb::mtpRunning() && switchu::usb::mtpConnected();
    // Battery figures come from the daemon's BatteryStatusChanged notification
    // (pollDaemonNotifications): psm gives nothing inside the menu applet.
    const auto& reading = m_core.status().latest();
    m_status.socCelsius = m_core.config().cards.showTemp ? reading.soc : -1.f;
#endif
    m_status.freeSpace.clear();
    const auto& space = m_core.status().latest();
    if (m_core.config().cards.showFree && space.freeValid) {
        const double gb = static_cast<double>(space.freeBytes) / 1e9;
        char free[24];
        std::snprintf(free, sizeof(free), "%.1f GB", gb);
        m_status.freeSpace = free;
    }
    m_status.avatar = m_avatar.get();
    m_status.musicPlaying = m_audio.isPlaying() && !m_audio.isPaused();
    {
        const auto song = m_core.audioServices().song();
        m_status.localSong = song.title;
        m_status.localPaused = song.paused;
    }
}

void CardsHomeActivity::loadAvatar() {
#ifdef SWITCHU_MENU
    m_faceStale = true; // the big one is made again when it is seen
    m_faceData.clear();
    m_facePath.clear();
    if (m_core.config().cards.topUser == 101) { // chosen in Settings > Home (4.9)
        const auto small = face::load(true);
        auto tex = std::make_unique<nxui::Texture>();
        if (!small.empty() && tex->loadFromPixels(app().gpu(), app().renderer(), small.data(), face::kSmall, face::kSmall)) {
            m_avatar = std::move(tex);
            m_facePath = face::kFile;
            return;
        }
    }
    // The icon chosen in Settings (OmniLaunch-Mod): your own picture, one of
    // the accounts, or (by default) the last one that played.
    const int pick = m_core.config().cards.topUser;
    if (pick == 100) {
        for (const char* p : {"sdmc:/config/OmniLaunch/user_icon.png", "sdmc:/config/OmniLaunch/user_icon.jpg"}) {
            auto tex = std::make_unique<nxui::Texture>();
            if (tex->loadFromFile(app().gpu(), app().renderer(), p, 128)) {
                m_avatar = std::move(tex);
                m_facePath = p;
                return;
            }
        }
    }
    AccountUid uid{};
    if (pick >= 0 && pick < 8) {
        AccountUid uids[8]{};
        s32 count = 0;
        if (R_SUCCEEDED(accountListAllUsers(uids, 8, &count)) && pick < count && accountUidIsValid(&uids[pick]))
            uid = uids[pick];
    }
    if (!accountUidIsValid(&uid) && (R_FAILED(accountGetLastOpenedUser(&uid)) || !accountUidIsValid(&uid))) {
        // Nothing has been opened yet on a cold boot: show the first account.
        AccountUid uids[8]{};
        s32 count = 0;
        if (R_FAILED(accountListAllUsers(uids, 8, &count)) || count <= 0 ||
            !accountUidIsValid(&uids[0]))
            return;
        uid = uids[0];
    }
    AccountProfile profile{};
    if (R_FAILED(accountGetProfile(&profile, uid)))
        return;
    u32 size = 0;
    if (R_SUCCEEDED(accountProfileGetImageSize(&profile, &size)) && size > 0) {
        std::vector<std::uint8_t> data(size);
        u32 real = 0;
        if (R_SUCCEEDED(accountProfileLoadImage(&profile, data.data(), size, &real)) && real > 0) {
            auto tex = std::make_unique<nxui::Texture>();
            if (tex->loadFromMemory(app().gpu(), app().renderer(), data.data(), real, 128)) {
                m_avatar = std::move(tex);
                data.resize(real);
                m_faceData = std::move(data);
            }
        }
    }
    accountProfileClose(&profile);
#endif
}

std::string CardsHomeActivity::lastPlayedText(std::uint64_t at) const {
    auto& i18n = nxui::I18n::instance();
    const std::uint64_t now = static_cast<std::uint64_t>(std::time(nullptr));
    if (at == 0 || now < 1000000000ULL)
        return {};
    const std::uint64_t s = now > at ? now - at : 0;
    auto ago = [&i18n](std::uint64_t n, const char* one, const char* oneFb, const char* many,
                       const char* manyFb) {
        std::string t = n == 1 ? i18n.tr(one, oneFb) : i18n.tr(many, manyFb);
        const auto pos = t.find("{n}");
        if (pos != std::string::npos)
            t.replace(pos, 3, std::to_string(n));
        return t;
    };
    if (s < 60)
        return i18n.tr("cards.played_now", "Played just now");
    if (s < 3600)
        return ago(s / 60, "cards.played_min", "Played {n} minute ago", "cards.played_mins",
                   "Played {n} minutes ago");
    if (s < 86400)
        return ago(s / 3600, "cards.played_hour", "Played {n} hour ago", "cards.played_hours",
                   "Played {n} hours ago");
    if (s < 30ULL * 86400ULL)
        return ago(s / 86400, "cards.played_day", "Played {n} day ago", "cards.played_days",
                   "Played {n} days ago");
    const std::time_t t = static_cast<std::time_t>(at);
    std::tm local{};
    localtime_r(&t, &local);
    char date[16];
    std::snprintf(date, sizeof(date), "%02d/%02d/%04d", local.tm_mday, local.tm_mon + 1, local.tm_year + 1900);
    std::string text = i18n.tr("cards.played_on", "Played on {date}");
    const auto pos = text.find("{date}");
    if (pos != std::string::npos)
        text.replace(pos, 6, date);
    return text;
}

void CardsHomeActivity::updateDetails(float dt) {
    // Adopt a finished query.
    if (m_detailsFuture.valid() &&
        m_detailsFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        m_detailsFuture.get();
        if (m_detailsPending && m_detailsPending->titleId == m_detailsWanted &&
            m_detailsPending->profile == switchu::menu::playtime::currentProfile(m_core.config()))
            m_details = *m_detailsPending;
            m_detailsAt = m_time;
        m_detailsPending.reset();
    }
    switchu::menu::frame_probe::mark("cards-details-adopt");
    const std::uint64_t id =
        (m_selected >= 0 && m_selected < m_catalog.count()) ? m_catalog.at(m_selected).app.titleId : 0;
    if (id != m_detailsWanted) {
        m_detailsWanted = id;
        m_detailsDelay = 0.2f; // let fast scrolling settle before asking pdm
    }
    if (id == 0 || pages::isSystemId(id) || m_details.titleId == id || m_detailsFuture.valid() || m_launching)
        return;
    m_detailsDelay -= dt;
    if (m_detailsDelay > 0.f)
        return;
    auto pending = std::make_shared<Details>();
    pending->titleId = id;
    pending->profile = switchu::menu::playtime::currentProfile(m_core.config());
    switchu::menu::frame_probe::mark("cards-details-profile");
    m_detailsPending = pending;
    m_detailsFuture = m_core.threadPool().submit([pending]() {
#ifdef SWITCHU_MENU
        switchu::control_cache::Meta meta{};
        if (switchu::control_cache::readMeta(pending->titleId, meta) && meta.display_version[0] != '\0')
            pending->version = meta.display_version;
        pending->lastPlayed = switchu::menu::playtime::queryLastPlayed(pending->titleId, pending->profile);
        if (!pages::isHomebrewId(pending->titleId) && !retro::isRomId(pending->titleId) &&
            R_SUCCEEDED(switchu::menu::ensureNsService("cards-details"))) {
            // Occupied size: up to 4 storages, each with the game, its update
            // and its DLC sizes (0x20 bytes per storage).
            NsApplicationOccupiedSize occ{};
            if (R_SUCCEEDED(nsCalculateApplicationOccupiedSize(pending->titleId, &occ))) {
                long long sum = 0;
                for (int k = 0; k < 4; ++k) {
                    s64 v[3] = {};
                    std::memcpy(v, occ.unk_x0 + k * 0x20 + 8, sizeof(v));
                    for (s64 x : v)
                        if (x > 0) sum += x;
                }
                pending->sizeBytes = sum;
            }
            NsApplicationContentMetaStatus st[32] = {};
            s32 n = 0;
            if (R_SUCCEEDED(nsListApplicationContentMetaStatus(pending->titleId, 0, st, 32, &n)))
                for (s32 k = 0; k < n; ++k) {
                    if (st[k].meta_type == NcmContentMetaType_Patch) pending->hasUpdate = true;
                    if (st[k].meta_type == NcmContentMetaType_AddOnContent) pending->hasDlc = true;
                }
        }
#endif
    });
}

} // namespace cards
