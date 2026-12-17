// CardsHomeActivity, the games of a USB drive coming and going: they drop into
// the row from the top like cartridges, one right after another, with a small
// sound once the last one is in; out, they lift away the same way.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsLayout.hpp"
#include "core/DebugLog.hpp"
#include <switchu/system_settings_ini.hpp>
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/ThreadPool.hpp>
#ifdef SWITCHU_MENU
#include <switchu/sd_commit.hpp>
#endif
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unordered_map>

namespace cards {

namespace {
constexpr int kMaxFront = 8;        // a drive's games that go to the front of the row
constexpr float kOpenGap = 0.16f;   // the row makes room first
constexpr float kDropStep = 0.09f;  // between one and the next
constexpr float kDropTime = 0.62f;  // one fall, settling included
constexpr float kLeaveStep = 0.07f;
constexpr float kLeaveTime = 0.44f;
constexpr float kLeaveWait = 0.06f; // past the frame that reloads the row
constexpr float kIconWait = 1.5f;   // at most, for the icons before they fall

// Slows down into its place, a little past it and back, in one movement.
float settle(float t) {
    constexpr float s = 0.55f;
    const float u = t - 1.f;
    return 1.f + (s + 1.f) * u * u * u + s * u * u;
}

bool has(const std::vector<std::uint64_t>& v, std::uint64_t id) {
    return std::find(v.begin(), v.end(), id) != v.end();
}
} // namespace

// Called after each reload of the list, with the row as it was before it.
void CardsHomeActivity::trackUsbGames(bool firstLoad, const std::vector<std::uint64_t>& rowBefore,
                                      float scrollBefore) {
    std::vector<std::uint64_t> titles, usb, arrived;
    titles.reserve(m_catalog.all().size());
    for (const auto& a : m_catalog.all())
        titles.push_back(a.titleId);
    for (const auto& a : m_catalog.all()) {
        // The list of USB games may be being rewritten right now: one seen on
        // the drive stays so while it is in the menu.
        if (!a.isUsbGame() && !has(m_usbGames, a.titleId))
            continue;
        usb.push_back(a.titleId);
        if (!firstLoad && !has(m_titlesSeen, a.titleId))
            arrived.push_back(a.titleId);
    }
    std::vector<std::uint64_t> left;
    if (!firstLoad)
        for (auto id : m_usbGames)
            if (!has(titles, id))
                left.push_back(id);
    m_titlesSeen = std::move(titles);
    m_usbGames = std::move(usb);
    for (auto id : left) {
        std::erase(m_usbWaiting, id);
        std::erase_if(m_usbDrop, [id](const UsbDrop& d) { return d.id == id; });
    }

    const bool motion = m_core.config().cards.motion;
    if (!left.empty() && motion && !m_libraryOpen) {
        // The ones that were on screen, left to right.
        float at = m_time + kLeaveWait;
        for (const auto& g : m_usbGhosts)
            at = std::max(at, g.at + kLeaveStep);
        bool any = false;
        for (std::size_t i = 0; i < rowBefore.size(); ++i) {
            if (!has(left, rowBefore[i]))
                continue;
            nxui::Rect r;
            float chosen = 0.f;
            if (!layout::cardRect(static_cast<int>(i), scrollBefore, r, chosen))
                continue;
            m_usbGhosts.push_back({rowBefore[i], r, at});
            at += kLeaveStep;
            any = true;
        }
        if (any) {
            // The others keep their places until these are out, then close up.
            m_reflowAt = at - kLeaveStep + kLeaveTime;
            m_usbBusyUntil = m_reflowAt + 0.5f;
            m_reflowShift = m_scroll - scrollBefore;
            const std::uint64_t now = m_selected >= 0 && m_selected < m_catalog.count()
                ? m_catalog.at(m_selected).app.titleId : 0;
            const int before = static_cast<int>(std::lround(scrollBefore));
            if (before < 0 || before >= static_cast<int>(rowBefore.size()) ||
                rowBefore[static_cast<std::size_t>(before)] != now)
                m_reflowGrow = now;
        }
        DebugLog::log("[usb] %d game(s) left with the drive", static_cast<int>(left.size()));
    }
    if (!left.empty() && m_time - m_usbLeftSoundAt > 3.f && !m_lock.isLocked() && !m_launching && !m_leaving) {
        m_usbLeftSoundAt = m_time;
        playCartSound(false);
    }

    if (arrived.empty())
        return;
    DebugLog::log("[usb] %d game(s) arrived with a drive", static_cast<int>(arrived.size()));
    // As a game card does: they take the first places once, the last played
    // first. With a full drive only a few; the rest keep theirs in the library.
    auto& config = m_core.config();
    const std::unordered_map<std::uint64_t, std::uint64_t> opened(config.lastOpened.begin(), config.lastOpened.end());
    std::stable_sort(arrived.begin(), arrived.end(), [&opened](std::uint64_t a, std::uint64_t b) {
        const auto ia = opened.find(a), ib = opened.find(b);
        return (ia == opened.end() ? 0 : ia->second) > (ib == opened.end() ? 0 : ib->second);
    });
    if (arrived.size() > kMaxFront)
        arrived.resize(kMaxFront);
    for (auto it = arrived.rbegin(); it != arrived.rend(); ++it)
        config.noteOpened(*it, config.nextLastOpenedAt());
    m_configSaveDirty = true;
    for (auto id : arrived)
        if (!has(m_usbWaiting, id))
            m_usbWaiting.push_back(id);
    m_usbRowBefore = rowBefore;
    m_usbScrollBefore = scrollBefore;
    m_usbRowAt = m_time;
}

// Once HOME is free: its Games row, and the games falling into it.
void CardsHomeActivity::startUsbArrival() {
    if (m_usbHoldUntil >= 0.f && !m_usbDrop.empty()) {
        // Their icons first: none falls as an empty card. Everything planned
        // moves along with the wait.
        const bool missing = std::any_of(m_usbDrop.begin(), m_usbDrop.end(), [this](const UsbDrop& d) {
            const int i = m_catalog.indexOf(d.id);
            return i >= 0 && !m_catalog.at(i).icon && !m_catalog.at(i).iconFailed;
        });
        if (missing && m_time < m_usbHoldUntil) {
            const float late = m_time + kOpenGap - m_usbDrop.front().at;
            for (auto& d : m_usbDrop)
                d.at += late;
            m_usbLandsAt += late;
            m_usbBusyUntil += late;
            if (m_reflowAt >= m_time - 0.1f)
                m_reflowAt = m_time + 0.001f;
        } else {
            m_usbHoldUntil = -1.f;
        }
    }
    if (!m_usbDrop.empty() && m_usbLandsAt >= 0.f && m_time >= m_usbLandsAt) {
        m_usbLandsAt = -1.f;
        m_usbDrop.clear();
        if (!m_lock.isLocked() && !m_launching && !m_leaving)
            playCartSound(true);
    }
    if (m_usbWaiting.empty() || m_lock.isLocked() || m_launching || m_leaving || m_catalog.loading())
        return;
    if (overlayActive() || m_sheet.isOpen() || m_musicSheet.isOpen() || m_newsSheet.isOpen() || m_moving)
        return;
    const bool wasHere = m_page == AppConfig::CardsPrefs::kGames && !m_libraryOpen; // the row was on screen
    if (m_receiveOpen)
        closeReceive();
    if (m_libraryOpen)
        closeLibrary();
    if (m_page != AppConfig::CardsPrefs::kGames)
        goToPage(AppConfig::CardsPrefs::kGames, -1);
    m_topZone = false;
    m_panelZone = false;

    // Where the others are on screen: as before the reload when this is the
    // same frame; later, the row as it is (with gaps for the ones waiting).
    const bool sameFrame = m_usbRowAt == m_time;
    const auto before = sameFrame ? m_usbRowBefore : m_catalog.pageIds();
    const float scrollBefore = sameFrame ? m_usbScrollBefore : m_scroll;
    m_catalog.rebuild(m_core.config()); // in their new places
    int first = -1;
    std::vector<std::uint64_t> order;
    for (int i = 0; i < m_catalog.count(); ++i) {
        const std::uint64_t id = m_catalog.at(i).app.titleId;
        if (!has(m_usbWaiting, id))
            continue;
        if (first < 0)
            first = i;
        // Only the ones on screen fall; the rest are already there when the
        // row moves on to them.
        nxui::Rect r;
        float chosen = 0.f;
        if (layout::cardRect(i, static_cast<float>(first), r, chosen))
            order.push_back(id);
    }
    m_usbWaiting.clear();
    if (first < 0) {
        m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
        return; // moved to another tab, or only in the library
    }
    m_selected = first;
    m_detailChangedAt = m_time;
    m_scroll = static_cast<float>(first);
    if (!m_core.config().cards.motion) {
        playCartSound(true);
        return;
    }
    m_reflowOff.clear();
    m_reflowNew.clear();
    m_reflowShift = 0.f;
    m_reflowGrow = 0;
    if (wasHere) {
        beginReflow(before);
        m_reflowAt = m_time;
        m_reflowShift = m_scroll - scrollBefore;
    }
    // Any still falling from an earlier notice go on; these follow them.
    float at = m_time + kOpenGap;
    for (const auto& d : m_usbDrop)
        at = std::max(at, d.at + kDropStep);
    for (auto id : order) {
        m_usbDrop.push_back({id, at});
        m_usbLandsAt = at + kDropTime;
        at += kDropStep;
    }
    m_usbHoldUntil = m_time + kIconWait;
    m_usbBusyUntil = m_usbLandsAt + 0.1f;
}

bool CardsHomeActivity::usbCardRect(std::uint64_t id, nxui::Rect& r) const {
    for (const auto& d : m_usbDrop) {
        if (d.id != id)
            continue;
        const float t = (m_time - d.at) / kDropTime;
        if (t <= 0.f)
            return false;
        if (t < 1.f)
            r.y -= (r.y + r.height + 30.f) * (1.f - settle(t));
        return true;
    }
    return false; // waiting for its turn
}

void CardsHomeActivity::drawUsbLeaving(nxui::Renderer& ren) {
    std::erase_if(m_usbGhosts, [this](const UsbGhost& g) { return m_time - g.at >= kLeaveTime; });
    if (m_libraryOpen)
        return;
    for (const auto& g : m_usbGhosts) {
        // Gathers speed gently, the first ones ahead.
        const float t = std::clamp((m_time - g.at) / kLeaveTime, 0.f, 1.f);
        nxui::Rect r = g.rect;
        r.y -= (r.y + r.height + 30.f) * t * t * (0.4f + 0.6f * t);
        ren.drawRoundedRect({r.x - 2.f, r.y + 4.f, r.width + 4.f, r.height + 4.f}, {0.f, 0.f, 0.f, 0.3f},
                            layout::kCardRadius + 2.f);
        const nxui::Texture* icon = m_catalog.parkedIcon(g.id);
        if (icon && icon->valid())
            ren.drawTextureRounded(icon, r, layout::kCardRadius, CardsChrome::kWhite);
        else
            ren.drawRoundedRect(r, {0.20f, 0.23f, 0.31f, 0.88f}, layout::kCardRadius);
    }
}

// ── From the console to the drive, and letting go of it ─────────────────────
// The daemon does both (cart_install.cpp there) and says in drive.txt whether
// there is a drive that can take a game.
namespace {
constexpr const char* kDriveFile = "sdmc:/config/OmniLaunch/cart_install/drive.txt";
constexpr const char* kEjectFile = "sdmc:/config/OmniLaunch/cart_install/eject.txt";
constexpr const char* kRequestFile = "sdmc:/config/OmniLaunch/cart_install/request.txt";
constexpr const char* kFormatFile = "sdmc:/config/OmniLaunch/cart_install/format.txt";
constexpr const char* kFilesFile = "sdmc:/config/OmniLaunch/cart_install/files.txt";
constexpr const char* kFilesDoneFile = "sdmc:/config/OmniLaunch/cart_install/files_done.txt";
constexpr float kFormatTimeout = 240.f;
constexpr float kEjectTimeout = 45.f; // a hard drive takes a while to stop
} // namespace

CardsHomeActivity::UsbDrive CardsHomeActivity::usbDrive() {
    UsbDrive d;
    if (FILE* f = std::fopen(kDriveFile, "r")) {
        char line[320];
        int exfat = 0;
        if (!std::fgets(line, sizeof(line), f) ||
            std::sscanf(line, "%d %lld %lld %d %u", &d.count, &d.free, &d.size, &exfat, &d.module) < 3)
            d = {};
        char kind[16] = {};
        int name = 0;
        if (d.module >= 2 && std::fgets(line, sizeof(line), f) &&
            std::sscanf(line, "format %d %llx %x %15s %u %n", &d.formatIndex, &d.formatSize, &d.formatSerial, kind,
                        &d.formatGames, &name) == 5 && d.formatSize > 0) {
            d.needsFormat = true;
            d.unreadable = std::strcmp(kind, "unreadable") == 0;
            d.formatName = name > 0 ? line + name : "";
            while (!d.formatName.empty() && std::isspace(static_cast<unsigned char>(d.formatName.back())))
                d.formatName.pop_back();
        }
        std::fclose(f);
    }
    return d;
}

void CardsHomeActivity::askMoveToUsb(std::uint64_t titleId, const std::string& title) {
    auto& i18n = nxui::I18n::instance();
    if (usbBusy()) {
        showToast(i18n.tr("cards.install_busy", "A game is already being installed"));
        return;
    }
    if (!m_userSelect)
        return;
    char free[48];
    std::snprintf(free, sizeof(free), "%.1f GB", static_cast<double>(usbDrive().free) / (1024.0 * 1024.0 * 1024.0));
    m_audio.playSfx(Sfx::ModalShow);
    std::vector<OverlayDialog::ButtonDef> options;
    options.push_back({i18n.tr("button.cancel", "Cancel"), []() {}, true});
    options.push_back({i18n.tr("cards.usb_move_go", "Copy"), [this, titleId, title]() {
        requestDaemonCopy(titleId, title, 0, 2);
    }, true});
    m_userSelect->show(i18n.tr("cards.usb_move_opt", "Move to the external storage"),
                       title + "\n\n" +
                           i18n.tr("cards.usb_move_body", "It is copied and checked in the background. Do not unplug the drive. "
                                                          "When it ends you choose whether to delete it from the console.") +
                           "\n\n" + i18n.tr("cards.usb_free", "Free on the drive") + ": " + free,
                       std::move(options), 1, {});
    focusManager().setFocus(m_userSelect.get());
}

// The copy is on the drive and was read back: only now can the console's go.
void CardsHomeActivity::askRemoveFromConsole(std::uint64_t titleId, const std::string& title) {
    if (!m_userSelect)
        return;
    auto& i18n = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ConfirmPositive);
    std::vector<OverlayDialog::ButtonDef> options;
    options.push_back({i18n.tr("cards.usb_keep_both", "Keep it here too"), []() {}, true});
    options.push_back({i18n.tr("cards.usb_free_console", "Delete from the console"), [this, titleId, title]() {
#ifdef SWITCHU_MENU
        if (isRunningCard(titleId)) {
            showToast(nxui::I18n::instance().tr("cards.usb_close_first", "Close the game first"));
            return;
        }
#endif
        requestDaemonCopy(titleId, title, 0, 3);
    }, true});
    m_userSelect->show(i18n.tr("cards.usb_on_drive", "It is on the external storage"),
                       title + "\n\n" +
                           i18n.tr("cards.usb_on_drive_body", "The copy was checked and is complete. Delete it from the console to free its space? "
                                                              "Your saved games stay."),
                       std::move(options), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::ejectUsb() {
    auto& i18n = nxui::I18n::instance();
    if (usbBusy()) {
        showToast(i18n.tr("cards.usb_eject_copying", "Wait until the copy ends"), "usb");
        return;
    }
    if (m_ejectAskedAt >= 0.f)
        return;
    std::remove(kEjectFile);
    FILE* f = std::fopen(kRequestFile, "w");
    if (!f)
        return;
    std::fputs("0 0 4\n", f);
    std::fclose(f);
    m_ejectAskedAt = m_ejectPolledAt = m_time;
    m_audio.playSfx(Sfx::ConfirmPositive);
    showToast(i18n.tr("cards.usb_ejecting", "Ejecting the external storage..."), "usb");
}

void CardsHomeActivity::pollEjectUsb() {
    if (m_ejectAskedAt < 0.f || m_time - m_ejectPolledAt < 0.3f)
        return;
    m_ejectPolledAt = m_time;
    char said[16] = {};
    if (FILE* f = std::fopen(kEjectFile, "r")) {
        if (std::fscanf(f, "%15s", said) != 1)
            said[0] = 0;
        std::fclose(f);
    }
    if (!said[0] && m_time - m_ejectAskedAt < kEjectTimeout)
        return;
    m_ejectAskedAt = -1.f;
    std::remove(kEjectFile);
    auto& i18n = nxui::I18n::instance();
    DebugLog::log("[usb] eject: %s", said[0] ? said : "no answer");
    if (!std::strcmp(said, "ok"))
        showToast(i18n.tr("cards.usb_ejected", "You can unplug the external storage now"), "usb");
    else if (!std::strcmp(said, "busy"))
        showToast(i18n.tr("cards.usb_eject_busy", "Close the game that is open from the drive first"), "usb");
    else if (!std::strcmp(said, "none"))
        showToast(i18n.tr("cards.usb_not_there", "The external storage is not connected."), "usb");
    else
        showToast(i18n.tr("cards.usb_eject_failed", "The drive could not be ejected. Turn the console off before unplugging it"), "usb");
}

// ── Captures and videos (the "Send to" list of the gallery) ─────────────────
// The marked ones, or the one being looked at. The daemon copies and checks
// them; nothing is deleted before the owner is asked.
void CardsHomeActivity::copyShotsToUsb() {
    auto& i18n = nxui::I18n::instance();
    if (usbBusy()) {
        showToast(i18n.tr("cards.usb_files_busy", "Wait until the other copy ends"), "usb");
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(kFilesFile).parent_path(), ec);
    FILE* f = std::fopen(kFilesFile, "w");
    int count = 0;
    long long bytes = 0;
    if (f) {
        for (std::size_t i = 0; i < m_shots.size(); ++i) {
            if (m_shareOnly >= 0 ? static_cast<int>(i) != m_shareOnly : i >= m_shareSel.size() || !m_shareSel[i])
                continue;
            if (m_shots[i].audio)
                continue;
            std::fprintf(f, "%s\n", m_shots[i].path.c_str());
            bytes += static_cast<long long>(m_shots[i].size);
            ++count;
        }
        std::fclose(f);
    }
    if (count == 0)
        return;
    if (bytes > m_shareUsb.free) {
        std::remove(kFilesFile);
        showToast(i18n.tr("cards.usb_no_space", "There is not enough free space on the external storage."), "usb");
        return;
    }
    std::remove(kFilesDoneFile);
    requestDaemonCopy(kUsbFilesId, std::to_string(count) + " " + (count == 1 ? i18n.tr("cards.receive_file", "file")
                                                                              : i18n.tr("cards.receive_files", "files")), 0, 5);
    if (m_cartInstall.pending)
        showToast(i18n.tr("cards.usb_files_started", "Copying to the external storage..."), "usb");
    if (m_shareOnly < 0)
        m_shareSel.assign(m_shots.size(), 0);
    m_shareOnly = -1;
    m_shareStage = 0;
}

void CardsHomeActivity::askRemoveFiles() {
    std::vector<std::string> paths;
    if (FILE* f = std::fopen(kFilesDoneFile, "r")) {
        char line[1024];
        while (std::fgets(line, sizeof(line), f)) {
            std::string path(line);
            while (!path.empty() && (path.back() == '\n' || path.back() == '\r'))
                path.pop_back();
            if (!path.empty())
                paths.push_back(std::move(path));
        }
        std::fclose(f);
        std::remove(kFilesDoneFile);
    }
    if (paths.empty() || !m_userSelect)
        return;
    auto& i18n = nxui::I18n::instance();
    const std::string count = std::to_string(paths.size()) + " " +
        (paths.size() == 1 ? i18n.tr("cards.receive_file", "file") : i18n.tr("cards.receive_files", "files"));
    m_audio.playSfx(Sfx::ConfirmPositive);
    std::vector<OverlayDialog::ButtonDef> options;
    options.push_back({i18n.tr("cards.usb_keep_files", "Keep them here too"), []() {}, true});
    options.push_back({i18n.tr("cards.usb_free_console", "Delete from the console"), [this, paths]() {
        if (m_galleryDeleting) {
            showToast(nxui::I18n::instance().tr("cards.usb_files_busy", "Wait until the other copy ends"));
            return;
        }
        if (m_shareOpen && !m_shareAlbumMode)
            closeShare(); // its list would keep showing them
        m_galleryDeletePaths = paths;
        m_galleryDeleteConfirm = true;
        startGalleryDelete();
    }, true});
    m_userSelect->show(i18n.tr("cards.usb_files_on_drive", "They are on the external storage"),
                       count + "\n\n" +
                           i18n.tr("cards.usb_files_on_drive_body",
                                   "They were checked one by one and are in the drive's Prisma HOME folder (Capturas and Videos). "
                                   "Delete them from the console to free its space?"),
                       std::move(options), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

// ── Formatting ──────────────────────────────────────────────────────────────
// Only offered for a drive in FAT32 or one that cannot be read, and asked
// twice, with its name and size. The daemon gives those back to the module,
// which refuses any other drive.
namespace {
std::string driveLabel(const std::string& name, unsigned long long size) {
    char text[32];
    const double gb = static_cast<double>(size) / 1e9; // as printed on the drive
    std::snprintf(text, sizeof(text), gb >= 1000.0 ? "%.1f TB" : "%.0f GB", gb >= 1000.0 ? gb / 1000.0 : gb);
    return name.empty() ? text : name + "  \u00B7  " + text;
}
} // namespace

void CardsHomeActivity::askFormatUsb() {
    auto& i18n = nxui::I18n::instance();
    if (usbBusy()) {
        showToast(i18n.tr("cards.usb_eject_copying", "Wait until the copy ends"), "usb");
        return;
    }
    const UsbDrive drive = usbDrive();
    if (!drive.needsFormat || !m_userSelect) {
        showToast(i18n.tr("cards.usb_not_there", "The external storage is not connected."), "usb");
        return;
    }
    m_audio.playSfx(Sfx::ModalShow);
    std::vector<OverlayDialog::ButtonDef> options;
    options.push_back({i18n.tr("button.cancel", "Cancel"), []() {}, true});
    options.push_back({i18n.tr("cards.usb_format_next", "Continue"), [this, drive]() { confirmFormatUsb(drive); }, true});
    m_userSelect->show(i18n.tr("cards.usb_format", "Format the external storage"),
                       driveLabel(drive.formatName, drive.formatSize) + "\n\n" +
                           (drive.unreadable
                                ? i18n.tr("cards.usb_format_unreadable", "The console cannot read this drive: it may be in NTFS or another format, and still have files a computer can read.")
                                : i18n.tr("cards.usb_format_fat32", "This drive is in FAT32, which does not take files over 4 GB.")) +
                           " " + i18n.tr("cards.usb_format_body", "It will be left empty, in exFAT, ready for games, captures and videos."),
                       std::move(options), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::confirmFormatUsb(const UsbDrive& drive) {
    auto& i18n = nxui::I18n::instance();
    std::string lost = i18n.tr("cards.usb_format_lost", "EVERYTHING on it will be deleted, also its other partitions. It cannot be undone.");
    if (drive.formatGames > 0)
        lost += " " + i18n.tr("cards.usb_format_games", "Games on it") + ": " + std::to_string(drive.formatGames) + ".";
    std::vector<OverlayDialog::ButtonDef> options;
    options.push_back({i18n.tr("button.cancel", "Cancel"), []() {}, true});
    options.push_back({i18n.tr("cards.usb_format_go", "Delete everything"), [this, drive]() {
        auto& t = nxui::I18n::instance();
        // Still the same one, after all that reading.
        const UsbDrive now = usbDrive();
        if (usbBusy() || !now.needsFormat || now.formatIndex != drive.formatIndex || now.formatSize != drive.formatSize ||
            now.formatSerial != drive.formatSerial || now.formatName != drive.formatName) {
            showToast(t.tr("cards.usb_format_changed", "The drive changed. Nothing was deleted"), "usb");
            return;
        }
        std::remove(kFormatFile);
        FILE* f = std::fopen(kRequestFile, "w");
        if (!f)
            return;
        std::fprintf(f, "%llx %d 6 %x\n", drive.formatSize, drive.formatIndex, drive.formatSerial);
        std::fclose(f);
        DebugLog::log("[usb] format asked: '%s' %llu bytes", drive.formatName.c_str(), drive.formatSize);
        m_formatAskedAt = m_formatPolledAt = m_time;
        showToast(t.tr("cards.usb_formatting", "Formatting the external storage. Do not unplug it..."), "usb");
    }, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(i18n.tr("cards.usb_format_sure", "Delete everything on the drive?"),
                       driveLabel(drive.formatName, drive.formatSize) + "\n\n" + lost, std::move(options), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::pollFormatUsb() {
    if (m_formatAskedAt < 0.f || m_time - m_formatPolledAt < 0.5f)
        return;
    m_formatPolledAt = m_time;
    char said[16] = {};
    unsigned rc = 0;
    if (FILE* f = std::fopen(kFormatFile, "r")) {
        if (std::fscanf(f, "%15s %x", said, &rc) < 1)
            said[0] = 0;
        std::fclose(f);
    }
    if (!said[0] && m_time - m_formatAskedAt < kFormatTimeout)
        return;
    m_formatAskedAt = -1.f;
    std::remove(kFormatFile);
    if (!said[0])
        std::remove(kRequestFile); // never taken: not later either
    auto& i18n = nxui::I18n::instance();
    DebugLog::log("[usb] format: %s rc=0x%X", said[0] ? said : "no answer", rc);
    if (!std::strcmp(said, "ok")) {
        m_audio.playSfx(Sfx::ConfirmPositive);
        showToast(i18n.tr("cards.usb_formatted", "The external storage is ready, in exFAT"), "usb");
    } else if (!std::strcmp(said, "busy")) {
        showToast(i18n.tr("cards.usb_eject_busy", "Close the game that is open from the drive first"), "usb");
    } else if (!std::strcmp(said, "none")) {
        showToast(i18n.tr("cards.usb_format_changed", "The drive changed. Nothing was deleted"), "usb");
    } else if (m_userSelect) {
        char code[24];
        std::snprintf(code, sizeof(code), " (%X)", rc);
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(i18n.tr("cards.usb_format_failed_title", "The drive was not formatted"),
                           i18n.tr("cards.usb_format_failed", "The drive did not accept it. Unplug it, plug it back in and try again; if it happens again, format it on a computer.") + code,
                           {{i18n.tr("button.ok", "OK"), []() {}, true}}, 0, {});
        focusManager().setFocus(m_userSelect.get());
    }
}

// A drive that cannot be read shows nothing by itself: said once, where to
// fix it. Read away from the frame.
void CardsHomeActivity::watchUsbDrive() {
    if (m_usbWatch.valid()) {
        if (m_usbWatch.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try { m_usbWatch.get(); } catch (...) {}
        const UsbDrive drive = m_usbWatched ? *m_usbWatched : UsbDrive{};
        m_usbWatched.reset();
        if (!drive.unreadable) {
            m_usbNoticed = false;
        } else if (!m_usbNoticed && m_formatAskedAt < 0.f) {
            m_usbNoticed = true;
            showToast(nxui::I18n::instance().tr("cards.usb_unreadable", "The external storage cannot be read. You can format it in Settings, Console"), "usb");
        }
        return;
    }
    if (m_time < 5.f || m_time - m_usbWatchedAt < 6.f || m_lock.isLocked() || m_launching || m_leaving)
        return;
    m_usbWatchedAt = m_time;
    try {
        m_usbWatched = std::make_shared<UsbDrive>();
        m_usbWatch = m_core.threadPool().submit([out = m_usbWatched]() { *out = usbDrive(); });
    } catch (...) {}
}

// ── USB 3.0 ─────────────────────────────────────────────────────────────────
// The system keeps the dock's ports in USB 2.0. Atmosphère turns 3.0 on with a
// line of its system_settings.ini, read when the console starts.
namespace {
constexpr const char* kIniBackup = "sdmc:/atmosphere/config/system_settings.ini.prisma-respaldo";
bool readText(const char* path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
        return false;
    out.assign(std::istreambuf_iterator<char>(file), {});
    return !file.bad();
}
bool writeText(const std::string& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
    file.close();
    std::string back;
    return !file.fail() && readText(path.c_str(), back) && back == text;
}
} // namespace

bool CardsHomeActivity::usb3Enabled() {
    std::string text;
    return readText(atmosphere_ini::kPath, text) &&
           atmosphere_ini::value(text, "usb", "usb30_force_enabled") == "u8!0x1";
}

bool CardsHomeActivity::setUsb3(bool on) {
    std::error_code ec;
    const std::string path = atmosphere_ini::kPath, fresh = path + ".nuevo", old = path + ".anterior";
    std::string text;
    const bool had = std::filesystem::exists(path, ec);
    if (ec || (had && !readText(path.c_str(), text)))
        return false;
    if (had && !std::filesystem::exists(kIniBackup, ec) && !writeText(kIniBackup, text))
        return false; // as it was before Prisma touched it, kept for good
    std::filesystem::create_directories("sdmc:/atmosphere/config", ec);
    if (!writeText(fresh, atmosphere_ini::withValue(text, "usb", "usb30_force_enabled", on ? "u8!0x1" : "u8!0x0")))
        return false;
    // The old one is there until the new one has its name.
    std::filesystem::remove(old, ec);
    ec.clear();
    if (had) {
        std::filesystem::rename(path, old, ec);
        if (ec) return false;
    }
    std::filesystem::rename(fresh, path, ec);
    if (ec) {
        std::error_code back;
        if (had) std::filesystem::rename(old, path, back);
        return false;
    }
    std::filesystem::remove(old, ec);
#ifdef SWITCHU_MENU
    switchu::commitSdCard("usb 3.0");
#endif
    DebugLog::log("[usb] USB 3.0 %s from the next start", on ? "on" : "off");
    return true;
}

void CardsHomeActivity::askUsb3() {
    if (!m_userSelect)
        return;
    auto& i18n = nxui::I18n::instance();
    const bool on = !usb3Enabled();
    auto apply = [this, on]() {
        auto& t = nxui::I18n::instance();
        showToast(setUsb3(on) ? t.tr("cards.usb3_saved", "Saved. It applies when the console restarts")
                              : t.tr("cards.usb3_failed", "The setting could not be saved"), "usb");
    };
    if (!on) {
        apply();
        return;
    }
    std::vector<OverlayDialog::ButtonDef> options;
    options.push_back({i18n.tr("button.cancel", "Cancel"), []() {}, true});
    options.push_back({i18n.tr("cards.usb3_go", "Turn on"), apply, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(i18n.tr("cards.usb3", "USB 3.0"),
                       i18n.tr("cards.usb3_body", "A USB 3.0 drive in the dock can be several times faster. It can also interfere with "
                                                  "wireless controllers and 2.4 GHz Wi-Fi: if they fail, turn it off here. "
                                                  "It applies when the console restarts."),
                       std::move(options), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

} // namespace cards
