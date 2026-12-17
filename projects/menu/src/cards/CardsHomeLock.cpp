// CardsHomeActivity, the lock screen, its PIN and when the console may go to sleep.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "localsend/LocalSendServer.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#ifdef SWITCHU_MENU
#include <switchu/sd_commit.hpp>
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

// The stored PIN reaches the lock screen, and the daemon learns whether a wake
// may go straight back to the game (never with a PIN set).
void CardsHomeActivity::applyPin() {
    m_lock.setPin(lockpin::storedLength(), [](const std::string& pin) { return lockpin::check(pin); });
#ifdef SWITCHU_MENU
    const bool direct = m_core.config().cards.wakeToGame && !m_lock.pinActive();
    std::error_code ec;
    const bool marked = std::filesystem::exists(switchu::smi::kWakeToGameFlag, ec);
    if (direct == marked)
        return;
    if (direct) {
        if (FILE* f = std::fopen(switchu::smi::kWakeToGameFlag, "wb")) std::fclose(f);
    } else {
        std::filesystem::remove(switchu::smi::kWakeToGameFlag, ec);
    }
    switchu::commitSdCard("wake mode");
#endif
}

void CardsHomeActivity::ensureClockFont() {
    if (m_fontClock.valid())
        return;
    // Lock screen faces (OmniLaunch-Mod): rounded, iOS-like; DejaVu if missing.
    const std::string fallback = std::string(kAssets) + "/fonts/DejaVuSans.ttf";
    const std::string bold = std::string(kAssets) + "/fonts/RoundedMplus1c-Bold.ttf";
    const std::string medium = std::string(kAssets) + "/fonts/RoundedMplus1c-Medium.ttf";
    if (!m_fontClock.load(app().gpu(), app().renderer(), bold, 132) &&
        !m_fontClock.load(app().gpu(), app().renderer(), fallback, 120))
        DebugLog::log("[cards] clock font load failed");
    if (!m_fontLockText.load(app().gpu(), app().renderer(), medium, 34))
        m_fontLockText.load(app().gpu(), app().renderer(), fallback, 30);
}

#ifdef SWITCHU_MENU
namespace {
// Same table as Classic (WiiUMenuApp.cpp sleepPlanSeconds).
float sleepPlanSeconds(bool docked, std::uint8_t plan) {
    static const float kHandheld[] = {60.f, 180.f, 300.f, 600.f, 1800.f};
    static const float kDocked[] = {3600.f, 7200.f, 10800.f, 21600.f, 43200.f};
    const int index = static_cast<int>(plan);
    if (index < 0 || index > 4)
        return -1.f;
    return docked ? kDocked[index] : kHandheld[index];
}
} // namespace
#endif

void CardsHomeActivity::updateLock(float dt) {
    // As Classic (WiiUMenuApp onUpdate tail): the suspend countdown is held
    // off while a title runs or a launch is under way; the black low-power
    // frame stops presentation after one frame.
#ifdef SWITCHU_MENU
    const bool sleepSuppressed = m_launching || m_core.launcher().isAppRunning() ||
                                 m_fetch.running() ||
                                 (!app().renderEnabled() && !m_lockLowPowerPrimed);
    m_sleepPlanTimer += dt;
    if (m_sleepPlanTimer >= 3.f) {
        m_sleepPlanTimer = 0.f;
        const auto& plan = m_core.status().latest();
        if (plan.sleepValid) {
            const bool docked = appletGetOperationMode() != AppletOperationMode_Handheld;
            m_lock.setSleepDelaySeconds(
                sleepPlanSeconds(docked, docked ? plan.consoleSleep : plan.handheldSleep));
        }
    }
#else
    const bool sleepSuppressed = true;
#endif
    m_lock.update(dt, app().input(), sleepSuppressed);
    if (!m_lock.hidesScene()) {
        m_lockLowPowerPrimed = false;
        m_sleepAsked = false;
        if (!app().renderEnabled())
            app().setRenderEnabled(true);
    } else if (!m_lockLowPowerPrimed) {
        m_lockLowPowerPrimed = true;
    } else if (app().renderEnabled()) {
        DebugLog::log("[cards] lock low power: presentation stopped");
        app().setRenderEnabled(false);
    }
#ifdef SWITCHU_MENU
    // A lock screen nobody touched goes to sleep for real. It only went black
    // before: the console stayed awake behind it (a game could be heard) and
    // POWER had to be pressed twice, once to sleep it and once to wake it.
    if (m_lock.hidesScene() && m_lockLowPowerPrimed && !m_sleepAsked && idleSleepAllowed()) {
        m_sleepAsked = true;
        DebugLog::log("[cards] lock left alone: sleeping");
        m_core.enterSleep();
    }
#endif
}

// Nothing under way that sleeping would cut short.
bool CardsHomeActivity::idleSleepAllowed() {
    if (m_launching || m_leaving || poweringOut() || usbBusy() || m_fetch.running() || deleteRunning() || m_shareOpen)
        return false;
    const SysUpdateState update = sysUpdateState();
    if (update == SysUpdateState::Downloading || update == SysUpdateState::Ready)
        return false;
    if (m_receiver && m_receiver->running()) {
        using P = localsend::Status::Phase;
        const auto phase = m_receiver->snapshot().phase;
        if (phase == P::Asking || phase == P::Receiving)
            return false;
    }
    // The owner's music goes on playing behind a dark lock screen.
    const auto song = m_core.audioServices().song();
    return !song.any || song.paused;
}

// The game that is open (suspended), for the lock screen art; 0 if none.
std::uint64_t CardsHomeActivity::lockArtId() const {
#ifdef SWITCHU_MENU
    if (!m_core.launcher().runningHomebrew().empty())
        return 0; // a homebrew's host title has no art of its own
    const std::uint64_t id = m_core.launcher().suspendedTitleId();
    return id && !pages::isSystemId(id) ? id : 0;
#else
    return 0;
#endif
}

} // namespace cards
