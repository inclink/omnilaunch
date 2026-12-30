// CardsHomeActivity, what a console needs for PS Vita games (5.0): Xenosphere, for
// its own version of Atmosphère, and Vista. Both are looked at first; what is
// missing is downloaded from its author's page when the owner says so, and
// checked byte for byte. Offered with the first PS Vita game, and at any time in
// Settings, System, PS Vita. How Xenosphere is put in, and taken out: core/Xenosphere.
// One question for all of it (5.0.1): Vista comes, then Xenosphere, the console
// restarts into its trial and, having started well, it stays. Xenosphere is only
// named in Settings, where it is taken out.
#include "cards/CardsHomeActivity.hpp"
#include "core/DebugLog.hpp"
#include "core/VitaGames.hpp"
#include "core/Xenosphere.hpp"
#include "home/HomeCore.hpp"
#include "launcher/AppletLauncher.hpp"
#include "launcher/HekateReboot.hpp"
#include "net/NetService.hpp"
#include "themeshop/ZipReader.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/ProgressDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <utility>
#ifdef SWITCHU_MENU
#include <switch.h>
#endif

namespace cards {

#ifdef SWITCHU_MENU
namespace {
namespace fs = std::filesystem;
constexpr const char* kFolder = "sdmc:/config/OmniLaunch/xenosphere";
constexpr const char* kState = "sdmc:/config/OmniLaunch/xenosphere/state.txt";
// Vista as its author published it on 2026-12-17; from there on it updates itself,
// and checks the signature of each update.
constexpr const char* kVistaUrl = "https://github.com/aks796/Vista/releases/download/v1.0.0-rc13/vista.nro";
constexpr const char* kVistaSha = "bedd9b7db7ee46d66b1d720a56518896e3c8fb4106221beac240f94040829358";
constexpr int kVistaMb = 54;
constexpr int kXenoMb = 2;

xeno::Console console() {
    xeno::Console c;
    SetSysFirmwareVersion v{};
    if (R_SUCCEEDED(setsysGetFirmwareVersion(&v))) c.firmware = {v.major, v.minor, v.micro};
    u64 api = 0, emummc = 0, usb3 = 0;
    const auto ask = [](int item, u64& out) { return R_SUCCEEDED(splGetConfig(static_cast<SplConfigItem>(item), &out)); };
    if (ask(65000, api)) // ExosphereApiVersion
        c.atmosphere = {static_cast<int>((api >> 56) & 0xFF), static_cast<int>((api >> 48) & 0xFF), static_cast<int>((api >> 40) & 0xFF)};
    c.known = c.atmosphere.known() && c.firmware.known() && ask(65007, emummc) && ask(65010, usb3); // EmummcType, ForceEnableUsb30
    c.emummc = emummc != 0;
    c.usb3 = usb3 != 0;
    return c;
}

// The package3 of the release for this console: its path, or "" and why.
std::string bring(net::NetService& net, const xeno::Console& c, const std::atomic<bool>& stop, std::string& error) {
    const xeno::Build* build = xeno::buildFor(c.atmosphere);
    if (!build) { error = "version"; return {}; }
    const std::string zip = std::string(kFolder) + "/xenosphere.zip", out = std::string(kFolder) + "/nuevo";
    std::error_code ec;
    fs::create_directories(kFolder, ec);
    fs::remove_all(out, ec);
    fs::create_directories(out, ec);
    net::Download dl;
    dl.url = xeno::url(*build);
    dl.path = zip;
    dl.maxBytes = 16u << 20;
    dl.timeoutMs = 90000;
    dl.cancel = &stop;
    auto res = net.download(dl);
    if (!res.ok() && !stop.load()) res = net.download(dl); // a network that has just come up fails once
    if (!res.ok()) {
        DebugLog::log("[xeno] %s: status=%ld %s", dl.url.c_str(), res.status, res.error.c_str());
        std::remove(zip.c_str());
        error = "net";
        return {};
    }
    themeshop::ZipExtractPolicy policy;
    policy.allowExecutablePayload = true;
    policy.requiredRoots = {"atmosphere/"};
    policy.onlyRoots = {"atmosphere/package3"};
    const auto un = themeshop::extractZipFile(zip, out, {}, policy);
    std::remove(zip.c_str());
    if (!un.success) {
        DebugLog::log("[xeno] archive: %s", un.error.c_str());
        error = "wrong";
        return {};
    }
    return out + "/atmosphere/package3";
}
} // namespace

struct CardsHomeActivity::VitaSetup {
    enum class Job { Look, Try, Keep, Remove };
    std::mutex mutex;
    std::atomic<bool> stop{false};
    Job job = Job::Look;
    bool done = false;
    xeno::Status status;
    std::string error;
    int entry = 0;
};

bool CardsHomeActivity::vitaSetupBusy() const {
    return m_vitaJob.valid() && m_vitaJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

void CardsHomeActivity::runVitaSetup(int what) {
    if (vitaSetupBusy() || !m_core.threadPool().acceptingTasks())
        return;
    using Job = VitaSetup::Job;
    const Job job = static_cast<Job>(what);
    m_vitaSetup = std::make_shared<VitaSetup>();
    m_vitaSetup->job = job;
    net::NetService* net = &m_core.net();
    try {
        m_vitaJob = m_core.threadPool().submit([m = m_vitaSetup, net, job, c = console()]() {
            xeno::Status status;
            std::string error;
            int entry = 0;
            try {
                std::error_code ec;
                if (job == Job::Look) {
                    status = xeno::look(c);
                } else if (job == Job::Keep) {
                    error = xeno::keep(c);
                } else if (job == Job::Remove) {
                    error = xeno::remove(c);
                } else if (const auto space = fs::space("sdmc:/", ec); !ec && space.available < 48ULL << 20) {
                    error = "space";
                } else if (error = xeno::prepareAgain(c, entry); error == "missing") {
                    error.clear();
                    const std::string fresh = bring(*net, c, m->stop, error);
                    if (error.empty()) error = xeno::prepare(c, fresh, entry);
                    fs::remove_all(std::string(kFolder) + "/nuevo", ec);
                }
            } catch (...) {
                error = "memory";
            }
            if (job != Job::Look) DebugLog::log("[xeno] job %d: %s entry=%d", static_cast<int>(job), error.empty() ? "ok" : error.c_str(), entry);
            std::lock_guard<std::mutex> lock(m->mutex);
            m->status = status;
            m->error = error;
            m->entry = entry;
            m->done = true;
        });
    } catch (...) {
        m_vitaSetup.reset();
    }
}

void CardsHomeActivity::stopVitaSetup() {
    if (m_vitaSetup) m_vitaSetup->stop.store(true);
    if (m_vitaJob.valid()) {
        m_vitaJob.wait();
        try { m_vitaJob.get(); } catch (...) {}
    }
}

/// `card`: the game that opens once everything is there; 0: only asked for.
void CardsHomeActivity::askVitaSetup(std::uint64_t card) {
    if (vitaSetupBusy())
        return;
    m_vitaAsked = true;
    m_vitaFor = card;
    runVitaSetup(static_cast<int>(VitaSetup::Job::Look));
}

bool CardsHomeActivity::vistaThere() const {
    std::error_code ec;
    return m_catalog.vistaIcon() != 0 || fs::is_regular_file(vita::kProgram, ec);
}

namespace {
std::string reasonText(const std::string& why, const std::string& atmosphere) {
    auto& t = nxui::I18n::instance();
    if (why == "version")
        return t.tr("cards.xeno_why_version", "Prisma HOME cannot prepare this version of Atmosphere yet.") + (atmosphere.empty() ? "" : " (" + atmosphere + ")");
    if (why == "firmware")
        return t.tr("cards.check_ams_old", "This firmware is newer than what this Atmosphere supports. Update Atmosphere.");
    if (why == "hekate")
        return t.tr("cards.xeno_why_hekate", "The console does not start from a Hekate entry that Prisma HOME can change safely.");
    if (why == "changed")
        return t.tr("cards.xeno_why_changed", "This console's Atmosphere is not the official one: it was changed by a pack or another program.");
    if (why == "net")
        return t.tr("cards.emu_failed_body2", "Check the internet connection and try again.");
    if (why == "wrong")
        return t.tr("cards.xeno_why_wrong", "The downloaded file is not the expected one, so it was not used. Look for an update of Prisma HOME.");
    if (why == "space")
        return t.tr("cards.usbmod_why_space", "It needs 48 MB free on the micro SD.");
    return t.tr("cards.usbmod_why_other", "The micro SD card could not be written.") + " (" + why + ")";
}
} // namespace

void CardsHomeActivity::sayVitaSetup(const std::string& title, const std::string& body, const std::string& go, std::function<void()> what, bool onIt) {
    if (!m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({go.empty() ? t.tr("button.ok", "OK") : t.tr("cards.usbmod_later", "Later"), []() {}, true});
    if (!go.empty()) buttons.push_back({go, std::move(what), true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(title, body, std::move(buttons), !go.empty() && onIt ? 1 : 0, {});
    focusManager().setFocus(m_userSelect.get());
}

/// The only question. `restart`: Xenosphere is missing too, so the console restarts once.
void CardsHomeActivity::askPrepareVita(std::uint64_t card, bool restart) {
    auto& t = nxui::I18n::instance();
    if (m_fetch.running()) {
        showToast(t.tr("cards.downloading_app", "Downloading app..."), "download");
        return;
    }
    const int mb = (vistaThere() ? 0 : kVistaMb) + (restart ? kXenoMb : 0);
    std::string body = t.tr("cards.vita_offer_body", "To play PS Vita games, the console has to be prepared.") + " ";
    if (restart) {
        body += t.tr("cards.vita_offer_restart", "It will restart once.");
        if (m_core.launcher().suspendedTitleId() != 0)
            body += " " + t.tr("cards.vita_offer_game", "The open game will be closed.");
    } else {
        body += t.tr("cards.vita_offer_stay", "It does not restart.");
    }
    body += "\n" + t.tr("cards.vita_offer_size", "Download:") + " ~" + std::to_string(mb) + " MB";
    if (restart)
        body += "\n\n" + t.tr("cards.vita_offer_help", "If the console does not start, hold the power button until it turns off and turn it on again: it starts as always.");
    sayVitaSetup(t.tr("cards.vita_offer_title", "Prepare PS Vita"), body, t.tr("cards.vita_offer_go", "Prepare"),
                 [this, card, restart]() { prepareVita(card, restart); });
}

/// Said yes. What would stop it halfway is looked at before anything is downloaded.
void CardsHomeActivity::prepareVita(std::uint64_t card, bool restart) {
    auto& t = nxui::I18n::instance();
    if (restart && usbBusy()) {
        showToast(t.tr("cards.usb_eject_copying", "A copy is in progress"), "usb");
        return;
    }
    if (!m_core.net().online()) {
        sayVitaSetup(t.tr("cards.net_offline", "No internet connection"), t.tr("cards.emu_offline", "Connect to the internet to download it. It is only needed once."),
                     t.tr("cards.tour_go_net", "Connect to the internet"), [this]() { openWifi(false); });
        return;
    }
    if (vistaThere()) {
        tryXenosphere();
        return;
    }
    std::error_code ec;
    const auto space = fs::space("sdmc:/", ec);
    if (!ec && space.available < 650ULL << 20) { // Vista, what it unpacks, the Vita's system and Xenosphere
        sayVitaSetup(t.tr("cards.vita_no_room", "Not enough space on the micro SD card."), t.tr("cards.vista_room", "PS Vita games need about 650 MB free, besides the games."));
        return;
    }
    if (!beginFetch(card, "Vista", kVistaUrl, vita::kProgram, kVistaSha)) {
        showToast(t.tr("cards.download_failed", "Download failed."), "warning");
        return;
    }
    m_fetchVista = true;
    m_vitaThenTry = restart;
}

// The last thing before the restart, so nothing is left halfway.
void CardsHomeActivity::tryXenosphere() {
    showToast(nxui::I18n::instance().tr("cards.usbmod_preparing", "Preparing. The console will restart..."), "download");
    runVitaSetup(static_cast<int>(VitaSetup::Job::Try));
}

// It came, or not. True: that was Vista.
bool CardsHomeActivity::vistaArrived(bool ok, std::uint64_t card) {
    if (!std::exchange(m_fetchVista, false))
        return false;
    auto& t = nxui::I18n::instance();
    const bool more = std::exchange(m_vitaThenTry, false);
    if (!ok) {
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(t.tr("cards.vista_failed", "PS Vita could not be prepared: the download failed"), "warning");
        return true;
    }
    m_catalog.refreshPageFiles(m_core.threadPool(), m_core.config());
    if (more) {
        tryXenosphere();
        return true;
    }
    m_audio.playSfx(Sfx::ConfirmPositive);
    const int index = card ? m_catalog.indexOf(card) : -1;
    if (index >= 0 && index == m_selected && onBareHome() && !m_lock.isLocked() && !m_launching && !m_leaving)
        launchVita(m_catalog.at(index));
    else
        showToast(t.tr("cards.vista_ready", "PS Vita is ready. Open a game to begin."), "download");
    return true;
}

void CardsHomeActivity::pollVitaSetup() {
    if (vitaSetupBusy())
        return;
    const bool question = m_userSelect && m_userSelect->isActive();
    if (question || m_lock.isLocked() || m_launching || m_leaving || tourCovers() || tourBuilding() || m_tip.open || m_tutorialCard > 0)
        return;
    auto& t = nxui::I18n::instance();
    if (!m_vitaSetup) {
        if (m_time < 8.f || !onBareHome())
            return;
        if (!m_vitaLooked) { // once: how a trial ended, or whether Atmosphère was updated since
            m_vitaLooked = true;
            std::error_code ec;
            if (fs::exists(kState, ec)) {
                runVitaSetup(static_cast<int>(VitaSetup::Job::Look));
                return;
            }
        }
        // The first PS Vita game, without what opens it.
        if (!(m_core.config().cards.vitaSaid & 1) && m_catalog.hasVitaGames() && !vistaThere()) {
            m_core.config().cards.vitaSaid |= 1;
            saveConfig("cards vita offer");
            askVitaSetup(0); // looked at first: the question says only what this console needs
        }
        return;
    }
    VitaSetup::Job job;
    xeno::Status st;
    std::string error;
    int entry;
    {
        std::lock_guard<std::mutex> lock(m_vitaSetup->mutex);
        if (!m_vitaSetup->done)
            return;
        job = m_vitaSetup->job;
        // What was asked for is answered over Settings or the library too; the rest waits for the row.
        if (m_vitaAsked || job != VitaSetup::Job::Look ? overlayActive() : !onBareHome())
            return;
        st = m_vitaSetup->status;
        error = m_vitaSetup->error;
        entry = m_vitaSetup->entry;
    }
    m_vitaSetup.reset(); // read
    const std::string untouched = " " + t.tr("cards.usbmod_untouched", "The console starts as before.");
    const std::string atmosphere = console().atmosphere.known() ? console().atmosphere.text() : std::string();

    if (job != VitaSetup::Job::Look) {
        if (!error.empty()) {
            if (error == "net" || error == "wrong" || error == "space" || job != VitaSetup::Job::Try) xeno::forgetTrial();
            sayVitaSetup(job == VitaSetup::Job::Remove ? t.tr("cards.xeno_remove_failed", "Xenosphere could not be taken out") : t.tr("cards.xeno_failed", "PS Vita could not be prepared"),
                         reasonText(error, atmosphere) + (job == VitaSetup::Job::Remove ? std::string() : untouched));
        } else if (job == VitaSetup::Job::Remove) {
            m_vitaReady = false;
            sayVitaSetup(t.tr("cards.xeno_removed", "Xenosphere was taken out"), t.tr("cards.xeno_removed_body", "From the next start, the console uses your original Atmosphere."));
        } else if (job == VitaSetup::Job::Keep) {
            m_audio.playSfx(Sfx::ConfirmPositive);
            if (!vistaThere()) { askVitaSetup(0); return; } // tried with 5.0, which left Vista for later
            m_vitaReady = true;
            sayVitaSetup(t.tr("cards.vita_all_ready", "PS Vita is ready"),
                         t.tr("cards.vita_kept_body", "Open a game to begin. The first time takes longer: the PS Vita's system software is downloaded from PlayStation's servers.\n\n"
                                                      "Before updating Atmosphere, take the preparation out in Settings › System › PS Vita."));
        } else {
            startPowerOut(true, [this, entry]() {
                std::string hekateError;
                if (hekate::prepareEntryReboot(entry, hekateError)) {
                    saveConfigNow("before the trial of xenosphere");
                    m_core.launcher().reboot();
                    return;
                }
                endPowerOut();
                xeno::forgetTrial();
                auto& tt = nxui::I18n::instance();
                sayVitaSetup(tt.tr("cards.xeno_failed", "PS Vita could not be prepared"), hekateError + " " + tt.tr("cards.usbmod_untouched", "The console starts as before."));
            }, []() { xeno::forgetTrial(); });
        }
        return;
    }

    const bool asked = std::exchange(m_vitaAsked, false);
    if (st.undone) {
        sayVitaSetup(t.tr("cards.xeno_undone", "Atmosphere was updated"),
                     t.tr("cards.xeno_undone_body", "The PS Vita preparation was for the previous version and was taken out. Restart the console, and prepare PS Vita again in Settings › System › PS Vita."));
        return;
    }
    if (st.trying) {
        // It started well, and the owner already said yes: it stays.
        showToast(t.tr("cards.usbmod_keeping", "Saving. Do not turn off the console..."), "download");
        runVitaSetup(static_cast<int>(VitaSetup::Job::Keep));
        return;
    }
    if (st.failed) {
        sayVitaSetup(t.tr("cards.xeno_not_started", "PS Vita could not be prepared"),
                     t.tr("cards.xeno_not_started_body", "The console started as always and nothing was changed. You can try again in Settings › System › PS Vita."));
        return;
    }
    if (!asked)
        return;
    const std::uint64_t card = m_vitaFor;
    const auto open = [this, card]() {
        m_vitaReady = true; // not looked at again in this HOME
        const int i = card ? m_catalog.indexOf(card) : -1;
        if (i < 0) return;
        m_selected = i;
        launchVita(m_catalog.at(i));
    };
    if (st.ready) {
        if (!vistaThere()) { askPrepareVita(card, false); return; }
        if (card) { open(); return; }
        m_vitaReady = true;
        if (st.ours)
            sayVitaSetup(t.tr("cards.vita_all_ready", "PS Vita is ready"),
                         t.tr("cards.vita_all_ready_ours", "Xenosphere and Vista are installed. Before updating Atmosphere, take Xenosphere out here."),
                         t.tr("cards.xeno_remove", "Take Xenosphere out"), [this]() { runVitaSetup(static_cast<int>(VitaSetup::Job::Remove)); }, false);
        else
            sayVitaSetup(t.tr("cards.vita_all_ready", "PS Vita is ready"), t.tr("cards.vita_all_ready_body", "Xenosphere and Vista are installed."));
        return;
    }
    // Tried another day and not kept: this start is not that one, so it is tried again.
    if (st.why.empty()) { askPrepareVita(card, true); return; }
    // It cannot be done from here: said, and nobody is stopped who knows better.
    const std::string body = reasonText(st.why, atmosphere) + "\n\n" + t.tr("cards.xeno_by_hand", "Its author explains how to install it from a computer: aks796.github.io/xenosphere");
    if (card && vistaThere())
        sayVitaSetup(t.tr("cards.xeno_missing", "PS Vita cannot be prepared from here"), body, t.tr("cards.vita_open", "Open Vista"), open, false);
    else
        sayVitaSetup(t.tr("cards.xeno_missing", "PS Vita cannot be prepared from here"), body);
}
#endif

} // namespace cards
