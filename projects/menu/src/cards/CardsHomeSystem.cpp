// CardsHomeActivity, what the daemon says (HOME, power, game cards) and USB to a computer.

#include "cards/CardsHomeActivity.hpp"
#include "usb/Mtp.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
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

void CardsHomeActivity::pollDaemonNotifications() {
#ifdef SWITCHU_MENU
    // While the console closes a game it does not answer this, and the frame
    // waited for it (0.1 to 0.5 s in the reports): its answer is not here yet.
    if (m_core.launcher().justAskedToClose(450)) {
        m_sysMsg.pump();
        return;
    }
    AppletStorage st;
    while (R_SUCCEEDED(appletPopInteractiveInData(&st))) {
        switchu::smi::DaemonNotification notif{};
        s64 size = 0;
        appletStorageGetSize(&st, &size);
        if (size >= static_cast<s64>(sizeof(notif)))
            appletStorageRead(&st, 0, &notif, sizeof(notif));
        appletStorageClose(&st);
        if (notif.magic != switchu::smi::kNotifyMagic)
            continue;
        DebugLog::log("[cards] notify msg=%u", static_cast<unsigned>(notif.msg));
        auto& launcher = m_core.launcher();
        switch (notif.msg) {
        case switchu::smi::MenuMessage::HomeRequest:
            m_sysMsg.pushAction(SysAction::HomeDismiss);
            break;
        case switchu::smi::MenuMessage::ApplicationExited:
            launcher.setAppRunning(false);
            launcher.setAppHasForeground(false);
            launcher.setSuspendedTitleId(0);
            m_launching = false;
            if (m_afterClose)
                m_afterCloseReady = true; // open what was chosen (OmniLaunch-Mod)
            m_playtimeQueued = true;
            break;
        case switchu::smi::MenuMessage::ApplicationSuspended:
            launcher.setAppRunning(true);
            launcher.setAppHasForeground(false);
            launcher.setSuspendedTitleId(notif.app_id);
            break;
        case switchu::smi::MenuMessage::BatteryStatusChanged: {
            const bool wasCharging = m_status.charging;
            m_status.batteryPercent =
                static_cast<int>(switchu::smi::batteryPayloadPercentage(notif.payload));
            m_status.charging = switchu::smi::batteryPayloadCharging(notif.payload);
            handleUsbHost(static_cast<int>(switchu::smi::batteryPayloadChargerType(notif.payload)));
            // Charger just plugged in (not the first report after start).
            if (m_batteryKnown && !wasCharging && m_status.charging) {
                m_chargeAnimAt = m_time;
                m_audio.playSfx(Sfx::ThemeToggle); // toggle_on
                // The notice comes down from the top, as the other notices.
                showToast(nxui::I18n::instance().tr("cards.charging", "Charging") + "  " +
                          std::to_string(m_status.batteryPercent) + "%", "bolt");
                if (m_lock.isLocked()) {
                    // A dark lock screen lights up to show it, as on a phone.
                    m_lock.showAfterSystemWake();
                    m_lockLowPowerPrimed = false;
                    app().setRenderEnabled(true);
                }
            }
            m_batteryKnown = true;
            break;
        }
        case switchu::smi::MenuMessage::AppRecordsChanged:
        case switchu::smi::MenuMessage::GameCardMountFailure:
            m_refreshQueued = true;
            m_refreshDelayFrames = 3;
            break;
        case switchu::smi::MenuMessage::SleepSequence:
            m_homeLed.off(); // no light left breathing on a sleeping console
            m_touch.cancel();
            m_touchPageIds.clear();
            // Lock on the way under (OmniLaunch-Mod: always, PS5 style); WakeUp
            // locks too in case Horizon suspended the applet first.
            ensureClockFont();
            m_lock.lockNow();
            // Black before it sleeps: what is on screen now is what the panel
            // shows first on waking.
            m_lock.goDark();
            m_sleepAsked = true;
            m_lockLowPowerPrimed = false;
            app().setRenderEnabled(true);
            break;
        case switchu::smi::MenuMessage::WakeUp:
            m_touch.cancel();
            m_touchPageIds.clear();
            ensureClockFont();
            m_wakeTick = armGetSystemTick();
            m_lock.lockNow();
            // Already black from going to sleep; if that notice came too late,
            // no slow fade over the HOME either.
            if (!m_lock.fullyShown())
                m_lock.showInstant();
            m_lock.showAfterSystemWake();
            m_lock.resetSleepCountdown();
            m_lockLowPowerPrimed = false;
            app().setRenderEnabled(true);
            break;
        case switchu::smi::MenuMessage::AppViewFlagsUpdate:
            m_catalog.updateViewFlags(notif.app_id, notif.payload);
            trackGameCards(false);
            break;
        default:
            break;
        }
    }
    m_sysMsg.pump();
#endif
}

// HOME pressed with Settings (or another sheet) open: it fades as it goes and the
// HOME comes up from below, as from the library. It was cut from one to the other.
void CardsHomeActivity::leaveSheetHome() {
    if (!m_sheet.isOpen() || m_sheet.isClosing())
        return;
    const bool covered = m_sheet.covers();
    m_sheet.leaveHome();
    m_subSheetTitle.clear();
    m_sheetBack = {};
    m_cardOptReturn.valid = false;
    if (m_achievementsCancel) m_achievementsCancel->store(true);
    m_audio.playSfx(Sfx::ModalHide);
    if (covered && !m_libraryOpen) m_libraryClosedAt = m_calm;
}

#ifdef SWITCHU_MENU
void CardsHomeActivity::handleSystemAction(SysAction action) {
    switch (action) {
    case SysAction::HomeDismiss:
        // E4: nothing leaves HOME while a delete runs (as Classic's progress
        // dialog); the result has to land in this frontend's preferences.
        if (deleteRunning() || poweringOut())
            break;
        // Ronda 81, parte 2: this HOME came from "Buscar" in the overlay's
        // HOME menu: Mandos opens searching (not the game again).
        if (!m_lock.isLocked()) {
            const OverlayAsk ask = takeOverlayAsk();
            if (ask != OverlayAsk::None) {
                m_overlayAskChecked = true;
                m_overlayAsk = ask;
                break;
            }
        }
        // D2: HOME during a frontend switch cancels it.
        if (m_switchQueued || m_switchFade >= 0.f) {
            m_switchQueued = false;
            m_switchFade = -1.f;
            DebugLog::log("[cards] frontend switch cancelled by HOME");
            break;
        }
        // HOME is a system-authenticated unlock, as in Classic.
        if (m_lock.isLocked()) {
            // A password lock only opens its recovery window on HOME (E9).
            // Three HOME presses unlock into the HOME menu (not the game).
            m_homeUnlocking = true;
            m_lock.homePressed();
            m_homeUnlocking = false;
            m_lockLowPowerPrimed = false;
            app().setRenderEnabled(true);
            break;
        }
        if (m_userSelect && m_userSelect->isActive()) {
            m_userSelect->hide();
            m_overlayLatch = true;
            break;
        }
        if (m_text && m_text->isActive()) {
            m_text->hide(false);
            m_overlayLatch = true;
            break;
        }
        if (m_profiles && m_profiles->isActive()) {
            m_profiles->hide();
            m_overlayLatch = true;
            break;
        }
        if (m_picker && m_picker->isActive()) {
            m_picker->hide();
            m_overlayLatch = true;
            break;
        }
        if (m_padTest && m_padTest->isActive()) {
            m_padTest->hide();
            m_overlayLatch = true;
            break;
        }
        if (m_egg.open) {
            m_egg.open = false;
            m_waitRelease = true;
            break;
        }
        if (m_whatsNew.open) {
            closeWhatsNew();
            break;
        }
        if (m_send.open) {
            closeSendPanel(true);
            break;
        }
        if (m_recv.open) {
            answerTransfer("reject");
            break;
        }
        if (activityOpen()) {
            closeActivity();
            break;
        }
        if (wifiOpen()) {
            closeWifi();
            leaveSheetHome();
            break;
        }
        if (tourCovers() || tourBuilding())
            break; // it goes on: there is a button to leave it
        if (m_tip.open)
            break; // it stays until one of its buttons
        if (m_guide.open) {
            closeGuide();
            leaveSheetHome();
            break;
        }
        if (m_shareOpen) { // the Gallery, whatever it has open (5.0); as the gesture from the bottom
            closeShare();
            break;
        }
        if (screenOpen()) {
            closeScreen();
            leaveSheetHome(); // HOME goes home, also past the Settings behind
            m_waitRelease = true;
            break;
        }
        if (m_tutorialCard > 0) {
            m_tutorialCard = 0;
            m_core.config().cards.tutorialDone = true;
            saveConfig("cards tutorial dismissed");
            m_waitRelease = true;
            break;
        }
        if (m_sheet.isOpen()) {
            leaveSheetHome();
            m_waitRelease = true;
            break;
        }
        if (m_musicSheet.isOpen()) {
            m_musicSheet.beginClose(); // it leaves as with B (3.2)
            m_waitRelease = true;
            break;
        }
        if (m_newsSheet.isOpen()) {
            m_newsSheet.close();
            m_waitRelease = true;
            break;
        }
        if (m_tabMove.on) {
            dropTab();
            break;
        }
        if (dockHeld()) {
            cancelDock();
            m_waitRelease = true;
            break;
        }
        if (m_moving) {
            finishMove(false);
            m_waitRelease = true;
            break;
        }
        // OmniLaunch-Mod: HOME inside the menu goes back to the last game,
        // the first card of the Games row (closing the library,
        // the power menu or a card's menu). Pressed again there with a
        // game open, it goes back into that game.
        if (m_cardOptOpen) { closeCardOptions(); m_waitRelease = true; }
        if (m_powerOpen) { closePowerMenu(); m_waitRelease = true; }
        if (m_dotsOpen) { m_dotsOpen = false; m_waitRelease = true; }
        if (!atLastGame()) {
            goToLastGame();
            break;
        }
        if (m_core.launcher().suspendedTitleId() != 0) {
            resumeSuspended();
        } else {
            m_homeEmphasisAt = m_time; // already on it: show it
            m_audio.playSfx(Sfx::Navigate);
        }
        break;
    default:
        break;
    }
}
#endif

// USB to a computer (OmniLaunch-Mod). A computer's USB port shows up as a
// low-power charger (no USB-PD). With "Ask", the SD card is only shared after
// the owner allows it; the answer lasts until the cable is unplugged (two
// marker files, since the menu restarts on every return to HOME).
void CardsHomeActivity::handleUsbHost(int chargerType) {
#ifdef SWITCHU_MENU
    static constexpr const char* kAllowed = "sdmc:/config/OmniLaunch/.usb_allowed";
    static constexpr const char* kDeclined = "sdmc:/config/OmniLaunch/.usb_declined";
    auto exists = [](const char* p) { std::error_code ec; return std::filesystem::exists(p, ec); };
    auto mark = [](const char* p) { if (FILE* f = std::fopen(p, "wb")) std::fclose(f); };
    auto unmark = [](const char* p) { std::error_code ec; std::filesystem::remove(p, ec); };
    const int mode = m_core.config().usbMode;
    // Battery reports come often: with nothing new about the cable, no SD work.
    const bool sameCable = chargerType == m_lastChargerType;
    m_lastChargerType = chargerType;
    if (sameCable && (chargerType == 0 || m_usbPrompted || switchu::usb::mtpRunning()))
        return;
    if (chargerType == 0) {
        unmark(kAllowed);
        unmark(kDeclined);
        m_usbPrompted = false;
        if (mode == 0 && switchu::usb::mtpRunning())
            switchu::usb::mtpStop();
        return;
    }
    const bool computerLike = chargerType == 2 || chargerType == 3;
    if (mode != 0 || !computerLike || m_usbPrompted)
        return;
    if (exists(kAllowed)) {
        if (!switchu::usb::mtpRunning())
            switchu::usb::mtpStart();
        return;
    }
    if (exists(kDeclined) || !m_userSelect)
        return;
    m_usbPrompted = true;
    // Asked once the HOME is settled (art in, no return splash, nothing else
    // open): asked at once, right after a return, the dialog's glass caught
    // the bare default background behind it.
    m_usbPromptPending = true;
#else
    (void)chargerType;
#endif
}

void CardsHomeActivity::pollUsbPrompt() {
#ifdef SWITCHU_MENU
    static constexpr const char* kAllowed = "sdmc:/config/OmniLaunch/.usb_allowed";
    static constexpr const char* kDeclined = "sdmc:/config/OmniLaunch/.usb_declined";
    if (!m_usbPromptPending || !m_userSelect)
        return;
    if (m_lastChargerType == 0) { // unplugged meanwhile
        m_usbPromptPending = false;
        return;
    }
    if (m_usbWaitSince < 0.f)
        m_usbWaitSince = m_time;
    const bool artSettled = m_lastBgAlpha >= 0.99f || m_bgId == 0 || m_time - m_usbWaitSince > 2.5f;
    if (m_time < 1.0f || leaveSplashActive() || m_lock.isLocked() || overlayActive() || m_launching ||
        m_leaving || !artSettled || m_time - m_usbWaitSince < 0.35f)
        return;
    m_usbPromptPending = false;
    m_usbWaitSince = -1.f;
    auto mark = [](const char* p) { if (FILE* f = std::fopen(p, "wb")) std::fclose(f); };
    auto& t = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(
        t.tr("cards.usb_prompt_title", "Connected to a computer"),
        t.tr("cards.usb_prompt_body",
             "Allow access to the micro SD card?"),
        {{t.tr("cards.usb_only_charge", "Only charge"), [mark]() { mark(kDeclined); }, true},
         {t.tr("cards.usb_allow", "Allow access"), [this, mark]() {
              mark(kAllowed);
              switchu::usb::mtpStart();
              showToast(nxui::I18n::instance().tr("cards.usb_allowed", "Access to the micro SD card allowed"));
          }, true}},
        0, {});
    focusManager().setFocus(m_userSelect.get());
#endif
}

} // namespace cards
