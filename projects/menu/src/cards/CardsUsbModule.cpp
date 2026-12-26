// OmniLaunch-Mod: the USB module (USB Loader NX with Prisma's orders) that comes
// with each update, put in the console without copying anything by hand.
//
// It lives inside Atmosphère's package3, so a bad one would stop the console from
// starting. atmosphere/package3 itself is never written: ams.mitm keeps it open
// while the console is on, so that nobody changes it (amsmitm_initialization.cpp),
// and it stays as the way back. The order:
//   1. The console's own package3 is copied and the copy read back.
//   2. The new one is built from it as package3-prueba. Only the exact bytes
//      known beforehand (kWanted) are accepted.
//   3. One restart into an entry of its own in Hekate. Turning the console off
//      and on goes back to the usual start, whatever happened.
//   4. HOME came up with the new module: the owner decides whether it stays, and
//      only then does Hekate's usual entry name a file of its own (kKept). One
//      line of hekate_ipl.ini changes; the original is kept next to it.
// The old one stays in Hekate as "PRISMA ANTERIOR (RESPALDO)".
#include "cards/CardsHomeActivity.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "launcher/AppletLauncher.hpp"
#include "launcher/HekateReboot.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <switchu/hekate_entries.hpp>
#include <switchu/hekate_rtc_reason.hpp>
#include <switchu/package3.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#ifdef SWITCHU_MENU
#include <switch.h>
#include <switchu/sd_commit.hpp>
#endif

namespace cards {

namespace {
namespace fs = std::filesystem;
using switchu::package3::Bytes;

// romfs/usbmodule of the repository. Changing it means new numbers here
// (tools/usbmodule/test.sh says whether they match).
constexpr const char* kLoader = "sdmc:/switch/OmniLaunch/usbmodule/loader.kip";
constexpr const char* kMitm = "sdmc:/switch/OmniLaunch/usbmodule/ams_mitm.kip";
constexpr unsigned kVersion = 2; // what it answers to GetPrismaVersion
// The package3 it makes (Atmosphère 1.12.2 with Xenosphere and v1.4.0-prisma3)
// and the ones it can be made from.
constexpr const char* kWanted = "653042588f42649402eb955621ff149a853edb4ba631bbd4f1f92bdc2296b771";
constexpr const char* kBases[] = {
    "42e2a87df4f12bd9c2e14a9d5ff5780c87479e222c63d5eb87164d1d40ef59ac", // Xenosphere 1.12.2 as released
    "a4e22d7f82291befa1d7379b7faab0a77b0cf6ea785a8ce2db5b9c4aab830022", // v1.4.0-prisma1
    "75f4438d9d40a317b03642de69bcb6dce55abd7005e9626163a58e6dbe0b3ce8", // v1.4.0-prisma2
};

constexpr const char* kPackage = "sdmc:/atmosphere/package3";
constexpr const char* kTrial = "sdmc:/atmosphere/package3-prueba";
constexpr const char* kBackup = "sdmc:/atmosphere/package3-respaldo";
// Named after what it is: one that the console starts with is never rewritten.
constexpr const char* kKeptPrefix = "atmosphere/package3-prisma-";
constexpr const char* kLeftover = "sdmc:/atmosphere/package3.prisma-nuevo"; // build 100, which could not finish
constexpr const char* kIpl = "sdmc:/bootloader/hekate_ipl.ini";
constexpr const char* kIplBackup = "sdmc:/bootloader/hekate_ipl.ini.prisma-respaldo";
constexpr const char* kIniFolder = "sdmc:/bootloader/ini";
// Last by name: the entries that were there keep their numbers.
constexpr const char* kIniName = "zz-prisma.ini";
constexpr const char* kEntry = "PRISMA PRUEBA";
constexpr const char* kTrialEntry = "[PRISMA PRUEBA]\r\npkg3=atmosphere/package3-prueba\r\nemummc_force_disable=1\r\n\r\n";
constexpr const char* kBackupEntry = "[PRISMA ANTERIOR (RESPALDO)]\r\npkg3=atmosphere/package3-respaldo\r\nemummc_force_disable=1\r\n";
constexpr const char* kModuleConfig = "sdmc:/usbloadernx/config.ini";
constexpr const char* kFolder = "sdmc:/config/OmniLaunch/usb_module";
constexpr const char* kState = "sdmc:/config/OmniLaunch/usb_module/state.txt";
constexpr const char* kDriveFile = "sdmc:/config/OmniLaunch/cart_install/drive.txt"; // the daemon writes it at every start

std::string keptPath() { return kKeptPrefix + std::string(kWanted, 8); }

enum class Stage { None, Offered, Trial, Passed, Failed };
constexpr const char* kStageNames[] = {"none", "offered", "trial", "passed", "failed"};

bool readFile(const std::string& path, Bytes& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    const auto size = f ? static_cast<std::streamoff>(f.tellg()) : std::streamoff(-1);
    if (size < 0 || size > 16 * 1024 * 1024)
        return false;
    out.resize(static_cast<std::size_t>(size));
    f.seekg(0);
    return size == 0 || static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), size));
}
bool readFile(const std::string& path, std::string& out) {
    Bytes b;
    if (!readFile(path, b)) return false;
    out.assign(b.begin(), b.end());
    return true;
}

void sha256(void* out, const void* data, std::size_t size) {
#ifdef SWITCHU_MENU
    sha256CalculateHash(out, data, size);
#else
    (void)data; (void)size;
    std::memset(out, 0, 32);
#endif
}
std::string hexOf(const std::uint8_t (&digest)[32]) {
    std::string out;
    char two[3];
    for (const auto b : digest) {
        std::snprintf(two, sizeof(two), "%02x", b);
        out += two;
    }
    return out;
}
std::string hashOf(const Bytes& data) {
    std::uint8_t digest[32];
    sha256(digest, data.data(), data.size());
    return hexOf(digest);
}
// A piece at a time: these files are 8 MB and the menu has little to spare.
// "" when it cannot be read whole.
std::string hashOfFile(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    std::uint8_t digest[32] = {};
    Bytes piece(256 * 1024);
#ifdef SWITCHU_MENU
    Sha256Context ctx;
    sha256ContextCreate(&ctx);
    for (std::size_t n; (n = std::fread(piece.data(), 1, piece.size(), f)) > 0;)
        sha256ContextUpdate(&ctx, piece.data(), n);
    sha256ContextGetHash(&ctx, digest);
#endif
    const bool bad = std::ferror(f) != 0;
    std::fclose(f);
    return bad ? std::string() : hexOf(digest);
}

bool commit() {
#ifdef SWITCHU_MENU
    return switchu::commitSdCard("usb module");
#else
    return true;
#endif
}

// Whole and read back before it takes the name.
bool writeChecked(const std::string& path, const void* data, std::size_t size) {
    const std::string fresh = path + ".nuevo";
    {
        std::ofstream f(fresh, std::ios::binary | std::ios::trunc);
        f.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
        f.close();
        if (f.fail()) { std::remove(fresh.c_str()); return false; }
    }
    std::uint8_t digest[32];
    sha256(digest, data, size);
    if (!commit() || hashOfFile(fresh) != hexOf(digest)) {
        std::remove(fresh.c_str());
        return false;
    }
    std::remove(path.c_str());
    return std::rename(fresh.c_str(), path.c_str()) == 0 && commit();
}
bool writeChecked(const std::string& path, const std::string& text) { return writeChecked(path, text.data(), text.size()); }

Stage readStage() {
    char hash[80] = {}, name[16] = {};
    if (FILE* f = std::fopen(kState, "r")) {
        if (std::fscanf(f, "%79s %15s", hash, name) != 2) name[0] = 0;
        std::fclose(f);
    }
    if (std::string(kWanted) != hash) return Stage::None; // of another module
    for (int i = 0; i < 5; ++i)
        if (!std::strcmp(name, kStageNames[i])) return static_cast<Stage>(i);
    return Stage::None;
}
bool writeStage(Stage stage) {
    std::error_code ec;
    fs::create_directories(kFolder, ec);
    DebugLog::log("[usbmod] stage: %s", kStageNames[static_cast<int>(stage)]);
    return writeChecked(kState, std::string(kWanted) + " " + kStageNames[static_cast<int>(stage)] + "\n");
}

bool iniFiles(std::vector<switchu::hekate_entries::File>& out) {
    std::error_code ec;
    for (auto it = fs::directory_iterator(kIniFolder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const std::string name = it->path().filename().string();
        std::string ext = it->path().extension().string();
        for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (name.empty() || name[0] == '.' || ext != ".ini" || it->is_directory(ec)) continue;
        std::string text;
        if (!readFile(it->path().string(), text)) return false;
        out.push_back({name, std::move(text)});
    }
    return !ec;
}

// "" when this console can take it, or the key of the reason.
std::string whyNot(const std::string& hash) {
    if (std::none_of(std::begin(kBases), std::end(kBases), [&](const char* b) { return hash == b; }))
        return "base";
#ifdef SWITCHU_MENU
    if (hosversionBefore(21, 0, 0) || hosversionAtLeast(23, 0, 0))
        return "firmware";
    u64 emummc = 0;
    if (R_FAILED(splGetConfig(static_cast<SplConfigItem>(65007), &emummc)) || emummc != 0)
        return "emummc";
#endif
    std::string ipl;
    switchu::hekate_entries::Usual usual;
    if (!readFile(kIpl, ipl) || !switchu::hekate_entries::usualEntry(ipl, usual) ||
        (usual.path != "atmosphere/package3" && usual.path.rfind(kKeptPrefix, 0) != 0))
        return "hekate";
    std::error_code ec;
    if (!fs::exists(kLoader, ec) || !fs::exists(kMitm, ec))
        return "files";
    return "";
}

// What the console starts with by itself is the new one.
bool isKept() {
    std::string ipl;
    switchu::hekate_entries::Usual usual;
    return readFile(kIpl, ipl) && switchu::hekate_entries::usualEntry(ipl, usual) && usual.path == keptPath() &&
           hashOfFile("sdmc:/" + keptPath()) == kWanted;
}

// A power cut between the two steps of replacing hekate_ipl.ini: the original back.
void healIpl() {
    std::error_code ec;
    if (fs::exists(kIpl, ec) || ec) return;
    std::string ipl;
    if (readFile(kIplBackup, ipl) && !ipl.empty())
        DebugLog::log("[usbmod] hekate_ipl.ini was missing, put back: %d", writeChecked(kIpl, ipl) ? 1 : 0);
}

// Steps 1 to 3. "" when ready to restart into `entry`, or what failed.
std::string prepareTrial(int& entry) {
    std::error_code ec;
    const auto space = fs::space("sdmc:/", ec);
    if (!ec && space.available < 48ULL << 20) return "space";
    Bytes data;
    if (!readFile(kPackage, data)) return "read";
    const std::string before = hashOf(data);
    if (const std::string why = whyNot(before); !why.empty()) return why;
    if (hashOfFile(kBackup) != before && !writeChecked(kBackup, data.data(), data.size())) return "backup";
    if (hashOfFile(kBackup) != before) return "backup";
    {
        Bytes loader, mitm;
        if (!readFile(kLoader, loader) || !readFile(kMitm, mitm)) return "files";
        const std::string why = switchu::package3::putModule(data, loader, mitm, sha256);
        if (!why.empty() || hashOf(data) != kWanted) {
            DebugLog::log("[usbmod] not the expected package3 (%s)", why.c_str());
            return "build";
        }
    }
    if (hashOfFile(kTrial) != kWanted && !writeChecked(kTrial, data.data(), data.size())) return "write";
    if (!fs::exists(kModuleConfig, ec)) { // never had the module: the settings it was tested with
        fs::create_directories("sdmc:/usbloadernx", ec);
        if (!writeChecked(kModuleConfig, "[format]\nversion = 1\n\n[usbloadernx]\nhomebrew_access = 0\nhide_when_removed = 1\n"))
            return "write";
    }
    fs::create_directories(kIniFolder, ec);
    if (!writeChecked(std::string(kIniFolder) + "/" + kIniName, std::string(kTrialEntry) + kBackupEntry)) return "write";
    std::vector<switchu::hekate_entries::File> files;
    if (!iniFiles(files)) return "hekate";
    entry = switchu::hekate_entries::numberOf(std::move(files), kEntry);
    if (entry < 1 || entry > switchu::hekate_rtc::kMaxEntry) return "hekate";
    return writeStage(Stage::Trial) ? "" : "write";
}

// Step 4: the tried package3 under its own name, and then the usual entry names
// it. "" or what failed; until the last write nothing has changed.
std::string keepModule() {
    if (isKept()) return "";
    std::remove(kLeftover);
    const std::string before = hashOfFile(kPackage);
    if (const std::string why = whyNot(before); !why.empty()) return why;
    if (hashOfFile(kBackup) != before) return "backup"; // made for the trial
    const std::string kept = "sdmc:/" + keptPath();
    if (hashOfFile(kept) != kWanted) {
        Bytes data;
        if (!readFile(kTrial, data) || hashOf(data) != kWanted) return "read";
        if (!writeChecked(kept, data.data(), data.size()) || hashOfFile(kept) != kWanted) return "write";
    }
    std::string ipl;
    switchu::hekate_entries::Usual usual;
    if (!readFile(kIpl, ipl) || !switchu::hekate_entries::usualEntry(ipl, usual)) return "hekate";
    std::string back;
    if (usual.path == "atmosphere/package3" && // as it was before Prisma
        (!writeChecked(kIplBackup, ipl) || !readFile(kIplBackup, back) || back != ipl))
        return "backup";
    std::string changed = ipl;
    changed.replace(usual.at, usual.path.size(), keptPath());
    switchu::hekate_entries::Usual now;
    if (!switchu::hekate_entries::usualEntry(changed, now) || now.path != keptPath()) return "hekate";
    if (!writeChecked(kIpl, changed) || !isKept()) {
        const bool undone = writeChecked(kIpl, ipl);
        DebugLog::log("[usbmod] hekate_ipl.ini could not be changed, as before=%d", undone ? 1 : 0);
        healIpl();
        return "write";
    }
    writeChecked(std::string(kIniFolder) + "/" + kIniName, kBackupEntry);
    writeStage(Stage::Passed);
    return "";
}
} // namespace

struct CardsHomeActivity::UsbModule {
    enum class Job { Check, Try, Keep };
    std::mutex mutex;
    // What the last look found.
    bool known = false;
    bool installed = false;  // the console starts with it by itself
    std::string why;         // why it cannot be put in; "" when it can
    Stage stage = Stage::None;
    bool answered = false;   // the daemon said which module is running
    unsigned running = 0;
    // What a job ended with.
    Job job = Job::Check;
    bool done = false;
    std::string error;
    int entry = 0;
};

bool CardsHomeActivity::usbModuleBusy() const {
    return m_usbModJob.valid() && m_usbModJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

void CardsHomeActivity::checkUsbModule() {
    if (usbModuleBusy() || !m_core.threadPool().acceptingTasks())
        return;
    if (!m_usbMod)
        m_usbMod = std::make_shared<UsbModule>();
    {
        std::lock_guard<std::mutex> lock(m_usbMod->mutex);
        if (m_usbMod->done) return; // a result nobody has read yet
        m_usbMod->job = UsbModule::Job::Check;
    }
    try {
        m_usbModJob = m_core.threadPool().submit([m = m_usbMod]() {
            bool installed = false, answered = false;
            unsigned running = 0;
            std::string why = "base";
            Stage stage = Stage::None;
            try {
                healIpl();
                installed = isKept();
                why = installed ? "" : whyNot(hashOfFile(kPackage));
                stage = readStage();
                std::error_code ec;
                answered = fs::exists(kDriveFile, ec);
                running = usbDrive().module;
            } catch (...) {}
            std::lock_guard<std::mutex> lock(m->mutex);
            m->installed = installed;
            m->why = why;
            m->stage = stage;
            m->answered = answered;
            m->running = running;
            m->known = true;
            m->done = true;
        });
    } catch (...) {}
}

void CardsHomeActivity::runUsbModule(bool keep) {
    auto& i18n = nxui::I18n::instance();
    if (usbBusy()) {
        showToast(i18n.tr("cards.usb_eject_copying", "A copy is in progress"), "usb");
        return;
    }
    if (!m_usbMod || usbModuleBusy() || !m_core.threadPool().acceptingTasks())
        return;
    {
        std::lock_guard<std::mutex> lock(m_usbMod->mutex);
        m_usbMod->job = keep ? UsbModule::Job::Keep : UsbModule::Job::Try;
        m_usbMod->done = false;
        m_usbMod->error.clear();
    }
    showToast(keep ? i18n.tr("cards.usbmod_keeping", "Saving. Do not turn off the console...")
                   : i18n.tr("cards.usbmod_preparing", "Preparing. The console will restart..."), "usb");
    try {
        m_usbModJob = m_core.threadPool().submit([m = m_usbMod, keep]() {
            std::string error;
            int entry = 0;
            try {
                error = keep ? keepModule() : prepareTrial(entry);
            } catch (...) {
                error = "memory";
            }
            DebugLog::log("[usbmod] %s: %s entry=%d", keep ? "keep" : "try", error.empty() ? "ok" : error.c_str(), entry);
            std::lock_guard<std::mutex> lock(m->mutex);
            m->error = error;
            m->entry = entry;
            m->done = true;
        });
    } catch (...) {}
}

void CardsHomeActivity::sayUsbModule(const std::string& title, const std::string& body) {
    if (!m_userSelect)
        return;
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(title, body, {{nxui::I18n::instance().tr("button.ok", "OK"), []() {}, true}}, 0, {});
    focusManager().setFocus(m_userSelect.get());
}

namespace {
std::string reasonText(const std::string& why) {
    auto& t = nxui::I18n::instance();
    if (why == "base")
        return t.tr("cards.usbmod_why_base", "Requires Atmosphère 1.12.2 with Xenosphere.");
    if (why == "firmware")
        return t.tr("cards.usbmod_why_firmware", "Requires firmware 21 or 22.");
    if (why == "emummc")
        return t.tr("cards.usbmod_why_emummc", "Not compatible with emuMMC.");
    if (why == "hekate")
        return t.tr("cards.usbmod_why_hekate", "Hekate configuration not supported.");
    if (why == "files")
        return t.tr("cards.usbmod_why_files", "Module files are missing. Update Prisma HOME.");
    if (why == "space")
        return t.tr("cards.usbmod_why_space", "It needs 48 MB free on the micro SD.");
    return t.tr("cards.usbmod_why_other", "The micro SD card could not be written.") + " (" + why + ")";
}
} // namespace

void CardsHomeActivity::askTryUsbModule() {
    if (!m_userSelect)
        return;
    auto& i18n = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(i18n.tr("cards.usbmod_try_title", "New USB module"),
                       i18n.tr("cards.usbmod_try_body",
                               "Adds USB 3.0, formatting and copying captures. The console will restart and the open game will close.\n\nIf it does not start, hold the power button until it turns off and turn it on again: the previous module will be restored."),
                       {{i18n.tr("cards.usbmod_later", "Later"), []() {}, true},
                        {i18n.tr("cards.usbmod_try", "Try"), [this]() { runUsbModule(false); }, true}},
                       1, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::askKeepUsbModule() {
    if (!m_userSelect)
        return;
    auto& i18n = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(i18n.tr("cards.usbmod_keep_title", "Keep the new USB module?"),
                       i18n.tr("cards.usbmod_keep_body",
                               "The module started correctly. hekate_ipl.ini will be modified, with a copy of the original. The previous module stays available in Hekate."),
                       {{i18n.tr("cards.usbmod_not_yet", "Later"), []() {}, true},
                        {i18n.tr("cards.usbmod_keep", "Keep"), [this]() { runUsbModule(true); }, true}},
                       0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::askUsbModule() {
    m_usbModAsked = true; // answered by pollUsbModule with what is true now
    checkUsbModule();
}

std::string CardsHomeActivity::usbModuleText() const {
    auto& t = nxui::I18n::instance();
    if (!m_usbMod)
        return {};
    std::lock_guard<std::mutex> lock(m_usbMod->mutex);
    const auto& m = *m_usbMod;
    if (!m.known)
        return "...";
    if (m.installed)
        return m.running >= kVersion ? t.tr("cards.usbmod_ok", "Up to date") : t.tr("cards.usbmod_restart", "Restart to use it");
    if (!m.why.empty())
        return t.tr("cards.usbmod_no", "Not available (A: reason)");
    if (m.running >= kVersion || m.stage == Stage::Passed)
        return t.tr("cards.usbmod_trial", "Tested (A: keep)");
    return t.tr("cards.usbmod_new", "New version (A: try)");
}

void CardsHomeActivity::pollUsbModule() {
    // One look per HOME, a while after it is up: the daemon says first which
    // module is running, and a failed start is not called before 30 s.
    if (!m_usbMod) {
        if (m_time > 12.f && !m_lock.isLocked() && !m_usbModSettled) {
            // Nothing to say by itself after the first time: the file is not
            // read again every time HOME opens, only from Settings.
            std::error_code ec;
            const Stage stage = readStage();
            m_usbModSettled = stage != Stage::None && stage != Stage::Trial && fs::exists(kIpl, ec);
            if (!m_usbModSettled)
                checkUsbModule();
        }
        return;
    }
    if (usbModuleBusy())
        return;
    // Every answer below opens a dialog or restarts: in a calm moment.
    // Over Settings only what was asked for there, and what follows from it.
    bool wanted = m_usbModAsked;
    {
        std::lock_guard<std::mutex> lock(m_usbMod->mutex);
        wanted = wanted || m_usbMod->job != UsbModule::Job::Check;
    }
    const bool question = m_userSelect && m_userSelect->isActive();
    if (question || (overlayActive() && !(wanted && screenOpen())) || (m_sheet.isOpen() && !wanted) || m_lock.isLocked() || m_launching || m_leaving)
        return;
    auto& i18n = nxui::I18n::instance();
    UsbModule::Job job;
    std::string error, why;
    int entry;
    bool installed, answered;
    unsigned running;
    Stage stage;
    {
        std::lock_guard<std::mutex> lock(m_usbMod->mutex);
        auto& m = *m_usbMod;
        if (!m.done)
            return;
        job = m.job;
        // A start on trial without its module yet: look again until it is late.
        if (job == UsbModule::Job::Check && m.stage == Stage::Trial && !m.installed &&
            (!m.answered || m.running < kVersion) && m_time < 40.f) {
            if (m_time - m_usbModLookedAt < 3.f) return;
            m_usbModLookedAt = m_time;
            m.done = false;
            job = UsbModule::Job::Check;
            entry = -1;
        } else {
            entry = m.entry;
            m.done = false;
        }
        error = m.error;
        why = m.why;
        installed = m.installed;
        answered = m.answered;
        running = m.running;
        stage = m.stage;
        m.error.clear();
    }
    if (entry < 0) {
        checkUsbModule();
        return;
    }

    if (job != UsbModule::Job::Check) {
        if (!error.empty()) {
            sayUsbModule(i18n.tr("cards.usbmod_failed_title", "The USB module could not be installed"),
                         reasonText(error) + " " + i18n.tr("cards.usbmod_untouched", "The console starts as before."));
        } else if (job == UsbModule::Job::Keep) {
            m_audio.playSfx(Sfx::ConfirmPositive);
            showToast(i18n.tr("cards.usbmod_kept", "USB module installed"), "usb");
            checkUsbModule(); // what Settings says
        } else {
            startPowerOut(true, [this, entry]() {
                std::string hekateError;
                if (hekate::prepareEntryReboot(entry, hekateError)) {
                    saveConfigNow("before the usb module's trial");
                    m_core.launcher().reboot();
                    return;
                }
                endPowerOut();
                writeStage(Stage::Offered);
                auto& t = nxui::I18n::instance();
                sayUsbModule(t.tr("cards.usbmod_failed_title", "The USB module could not be installed"),
                             hekateError + " " + t.tr("cards.usbmod_untouched", "The console starts as before."));
            }, []() { writeStage(Stage::Offered); });
        }
        return;
    }

    const bool asked = m_usbModAsked;
    m_usbModAsked = false;
    DebugLog::log("[usbmod] installed=%d running=%u answered=%d why=%s stage=%s asked=%d", installed ? 1 : 0, running,
                  answered ? 1 : 0, why.c_str(), kStageNames[static_cast<int>(stage)], asked ? 1 : 0);
    if (installed) {
        if (stage == Stage::None || stage == Stage::Trial) writeStage(Stage::Passed);
        if (asked)
            showToast(running >= kVersion ? i18n.tr("cards.usbmod_latest", "The USB module is up to date")
                                          : i18n.tr("cards.usbmod_on_restart", "Restart the console to use the USB module"), "usb");
        return;
    }
    // On trial, and here we are; or a trial that went well before this start.
    if (why.empty() && (running >= kVersion || (stage == Stage::Passed && asked))) {
        if (stage != Stage::Passed) writeStage(Stage::Passed);
        if (asked || stage != Stage::Passed) askKeepUsbModule();
        return;
    }
    if (stage == Stage::Trial) {
        writeStage(Stage::Failed);
        sayUsbModule(i18n.tr("cards.usbmod_trial_failed_title", "The USB module did not start"),
                     i18n.tr("cards.usbmod_trial_failed", "The previous module was restored. You can try again in Settings › Console."));
        return;
    }
    if (!why.empty()) {
        if (asked)
            sayUsbModule(i18n.tr("cards.usbmod", "USB module"), reasonText(why));
        return;
    }
    if (asked || stage == Stage::None) {
        if (stage == Stage::None) writeStage(Stage::Offered);
        askTryUsbModule();
    }
}

} // namespace cards
