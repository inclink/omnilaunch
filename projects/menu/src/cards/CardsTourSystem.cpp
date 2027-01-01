// The welcome's work (3.9; its screens are CardsTour.cpp and CardsTourScenes.cpp), and giving Prisma HOME
// to somebody else, from Settings › System:
// - The package: the published ZIP and how this console looks (core/SharePack).
// - The rehearsal: the welcome as on a console that never had Prisma. The menu
//   starts again with settings of its own (AppConfig::kRehearsalMark); the
//   owner's are not touched, not even read. Downloads are real, but go to a
//   ends in Settings, or when the console restarts.
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsPages.hpp"
#include "cards/RetroSystems.hpp"
#include "core/DebugLog.hpp"
#include "core/SharePack.hpp"
#include "core/UpdateSource.hpp"
#include "core/SystemCheck.hpp"
#include "home/HomeCore.hpp"
#include "net/NetService.hpp"
#include "themeshop/ZipReader.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <switchu/sd_commit.hpp>
#include <sys/statvfs.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#ifdef SWITCHU_MENU
#include <switch.h>
#endif

namespace cards {

namespace fs = std::filesystem;

namespace {
constexpr const char* kPackFolder = "sdmc:/Prisma HOME/Compartir";

bool isFile(const std::string& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec) && fs::file_size(p, ec) > 0;
}

} // namespace

struct CardsHomeActivity::PackJob {
    std::atomic<int> percent{0};
    std::atomic<bool> stop{false};
    std::string path, error;
    std::future<void> work;
    int told = -1;
};

bool CardsHomeActivity::tourRehearsal() const { return AppConfig::rehearsing(); }

// ── What the console has ────────────────────────────────────────────────────
std::vector<CardsHomeActivity::Tour::Fact> CardsHomeActivity::tourFacts() {
    auto& t = nxui::I18n::instance();
    std::vector<Tour::Fact> out;
    // Atmosphere and the console's system: whether they go together.
    syscheck::Version ams, fw;
#ifdef SWITCHU_MENU
    SetSysFirmwareVersion v{};
    if (R_SUCCEEDED(setsysGetFirmwareVersion(&v))) fw = {v.major, v.minor, v.micro};
    u64 api = 0;
    if (R_SUCCEEDED(splGetConfig(static_cast<SplConfigItem>(65000), &api)))
        ams = {static_cast<int>((api >> 56) & 0xFF), static_cast<int>((api >> 48) & 0xFF), static_cast<int>((api >> 40) & 0xFF)};
#endif
    if (fw.known()) {
        const bool tooNew = syscheck::firmwareTooNew(ams, fw);
        const std::string both = "Firmware " + fw.text() + (ams.known() ? "  \xC2\xB7  Atmosph\xC3\xA8re " + ams.text() : std::string());
        out.push_back({tooNew ? "warning" : "gear", t.tr("cards.tour_f_system", "System"),
                       tooNew ? both + ". " + t.tr("cards.check_ams_old", "This firmware is newer than what this Atmosphere supports. Update Atmosphere.") : both, !tooNew});
    }
    // The package, as it was put on the card: a copy that stopped halfway shows here.
    std::string lost;
    for (const char* f : {"sdmc:/atmosphere/contents/0100000000001E00/exefs.nsp", "sdmc:/atmosphere/contents/0100000000001E01/exefs.nsp",
                          "sdmc:/switch/OmniLaunch/bin/loader.nro", retro::kPrismaDs, "sdmc:/switch/OmniLaunch/bin/overlay/main",
                          "sdmc:/switch/OmniLaunch/bin/overlay/main.npdm", "sdmc:/switch/PrismaTV/PrismaTV.nro"})
        if (lost.empty() && !isFile(f)) lost = f;
    if (!lost.empty()) DebugLog::log("[tour] missing: %s", lost.c_str());
    out.push_back({"prisma", "Prisma HOME " + localVersion(),
                   lost.empty() ? t.tr("cards.tour_f_whole", "Complete: nothing of the package is missing.")
                                : t.tr("cards.tour_f_lost", "Missing files. Extract the package on the card again:") + " " + fs::path(lost).filename().string(),
                   lost.empty()});
    struct statvfs st{};
    if (statvfs("sdmc:/", &st) == 0) {
        const double free = static_cast<double>(st.f_bavail) * static_cast<double>(st.f_frsize) / 1e9;
        char b[32];
        std::snprintf(b, sizeof(b), "%.1f GB ", free);
        out.push_back({"microsd", t.tr("cards.tour_f_card", "micro SD card"),
                       b + (free < 2.0 ? t.tr("cards.tour_f_low", "free. It is very little: make room before downloading.") : t.tr("cards.tour_f_free", "free.")), free >= 2.0});
    }
    const auto patches = syscheck::patches();
    out.push_back({syscheck::patched(patches) ? "lock" : "warning", t.tr("cards.check_patches", "Signature patches"),
                   syscheck::patched(patches)            ? t.tr("cards.tour_f_keys", "Ready.")
                   : patches == syscheck::Patches::Off ? t.tr("cards.check_patches_off", "sys-patch is on the card but does not start with the console. Turn it on and restart.")
                                                       : t.tr("cards.check_patches_none", "sys-patch was not found. Without it, installed game cards and icons made by the community do not open."),
                   syscheck::patched(patches)});
    const bool keys = !tourRehearsal() && syscheck::hasKeys();
    out.push_back({"gamecard", t.tr("cards.tour_f_cart", "Installing game cards"),
                   keys ? t.tr("cards.tour_f_keys", "Ready.")
                        : t.tr("cards.tour_f_nokeys", "Only if you want it: it needs your console's own keys, taken with Lockpick_RCM."),
                   keys});
    return out;
}

// Settings, System: the same check at any time, with what is well too.
void CardsHomeActivity::showCheck() {
    if (!m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    std::string wrong, well;
    for (const auto& f : tourFacts()) {
        if (!f.good) wrong += (wrong.empty() ? "" : "\n\n") + f.title + ": " + f.text;
        else well += (well.empty() ? "" : "\n") + f.title + ": " + f.text;
    }
    if (!m_core.net().online()) wrong += (wrong.empty() ? "" : "\n\n") + t.tr("cards.net_offline", "No internet connection") + ".";
    DebugLog::log("[check] %s", wrong.empty() ? "nothing is missing" : wrong.c_str());
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(wrong.empty() ? t.tr("cards.check_ok", "Nothing is missing") : t.tr("cards.tour_trouble", "Important notices"),
                       wrong.empty() ? well : wrong, {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
    focusManager().setFocus(m_userSelect.get());
}

// The menu closes, or the console is about to turn off.
void CardsHomeActivity::stopPack() {
    if (!m_packJob) return;
    m_packJob->stop.store(true);
    if (m_packJob->work.valid()) m_packJob->work.wait();
}

// ── The rehearsal ───────────────────────────────────────────────────────────
void CardsHomeActivity::askRehearsal() {
    if (!m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("cards.trial", "Try the welcome"),
                       t.tr("cards.trial_body", "The menu starts again as on a console that never had Prisma HOME. Your settings are kept and nothing of yours changes. "
                                                "To come back: Settings, System, or restart the console."),
                       {{t.tr("button.cancel", "Cancel"), []() {}, true}, {t.tr("cards.trial_go", "Try"), [this]() { startRehearsal(); }, true}}, 1, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::startRehearsal() {
    auto& t = nxui::I18n::instance();
    flushConfigSave("before the rehearsal");
    std::string config;
    if (std::ifstream f(AppConfig::kConfigPath, std::ios::binary); f) config.assign(std::istreambuf_iterator<char>(f), {});
    std::error_code ec;
    for (const char* p : {AppConfig::kRehearsalConfig, AppConfig::kRehearsalBackup, AppConfig::kRehearsalLook}) fs::remove(p, ec);
    // As they will see it: with this console's look, which goes in the package.
    if (const std::string look = sharepack::lookOf(config); !look.empty())
        if (std::ofstream f(AppConfig::kRehearsalLook, std::ios::binary); f) f << look;
    bool ok = false;
    if (std::FILE* f = std::fopen(AppConfig::kRehearsalMark, "w")) {
        std::fputs("Prisma HOME: probando la bienvenida\n", f);
        ok = std::fclose(f) == 0;
    }
    switchu::commitSdCard("rehearsal");
    DebugLog::log("[tour] rehearsal: %s", ok ? "starts" : "NOT written");
    if (!ok) {
        showToast(t.tr("cards.save_failed", "The change could not be saved"));
        return;
    }
    app().requestExit(); // the daemon opens the menu again, with the other settings
}

void CardsHomeActivity::endRehearsal() {
    AppConfig::endRehearsal();
    switchu::commitSdCard("rehearsal over");
    DebugLog::log("[tour] rehearsal over");
    app().requestExit();
}

// ── The package ─────────────────────────────────────────────────────────────
void CardsHomeActivity::startPack() {
    auto& t = nxui::I18n::instance();
    if (m_packJob) {
        showToast(t.tr("cards.pack_busy", "The package is being made"), "download");
        return;
    }
    if (!m_core.net().online()) {
        showToast(t.tr("cards.net_offline", "No internet connection"), "wifi_off");
        return;
    }
    if (!m_core.threadPool().acceptingTasks())
        return;
    flushConfigSave("before the package");
    std::string config;
    // In a rehearsal as well, the look is the owner's.
    if (std::ifstream f(AppConfig::kConfigPath, std::ios::binary); f) config.assign(std::istreambuf_iterator<char>(f), {});
    auto job = std::make_shared<PackJob>();
    net::NetService* service = &m_core.net();
    try {
        job->work = m_core.threadPool().submit([raw = job.get(), service, config]() {
            PackJob& j = *raw;
            std::error_code ec;
            fs::create_directories(kPackFolder, ec);
            const std::string part = std::string(kPackFolder) + "/paquete.part", unpacked = std::string(kPackFolder) + "/paquete.tmp";
            try {
                const auto found = updates::latest(updateAsker(service), updates::readCode(), 0);
                net::Download dl;
                dl.url = found.url; // none: it fails, and says so
                dl.path = part;
                dl.maxBytes = 200ULL << 20;
                dl.cancel = &j.stop;
                dl.progress = [&j](std::uint64_t done, std::uint64_t total) {
                    if (total) j.percent.store(static_cast<int>(done * 100 / total));
                };
                const auto res = service->download(dl);
                DebugLog::log("[pack] HTTP %ld %s", res.status, res.error.c_str());
                if (!res.ok()) {
                    j.error = "download";
                } else if (const std::string lost = sharepack::missing(sharepack::names(part)); !lost.empty()) {
                    DebugLog::log("[pack] not in it: %s", lost.c_str());
                    j.error = "incomplete";
                } else {
                    // The version is that of the ZIP, which can be newer than this console's.
                    themeshop::ZipExtractPolicy policy;
                    policy.allowExecutablePayload = true;
                    policy.onlyRoots = {"switch/OmniLaunch/version.txt"};
                    std::string version;
                    if (themeshop::extractZipFile(part, unpacked, {}, policy).success)
                        std::ifstream(unpacked + "/switch/OmniLaunch/version.txt") >> version;
                    fs::remove_all(unpacked, ec);
                    if (version.empty() || version.find_first_not_of("0123456789.") != std::string::npos) version = localVersion();
                    std::vector<std::pair<std::string, std::string>> more{{"LEEME Prisma HOME.txt", sharepack::readMe(version)}};
                    if (const std::string look = sharepack::lookOf(config); !look.empty()) more.emplace_back(sharepack::kLookInZip, look);
                    if (sharepack::append(part, more, j.error)) {
                        j.path = std::string(kPackFolder) + "/Prisma HOME " + version + ".zip";
                        fs::remove(j.path, ec);
                        if (std::rename(part.c_str(), j.path.c_str()) != 0) j.error = "rename";
                    }
                }
            } catch (const std::exception& e) {
                j.error = e.what();
            }
            fs::remove(part, ec);
            switchu::commitSdCard("package");
            DebugLog::log("[pack] %s %s", j.path.c_str(), j.error.empty() ? "done" : j.error.c_str());
        });
    } catch (...) {
        return;
    }
    m_packJob = job;
    m_audio.playSfx(Sfx::ConfirmPositive);
    showToast(t.tr("cards.pack_making", "Making the package. You can go on using the console."), "download");
}

void CardsHomeActivity::pollPack() {
    if (!m_packJob || m_packJob->work.wait_for(std::chrono::seconds(0)) != std::future_status::ready || !m_userSelect || m_userSelect->isActive() ||
        m_launching || m_leaving)
        return;
    auto& t = nxui::I18n::instance();
    const auto job = std::move(m_packJob);
    m_packJob.reset();
    if (!job->error.empty()) {
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(t.tr("cards.pack_failed", "The package could not be made. Try again."));
        return;
    }
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("cards.pack_done", "The package is ready"),
                       t.tr("cards.pack_done_body", "It is in Prisma HOME/Compartir. It has the whole menu and your look, and nothing personal. Whoever gets it "
                                                    "extracts it on the root of the micro SD card of a console with Atmosphere."),
                       {{t.tr("cards.report_close", "Close"), []() {}, true},
                        {t.tr("cards.send_go", "Send"), [this, path = job->path]() {
                             m_sheet.close();
                             openMusicShare({path}, true);
                         }, true}}, 1, {});
    focusManager().setFocus(m_userSelect.get());
}

// Its rows in Settings › System.
void CardsHomeActivity::addShareRows(CardsSheet::Section& s) {
    auto& t = nxui::I18n::instance();
    CardsSheet::Row guide;
    guide.label = t.tr("cards.guide", "Guide");
    guide.detail = t.tr("cards.guide_desc", "Tips and features of Prisma HOME");
    guide.opens = true;
    guide.onA = [this]() { openGuide(); };
    s.rows.push_back(std::move(guide));
    CardsSheet::Row check;
    check.label = t.tr("cards.check", "Check the console");
    check.detail = t.tr("cards.check_desc", "Says whether something is missing, and how to solve it");
    check.opens = true;
    check.onA = [this]() { showCheck(); };
    s.rows.push_back(std::move(check));
    CardsSheet::Row vita;
    vita.label = t.tr("cards.page_ps_vita", "PS Vita");
    vita.detail = t.tr("cards.vita_setup_desc", "Checks and installs what its games need");
    vita.opens = true;
    vita.onA = [this]() { askVitaSetup(0); };
    s.rows.push_back(std::move(vita));
    CardsSheet::Row direct;
    direct.label = t.tr("cards.hek_row", "Start straight in Prisma HOME");
    direct.detail = t.tr("cards.hek_row_desc", "Without waiting in Hekate's menu");
    direct.toggle = [this]() { return startsDirect(); };
    direct.onA = [this]() { askHekateDirect(); };
    s.rows.push_back(std::move(direct));
    CardsSheet::Row pack;
    pack.label = t.tr("cards.pack", "Package to share Prisma HOME");
    pack.detail = t.tr("cards.pack_desc", "Everything needed, with your look and nothing personal");
    pack.value = [this]() { return m_packJob ? std::to_string(m_packJob->percent.load()) + " %" : std::string(); };
    pack.onA = [this]() { startPack(); };
    s.rows.push_back(std::move(pack));
    CardsSheet::Row trial;
    if (tourRehearsal()) {
        trial.label = t.tr("cards.tour_mine", "Back to my Prisma");
        trial.detail = t.tr("cards.trial_now", "You are seeing it as on a new console");
        trial.onA = [this]() { m_sheet.close(); endRehearsal(); };
    } else {
        trial.label = t.tr("cards.trial", "Try the welcome");
        trial.detail = t.tr("cards.trial_desc", "As on a new console, without touching yours");
        trial.onA = [this]() { askRehearsal(); };
    }
    s.rows.push_back(std::move(trial));
}

} // namespace cards
