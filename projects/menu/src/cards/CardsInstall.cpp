// OmniLaunch-Mod: install the game in the card slot on the console, in the
// background. The daemon does the copy (cart_install.cpp there); this side
// asks for it, shows the progress (a bar under the card, an island at the
// top) and tells how it ended.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "core/DebugLog.hpp"
#include "core/SystemCheck.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#ifdef SWITCHU_MENU
#include <switch.h>
#endif

namespace cards {

namespace {
constexpr const char* kDir = "sdmc:/config/OmniLaunch/cart_install";
constexpr const char* kRequest = "sdmc:/config/OmniLaunch/cart_install/request.txt";
constexpr const char* kCancel = "sdmc:/config/OmniLaunch/cart_install/cancel";
constexpr const char* kProgress = "sdmc:/config/OmniLaunch/cart_install/progress.txt";
// Where the copy comes from and goes, "<id hex> <from> <to>" (CopyPlace): only
// this menu reads it, to draw the right one when it opens halfway through.
constexpr const char* kRoute = "sdmc:/config/OmniLaunch/cart_install/route.txt";

std::string gigabytes(long long bytes) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    return buf;
}
} // namespace

void CardsHomeActivity::askCartInstall(std::uint64_t titleId, const std::string& title, bool fromUsb, bool warned) {
    auto& i18n = nxui::I18n::instance();
    if (usbBusy()) {
        showToast(i18n.tr("cards.install_busy", "An installation is already in progress"));
        return;
    }
#ifdef SWITCHU_MENU
    if (isRunningCard(titleId)) { // it reads the card the game plays from
        showToast(i18n.tr("cards.install_close_first", "Close the game to install it"));
        return;
    }
#endif
    // What it needs, before it starts and not after (4.3).
    if (const bool keys = syscheck::hasKeys(); m_userSelect && (!keys || (!warned && !syscheck::patched(syscheck::patches())))) {
        std::vector<OverlayDialog::ButtonDef> buttons{{keys ? i18n.tr("button.cancel", "Cancel") : i18n.tr("button.ok", "OK"), []() {}, true}};
        if (keys)
            buttons.push_back({i18n.tr("cards.check_go_on", "Continue"), [this, titleId, title, fromUsb]() { askCartInstall(titleId, title, fromUsb, true); }, true});
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(keys ? i18n.tr("cards.check_cart_title", "The game may not open") : i18n.tr("cards.check_keys_title", "The console's keys are missing"),
                           keys ? i18n.tr("cards.check_cart_body", "Signature patches (sys-patch) were not found. The game can be installed, but it will not open without them.")
                                : i18n.tr("cards.install_no_keys", "prod.keys is missing from the switch folder of the micro SD card. Lockpick_RCM creates it."),
                           std::move(buttons), 0, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
    m_installDlgChoices.clear();
    auto storageChoice = [&](int storage) {
        InstallChoice c;
        c.storage = storage;
        c.icon = storage == 5 ? "sd" : "console";
        c.label = storage == 5 ? i18n.tr("cards.install_sd", "micro SD card") : i18n.tr("cards.install_nand", "System memory");
#ifdef SWITCHU_MENU
        s64 freeB = 0, totalB = 0;
        const NcmStorageId id = storage == 5 ? NcmStorageId_SdCard : NcmStorageId_BuiltInUser;
        if (R_SUCCEEDED(nsGetFreeSpaceSize(id, &freeB))) {
            c.detail = gigabytes(freeB) + " " + i18n.tr("cards.install_free", "free");
            if (R_SUCCEEDED(nsGetTotalSpaceSize(id, &totalB)) && totalB > 0) {
                c.detail += " " + i18n.tr("cards.install_of", "of") + " " + gigabytes(totalB);
                c.used = std::clamp(1.f - static_cast<float>(static_cast<double>(freeB) / totalB), 0.f, 1.f);
            }
        }
#endif
        m_installDlgChoices.push_back(std::move(c));
    };
    // Every place there is; the one chosen in Settings first.
    const bool memoryFirst = !fromUsb && m_core.config().cartInstallTarget == 4;
    storageChoice(memoryFirst ? 4 : 5);
    storageChoice(memoryFirst ? 5 : 4);
    if (const UsbDrive drive = fromUsb ? UsbDrive{} : usbDrive(); drive.count > 0) {
        InstallChoice c;
        c.storage = kInstallOnDrive;
        c.icon = "usb";
        c.label = i18n.tr("cards.install_external", "External storage");
        c.detail = gigabytes(drive.free) + " " + i18n.tr("cards.install_free", "free");
        if (drive.size > 0) {
            c.detail += " " + i18n.tr("cards.install_of", "of") + " " + gigabytes(drive.size);
            c.used = std::clamp(1.f - static_cast<float>(static_cast<double>(drive.free) / drive.size), 0.f, 1.f);
        }
        m_installDlgChoices.push_back(std::move(c));
    }
    InstallChoice cancel;
    cancel.storage = -1;
    cancel.label = i18n.tr("button.cancel", "Cancel");
    m_installDlgChoices.push_back(std::move(cancel));
    m_installDlgId = titleId;
    m_installDlgTitle = title;
    m_installDlgUsb = fromUsb;
    m_installDlgSel = 0;
    m_installDlgIn = 0.f;
    m_installDlgAt = m_time;
    m_installDlgOpen = true;
    m_audio.playSfx(Sfx::ModalShow);
}

bool CardsHomeActivity::handleInstallDialogInput(nxui::Input& in) {
    if (!m_installDlgOpen)
        return false;
    using B = nxui::Button;
    const int n = static_cast<int>(m_installDlgChoices.size());
    auto choose = [&](int i) {
        const InstallChoice c = m_installDlgChoices[static_cast<std::size_t>(i)];
        m_installDlgOpen = false;
        m_waitRelease = true;
        if (c.storage > 0)
            startCartInstall(m_installDlgId, m_installDlgTitle, c.storage, m_installDlgUsb);
        else
            m_audio.playSfx(Sfx::ModalHide);
    };
    if (in.touchUp()) {
        if (!in.tapped()) return true; // it slid: not a press
        for (std::size_t i = 0; i < m_installDlgRects.size() && i < m_installDlgChoices.size(); ++i)
            if (m_installDlgRects[i].contains(in.touchX(), in.touchY())) {
                choose(static_cast<int>(i));
                return true;
            }
        return true;
    }
    const bool up = in.isStep(B::DUp) || in.isStep(B::LStickU) || in.isStep(B::DLeft) || in.isStep(B::LStickL);
    const bool down = in.isStep(B::DDown) || in.isStep(B::LStickD) || in.isStep(B::DRight) || in.isStep(B::LStickR);
    if (const int to = m_installDlgSel + (up ? -1 : down ? 1 : 0);
        n > 0 && to != m_installDlgSel && (!in.isRepeating() || (to >= 0 && to < n))) { // held, it stops at the end
        m_installDlgSel = (to + n) % n;
        m_audio.playSfx(Sfx::Navigate);
    }
    if (in.isDown(B::B)) {
        m_installDlgOpen = false;
        m_waitRelease = true;
        m_audio.playSfx(Sfx::ModalHide);
        return true;
    }
    if (in.isDown(B::A) && m_installDlgSel >= 0 && m_installDlgSel < n)
        choose(m_installDlgSel);
    return true;
}

void CardsHomeActivity::drawInstallDialog(nxui::Renderer& ren) {
    const float a = motion::step(m_installDlgIn, m_installDlgOpen);
    if (a <= 0.f)
        return;
    auto& i18n = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();

    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.45f * a});
    const float rise = (1.f - a) * 24.f;
    // Taller with a third place to choose.
    const float more = m_installDlgChoices.size() > 3 ? 78.f : 0.f;
    const nxui::Rect card{220.f, 120.f - more * 0.5f + rise, 840.f, 470.f + more};
    drawGlassCard(ren, card, 32.f, a);

    // The game's cover, like the + menu.
    const nxui::Rect art{card.x + 40.f, card.y + 40.f, 220.f, 308.f};
    const int at = m_catalog.indexOf(m_installDlgId);
    const nxui::Texture* icon = at >= 0 && m_catalog.at(at).icon && m_catalog.at(at).icon->valid() ? m_catalog.at(at).icon.get() : nullptr;
    ren.drawRoundedRect({art.x - 3.f, art.y + 8.f, art.width + 6.f, art.height + 6.f}, {0.f, 0.f, 0.f, 0.32f * a}, 27.f);
    if (const nxui::Texture* cover = m_art.cover(m_installDlgId)) {
        CardsChrome::drawCover(ren, cover, art, 24.f, CardsChrome::kWhite.withAlpha(a));
    } else {
        ren.drawRoundedRect(art, {0.28f, 0.31f, 0.40f, 0.88f * a}, 24.f);
        if (icon) {
            const float side = 170.f;
            ren.drawTextureRounded(icon,
                                   {art.x + (art.width - side) * 0.5f, art.y + (art.height - side) * 0.42f, side, side},
                                   24.f, CardsChrome::kWhite.withAlpha(a));
        }
    }
    // What it comes from, on the cover's corner.
    {
        const nxui::Rect badge{art.right() - 54.f, art.bottom() - 54.f, 42.f, 42.f};
        ren.drawCircle({badge.x + 21.f, badge.y + 21.f}, 21.f, {0.05f, 0.06f, 0.09f, 0.85f * a}, 32);
        m_chrome.icon(ren, m_installDlgUsb ? "usb" : "gamecard", badge.x + 21.f, badge.y + 21.f, 26.f, CardsChrome::kInstallInk.withAlpha(a));
    }

    const float tx = art.right() + 40.f;
    const float colW = card.right() - 40.f - tx;
    m_chrome.textMid(ren, sf, m_installDlgUsb ? i18n.tr("cards.usb_copy_title", "Copy to the console")
                                              : i18n.tr("cards.install_title", "Install game card"), tx, card.y + 52.f,
                     CardsChrome::kInstallInk.withAlpha(a));
    m_chrome.textMarquee(ren, tf, m_installDlgTitle, tx, card.y + 88.f, colW, CardsChrome::kWhite.withAlpha(a));
    float y = card.y + 128.f;
    const std::string body = m_installDlgUsb
        ? i18n.tr("cards.usb_copy_body", "Do not disconnect the external storage until the copy ends.")
        : i18n.tr("cards.install_body", "Do not remove the game card until the installation ends.");
    for (const auto& line : m_chrome.wrap(sf, body,
                                          colW, 3)) {
        m_chrome.textMid(ren, sf, line, tx, y, CardsChrome::kWhite.withAlpha(0.75f * a));
        y += 26.f;
    }

    // Choices: a place with its free space (and a bar of how full it is),
    // or Install / Cancel.
    m_installDlgRects.assign(m_installDlgChoices.size(), nxui::Rect());
    float by = std::max(y + 18.f, card.y + 220.f);
    for (std::size_t i = 0; i < m_installDlgChoices.size(); ++i) {
        const auto& c = m_installDlgChoices[i];
        const bool cancel = c.storage < 0;
        const float h = cancel ? 48.f : 66.f;
        const nxui::Rect r{tx, by, colW, h};
        m_installDlgRects[i] = r;
        const bool chosen = static_cast<int>(i) == m_installDlgSel;
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (chosen ? 0.20f : 0.08f) * a}, cancel ? h * 0.5f : 18.f);
        if (chosen)
            ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent(a), (cancel ? h * 0.5f : 18.f) + 3.f, 2.5f);
        if (cancel) {
            const float w = lf.measure(c.label).x;
            m_chrome.textMid(ren, lf, c.label, r.x + (r.width - w) * 0.5f, r.y + h * 0.5f, CardsChrome::kWhite.withAlpha(a));
        } else {
            // Icon: a micro SD card or the console.
            const float ix = r.x + 34.f, iy = r.y + h * 0.5f;
            // The same drawings as the install island (OmniLaunch-Mod).
            const nxui::Color ink = CardsChrome::kWhite.withAlpha(a);
            if (c.storage == kInstallOnDrive)
                m_chrome.icon(ren, "usb_color", ix, iy, 40.f, ink);
            else if (c.storage == 5)
                m_chrome.drawMicroSdIcon(ren, ix, iy, 40.f, a);
            else
                m_chrome.drawConsoleIcon(ren, ix, iy, 24.f, -1.f, a);
            const float lx = r.x + 72.f, room = r.width - 90.f;
            const bool sd = c.storage == 5;
            if (sd) // its logo, where the row has room for it
                m_chrome.iconWide(ren, "microsd_logo", r.right() - 18.f - 29.f, r.y + 23.f, 27.f,
                                  CardsChrome::kWhite.withAlpha(0.85f * a));
            const bool usb = c.storage == kInstallOnDrive;
            if (usb)
                m_chrome.iconWide(ren, "usb_logo", r.right() - 18.f - 23.f, r.y + 23.f, 21.f, CardsChrome::kWhite.withAlpha(a));
            m_chrome.textMarquee(ren, lf, c.label, lx, r.y + (c.detail.empty() ? h * 0.5f : 24.f), room - (sd || usb ? 72.f : 0.f),
                                 CardsChrome::kWhite.withAlpha(a));
            if (!c.detail.empty()) {
                m_chrome.textMarquee(ren, sf, c.detail, lx, r.y + 48.f, room * 0.55f,
                                     CardsChrome::kWhite.withAlpha(0.65f * a));
                if (c.used >= 0.f) {
                    const nxui::Rect bar{r.right() - 18.f - room * 0.4f, r.y + 46.f, room * 0.4f, 5.f};
                    ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.18f * a}, 2.5f);
                    ren.drawRoundedRect({bar.x, bar.y, std::max(5.f, bar.width * c.used), 5.f},
                                        (c.used > 0.9f ? nxui::Color(1.f, 0.42f, 0.38f, a) : CardsChrome::kInstallInk.withAlpha(a)),
                                        2.5f);
                }
            }
        }
        by += h + 12.f;
    }
}

void CardsHomeActivity::startCartInstall(std::uint64_t titleId, const std::string& title, int storage, bool fromUsb) {
    if (storage == kInstallOnDrive)
        requestDaemonCopy(titleId, title, 0, 7);
    else
        requestDaemonCopy(titleId, title, storage, fromUsb ? 1 : 0);
    if (m_cartInstall.pending)
        showToast(fromUsb ? nxui::I18n::instance().tr("cards.usb_copy_started", "Copying...")
                          : nxui::I18n::instance().tr("cards.install_started", "Installing..."));
}

// `what`, as cart_install.hpp in the daemon says: 0 from the game card, 1 from
// the USB drive, 2 to it, 3 off the console once the drive has it, 7 from the
// game card to the drive, 9 to `storage` from the other one of the console.
void CardsHomeActivity::requestDaemonCopy(std::uint64_t titleId, const std::string& title, int storage, int what) {
    std::error_code ec;
    std::filesystem::create_directories(kDir, ec);
    std::filesystem::remove(kCancel, ec);
    std::filesystem::remove(kProgress, ec);
    FILE* f = std::fopen(kRequest, "w");
    if (!f) {
        showToast(nxui::I18n::instance().tr("cards.install_failed", "The game could not be installed"));
        return;
    }
    std::fprintf(f, "%016llx %d %d\n", static_cast<unsigned long long>(titleId), storage, what);
    std::fclose(f);
    DebugLog::log("[cart-install] asked %016llX storage %d what %d", static_cast<unsigned long long>(titleId), storage, what);
    m_cartInstall = {};
    m_cartInstall.id = titleId;
    m_cartInstall.title = title;
    m_cartInstall.pending = true;
    m_cartInstall.pendingSince = m_time;
    m_cartInstall.doing = what == 2 || what == 5 ? "tousb" : what == 3 ? "moving" : what == 7 ? "cardusb" : what == 9 ? "swap" : "";
    const CopyPlace onConsole = storage == 5 ? CopyPlace::MicroSd : CopyPlace::Console;
    m_cartInstall.from = what == 0 || what == 7 ? CopyPlace::GameCard
                       : what == 1 ? CopyPlace::External
                       : what == 9 ? (storage == 5 ? CopyPlace::Console : CopyPlace::MicroSd)
                       : what == 5 ? CopyPlace::Captures : CopyPlace::Console;
    m_cartInstall.to = what == 0 || what == 1 || what == 9 ? onConsole : CopyPlace::External;
    if (FILE* route = std::fopen(kRoute, "w")) {
        std::fprintf(route, "%016llx %d %d\n", static_cast<unsigned long long>(titleId),
                     static_cast<int>(m_cartInstall.from), static_cast<int>(m_cartInstall.to));
        std::fclose(route);
    }
    m_audio.playSfx(Sfx::ConfirmPositive);
}

// The menu opened with a copy already running: its route, as it was asked, or
// the closest one that what the daemon is doing allows.
void CardsHomeActivity::restoreCopyRoute() {
    auto& c = m_cartInstall;
    if (FILE* f = std::fopen(kRoute, "r")) {
        unsigned long long id = 0;
        int from = 0, to = 0;
        const int n = std::fscanf(f, "%llx %d %d", &id, &from, &to);
        std::fclose(f);
        if (n == 3 && id == c.id && from >= 1 && from <= 5 && to >= 1 && to <= 5) {
            c.from = static_cast<CopyPlace>(from);
            c.to = static_cast<CopyPlace>(to);
            return;
        }
    }
    c.from = c.id == kUsbFilesId ? CopyPlace::Captures : c.fromCard() ? CopyPlace::GameCard : CopyPlace::Console;
    c.to = c.doing.empty() ? CopyPlace::Console : CopyPlace::External;
}

void CardsHomeActivity::cancelCartInstall() {
    m_moveQueue.clear(); // and what waited behind it (4.5)
    if (FILE* f = std::fopen(kCancel, "w"))
        std::fclose(f);
    std::error_code ec;
    std::filesystem::remove(kRequest, ec); // not picked up yet: nothing to stop
    m_audio.playSfx(Sfx::ToggleOff);
}

std::string CardsHomeActivity::installDoingText() const {
    auto& i18n = nxui::I18n::instance();
    const std::string& d = m_cartInstall.doing;
    return m_cartInstall.paused ? i18n.tr("cards.install_paused", "Paused")
         : d == "tousb"  ? i18n.tr("cards.usb_copying", "Copying")
         : d == "check" || d == "cardcheck" ? i18n.tr("cards.usb_checking", "Verifying")
         : d == "moving" || d == "swap" ? i18n.tr("cards.usb_moving", "Moving")
                         : i18n.tr("cards.installing", "Installing");
}

std::string CardsHomeActivity::installSpeedText() const {
    if (m_cartInstall.speed <= 0.f || m_cartInstall.paused)
        return {};
    char text[32];
    std::snprintf(text, sizeof(text), m_cartInstall.speed < 10.f ? "  \u00B7  %.1f MB/s" : "  \u00B7  %.0f MB/s",
                  static_cast<double>(m_cartInstall.speed));
    return text;
}

std::string CardsHomeActivity::installStatusText() const {
    const int pct = static_cast<int>(std::clamp(cartInstallFraction(), 0.f, 1.f) * 100.f);
    return installDoingText() + (m_cartInstall.doing == "moving" ? std::string() : " " + std::to_string(pct) + "%" + installSpeedText());
}

void CardsHomeActivity::pollCartInstall() {
    // Twice a second while a copy runs; at start, once, to pick one up that
    // was already running when the menu opened.
    const bool watching = cartInstallActive() || m_cartInstall.polledAt < 0.f;
    if (!watching || m_time - m_cartInstall.polledAt < 0.5f) {
        m_status.installProgress = cartInstallActive() ? cartInstallFraction() : -1.f;
        m_status.installExpanded = m_cartInstall.pending || m_time - m_cartInstall.pendingSince < 4.f;
        return;
    }
    const bool first = m_cartInstall.polledAt < 0.f;
    m_cartInstall.polledAt = m_time;
    FILE* f = std::fopen(kProgress, "r");
    if (f) {
        unsigned long long id = 0;
        long long done = 0, total = 0;
        int state = 0;
        char reason[32] = {};
        unsigned rc = 0;
        const int n = std::fscanf(f, "%llx %lld %lld %d %31s %x", &id, &done, &total, &state, reason, &rc);
        std::fclose(f);
        if (n >= 4 && (id == m_cartInstall.id || first || m_cartInstall.id == 0)) {
            const bool wasActive = m_cartInstall.state == 1 || m_cartInstall.pending;
            m_cartInstall.id = id;
            m_cartInstall.done = done;
            m_cartInstall.total = total;
            m_cartInstall.state = state;
            m_cartInstall.pending = false;
            m_cartInstall.paused = n >= 5 && std::strcmp(reason, "paused") == 0;
            if (state == 1 && n >= 5 && (!std::strcmp(reason, "tousb") || !std::strcmp(reason, "check") || !std::strcmp(reason, "moving") ||
                                         !std::strcmp(reason, "swap") || !std::strcmp(reason, "cardusb") || !std::strcmp(reason, "cardcheck")))
                m_cartInstall.doing = reason;
            if (first)
                restoreCopyRoute();
            // The speed, over a few seconds so that it can be read.
            auto& c = m_cartInstall;
            if (state != 1 || c.paused || c.speedAt < 0.f || done < c.speedFrom) {
                c.speedFrom = done;
                c.speedAt = m_time;
                if (c.paused) c.speed = 0.f;
            } else if (m_time - c.speedAt >= 2.f && done > c.speedFrom) {
                c.speed = static_cast<float>(static_cast<double>(done - c.speedFrom) / 1048576.0) / (m_time - c.speedAt);
                c.speedFrom = done;
                c.speedAt = m_time;
            }
            const bool files = id == kUsbFilesId;
            const bool onDrive = state == 2 && (files || std::strcmp(reason, "ondrive") == 0);
            const bool usbMove = !m_cartInstall.fromCard();
            if (m_cartInstall.title.empty()) {
                const int at = m_catalog.indexOf(id);
                if (at >= 0) m_cartInstall.title = m_catalog.at(at).app.title;
                if (files) m_cartInstall.title = nxui::I18n::instance().tr("cards.usb_files_title", "Captures and videos");
            }
            if (state != 1) {
                if (wasActive) m_cartInstalledAt = m_time;
                auto& i18n = nxui::I18n::instance();
                std::error_code ec;
                std::filesystem::remove(kProgress, ec);
                std::filesystem::remove(kRoute, ec);
                if (wasActive || !first || onDrive) { // this one asks something: never lost
                    const std::string r = reason;
                    if (onDrive && files) {
                        askRemoveFiles();
                    } else if (onDrive) {
                        askRemoveFromConsole(id, m_cartInstall.title);
                    } else if (state == 2 && (r == "moved" || r == "replug")) {
                        m_audio.playSfx(Sfx::ConfirmPositive);
                        m_catalog.dropIcon(id);
                        m_refreshQueued = true;
                        m_refreshDelayFrames = 3;
                        showToast(r == "moved" ? i18n.tr("cards.usb_moved", "Game moved to the external storage")
                                               : i18n.tr("cards.usb_replug", "Copy complete. Reconnect the external storage"),
                                  "usb");
                    } else if (state == 2 && r == "swapped") {
                        m_audio.playSfx(Sfx::ConfirmPositive);
                        m_refreshQueued = true;
                        m_refreshDelayFrames = 3;
                        showToast(i18n.tr("cards.sto_moved", "Moved") + ": " + m_cartInstall.title, "gear");
                    } else if (state == 2) {
                        m_catalog.dropIcon(id); // the one from the drive had its mark
                        // Stays on screen until it is read (OmniLaunch-Mod).
                        m_audio.playSfx(Sfx::ConfirmPositive);
                        m_refreshQueued = true;
                        m_refreshDelayFrames = 3;
                        if (m_userSelect) {
                            m_userSelect->show(i18n.tr("cards.install_done_title", "Installation complete"),
                                               m_cartInstall.title + "\n\n" +
                                                   (r == "unchecked"
                                                        ? i18n.tr("cards.usb_copy_unchecked",
                                                                  "Installed, but the copy could not be verified. Try the game before deleting the original.")
                                                    : r == "installed"
                                                        ? i18n.tr("cards.install_done_external",
                                                                  "Ready to play while the external storage is connected.")
                                                        : i18n.tr("cards.install_done_any",
                                                                  "Ready to play.")),
                                               {{i18n.tr("button.ok", "OK"), []() {}, true}}, 0, {});
                            focusManager().setFocus(m_userSelect.get());
                        }
                    } else if (state == 4 && r == "sleep") {
                        // The console slept mid-copy: it stopped cleanly, nothing half written.
                        showToast(i18n.tr("cards.usb_stopped_sleep", "Copy stopped when the console went to sleep"), "usb");
                    } else if (state == 4) {
                        showToast(files ? i18n.tr("cards.usb_files_cancelled", "Copy cancelled")
                                : usbMove ? i18n.tr("cards.usb_move_cancelled", "Copy cancelled")
                                          : i18n.tr("cards.install_cancelled", "Install cancelled"));
                    } else {
                        const std::string why =
                            r == "space" ? i18n.tr("cards.install_no_space", "Not enough free space")
                          : r == "card" ? i18n.tr("cards.install_card_out", "The game card could not be read. Insert it again.")
                          : r == "drive" ? i18n.tr("cards.usb_copy_drive", "The external storage could not be read.")
                          : r == "parts" ? i18n.tr("cards.usb_copy_parts", "Files of the game, its update or its DLC are missing.")
                          : r == "keys" ? i18n.tr("cards.install_no_keys",
                                                  "prod.keys is missing from the switch folder of the micro SD card. Lockpick_RCM creates it.")
                          : r == "usbspace" ? i18n.tr("cards.usb_no_space", "Not enough free space on the external storage.")
                          : r == "fat32" ? i18n.tr("cards.usb_fat32", "FAT32 does not support files over 4 GB. Format as exFAT in Settings › Console (all contents will be deleted).")
                          : r == "nodrive" || r == "gone" ? i18n.tr("cards.usb_not_there", "External storage not connected.")
                          : r == "differs" ? i18n.tr("cards.usb_differs", "The copy does not match the game on the console.")
                          : r == "open" ? i18n.tr("cards.usb_close_first", "Close the game first")
                          : usbMove ? i18n.tr("cards.usb_move_failed", "The game could not be copied.")
                                        : i18n.tr("cards.install_failed", "The game could not be installed");
                        // The step and its code, so the cause can be found.
                        char code[64];
                        std::snprintf(code, sizeof(code), " (%s %X)", reason, rc);
                        if (m_userSelect) {
                            m_audio.playSfx(Sfx::ModalShow);
                            m_userSelect->show(files ? i18n.tr("cards.usb_files_failed", "Copy incomplete")
                                                       : usbMove ? i18n.tr("cards.usb_move_failed_title", "The game is still on the console")
                                                       : i18n.tr("cards.install_failed_title", "Installation error"),
                                               (files ? i18n.tr("cards.usb_files_safe", "Nothing was deleted from the console.")
                                                      : m_cartInstall.title) + "\n\n" + why +
                                                   (r == "space" || r == "usbspace" || r == "fat32" || r == "nodrive" ? "" : code),
                                               {{i18n.tr("button.ok", "OK"), []() {}, true}}, 0, {});
                            focusManager().setFocus(m_userSelect.get());
                        } else {
                            showToast(why + code);
                        }
                        DebugLog::log("[cart-install] failed: %s rc=0x%X", reason, rc);
                    }
                }
                m_cartInstall.state = 0;
                m_cartInstall.id = 0;
                m_cartInstall.title.clear();
                m_cartInstall.doing.clear();
            }
        }
    } else if (m_cartInstall.pending && m_time - m_cartInstall.pendingSince > 20.f) {
        // The daemon never answered (an old one still installed?).
        m_cartInstall.pending = false;
        std::error_code ec;
        std::filesystem::remove(kRequest, ec);
        showToast(nxui::I18n::instance().tr("cards.install_no_daemon",
                                            "The installation could not start. Restart the console."));
    }
    m_status.installProgress = cartInstallActive() ? cartInstallFraction() : -1.f;
    m_status.installLabel = installDoingText();
    m_status.installSpeed = installSpeedText();
    if (cartInstallActive()) { // the island keeps its drawings while it closes
        m_status.installFrom = m_cartInstall.from;
        m_status.installTo = m_cartInstall.to;
        m_status.installPaused = m_cartInstall.paused;
    }
    // Wide with its percentage just after it starts and after a page change.
    m_status.installExpanded = m_cartInstall.pending || m_time - m_cartInstall.pendingSince < 4.f;
}

} // namespace cards
