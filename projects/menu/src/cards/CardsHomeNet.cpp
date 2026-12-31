// CardsHomeActivity, media app downloads, connection check and speed test.

#include "cards/CardsHomeActivity.hpp"
#include "cards/RetroSystems.hpp"
#include "widgets/OverlayDialog.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/ProgressDialog.hpp"
#include "themeshop/ThemeHttp.hpp"
#include <nxui/core/I18n.hpp>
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
#include <utility>
#include <switch.h>

namespace cards {

// Media app fetch (TikTok, BrowseNX): a progress dialog says what is happening
// (downloading with size and percentage, then installing) and offers Cancel.
// When the app arrives it opens at once, as CardsNX, if nothing else has taken
// the screen meanwhile.
void CardsHomeActivity::stopBrowserDownload() {
    m_fetch.stop();
    stopPack();
    stopVitaSetup();
    finishTweaks();
    finishMods();
}

void CardsHomeActivity::startAppFetch(const CardEntry& card) {
    auto& i18n = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    if (m_fetch.running()) {
        showToast(i18n.tr("cards.downloading_app", "Downloading app..."));
        return;
    }
    if (!m_core.net().online()) {
        showToast(i18n.tr("cards.net_offline", "No internet connection"));
        return;
    }
    beginFetch(card.app.titleId, card.app.title, card.downloadUrl, card.homebrewPath);
}

bool CardsHomeActivity::beginFetch(std::uint64_t cardId, const std::string& name, const std::string& url, const std::string& dest,
                                   const std::string& sha256, const home::AppFetch::Release& release) {
    auto& i18n = nxui::I18n::instance();
    if (!m_fetch.start(m_core.net(), m_core.threadPool(), url, dest, name, sha256, release))
        return false;
    m_fetchCardId = cardId;
    m_fetchCore.clear();
    m_fetchVista = m_vitaThenTry = false;
    if (!m_fetchProgress) {
        m_fetchProgress = std::make_shared<ProgressDialog>();
        m_fetchProgress->setFont(&m_font);
        m_fetchProgress->setSmallFont(&m_fontSmall);
        m_fetchProgress->setTheme(&m_overlayTheme);
        m_fetchProgress->setRect({0, 0, 1280, 720});
    }
    std::string title = i18n.tr("cards.fetch_title", "Getting {app}");
    if (const auto at = title.find("{app}"); at != std::string::npos)
        title.replace(at, 5, name);
    m_fetchProgress->show(title, i18n.tr("cards.fetch_connecting", "Connecting to GitHub..."), -1.f);
    m_fetchProgress->setCancelAction(i18n.tr("button.cancel", "Cancel"), [this]() {
        m_fetch.cancel();
        if (m_fetchProgress)
            m_fetchProgress->markCancelling(nxui::I18n::instance().tr("cards.fetch_cancelling", "Cancelling..."));
    });
    focusManager().setFocus(m_fetchProgress.get());
    DebugLog::log("[cards] fetch %s -> %s", url.c_str(), dest.c_str());
    return true;
}

// The emulator a ROM needs, the first time it needs it (4.3). `rom`: the card
// that opens once it is here; 0: whoever asked says it again (an online room).
void CardsHomeActivity::offerEmulator(std::uint64_t rom, const std::string& system, const std::string& core) {
    if (!m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    const retro::Wanted want = retro::wantedCore(core);
    const auto later = [this, rom, system, core]() { offerEmulator(rom, system, core); };
    const auto say = [&](const std::string& body, const std::string& go, std::function<void()> what) {
        m_audio.playSfx(Sfx::ModalShow);
        std::vector<OverlayDialog::ButtonDef> buttons;
        buttons.push_back({go.empty() ? t.tr("button.ok", "OK") : t.tr("cards.tour_not_now", "Not now"), []() {}, true});
        if (!go.empty()) buttons.push_back({go, std::move(what), true});
        const int last = static_cast<int>(buttons.size()) - 1;
        m_userSelect->show(t.tr("cards.emu_title", "This game needs its emulator"), body, std::move(buttons), last, {});
        focusManager().setFocus(m_userSelect.get());
    };
    if (m_fetch.running()) {
        showToast(t.tr("cards.downloading_app", "Downloading app..."), "download");
        return;
    }
    if (!m_core.net().online()) {
        say(t.tr("cards.emu_offline", "Connect to the internet to download it. It is only needed once."), t.tr("cards.tour_go_net", "Connect to the internet"),
            [this]() { openWifi(false); });
        return;
    }
    // The archive, what is in it and some air.
    struct statvfs st{};
    const double freeMb = statvfs("sdmc:/", &st) == 0 ? static_cast<double>(st.f_bavail) * static_cast<double>(st.f_frsize) / 1e6 : 1e9;
    if (freeMb < 3.0 * std::max(want.mb, 20) + 50.0) {
        say(t.tr("cards.emu_space", "There is not enough space on the micro SD card to download it. Make room and try again."), {}, {});
        return;
    }
    std::string body = system + (want.mb > 0 ? "  \xC2\xB7  ~" + std::to_string(want.mb) + " MB" : std::string()) + "\n\n" +
                       (rom ? t.tr("cards.emu_body", "It is downloaded only once. The game opens when it is ready.")
                            : t.tr("cards.emu_body_room", "It is downloaded only once. Then, join the room again."));
    if (core == "cachalote")
        body += "\n\n" + t.tr("cards.emu_cachalote", "Cachalote, by Olmectron, plays GameCube, Wii and Wii U. It is an early version: some games may fail.");
    if (core == "toronja")
        body += "\n\n" + t.tr("cards.emu_toronja", "Toronja Loader, by Olmectron, plays Nintendo 3DS. The first time, it prepares each game for up to a minute. It is an early version: some games may fail.");
    say(body, rom ? t.tr("cards.emu_go", "Download and play") : t.tr("cards.tour_download", "Download"), [this, rom, system, want, later]() {
        if (!m_core.net().online()) { later(); return; }
        if (beginFetch(rom, system, want.url, want.path, want.sha256, {want.repo, want.suffix, want.entry})) {
            m_fetchCore = want.file;
            m_fetchSystem = system;
        } else {
            showToast(nxui::I18n::instance().tr("cards.download_failed", "Download failed."), "warning");
        }
    });
}

// It came, or not. True: that was an emulator.
bool CardsHomeActivity::emulatorArrived(bool ok, std::uint64_t rom) {
    if (m_fetchCore.empty())
        return false;
    auto& t = nxui::I18n::instance();
    const std::string core = std::exchange(m_fetchCore, {}), system = std::exchange(m_fetchSystem, {});
    const bool busy = overlayActive(true) || m_sheet.isOpen() || m_musicSheet.isOpen() || m_newsSheet.isOpen() || m_dotsOpen || m_powerOpen ||
                      m_cardOptOpen || m_moving || m_launching || m_leaving || m_lock.isLocked();
    if (!ok) {
        if (busy || !m_userSelect) {
            showToast(t.tr("cards.emu_failed", "The emulator could not be downloaded"), "warning");
            return true;
        }
        m_audio.playSfx(Sfx::ToggleOff);
        m_userSelect->show(t.tr("cards.emu_failed", "The emulator could not be downloaded"),
                           t.tr("cards.emu_failed_body", "Check the internet connection and try again. Your game was not changed."),
                           {{t.tr("cards.tour_not_now", "Not now"), []() {}, true},
                            {t.tr("cards.tour_retry", "Try again"), [this, rom, system, core]() { offerEmulator(rom, system, core); }, true}},
                           1, {});
        focusManager().setFocus(m_userSelect.get());
        return true;
    }
    const int index = rom ? m_catalog.indexOf(rom) : -1;
    if (!busy && index >= 0 && index == m_selected) {
        launchTitle(m_catalog.at(index));
        return true;
    }
    m_catalog.refreshPageFiles(m_core.threadPool(), m_core.config());
    m_audio.playSfx(Sfx::ConfirmPositive);
    showToast(t.tr("cards.emu_ready", "Emulator ready"), "download");
    return true;
}

void CardsHomeActivity::pollBrowserDownload() {
    auto& i18n = nxui::I18n::instance();
    const auto state = m_fetch.poll();
    if (state == home::AppFetch::Running) {
        if (m_fetchProgress && m_fetchProgress->isActive() && !m_fetchProgress->cancelRequested()) {
            std::string message;
            if (m_fetch.installing()) {
                message = i18n.tr("cards.fetch_installing", "Installing...");
            } else if (m_fetch.received() > 0) {
                char size[48];
                const double mb = static_cast<double>(m_fetch.received()) / (1024.0 * 1024.0);
                if (m_fetch.total() > 0)
                    std::snprintf(size, sizeof(size), " %.1f / %.1f MB", mb,
                                  static_cast<double>(m_fetch.total()) / (1024.0 * 1024.0));
                else
                    std::snprintf(size, sizeof(size), " %.1f MB", mb);
                message = i18n.tr("cards.fetch_downloading", "Downloading...") + size;
            } else {
                message = i18n.tr("cards.fetch_connecting", "Connecting to GitHub...");
            }
            m_fetchProgress->updateState(message, m_fetch.progress());
        }
        return;
    }
    if (state == home::AppFetch::Idle)
        return;
    if (m_fetchProgress)
        m_fetchProgress->hide();
    const std::uint64_t id = m_fetchCardId;
    m_fetchCardId = 0;
    if (state == home::AppFetch::Cancelled) {
        m_fetchCore.clear();
        m_fetchVista = m_vitaThenTry = false;
        showToast(i18n.tr("cards.fetch_cancelled", "Download cancelled."));
        return;
    }
    if (emulatorArrived(state == home::AppFetch::Done, id) || vistaArrived(state == home::AppFetch::Done, id))
        return;
    if (state != home::AppFetch::Done) {
        showToast(i18n.tr("cards.download_failed", "Download failed."));
        return;
    }
    // The completed worker proves installation; no SD probe is needed here.
    m_catalog.noteInstalled(id);
    m_catalog.refreshPageFiles(m_core.threadPool(), m_core.config());
    m_catalog.rebuild(m_core.config());
    const bool busy = overlayActive(true) || m_sheet.isOpen() || m_musicSheet.isOpen() || m_newsSheet.isOpen() ||
                      m_dotsOpen || m_powerOpen || m_cardOptOpen || m_moving || m_launching || m_leaving ||
                      m_lock.isLocked();
    const int index = m_catalog.indexOf(id);
    if (busy || index < 0 || index != m_selected) {
        showToast(i18n.tr("cards.download_done", "Download complete!"));
        return;
    }
    launchTitle(m_catalog.at(index));
}

// ── Internet: connection check (HomeNX G1, C-NET-1) ─────────────────────────
// Network state plus one verified HTTPS request through NetService, on the
// Core pool. Cloudflare's 204 endpoint, as HomeNX uses for its test; the full
// speed test (C-NET-7) is G4.
void CardsHomeActivity::startNetCheck() {
    auto& tr = nxui::I18n::instance();
    if (m_netCheck.valid()) {
        showToast(tr.tr("cards.net_checking", "Checking the connection..."));
        return;
    }
    // The pool is shut down only on the main thread, after this frontend.
    if (!m_core.threadPool().acceptingTasks())
        return;
    showToast(tr.tr("cards.net_checking", "Checking the connection..."));
    net::NetService* service = &m_core.net();
    auto promise = std::make_shared<std::promise<std::string>>();
    m_netCheck = promise->get_future();
    // Texts are looked up here, on the main thread; the worker only picks one.
    struct Texts { std::string connecting, offline, ok, failed; };
    Texts texts{tr.tr("cards.net_connecting", "Connecting..."),
                tr.tr("cards.net_offline", "No internet connection"),
                tr.tr("cards.net_ok", "Connected"),
                tr.tr("cards.net_failed", "Connected, with an error in the test: ")};
    m_core.threadPool().submit([service, promise, texts]() {
        std::string text;
        const net::NetState state = service->state();
        if (state != net::NetState::Online) {
            text = state == net::NetState::Connecting ? texts.connecting : texts.offline;
        } else {
            net::Request req;
            req.method = "HEAD";
            req.url = "https://cp.cloudflare.com/generate_204";
            req.timeoutMs = 8000;
            req.attempts = 1;
            const net::Response res = service->request(req);
            char ms[32];
            std::snprintf(ms, sizeof(ms), " (%u ms)", res.elapsedMs);
            if (res.cancelled)
                text.clear();
            else if (res.status == 204 || res.ok())
                text = texts.ok + ms;
            else
                text = texts.failed +
                       (res.error.empty() ? "HTTP " + std::to_string(res.status) : res.error);
        }
        DebugLog::log("[net] connection check: %s", text.empty() ? "cancelled" : text.c_str());
        promise->set_value(std::move(text));
    });
}

void CardsHomeActivity::pollNetCheck() {
    if (m_speedJob.valid() && m_speedJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try { m_speedJob.get(); } catch (...) {}
    }
    if (!m_netCheck.valid() ||
        m_netCheck.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    const std::string text = m_netCheck.get();
    if (!text.empty())
        showToast(text);
}

// ── Internet: connection test (HomeNX G4, C-NET-7) ──────────────────────────
// Ping, download and upload against the project server's keyed /speedtest/
// endpoints (themeshop::http::speedProbe, the only code that sends the key).
// HomeNX used Cloudflare/Tele2 and a STUN NAT probe; OmniLaunch measures
// against its own server only.
namespace {
std::string speedText(int kbps) {
    char buf[32];
    if (kbps >= 1000)
        std::snprintf(buf, sizeof(buf), "%.1f Mbps", static_cast<double>(kbps) / 1000.0);
    else
        std::snprintf(buf, sizeof(buf), "%d kbps", kbps);
    return buf;
}
} // namespace

void CardsHomeActivity::openSpeedTest() {
    auto& i18n = nxui::I18n::instance();
    if (!m_speed)
        m_speed = std::make_shared<SpeedTest>();
    auto st = m_speed;
    using Row = CardsSheet::Row;
    auto value = [st](int which) {
        return [st, which]() -> std::string {
            auto& tr = nxui::I18n::instance();
            const int stage = st->stage.load();
            if (stage == 0) return "-";
            const int v = which == 1 ? st->pingMs.load() : which == 2 ? st->downKbps.load() : st->upKbps.load();
            if (v >= 0) return which == 1 ? std::to_string(v) + " ms" : speedText(v);
            if (stage == which) return "...";
            if ( stage > which && st->online.load()) return tr.tr("cards.speed_failed", "Couldn't test");
            return "-";
        };
    };
    Row status;
    status.label = i18n.tr("cards.speed_status", "Connection");
    status.enabled = false;
    status.value = [st]() -> std::string {
        auto& tr = nxui::I18n::instance();
        const int stage = st->stage.load();
        if (stage == 0) return tr.tr("cards.speed_ready", "Press A on Start test");
        if (stage < 4) return tr.tr("cards.speed_running", "Testing...");
        if (!st->online.load()) return tr.tr("cards.net_offline", "No internet connection");
        return st->failed.load() ? tr.tr("cards.speed_partial", "Connected, some tests failed")
                                 : tr.tr("cards.speed_done", "Connected");
    };
    Row signal;
    signal.label = i18n.tr("cards.speed_signal", "Signal");
    signal.enabled = false;
    signal.value = [st]() -> std::string {
        const int s = st->signal.load();
        if (s < 0) return "-";
        if (s >= 4) return nxui::I18n::instance().tr("cards.speed_wired", "Wired");
        return std::string(static_cast<std::size_t>(s), '|') + std::string(static_cast<std::size_t>(3 - s), '.');
    };
    Row ping;
    ping.label = "Ping";
    ping.enabled = false;
    ping.value = value(1);
    Row down;
    down.label = i18n.tr("cards.speed_down", "Download");
    down.enabled = false;
    down.value = value(2);
    Row up;
    up.label = i18n.tr("cards.speed_up", "Upload");
    up.enabled = false;
    up.value = value(3);
    Row run;
    run.label = i18n.tr("cards.speed_start", "Start test");
    run.detail = i18n.tr("cards.speed_note", "About 20 seconds");
    run.onA = [this]() { startSpeedTest(); };
    const std::string name = i18n.tr("cards.speed_test", "Connection test");
    std::vector<CardsSheet::Section> sections{{std::string(), {run, status, signal, ping, down, up}}};
    if (m_subSheetTitle == name && m_sheet.title() == name)
        m_sheet.open(name, std::move(sections));
    else
        openSubSheet(name, std::move(sections));
}

void CardsHomeActivity::startSpeedTest() {
    if (m_speedJob.valid() || !m_speed)
        return; // one run at a time; the sheet shows its progress
    if (!m_core.threadPool().acceptingTasks())
        return;
    // A fresh state per run, so a finished worker never writes into the next.
    auto st = std::make_shared<SpeedTest>();
    st->stage = 1;
    m_speed = st;
    openSpeedTest(); // rebind the rows to the new state, focus stays on Start
    net::NetService* service = &m_core.net();
    try {
        m_speedJob = m_core.threadPool().submit([st, service]() {
#ifdef SWITCHU_MENU
            NifmInternetConnectionType type{};
            u32 strength = 0;
            NifmInternetConnectionStatus status{};
            if (R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status)))
                st->signal = type == NifmInternetConnectionType_WiFi ? static_cast<int>(strength) : 4;
#endif
            st->online = service->state() == net::NetState::Online;
            if (!st->online || st->stop) {
                st->stage = 4;
                return;
            }
            using themeshop::http::SpeedProbeKind;
            auto p = themeshop::http::speedProbe(SpeedProbeKind::Ping, 8000, &st->stop);
            if (p.ok) st->pingMs = std::max(1, static_cast<int>(p.rttMs + 0.5));
            else st->failed = true;
            if (st->stop || p.cancelled) { st->stage = 4; return; }
            st->stage = 2;
            auto d = themeshop::http::speedProbe(SpeedProbeKind::Download, 8000, &st->stop);
            if (d.kbps() > 0) st->downKbps = d.kbps();
            else st->failed = true;
            if (st->stop || d.cancelled) { st->stage = 4; return; }
            st->stage = 3;
            auto u = themeshop::http::speedProbe(SpeedProbeKind::Upload, 8000, &st->stop);
            if (u.kbps() > 0) st->upKbps = u.kbps();
            else st->failed = true;
            DebugLog::log("[speedtest] result ping=%d down=%d up=%d kbps signal=%d", st->pingMs.load(),
                          st->downKbps.load(), st->upKbps.load(), st->signal.load());
            st->stage = 4;
        });
    } catch (...) {
        st->stage = 0; // pool shutting down
    }
}

void CardsHomeActivity::stopSpeedTest() {
    if (m_speed)
        m_speed->stop = true;
    if (m_speedJob.valid()) {
        m_speedJob.wait();
        try { m_speedJob.get(); } catch (...) {}
    }
}

} // namespace cards
