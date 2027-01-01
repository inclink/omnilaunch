// OmniLaunch-Mod: Prisma HOME updates itself from its GitHub releases, which a
// service hands to the consoles that have the access code (core/UpdateSource).
//
// Every build of the mod's master branch is published as a release tagged
// "b<build number>" with the install ZIP (atmosphere/ + switch/). The menu
// asks for the latest one, compares its number with the build it
// runs (switch/OmniLaunch/build.txt, written into each ZIP by the build), and
// offers it. The owner sees versions ("1.0", from version.txt of the
// repository: the ZIP carries it and the release has it in its title); the
// build number only decides which one is newer. The download goes to config/OmniLaunch/update/update.zip; when
// it is complete and verified the menu writes the "ready" marker and the
// console restarts. The daemon puts the files in place at boot, before the
// menu runs, with its rollback journal (update_apply.cpp). Right before the
// restart the menu puts the daemon's own files in place (placeUpdateDaemon), so
// the new daemon is the one that starts and one restart is enough; if it could
// not, the daemon restarts once more. Nothing else here replaces a file that is
// in use.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "core/DebugLog.hpp"
#include "core/UpdateSource.hpp"
#include "home/HomeCore.hpp"
#include "launcher/AppletLauncher.hpp"
#include "net/NetService.hpp"
#include "services/NtpClient.hpp"
#include "smi_commands.hpp"
#include "themeshop/ZipReader.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <cstdio>
#include <filesystem>
#include <mutex>
#ifdef SWITCHU_MENU
#include <switch.h>
#include <switchu/install_txn.hpp>
#include <switchu/sd_commit.hpp>
#endif

namespace cards {

namespace {
constexpr const char* kBuildFile = "sdmc:/switch/OmniLaunch/build.txt";
constexpr const char* kVersionFile = "sdmc:/switch/OmniLaunch/version.txt";
constexpr const char* kDir = "sdmc:/config/OmniLaunch/update";
constexpr const char* kPart = "sdmc:/config/OmniLaunch/update/update.zip.part";
constexpr const char* kZip = "sdmc:/config/OmniLaunch/update/update.zip";
constexpr const char* kReady = "sdmc:/config/OmniLaunch/update/ready";
// "The daemon that starts is already the archive's" (update_apply.cpp).
constexpr const char* kDaemonPlaced = "sdmc:/config/OmniLaunch/update/daemon";
constexpr const char* kDaemonFolder = "atmosphere/contents/0100000000001000/";
constexpr std::uint64_t kMaxBytes = 200ULL << 20;

bool isSha256(const std::string& s) {
    return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}

#ifdef SWITCHU_MENU
std::string sha256Of(const char* path) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return {};
    Sha256Context ctx;
    sha256ContextCreate(&ctx);
    std::vector<unsigned char> buf(256 * 1024);
    std::size_t n;
    while ((n = std::fread(buf.data(), 1, buf.size(), f)) > 0)
        sha256ContextUpdate(&ctx, buf.data(), n);
    std::fclose(f);
    unsigned char digest[SHA256_HASH_SIZE];
    sha256ContextGetHash(&ctx, digest);
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (unsigned char b : digest) {
        out.push_back(hex[b >> 4]);
        out.push_back(hex[b & 15]);
    }
    return out;
}
#endif
} // namespace

// Blocking, for a worker.
updates::Get updateAsker(net::NetService* service) {
    return [service](const std::string& url, const std::vector<std::string>& headers) {
        net::Request req;
        req.url = url;
        req.headers = headers;
        req.maxBytes = 1u << 20;
        req.waitOnlineMs = 8000;
        net::Response res = service->request(req);
        if (!res.ok()) DebugLog::log("[sysupd] %s: HTTP %ld %s", url.c_str(), res.status, res.error.c_str());
        return updates::Reply{static_cast<int>(res.status), std::move(res.body), std::move(res.error)};
    };
}

struct CardsHomeActivity::SysUpdate {
    std::mutex mutex;
    SysUpdateState state = SysUpdateState::Idle;
    int latest = 0;
    std::string url, sha, version;
    std::uint64_t size = 0;
    std::string error;
    bool wrongCode = false; // NeedsCode: there is one, and it was refused
    std::atomic<float> progress{0.f};
    std::atomic<bool> stop{false};
};

int CardsHomeActivity::localBuild() {
    if (m_localBuild >= 0)
        return m_localBuild;
    m_localBuild = 0;
    if (std::FILE* f = std::fopen(kBuildFile, "r")) {
        int n = 0;
        if (std::fscanf(f, "%d", &n) == 1)
            m_localBuild = n;
        std::fclose(f);
    }
    return m_localBuild;
}

std::string CardsHomeActivity::localVersion() {
    static const std::string version = [] {
        char text[16] = {};
        if (std::FILE* f = std::fopen(kVersionFile, "r")) {
            if (std::fscanf(f, "%15s", text) != 1)
                text[0] = 0;
            std::fclose(f);
        }
        return versionOfTitle(text);
    }();
    return version;
}

std::string CardsHomeActivity::prismaName(const std::string& version) {
    return version.empty() ? std::string("Prisma HOME") : "Prisma HOME " + version;
}

std::string CardsHomeActivity::sysUpdateVersion() const {
    if (!m_sysUpd) return {};
    std::lock_guard<std::mutex> lock(m_sysUpd->mutex);
    return m_sysUpd->version;
}

std::uint64_t CardsHomeActivity::sysUpdateSize() const {
    if (!m_sysUpd) return 0;
    std::lock_guard<std::mutex> lock(m_sysUpd->mutex);
    return m_sysUpd->size;
}

CardsHomeActivity::SysUpdateState CardsHomeActivity::sysUpdateState() const {
    if (!m_sysUpd) return SysUpdateState::Idle;
    std::lock_guard<std::mutex> lock(m_sysUpd->mutex);
    return m_sysUpd->state;
}

int CardsHomeActivity::sysUpdateLatest() const {
    if (!m_sysUpd) return 0;
    std::lock_guard<std::mutex> lock(m_sysUpd->mutex);
    return m_sysUpd->latest;
}

std::string CardsHomeActivity::sysUpdateError() const {
    if (!m_sysUpd) return {};
    std::lock_guard<std::mutex> lock(m_sysUpd->mutex);
    return m_sysUpd->error;
}

float CardsHomeActivity::sysUpdateProgress() const {
    return m_sysUpd ? m_sysUpd->progress.load() : 0.f;
}

void CardsHomeActivity::checkSystemUpdate(bool manual) {
    if (m_sysUpdJob.valid() && m_sysUpdJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    if (!m_core.threadPool().acceptingTasks())
        return;
    if (!m_sysUpd)
        m_sysUpd = std::make_shared<SysUpdate>();
    {
        std::lock_guard<std::mutex> lock(m_sysUpd->mutex);
        if (m_sysUpd->state == SysUpdateState::Downloading || m_sysUpd->state == SysUpdateState::Ready)
            return;
        m_sysUpd->state = SysUpdateState::Checking;
        m_sysUpd->error.clear();
    }
    m_sysUpdManual = manual;
    m_sysUpdSeen = SysUpdateState::Checking;
    auto job = m_sysUpd;
    net::NetService* service = &m_core.net();
    try {
        m_sysUpdJob = m_core.threadPool().submit([job, service, installed = localBuild()]() {
            SysUpdateState result = SysUpdateState::Failed;
            bool wrong = false;
            int latest = 0;
            std::string url, sha, version, error;
            std::uint64_t size = 0;
            try {
                const auto found = updates::latest(updateAsker(service), updates::readCode(), installed);
                error = found.error;
                if (found.state == updates::Latest::State::Found) {
                    result = SysUpdateState::Checked;
                    latest = found.build;
                    version = versionOfTitle(found.title);
                    url = found.url;
                    sha = found.sha;
                    size = found.size;
                } else if (found.state != updates::Latest::State::Failed) {
                    result = SysUpdateState::NeedsCode;
                    wrong = found.state == updates::Latest::State::WrongCode;
                }
            } catch (const std::exception& e) {
                error = e.what();
            } catch (...) {
                error = "check failed";
            }
            std::lock_guard<std::mutex> lock(job->mutex);
            job->state = result;
            job->latest = latest;
            job->url = url;
            job->version = version;
            job->sha = sha;
            job->wrongCode = wrong;
            job->size = size;
            job->error = error;
        });
    } catch (...) {
        std::lock_guard<std::mutex> lock(m_sysUpd->mutex);
        m_sysUpd->state = SysUpdateState::Idle;
    }
}

void CardsHomeActivity::startSystemUpdate() {
    if (!m_sysUpd || !m_core.threadPool().acceptingTasks())
        return;
    if (m_sysUpdJob.valid() && m_sysUpdJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    std::string url, sha;
    std::uint64_t size = 0;
    {
        std::lock_guard<std::mutex> lock(m_sysUpd->mutex);
        if (m_sysUpd->url.empty()) return;
        url = m_sysUpd->url;
        sha = m_sysUpd->sha;
        size = m_sysUpd->size;
        m_sysUpd->state = SysUpdateState::Downloading;
        m_sysUpd->progress.store(0.f);
        m_sysUpd->error.clear();
    }
    m_sysUpdSeen = SysUpdateState::Downloading;
    showToast(nxui::I18n::instance().tr("cards.sysupd_downloading", "Downloading update..."));
    auto job = m_sysUpd;
    net::NetService* service = &m_core.net();
    try {
        m_sysUpdJob = m_core.threadPool().submit([job, service, url, sha, size]() {
            std::string error;
            std::error_code ec;
            std::filesystem::create_directories(kDir, ec);
            std::filesystem::remove(kReady, ec);
            std::filesystem::remove(kDaemonPlaced, ec); // it spoke of the archive this one replaces
            std::filesystem::remove(kPart, ec);
            net::Download dl;
            dl.url = url;
            dl.path = kPart;
            dl.maxBytes = kMaxBytes;
            dl.timeoutMs = 900000;
            dl.cancel = &job->stop;
            dl.progress = [job](std::uint64_t done, std::uint64_t total) {
                if (total > 0)
                    job->progress.store(std::clamp(static_cast<float>(done) / static_cast<float>(total), 0.f, 1.f));
            };
            const net::Response res = service->download(dl);
            if (!res.ok()) {
                error = res.cancelled ? "cancelled" : !res.error.empty() ? res.error : "HTTP " + std::to_string(res.status);
            } else {
                const auto got = std::filesystem::file_size(kPart, ec);
                if (ec || got == 0 || (size != 0 && got != size)) {
                    error = "incomplete download";
                }
#ifdef SWITCHU_MENU
                else if (!isSha256(sha) || sha256Of(kPart) != sha) {
                    error = "checksum mismatch";
                }
#endif
            }
            if (error.empty()) {
                std::filesystem::remove(kZip, ec);
                std::filesystem::rename(kPart, kZip, ec);
                if (ec) error = "could not keep the download";
            }
            if (error.empty()) {
                // Last, so a partial download never looks ready to the daemon.
                if (std::FILE* f = std::fopen(kReady, "w")) {
                    std::fputs("1\n", f);
                    std::fclose(f);
                } else {
                    error = "could not mark it ready";
                }
            }
            if (!error.empty())
                std::filesystem::remove(kPart, ec);
#ifdef SWITCHU_MENU
            fsdevCommitDevice("sdmc");
#endif
            std::lock_guard<std::mutex> lock(job->mutex);
            job->state = error.empty() ? SysUpdateState::Ready : SysUpdateState::Failed;
            job->error = error;
            if (error.empty()) job->progress.store(1.f);
        });
    } catch (...) {
        std::lock_guard<std::mutex> lock(m_sysUpd->mutex);
        m_sysUpd->state = SysUpdateState::Failed;
    }
}

bool CardsHomeActivity::sysUpdateWrongCode() const {
    if (!m_sysUpd) return false;
    std::lock_guard<std::mutex> lock(m_sysUpd->mutex);
    return m_sysUpd->wrongCode;
}

void CardsHomeActivity::typeUpdateCode() {
    auto& t = nxui::I18n::instance();
    requestText(t.tr("cards.sysupd_code", "Access code"), t.tr("cards.sysupd_code_guide", "Capital letters, spaces and dashes make no difference"),
                std::string(), [this](const std::string& typed) {
                    auto& i = nxui::I18n::instance();
                    if (typed.empty())
                        return;
                    const std::string code = updates::cleanCode(typed);
                    if (code.size() < updates::kCodeLeast) {
                        showToast(i.tr("cards.sysupd_code_bad", "That code is not valid"));
                        return;
                    }
                    const bool kept = updates::writeCode(code);
#ifdef SWITCHU_MENU
                    switchu::commitSdCard("update code");
#endif
                    if (!kept) {
                        showToast(i.tr("cards.save_failed", "The change could not be saved"));
                        return;
                    }
                    checkSystemUpdate(true);
                    refreshReleaseNotes();
                }, 60);
}

// Once, by itself: the one who says later finds it in Settings › Updates.
void CardsHomeActivity::offerUpdateCode() {
    std::error_code ec;
    if (!m_userSelect || AppConfig::rehearsing() || std::filesystem::exists(updates::kCodeFile, ec) || !updates::writeCode({}))
        return;
    auto& t = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("cards.sysupd_code_title", "Access code for updates"),
                       t.tr("cards.sysupd_code_body", "An access code is needed to receive new versions of Prisma HOME. It is typed only once.\n\nIt can also be entered in Settings, Updates."),
                       {{t.tr("cards.sysupd_later", "Later"), []() {}, false},
                        {t.tr("cards.sysupd_code_enter", "Enter code"), [this]() { m_codeAsked = true; }, true}},
                       1, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::askSystemUpdate() {
    if (!m_userSelect)
        return;
    auto& i18n = nxui::I18n::instance();
    std::string body = i18n.tr("cards.sysupd_body",
                               "{new} is ready to download.\n\nThe console will restart when it ends.");
    auto put = [&](const char* key, const std::string& v) {
        const auto at = body.find(key);
        if (at != std::string::npos) body.replace(at, std::strlen(key), v);
    };
    put("{new}", prismaName(sysUpdateVersion()));
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(i18n.tr("cards.sysupd_title", "Prisma HOME update"), body,
                       {{i18n.tr("cards.sysupd_now", "Update"), [this]() { startSystemUpdate(); }, true},
                        {i18n.tr("cards.sysupd_later", "Later"), []() {}, false}},
                       0, {});
    focusManager().setFocus(m_userSelect.get());
}

// Earlier than the day this was compiled: it cannot be. A console whose
// battery ran out can go back months, and then every secure page is refused
// (its certificate is "not valid yet"): updates, covers and themes fail.
bool CardsHomeActivity::clockWrong() {
    static const std::time_t built = [] {
        static const char kMonths[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
        const char d[] = __DATE__; // "Dec 25 2026"
        std::tm tm{};
        for (int m = 0; m < 12; ++m)
            if (std::strncmp(kMonths + m * 3, d, 3) == 0) tm.tm_mon = m;
        tm.tm_mday = std::atoi(d + 4);
        tm.tm_year = std::atoi(d + 7) - 1900;
        return std::mktime(&tm);
    }();
    return built > 0 && std::time(nullptr) < built - 2 * 24 * 3600;
}

void CardsHomeActivity::fixClock() {
#ifdef SWITCHU_MENU
    if (m_clockFix)
        return;
    m_clockFix = std::make_shared<std::atomic<int>>(0);
    const Result rc = switchu::menu::smi_cmd::setInternetTimeSync(true);
    DebugLog::log("[clock] set by the internet: automatic rc=0x%X", rc);
    showToast(nxui::I18n::instance().tr("cards.clock_fixing", "Setting the date..."), "wifi");
    switchu::services::NtpClient::syncAsync([state = m_clockFix](bool ok, std::uint64_t) { state->store(ok ? 1 : -1); });
#endif
}

// Said once per start, in a calm moment.
void CardsHomeActivity::pollClock() {
#ifdef SWITCHU_MENU
    auto& t = nxui::I18n::instance();
    if (m_clockFix && m_clockFix->load() != 0) {
        const bool ok = m_clockFix->load() > 0;
        DebugLog::log("[clock] %s", ok ? "set" : "could not be set");
        showToast(ok ? t.tr("cards.clock_fixed", "Date set") : t.tr("cards.clock_not_fixed", "The date could not be set"), "wifi");
        m_clockFix.reset();
        if (ok) m_sysUpdAutoDone = false; // what the wrong date refused
    }
    if (m_clockAsked || m_time < 8.f || overlayActive() || m_launching || m_leaving || m_lock.isLocked() || !m_userSelect)
        return;
    if (!clockWrong()) {
        m_clockAsked = true;
        return;
    }
    if (!m_core.net().online())
        return;
    m_clockAsked = true;
    char now[32] = "";
    const std::time_t at = std::time(nullptr);
    if (const std::tm* tm = std::localtime(&at)) std::strftime(now, sizeof(now), "%d/%m/%Y", tm);
    DebugLog::log("[clock] wrong date: %s", now);
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("cards.clock_title", "The date of the console is wrong"),
                       t.tr("cards.clock_body", "Updates and pictures cannot be downloaded until it is right. The console says:") + " " + now,
                       {{t.tr("cards.sysupd_later", "Later"), []() {}, false},
                        {t.tr("cards.clock_fix", "Set it from the internet"), [this]() { fixClock(); }, true}},
                       1, {});
    focusManager().setFocus(m_userSelect.get());
#endif
}

void CardsHomeActivity::pollSystemUpdate() {
    // Once per console start, a little after the HOME is up and online.
    if (!m_sysUpdAutoDone && m_time > 20.f && m_core.config().cards.autoUpdateCheck && !m_launching) {
        if (m_core.net().online()) {
            m_sysUpdAutoDone = true;
            checkSystemUpdate(false);
        } else if (m_time > 120.f) {
            m_sysUpdAutoDone = true; // offline this time
        }
    }
    // The keyboard opens once the window that offered it has closed.
    if (m_codeAsked && !overlayActive() && !m_launching && !m_leaving) {
        m_codeAsked = false;
        typeUpdateCode();
    }
    if (!m_sysUpd)
        return;
    const SysUpdateState st = sysUpdateState();
    if (st == m_sysUpdSeen)
        return;
    // Its own section already shows what came out of a check. Ready
    // still restarts: Settings gets out of the way for it.
    if (updatesShown()) {
        if (st != SysUpdateState::Ready) {
            m_sysUpdSeen = st;
            if (st == SysUpdateState::Failed)
                DebugLog::log("[sysupd] failed: %s", sysUpdateError().c_str());
            else if (st == SysUpdateState::Checked)
                DebugLog::log("[sysupd] build %d is the latest (running %d)", sysUpdateLatest(), localBuild());
            return;
        }
    }
    // Wait for a calm moment to speak (not over a dialog or a sheet).
    if (overlayActive() || m_launching || m_leaving)
        return;
    m_sysUpdSeen = st;
    auto& i18n = nxui::I18n::instance();
    if (st == SysUpdateState::Checked) {
        const int latest = sysUpdateLatest();
        if (latest > localBuild()) {
            DebugLog::log("[sysupd] build %d available (running %d)", latest, localBuild());
            if (m_sheet.isOpen())
                showToast(i18n.tr("cards.sysupd_available", "Update available"), "arrows");
            else
                askSystemUpdate();
        } else if (m_sysUpdManual) {
            showToast(i18n.tr("cards.sysupd_none", "Prisma HOME is up to date"));
        }
    } else if (st == SysUpdateState::Failed) {
        std::string err;
        {
            std::lock_guard<std::mutex> lock(m_sysUpd->mutex);
            err = m_sysUpd->error;
        }
        DebugLog::log("[sysupd] failed: %s", err.c_str());
        if (m_sysUpdManual || err != "check failed")
            showToast(clockWrong() ? i18n.tr("cards.clock_title", "The date of the console is wrong")
                                    : i18n.tr("cards.sysupd_failed", "The update could not be downloaded")); // why: in the log
    } else if (st == SysUpdateState::NeedsCode) {
        DebugLog::log("[sysupd] access code: %s", sysUpdateWrongCode() ? "refused" : "none");
        if (sysUpdateWrongCode())
            showToast(i18n.tr("cards.sysupd_code_wrong", "The access code is not correct"));
        else
            offerUpdateCode();
    } else if (st == SysUpdateState::Ready) {
        DebugLog::log("[sysupd] update downloaded; restarting to install");
        m_audio.playSfx(Sfx::ConfirmPositive);
#ifdef SWITCHU_MENU
        const bool gameOpen = m_core.launcher().isAppRunning();
#else
        const bool gameOpen = false;
#endif
        if (gameOpen && m_userSelect) {
            // A game is open: its progress would be lost. Ask.
            m_userSelect->show(i18n.tr("cards.sysupd_ready_title", "Update ready"),
                               i18n.tr("cards.sysupd_ready_game",
                                       "Restart the console to install it? The open game will close."),
                               {{i18n.tr("cards.sysupd_restart", "Restart"), [this]() { startPowerOut(true, [this]() { placeUpdateDaemon(); placeUpdateOverlay(); m_core.launcher().reboot(); }); }, true},
                                {i18n.tr("cards.sysupd_later", "Later"), []() {}, false}},
                               0, {});
            focusManager().setFocus(m_userSelect.get());
        } else {
            showToast(i18n.tr("cards.sysupd_restarting", "Restarting to update..."), "arrows");
            m_sysUpdRebootAt = m_time + 3.f;
        }
    }
}

// The daemon's files from the archive, in the same rollback journal the daemon
// uses for the rest at boot. Only right before a restart: until then the old
// daemon could take this half for a finished update and drop its backup.
// Anything wrong puts them back, and the daemon does it all in two restarts.
void CardsHomeActivity::placeUpdateDaemon() {
#ifdef SWITCHU_MENU
    namespace txn = switchu::install_txn;
    std::error_code ec;
    if (!std::filesystem::exists(kReady, ec) || std::filesystem::exists(kDaemonPlaced, ec))
        return;
    txn::g_syncHook = +[]() { return switchu::commitSdCard("update daemon"); };
    if (std::filesystem::exists(txn::journalPath(txn::kUpdateBackupRoot), ec) || ec) {
        DebugLog::log("[sysupd] the last update is not settled yet: two restarts");
        return;
    }
    std::string error;
    {
        txn::Txn half(txn::kUpdateBackupRoot, txn::kCardRoot);
        if (!half.begin()) {
            error = "journal";
        } else {
            themeshop::ZipExtractPolicy policy;
            policy.allowExecutablePayload = true;
            policy.requiredRoots = {"atmosphere/", "switch/"};
            policy.onlyRoots = {kDaemonFolder};
            policy.txn = &half;
            const auto result = themeshop::extractZipFile(kZip, txn::kCardRoot, {}, policy);
            if (!result.success)
                error = result.error.empty() ? "extract" : result.error;
            else if (!half.completePass())
                error = "journal";
        }
    }
    if (error.empty()) {
        // Last: it says that what starts next is the new one.
        std::FILE* f = std::fopen(kDaemonPlaced, "w");
        const bool wrote = f && std::fputs("1\n", f) >= 0;
        if ((f && std::fclose(f) != 0) || !wrote || !txn::sync())
            error = "marker";
    }
    if (!error.empty()) {
        std::remove(kDaemonPlaced);
        std::string failed;
        const bool back = txn::rollback(txn::kUpdateBackupRoot, txn::kCardRoot, &failed);
        txn::sync();
        DebugLog::log("[sysupd] daemon not placed (%s), put back=%d %s: two restarts", error.c_str(), back ? 1 : 0, failed.c_str());
        return;
    }
    DebugLog::log("[sysupd] daemon in place: one restart");
#endif
}

void CardsHomeActivity::tickSystemUpdateReboot() {
    // Not over a copy, nor over something the owner is answering.
    if (m_sysUpdRebootAt > 0.f && m_time >= m_sysUpdRebootAt && !usbBusy() && !overlayActive() && !poweringOut()) {
        m_sysUpdRebootAt = -1.f;
        startPowerOut(true, [this]() {
            saveConfigNow("before update restart");
            placeUpdateDaemon(); // only right before the restart
            placeUpdateOverlay();
            m_core.launcher().reboot();
        });
    }
}

} // namespace cards
