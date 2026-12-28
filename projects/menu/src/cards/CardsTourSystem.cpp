// The welcome's work (3.9; its screens are CardsTour.cpp and CardsTourScenes.cpp), and giving Prisma HOME
// to somebody else, from Settings › System:
// - The package: the published ZIP and how this console looks (core/SharePack).
// - The rehearsal: the welcome as on a console that never had Prisma. The menu
//   starts again with settings of its own (AppConfig::kRehearsalMark); the
//   owner's are not touched, not even read. Downloads are real, but go to a
//   folder that is deleted. It ends in Settings, or when the console restarts.
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsPages.hpp"
#include "cards/RetroSystems.hpp"
#include "core/DebugLog.hpp"
#include "core/SharePack.hpp"
#include "home/AppFetch.hpp"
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
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#ifdef SWITCHU_MENU
#include <switch.h>
#endif

namespace cards {

namespace fs = std::filesystem;

namespace {
constexpr const char* kCores = "https://buildbot.libretro.com/nightly/nintendo/switch/libnx/latest/";
constexpr const char* kTrial = "sdmc:/config/OmniLaunch/ensayo"; // what a rehearsal downloads
constexpr const char* kWork = "sdmc:/config/OmniLaunch/tmp/tour";
constexpr const char* kPackage = "https://github.com/inclink/omnilaunch/releases/latest/download/OmniLaunch.zip";
constexpr const char* kPackFolder = "sdmc:/Prisma HOME/Compartir";

bool isFile(const std::string& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec) && fs::file_size(p, ec) > 0;
}

bool isNro(const std::string& path) {
    char magic[4] = {};
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    const bool ok = std::fseek(f, 0x10, SEEK_SET) == 0 && std::fread(magic, 1, 4, f) == 4 && std::memcmp(magic, "NRO0", 4) == 0;
    std::fclose(f);
    return ok;
}

// The file in its place, whole or not at all.
bool putInPlace(const std::string& from, const std::string& to) {
    std::error_code ec;
    fs::create_directories(fs::path(to).parent_path(), ec);
    const std::string old = to + ".old";
    fs::remove(old, ec);
    const bool had = fs::exists(to, ec);
    if (had && std::rename(to.c_str(), old.c_str()) != 0) return false;
    if (std::rename(from.c_str(), to.c_str()) != 0) {
        if (had) std::rename(old.c_str(), to.c_str());
        return false;
    }
    fs::remove(old, ec);
    return true;
}
} // namespace

struct CardsHomeActivity::TourJob {
    struct One { int item; std::string url, dest; };
    std::vector<One> list;
    std::atomic<int> at{0};
    std::atomic<float> fraction{0.f};
    std::atomic<bool> stop{false};
    std::vector<char> good; // read once `work` ends
    bool trial = false;
    std::future<void> work;
};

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
#ifdef SWITCHU_MENU
    std::string versions;
    SetSysFirmwareVersion fw{};
    if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw))) versions = t.tr("cards.set_system_version", "System version") + " " + fw.display_version;
    u64 ams = 0;
    if (R_SUCCEEDED(splGetConfig(static_cast<SplConfigItem>(65000), &ams))) {
        char b[48];
        std::snprintf(b, sizeof(b), "%sAtmosphere %u.%u.%u", versions.empty() ? "" : "  \xC2\xB7  ", static_cast<unsigned>((ams >> 56) & 0xFF),
                      static_cast<unsigned>((ams >> 48) & 0xFF), static_cast<unsigned>((ams >> 40) & 0xFF));
        versions += b;
    }
    out.push_back({"gear", t.tr("cards.tour_f_system", "System"), versions, true});
#endif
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
    const bool keys = !tourRehearsal() && isFile("sdmc:/switch/prod.keys");
    out.push_back({"gamecard", t.tr("cards.tour_f_cart", "Installing game cards"),
                   keys ? t.tr("cards.tour_f_keys", "Ready.")
                        : t.tr("cards.tour_f_nokeys", "Only if you want it: it needs your console's own keys, taken with Lockpick_RCM."),
                   keys});
    return out;
}

// ── What can be downloaded ──────────────────────────────────────────────────
std::vector<CardsHomeActivity::Tour::Item> CardsHomeActivity::tourItems() {
    auto& t = nxui::I18n::instance();
    const bool trial = tourRehearsal();
    std::vector<Tour::Item> out;
    // The first emulator of each console, as its tab opens it (RetroSystems).
    static constexpr struct { int page, mb; } kSystems[] = {{11, 11}, {12, 11}, {13, 12}, {14, 11}, {15, 17}, {18, 11}, {10, 26}};
    for (const auto& k : kSystems) {
        const retro::System* sys = retro::byPage(k.page);
        if (!sys || sys->cores.empty()) continue;
        const std::string file = std::string(sys->cores.front()) + "_libretro_libnx.nro";
        std::string icon = sys->icon;
        if (icon.size() > 4) icon.resize(icon.size() - 4); // without .png
        Tour::Item item{retro::pageName(k.page), "../" + icon, std::string(kCores) + file + ".zip", "sdmc:/retroarch/cores/" + file, k.mb};
        item.have = !trial && !retro::coreFor(*sys).empty();
        out.push_back(std::move(item));
    }
    Tour::Item web{t.tr("cards.tour_i_web", "Web browser"), "browser", home::kBrowserUrl, home::browserDownloadPath(), 14};
    web.have = !trial && !home::installedBrowserPath().empty();
    out.push_back(std::move(web));
    return out;
}

void CardsHomeActivity::startTourDownloads() {
    auto& s = m_tour;
    if (m_tourJob || !m_core.threadPool().acceptingTasks())
        return;
    // Closing the menu (a game, turning off) stops it: the next times it goes on.
    if (s.open && !s.rehearsal) {
        m_core.config().cards.tourCores = 3;
        saveConfig("tour cores");
    }
    auto job = std::make_shared<TourJob>();
    job->trial = s.rehearsal;
    for (int i = 0; i < static_cast<int>(s.items.size()); ++i) {
        auto& item = s.items[static_cast<std::size_t>(i)];
        item.bad = false;
        if (item.have) continue;
        job->list.push_back({i, item.url, job->trial ? std::string(kTrial) + "/" + fs::path(item.dest).filename().string() : item.dest});
    }
    job->good.assign(job->list.size(), 0);
    net::NetService* service = &m_core.net();
    try {
        job->work = m_core.threadPool().submit([raw = job.get(), service]() {
            TourJob& j = *raw; // whoever drops the job waits for this first
            std::error_code ec;
            for (std::size_t n = 0; n < j.list.size() && !j.stop.load(); ++n) {
                j.fraction.store(0.f);
                j.at.store(static_cast<int>(n));
                const auto& one = j.list[n];
                const bool zip = one.url.size() > 4 && one.url.compare(one.url.size() - 4, 4, ".zip") == 0;
                const std::string part = std::string(kWork) + "/download.part", folder = std::string(kWork) + "/files";
                try {
                    // Twice: a network that has just come up fails once.
                    for (int again = 0; again < 2 && !j.good[n] && !j.stop.load(); ++again) {
                        fs::remove_all(kWork, ec);
                        fs::create_directories(folder, ec);
                        net::Download dl;
                        dl.url = one.url;
                        dl.path = part;
                        dl.timeoutMs = 300000;
                        dl.cancel = &j.stop;
                        dl.progress = [&j](std::uint64_t done, std::uint64_t total) {
                            if (total) j.fraction.store(static_cast<float>(static_cast<double>(done) / static_cast<double>(total)));
                        };
                        const auto res = service->download(dl);
                        std::string file = part;
                        bool ok = res.ok();
                        if (ok && zip) {
                            themeshop::ZipExtractPolicy policy;
                            policy.allowExecutablePayload = true;
                            const auto un = themeshop::extractZipFile(part, folder, {}, policy);
                            file.clear();
                            for (fs::recursive_directory_iterator it(folder, ec), end; un.success && !ec && it != end; it.increment(ec))
                                if (it->path().extension() == ".nro") file = it->path().string();
                            ok = un.success && !file.empty();
                            if (!un.success) DebugLog::log("[tour] unzip: %s", un.error.c_str());
                        }
                        ok = ok && isNro(file) && !j.stop.load() && putInPlace(file, one.dest);
                        j.good[n] = ok ? 1 : 0;
                        DebugLog::log("[tour] %s: HTTP %ld %s, %s", one.url.c_str(), res.status, res.error.c_str(), ok ? "in place" : "failed");
                    }
                } catch (const std::exception& e) {
                    DebugLog::log("[tour] %s: %s", one.url.c_str(), e.what());
                }
            }
            fs::remove_all(kWork, ec);
            if (j.trial) fs::remove_all(kTrial, ec); // it was to see that it works
            switchu::commitSdCard("tour downloads");
        });
    } catch (...) {
        return;
    }
    m_tourJob = job;
    s.busy = true;
    s.failed = false;
    s.count = static_cast<int>(job->list.size());
    s.done = 0;
}

// What the welcome began to download and could not finish, at another start.
void CardsHomeActivity::resumeTourDownloads() {
    auto& left = m_core.config().cards.tourCores;
    if (left <= 0 || m_tourResumed || m_tourJob || m_time < 12.f || m_launching || m_leaving || tourRehearsal() || !m_core.net().online())
        return;
    m_tourResumed = true;
    --left;
    m_tour.items = tourItems();
    if (std::all_of(m_tour.items.begin(), m_tour.items.end(), [](const auto& i) { return i.have; })) {
        left = 0;
    } else {
        DebugLog::log("[tour] the downloads go on (%d more time(s) if it fails)", left);
        startTourDownloads();
    }
    saveConfig("tour cores");
}

void CardsHomeActivity::cancelTourDownloads() {
    if (m_tourJob) m_tourJob->stop.store(true);
}

// The menu closes, or the console is about to turn off.
void CardsHomeActivity::stopTourWork() {
    cancelTourDownloads();
    if (m_tourJob && m_tourJob->work.valid()) m_tourJob->work.wait();
    if (m_packJob) {
        m_packJob->stop.store(true);
        if (m_packJob->work.valid()) m_packJob->work.wait();
    }
}

void CardsHomeActivity::pollTour() {
    auto& s = m_tour;
    if (!m_tourJob)
        return;
    TourJob& j = *m_tourJob;
    s.done = j.at.load();
    s.fraction = j.fraction.load();
    s.current = s.done < static_cast<int>(j.list.size()) ? j.list[static_cast<std::size_t>(s.done)].item : -1;
    if (j.work.valid() && j.work.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    bool all = true, any = false;
    for (std::size_t n = 0; n < j.list.size(); ++n) {
        auto& item = s.items[static_cast<std::size_t>(j.list[n].item)];
        item.have = j.good[n] != 0;
        item.bad = !item.have && !j.stop.load();
        all = all && item.have;
        any = any || item.have;
    }
    const bool stopped = j.stop.load();
    m_tourJob.reset();
    s.busy = false;
    s.current = -1;
    s.failed = !all && !stopped;
    if (all && !s.rehearsal && m_core.config().cards.tourCores != 0) {
        m_core.config().cards.tourCores = 0;
        saveConfig("tour cores");
    }
    if (!s.open && !stopped) { // it was over already: said once, on the HOME
        auto& t = nxui::I18n::instance();
        showToast(all ? t.tr("cards.tour_cores_ok", "The emulators are ready") : t.tr("cards.tour_cores_bad", "Some emulators could not be downloaded"), "download");
        if (any && !s.rehearsal) m_catalog.refreshPageFiles(m_core.threadPool(), m_core.config());
        return;
    }
    if (any && !s.rehearsal) m_catalog.refreshPageFiles(m_core.threadPool(), m_core.config());
    m_audio.playSfx(all ? Sfx::ConfirmPositive : Sfx::ToggleOff);
}

// ── The panel ───────────────────────────────────────────────────────────────
bool CardsHomeActivity::turnTourPanelOn() {
    auto& t = nxui::I18n::instance();
    auto& s = m_tour;
    if (!s.rehearsal && !overlayOn()) {
        const int r = setOverlay(true);
        if (r != 0) {
            m_audio.playSfx(Sfx::ToggleOff);
            showToast(r == 2   ? t.tr("cards.ovl_other", "Something else is in its place")
                      : r == 3 ? t.tr("cards.ovl_missing", "Its files are missing. Update Prisma")
                               : t.tr("cards.ovl_failed", "The change could not be saved"), "power");
            return false;
        }
        s.restart = true;
    }
    s.panelOn = true;
    return true;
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
        showToast(t.tr("cards.ovl_failed", "The change could not be saved"));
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
                net::Download dl;
                dl.url = kPackage;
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
