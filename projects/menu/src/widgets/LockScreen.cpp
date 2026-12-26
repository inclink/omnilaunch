#include "LockScreen.hpp"
#include "BatteryIcon.hpp"
#include "LockPin.hpp"
#include "core/DebugLog.hpp"
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Animation.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace {

// Every button the sequence accepts, and the same set that counts as activity.
// The list is deliberately wide: whichever button the owner reaches for first
// is the one they will press three times.
constexpr nxui::Button kButtons[] = {
    nxui::Button::A,      nxui::Button::B,      nxui::Button::X,      nxui::Button::Y,
    nxui::Button::L,      nxui::Button::R,      nxui::Button::ZL,     nxui::Button::ZR,
    nxui::Button::Plus,   nxui::Button::Minus,  nxui::Button::DUp,    nxui::Button::DDown,
    nxui::Button::DLeft,  nxui::Button::DRight, nxui::Button::LStick, nxui::Button::RStick,
};

// A touch counts as its own button, so the sequence still works handheld with
// no controller attached. The value sits outside the HID button mask.
constexpr std::uint64_t kTouchButton = 1ull << 63;

// The stick has to be pushed rather than breathed on. A drifting stick must not
// hold the lock off forever, which is the failure that makes an idle timer
// useless on worn hardware.
constexpr float kStickActivity = 0.35f;

constexpr float kFadeInDur  = 0.45f;
constexpr float kFadeOutDur = 0.42f; // OmniLaunch-Mod: a softer lift into HOME
// How long a half-finished sequence is remembered. Long enough to be unhurried,
// short enough that a bag pressing one button twice never adds up to three.
constexpr float kSequenceLife = 2.5f;
constexpr float kBeadPopDur   = 0.28f;
constexpr float kWakeDisplayDuration = 15.f;
// How long input is ignored after the screen locks, so the press that asked for
// the lock cannot also count as the first press asking to leave it.
constexpr float kInputGrace = 0.4f;
constexpr float kRevealDur = 0.28f;  // up out of black after a wake
constexpr float kPadDur = 0.26f;     // clock <-> keypad
constexpr float kPadIdle = 20.f;     // an untouched keypad goes back to the clock
constexpr int kPinFreeTries = 5;     // then each miss waits
constexpr float kPinWait = 30.f;
constexpr int kKeyOk = 9, kKeyZero = 10, kKeyBack = 11;
// If a suspend request does not actually put the console under, do not spend the
// next frame asking again. One try, then a pause long enough to be noticed.
constexpr float kSleepRetryCooldown = 30.f;
// One full sweep of the slow drift, in seconds, and how far it travels.
constexpr float kDriftPeriod = 47.f;
constexpr float kDriftRange  = 0.f; // OmniLaunch-Mod: the lock screen stays still (the slow drift read as a glitch)

} // namespace

void LockScreen::setSleepDelaySeconds(float seconds) {
    if (seconds < 0.f) seconds = -1.f;
    if (m_sleepDelay == seconds) return;
    DebugLog::log("[lock] suspend plan is now %.0fs", (double)seconds);
    m_sleepDelay = seconds;
    m_sleepIdle = 0.f;
}

void LockScreen::resetSleepCountdown() {
    m_sleepIdle = 0.f;
    m_sleepCooldown = 0.f;
}

void LockScreen::lockNow() {
    if (m_padModal) {
        // The console sleeps with the keypad of Settings open: that is dropped
        // and the real lock takes its place.
        m_padModal = false;
        m_padDone = nullptr;
        m_state = State::Open;
    }
    if (m_state == State::Locked) return;
    m_modalLeaving = false;
    m_padOpen = false;
    m_padT = 0.f;
    m_pinEntry.clear();
    DebugLog::log("[lock] locked");
    m_inputGrace = kInputGrace;
    m_state = State::Locked;
    m_presses = 0;
    m_sequenceButton = 0;
    m_sequenceAge = 0.f;
    m_beadPop = 0.f;
    m_wakeDisplaySeconds = 0.f;
    m_clockTimer = 1.f;
    if (m_lockedCb) m_lockedCb();
}

void LockScreen::unlockNow() {
    beginRelease();
}

void LockScreen::reveal() {
    if (hidesScene())
        m_reveal = 1.f;
    m_wakeDisplaySeconds = kWakeDisplayDuration;
}

void LockScreen::goDark() {
    if (m_state != State::Locked)
        return;
    m_fade = 1.f;
    m_wakeDisplaySeconds = 0.f;
    m_reveal = 0.f;
    m_presses = 0;
    m_sequenceButton = 0;
    m_padOpen = false;
    m_padT = 0.f;
    m_pinEntry.clear();
}

// ── PIN ─────────────────────────────────────────────────────────────────

void LockScreen::setPin(std::size_t length, std::function<bool(const std::string&)> check) {
    m_pinLength = length;
    m_pinCheck = std::move(check);
    m_pinEntry.clear();
    m_pinFails = 0;
    m_pinWait = 0.f;
}

void LockScreen::openPad(Pad pad) {
    m_pad = pad;
    m_padOpen = true;
    m_padIdle = 0.f;
    m_padFocus = 4;
    m_pinMismatch = false;
    m_pinEntry.clear();
}

void LockScreen::openModal(Pad pad, std::function<void(const std::string&)> done) {
    if (m_state == State::Locked)
        return;
    // Same keypad over the same backdrop, but nothing was locked: none of the
    // lock's callbacks run.
    m_padModal = true;
    m_modalLeaving = false;
    m_padDone = std::move(done);
    m_state = State::Locked;
    m_inputGrace = 0.2f; // the A that opened it is not a key
    m_wakeDisplaySeconds = kWakeDisplayDuration;
    m_pinFirst.clear();
    openPad(pad);
    m_padTouchMode = false;
    m_padT = 1.f;
}

void LockScreen::askNewPin(std::function<void(const std::string&)> done) {
    openModal(Pad::Create, std::move(done));
}

void LockScreen::askCurrentPin(std::function<void(const std::string&)> done) {
    openModal(Pad::Verify, std::move(done));
}

void LockScreen::closeModal(const std::string& pin) {
    auto done = std::move(m_padDone);
    m_padDone = nullptr;
    m_padModal = false;
    m_modalLeaving = true;
    m_pinEntry.clear();
    m_pinFirst.clear();
    m_state = State::Releasing;
    if (done) done(pin); // may open the next one (change PIN)
}

bool LockScreen::homePressed() {
    if (m_state != State::Locked)
        return false;
    if (m_padModal) {
        closeModal("");
        return false;
    }
    // On a dark lock HOME only wakes it.
    if (hidesScene() || m_inputGrace > 0.f) {
        reveal();
        return false;
    }
    m_wakeDisplaySeconds = kWakeDisplayDuration;
    if (m_pinLength > 0) {
        if (m_padOpen) {
            m_padOpen = false;
        } else {
            openPad(Pad::Unlock);
            m_padTouchMode = false;
        }
        return false;
    }
    // OmniLaunch-Mod: HOME is one of the three presses, like any other button.
    constexpr std::uint64_t kHomeButton = 1ull << 62;
    if (m_sequenceButton != kHomeButton) {
        m_sequenceButton = kHomeButton;
        m_presses = 1;
    } else {
        ++m_presses;
    }
    m_sequenceAge = 0.f;
    m_beadPop = kBeadPopDur;
    if (m_presses >= kUnlockPresses) {
        beginRelease();
        return true;
    }
    if (m_progressCb) m_progressCb();
    return false;
}

nxui::Rect LockScreen::keyRect(int key) {
    constexpr float kSize = 92.f, kGapX = 30.f, kGapY = 14.f;
    const float x0 = 640.f - (kSize * 3.f + kGapX * 2.f) * 0.5f;
    const int col = key % 3, row = key / 3;
    return {x0 + col * (kSize + kGapX), 250.f + row * (kSize + kGapY), kSize, kSize};
}

bool LockScreen::keyEnabled(int key) const {
    if (key == kKeyOk) // only to finish a new PIN, which has no fixed length
        return m_pad == Pad::Create;
    return true;
}

void LockScreen::rejectPin() {
    m_pinEntry.clear();
    m_pinShake = 0.45f;
    if (m_rejectedCb) m_rejectedCb();
}

void LockScreen::pressKey(int key) {
    m_keyPress[key] = 1.f;
    if (key == kKeyBack) {
        if (!m_pinEntry.empty())
            m_pinEntry.pop_back();
        else if (m_padModal)
            closeModal("");
        else
            m_padOpen = false;
        if (m_progressCb) m_progressCb();
        return;
    }
    if (m_pinWait > 0.f)
        return;
    if (key == kKeyOk) {
        if (m_pinEntry.size() < lockpin::kMin) {
            m_pinShake = 0.45f;
            if (m_rejectedCb) m_rejectedCb();
            return;
        }
        m_pinFirst = m_pinEntry;
        openPad(Pad::Confirm);
        if (m_progressCb) m_progressCb();
        return;
    }
    const std::size_t wanted = m_pad == Pad::Create ? lockpin::kMax
                             : m_pad == Pad::Confirm ? m_pinFirst.size() : m_pinLength;
    if (m_pinEntry.size() >= wanted)
        return;
    m_pinEntry.push_back(key == kKeyZero ? '0' : static_cast<char>('1' + key));
    m_pinMismatch = m_pinWrong = false;
    m_beadPop = kBeadPopDur;
    if (m_progressCb) m_progressCb();
    if (m_pad == Pad::Create || m_pinEntry.size() < wanted)
        return;

    const std::string pin = m_pinEntry;
    if (m_pad == Pad::Confirm) {
        if (pin == m_pinFirst) {
            closeModal(pin);
            return;
        }
        rejectPin();
        openPad(Pad::Create);
        m_pinFirst.clear();
        m_pinMismatch = true;
        return;
    }
    if (m_pinCheck && m_pinCheck(pin)) {
        m_pinFails = 0;
        if (m_padModal)
            closeModal(pin);
        else
            beginRelease();
        return;
    }
    m_pinWrong = true;
    if (++m_pinFails >= kPinFreeTries)
        m_pinWait = kPinWait;
    DebugLog::log("[lock] wrong PIN (%d)", m_pinFails);
    rejectPin();
}

void LockScreen::updatePad(float dt, nxui::Input& input) {
    using B = nxui::Button;
    m_wakeDisplaySeconds = kWakeDisplayDuration; // lit while it is open
    m_padIdle = consumeActivity(input) ? 0.f : m_padIdle + dt;
    if (m_padIdle > kPadIdle && !m_padModal) {
        m_padOpen = false;
        return;
    }
    if (m_inputGrace > 0.f || m_padT < 0.4f)
        return;
    if (input.touchDown()) {
        m_padTouchMode = true;
        for (int k = 0; k < 12; ++k)
            if (keyEnabled(k) && keyRect(k).expanded(6.f).contains(input.touchX(), input.touchY())) {
                pressKey(k);
                return;
            }
        return;
    }
    int dx = 0, dy = 0;
    if (input.isDown(B::DLeft) || input.isDown(B::LStickL)) dx = -1;
    else if (input.isDown(B::DRight) || input.isDown(B::LStickR)) dx = 1;
    else if (input.isDown(B::DUp) || input.isDown(B::LStickU)) dy = -1;
    else if (input.isDown(B::DDown) || input.isDown(B::LStickD)) dy = 1;
    if (dx || dy) {
        m_padTouchMode = false;
        int col = m_padFocus % 3, row = m_padFocus / 3;
        do {
            col = (col + dx + 3) % 3;
            row = (row + dy + 4) % 4;
        } while (!keyEnabled(row * 3 + col));
        m_padFocus = row * 3 + col;
        return;
    }
    if (input.isDown(B::B)) {
        pressKey(kKeyBack);
    } else if (input.isDown(B::Plus) && keyEnabled(kKeyOk)) {
        pressKey(kKeyOk);
    } else if (input.isDown(B::A)) {
        if (m_padTouchMode)
            m_padTouchMode = false; // the first press only shows where the focus is
        else
            pressKey(m_padFocus);
    }
}

void LockScreen::renderPad(nxui::Renderer& ren, float w, float h, float alpha) {
    (void)h;
    nxui::Font* font = m_ps5Text ? m_ps5Text : m_captionFont;
    if (!font || alpha <= 0.f)
        return;
    auto& i18n = nxui::I18n::instance();
    const auto centred = [&](const std::string& text, float cx, float cy, float scale, const nxui::Color& c) {
        const nxui::Vec2 sz = font->measure(text);
        ren.drawText(text, {cx - sz.x * scale * 0.5f, cy - sz.y * scale * 0.5f}, font, c, scale);
    };
    const float rise = (1.f - alpha) * 30.f;
    const nxui::Color white{1.f, 1.f, 1.f, alpha};

    std::string title;
    if (m_pinWait > 0.f) {
        title = i18n.tr("lock_screen.pin_wait", "Try again in {n} s");
        if (const auto at = title.find("{n}"); at != std::string::npos)
            title.replace(at, 3, std::to_string(static_cast<int>(std::ceil(m_pinWait))));
    } else if (m_pad == Pad::Create) {
        title = m_pinMismatch ? i18n.tr("lock_screen.pin_mismatch", "They do not match. Choose a PIN again")
                              : i18n.tr("lock_screen.pin_new", "Choose a PIN of 4 to 8 digits");
    } else if (m_pad == Pad::Confirm) {
        title = i18n.tr("lock_screen.pin_again", "Enter it again");
    } else if (m_pinWrong && m_pinEntry.empty()) {
        const int left = kPinFreeTries - m_pinFails;
        title = left == 1 ? i18n.tr("lock_screen.pin_wrong_last", "Incorrect PIN. 1 attempt left")
              : left > 1  ? i18n.tr("lock_screen.pin_wrong_left", "Incorrect PIN. {n} attempts left")
                          : i18n.tr("lock_screen.pin_wrong", "Incorrect PIN");
        if (const auto at = title.find("{n}"); at != std::string::npos)
            title.replace(at, 3, std::to_string(left));
    } else {
        title = m_padModal ? i18n.tr("lock_screen.pin_current", "Enter your current PIN") : i18n.tr("lock_screen.pin_enter", "Enter your PIN");
    }
    centred(title, w * 0.5f, 134.f + rise, 0.86f, white);

    // One dot per digit; a wrong PIN shakes them, as a head saying no.
    const int dots = static_cast<int>(m_pad == Pad::Create ? std::max(lockpin::kMin, m_pinEntry.size())
                                      : m_pad == Pad::Confirm ? m_pinFirst.size() : m_pinLength);
    const float shake = m_pinShake > 0.f ? std::sin(m_pinShake * 42.f) * 16.f * (m_pinShake / 0.45f) : 0.f;
    constexpr float kDotGap = 34.f;
    const float x0 = w * 0.5f - kDotGap * static_cast<float>(dots - 1) * 0.5f + shake;
    for (int i = 0; i < dots; ++i) {
        const nxui::Vec2 c{x0 + kDotGap * static_cast<float>(i), 196.f + rise};
        const bool filled = i < static_cast<int>(m_pinEntry.size());
        const bool newest = i + 1 == static_cast<int>(m_pinEntry.size());
        const float pop = newest && m_beadPop > 0.f ? std::sin(m_beadPop / kBeadPopDur * 3.14159265f) * 2.5f : 0.f;
        if (filled)
            ren.drawCircle(c, 8.f + pop, white, 28);
        else
            ren.drawRoundedRectOutline({c.x - 8.f, c.y - 8.f, 16.f, 16.f}, white.withAlpha(0.75f * alpha), 8.f, 2.f);
    }

    const float keysAlpha = m_pinWait > 0.f ? alpha * 0.35f : alpha;
    for (int k = 0; k < 12; ++k) {
        if (!keyEnabled(k))
            continue;
        nxui::Rect r = keyRect(k);
        r.y += rise;
        const bool digit = k != kKeyOk && k != kKeyBack;
        const bool focus = !m_padTouchMode && k == m_padFocus;
        const float press = m_keyPress[k];
        const float a = k == kKeyBack ? alpha : keysAlpha;
        const nxui::Vec2 c{r.x + r.width * 0.5f, r.y + r.height * 0.5f};
        const float radius = r.width * 0.5f - 3.f * press;
        const float glass = (digit ? 0.16f : 0.f) + (focus ? 0.14f : 0.f) + 0.34f * press;
        if (glass > 0.f)
            ren.drawCircle(c, radius, nxui::Color(1.f, 1.f, 1.f, glass * a), 48);
        if (focus)
            ren.drawRoundedRectOutline({c.x - radius - 4.f, c.y - radius - 4.f, radius * 2.f + 8.f, radius * 2.f + 8.f},
                                       nxui::Color(1.f, 1.f, 1.f, 0.92f * a), radius + 4.f, 2.5f);
        std::string label;
        if (k == kKeyOk) label = i18n.tr("lock_screen.pin_ok", "Done");
        else if (k == kKeyBack)
            label = m_pinEntry.empty() ? i18n.tr("lock_screen.pin_cancel", "Cancel")
                                       : i18n.tr("lock_screen.pin_delete", "Delete");
        else label = k == kKeyZero ? "0" : std::to_string(k + 1);
        const bool dim = k == kKeyOk && m_pinEntry.size() < lockpin::kMin;
        centred(label, c.x, c.y, digit ? 1.12f : 0.72f, nxui::Color(1.f, 1.f, 1.f, (dim ? 0.4f : 1.f) * a));
    }
}

void LockScreen::showAfterSystemWake(float seconds) {
    if (m_state != State::Locked)
        return;
    reveal();
    if (seconds > 0.f)
        m_wakeDisplaySeconds = seconds;
    DebugLog::log("[lock] system wake reveal for %.0fs", (double)m_wakeDisplaySeconds);
}

void LockScreen::reset() {
    m_state = State::Open;
    m_fade = 0.f;
    m_inputGrace = 0.f;
    m_presses = 0;
    m_sequenceButton = 0;
    m_wakeDisplaySeconds = 0.f;
    m_padOpen = m_padModal = m_modalLeaving = false;
    m_padT = m_reveal = 0.f;
    m_pinEntry.clear();
}

void LockScreen::beginRelease() {
    if (m_state != State::Locked) return;
    DebugLog::log("[lock] unlocking after %d press(es)", m_presses);
    m_state = State::Releasing;
    m_presses = 0;
    m_sequenceButton = 0;
    if (m_unlockedCb) m_unlockedCb();
}

bool LockScreen::consumeActivity(nxui::Input& input) {
    for (nxui::Button b : kButtons) {
        if (input.isHeld(b)) return true;
    }
    if (input.isTouching()) return true;
    return std::fabs(input.leftStickX())  > kStickActivity ||
           std::fabs(input.leftStickY())  > kStickActivity ||
           std::fabs(input.rightStickX()) > kStickActivity ||
           std::fabs(input.rightStickY()) > kStickActivity;
}

std::uint64_t LockScreen::pressedUnlockButton(nxui::Input& input) const {
    const bool media = m_media && m_mediaShown;
    for (nxui::Button b : kButtons) {
        if (media && (b == nxui::Button::L || b == nxui::Button::R))
            continue; // music controls while the widget shows
        if (input.isDown(b))
            return static_cast<std::uint64_t>(b);
    }
    if (input.touchDown() && media) {
        const float x = input.touchX(), y = input.touchY();
        for (const auto& r : m_mediaRects)
            if (r.width > 0.f && r.expanded(10.f).contains(x, y))
                return 0;
    }
    return input.touchDown() ? kTouchButton : 0;
}

bool LockScreen::handleMedia(nxui::Input& input) {
    if (!m_media || !m_mediaShown || m_inputGrace > 0.f)
        return false;
    if (input.isDown(nxui::Button::L)) { m_media(-1); return true; }
    if (input.isDown(nxui::Button::R)) { m_media(1); return true; }
    if (input.touchUp()) {
        const float x = input.touchX(), y = input.touchY();
        for (int i = 0; i < 3; ++i)
            if (m_mediaRects[i].width > 0.f && m_mediaRects[i].expanded(10.f).contains(x, y)) {
                m_media(i - 1);
                return true;
            }
    }
    return false;
}

void LockScreen::updateClock(float dt) {
    m_clockTimer += dt;
    if (m_clockTimer < 1.f && !m_timeStr.empty()) return;
    m_clockTimer = 0.f;

    std::time_t t = std::time(nullptr);
    std::tm* tm = std::localtime(&t);
    if (!tm) return;
    char buf[64];
    if (m_use12Hour) {
        int hour = tm->tm_hour % 12;
        if (hour == 0) hour = 12;
        std::snprintf(buf, sizeof(buf), "%d:%02d %s", hour, tm->tm_min,
                      tm->tm_hour >= 12 ? "PM" : "AM");
    } else {
        std::snprintf(buf, sizeof(buf), "%02d:%02d", tm->tm_hour, tm->tm_min);
    }
    m_timeStr = buf;
    // Written out, iOS style (OmniLaunch-Mod): "miércoles, 9 de diciembre".
    static const char* kDays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char* kMonths[] = {"January", "February", "March", "April", "May", "June", "July",
                                    "August", "September", "October", "November", "December"};
    auto& i18n = nxui::I18n::instance();
    const int wd = std::clamp(tm->tm_wday, 0, 6), mo = std::clamp(tm->tm_mon, 0, 11);
    const std::string day = i18n.tr("lock_screen.day" + std::to_string(wd), kDays[wd]);
    const std::string month = i18n.tr("lock_screen.month" + std::to_string(mo), kMonths[mo]);
    std::string fmt = i18n.tr("lock_screen.date_format", "{weekday}, {month} {day}");
    auto put = [&fmt](const std::string& key, const std::string& value) {
        const auto at = fmt.find(key);
        if (at != std::string::npos) fmt.replace(at, key.size(), value);
    };
    put("{weekday}", day);
    put("{month}", month);
    put("{day}", std::to_string(tm->tm_mday));
    m_dateStr = fmt;
}

void LockScreen::update(float dt, nxui::Input& input, bool sleepSuppressed) {
    m_animTime += dt;
    if (m_beadPop > 0.f)
        m_beadPop = std::max(0.f, m_beadPop - dt);
    if (m_inputGrace > 0.f)
        m_inputGrace = std::max(0.f, m_inputGrace - dt);
    if (m_reveal > 0.f)
        m_reveal = std::max(0.f, m_reveal - dt / kRevealDur);
    if (m_pinShake > 0.f)
        m_pinShake = std::max(0.f, m_pinShake - dt);
    if (m_pinWait > 0.f)
        m_pinWait = std::max(0.f, m_pinWait - dt);
    for (float& k : m_keyPress)
        k = std::max(0.f, k - dt / 0.22f);
    {
        const float want = m_padOpen ? 1.f : 0.f;
        const float step = dt / kPadDur;
        m_padT = want > m_padT ? std::min(want, m_padT + step) : std::max(want, m_padT - step);
    }
    if (m_sleepCooldown > 0.f)
        m_sleepCooldown = std::max(0.f, m_sleepCooldown - dt);

    // The suspend countdown runs in every state. Locking the screen is not the
    // end of being idle: on a real console the lock screen is what the owner
    // walks away from, and the console still goes to sleep behind it.
    if (m_sleepDelay < 0.f || sleepSuppressed || consumeActivity(input) ||
        pressedUnlockButton(input) != 0) {
        m_sleepIdle = 0.f;
    } else {
        m_sleepIdle += dt;
        if (m_sleepIdle >= m_sleepDelay && m_sleepCooldown <= 0.f) {
            DebugLog::log("[lock] idle %.0fs reached suspend plan %.0fs, requesting suspend",
                          (double)m_sleepIdle, (double)m_sleepDelay);
            m_sleepIdle = 0.f;
            m_sleepCooldown = kSleepRetryCooldown;
            if (m_sleepCb) m_sleepCb();
        }
    }

    switch (m_state) {
        case State::Open:
            // Nothing counts down here any more. The screen locks when the
            // console goes under and when it comes back, not on a timer of
            // its own.
            m_fade = std::max(0.f, m_fade - dt / kFadeOutDur);
            break;
        case State::Locked: {
            m_fade = std::min(1.f, m_fade + dt / kFadeInDur);
            m_driftPhase = std::fmod(m_driftPhase + dt, kDriftPeriod);
            updateClock(dt);

            // Wake press is deliberately not one of the three unlock presses.
            if (hidesScene()) {
                if (m_inputGrace <= 0.f && pressedUnlockButton(input) != 0)
                    reveal();
                break;
            }

            if (m_wakeDisplaySeconds > 0.f)
                m_wakeDisplaySeconds = std::max(0.f, m_wakeDisplaySeconds - dt);
            if (m_padOpen) {
                updatePad(dt, input);
                break;
            }
            if (handleMedia(input)) {
                m_wakeDisplaySeconds = kWakeDisplayDuration;
                break;
            }

            if (m_pinLength > 0) {
                // With a PIN any press brings the keypad up; nothing to count.
                if (m_inputGrace <= 0.f && pressedUnlockButton(input) != 0) {
                    openPad(Pad::Unlock);
                    m_padTouchMode = input.touchDown(); // a finger needs no focus ring
                    if (m_progressCb) m_progressCb();
                }
                break;
            }

            if (m_sequenceButton != 0) {
                m_sequenceAge += dt;
                if (m_sequenceAge > kSequenceLife) {
                    // Drain one step rather than resetting outright, so a slow
                    // hand is not punished as hard as a bumped pocket.
                    m_sequenceAge = 0.f;
                    if (--m_presses <= 0) {
                        m_presses = 0;
                        m_sequenceButton = 0;
                    }
                }
            }

            const std::uint64_t pressed = m_inputGrace > 0.f ? 0 : pressedUnlockButton(input);
            if (pressed == 0)
                break;

            if (pressed != m_sequenceButton) {
                // A different button starts its own count at one. The console
                // asks for the same button three times, and so does this.
                m_sequenceButton = pressed;
                m_presses = 1;
            } else {
                ++m_presses;
            }
            m_sequenceAge = 0.f;
            m_beadPop = kBeadPopDur;

            if (m_presses >= kUnlockPresses) {
                beginRelease();
            } else {
                DebugLog::log("[lock] unlock press %d/%d", m_presses, kUnlockPresses);
                if (m_progressCb) m_progressCb();
            }
            break;
        }
        case State::Releasing: {
            m_fade = std::max(0.f, m_fade - dt / kFadeOutDur);
            if (m_fade <= 0.f) {
                m_state = State::Open;
                m_padOpen = false;
                m_padT = 0.f;
                const bool modal = m_modalLeaving;
                m_modalLeaving = false;
                if (!modal && m_releasedCb) m_releasedCb();
            }
            break;
        }
    }
}

void LockScreen::render(nxui::Renderer& ren) {
    m_batteryRect = nxui::Rect();
    if (m_fade <= 0.001f || !m_theme)
        return;

    auto& i18n = nxui::I18n::instance();
    const float w = static_cast<float>(ren.width());
    const float h = static_cast<float>(ren.height());
    const float fade = std::clamp(m_fade, 0.f, 1.f);

    // Present one all-black frame before WiiUMenuApp stops rendering. This
    // removes all per-frame GPU work and lets OLED panels draw almost no power.
    // LCD backlight control belongs to Horizon, so physical panel sleep still
    // follows the console's normal auto-sleep setting.
    if (hidesScene()) {
        ren.drawRect({0.f, 0.f, w, h}, nxui::Color(0.f, 0.f, 0.f, 1.f));
        return;
    }

    const float ease = nxui::Easing::outCubic(fade);

    const float drift = std::sin(m_driftPhase / kDriftPeriod * 6.2831853f) * kDriftRange;
    // Everything rises into place; on the way out it simply fades.
    const float rise = (1.f - ease) * 14.f;

    if (m_backdrop) {
        renderPs5(ren, w, h, ease, drift);
        if (m_reveal > 0.f)
            ren.drawRect({0.f, 0.f, w, h}, nxui::Color(0.f, 0.f, 0.f, m_reveal * m_reveal));
        return;
    }
    // The scrim is the theme's own background rather than flat black, so a
    // light theme locks to a pale screen instead of a hole.
    ren.drawRect({0.f, 0.f, w, h}, m_theme->background.withAlpha(0.93f * ease));

    if (m_clockFont && !m_timeStr.empty()) {
        // Left-anchored rather than centred. The clock is the one thing worth
        // reading here, and against the left margin it sits where the menu's own
        // headings sit instead of turning the screen into a poster.
        // Drawn at 1:1. The face behind this is loaded at the size it appears
        // at, so nothing here is an upscale of a smaller bitmap.
        const float clockScale = 1.f;
        const nxui::Vec2 timeSz = m_clockFont->measure(m_timeStr);
        const float x = w * 0.075f + drift;
        const float y = h * 0.34f + rise + drift * 0.4f;
        ren.drawText(m_timeStr, {x, y}, m_clockFont,
                     m_theme->textPrimary.withAlpha(ease), clockScale);

        if (m_captionFont && !m_dateStr.empty()) {
            ren.drawText(m_dateStr, {x + 4.f, y + timeSz.y * clockScale + 10.f},
                         m_captionFont,
                         m_theme->textSecondary.withAlpha(0.85f * ease), 1.f);
        }
    }

    // The beads: one per press the sequence still owes. They are the only moving
    // part, and the only thing on screen that answers "what do I do now".
    const int beads = kUnlockPresses;
    const int filledCount = m_presses;
    const float beadW = 58.f, beadH = 12.f, beadGap = 16.f;
    const float totalW = beads * beadW + (beads - 1) * beadGap;
    const float beadY = h - 104.f + rise + drift * 0.4f;
    const float beadX0 = (w - totalW) * 0.5f + drift;
    const float pop = m_beadPop > 0.f ? (m_beadPop / kBeadPopDur) : 0.f;

    for (int i = 0; i < beads; ++i) {
        const bool filled = i < filledCount;
        const bool newest = filled && i == filledCount - 1;
        const float grow = newest ? nxui::Easing::outCubic(pop) * 3.f : 0.f;
        const nxui::Rect r{beadX0 + i * (beadW + beadGap) - grow, beadY - grow * 0.5f,
                           beadW + grow * 2.f, beadH + grow};
        if (filled) {
            ren.drawRoundedRect(r, m_theme->textPrimary.withAlpha(ease), r.height * 0.5f);
        } else {
            ren.drawRoundedRect(r, m_theme->panelBase.withAlpha(0.5f * ease), r.height * 0.5f);
            ren.drawRoundedRectOutline(r, m_theme->panelBorder.withAlpha(0.9f * ease),
                                       r.height * 0.5f, 2.f);
        }
    }

    if (m_captionFont) {
        const std::string hint = i18n.tr("lock_screen.hint", "Press the same button three times to unlock");
        const nxui::Vec2 sz = m_captionFont->measure(hint);
        ren.drawText(hint, {(w - sz.x) * 0.5f + drift, beadY - sz.y - 22.f},
                     m_captionFont, m_theme->textSecondary.withAlpha(0.8f * ease), 1.f);
    }
}

// PS5-style lock (OmniLaunch-Mod): the focused game's art, dimmed evenly so
// the text reads without boxes behind it; date over a large rounded clock in
// the top left (both centred on one axis, iOS style); battery with its
// percentage inside, top right; "now playing" and the owner's song as glass
// cards; the unlock hint at the bottom, which brightens a step per press. The
// third press lifts everything away.
void LockScreen::renderPs5(nxui::Renderer& ren, float w, float h, float full, float drift) {
    auto& i18n = nxui::I18n::instance();
    const bool releasing = m_state == State::Releasing;
    const float pad = nxui::Easing::outCubic(std::clamp(m_padT, 0.f, 1.f));
    // The clock and its cards give way to the keypad, rising a little.
    const float ease = full * (1.f - pad);
    const float lift = (releasing ? -(1.f - full) * 60.f : (1.f - full) * 14.f) - pad * 26.f;
    nxui::Font* clockF = m_ps5Clock ? m_ps5Clock : m_clockFont;
    nxui::Font* textF = m_ps5Text ? m_ps5Text : m_captionFont;

    ren.drawRect({0.f, 0.f, w, h}, nxui::Color(0.02f, 0.03f, 0.06f, full));
    m_backdrop(ren, full);
    // Even dim, a little deeper at the top where the clock sits.
    ren.drawRect({0.f, 0.f, w, h}, nxui::Color(0.f, 0.f, 0.f, std::max(m_dim, m_dim + (0.72f - m_dim) * pad) * full));
    ren.drawGradientRect({0.f, 0.f, w, 300.f}, nxui::Color(0.f, 0.f, 0.f, 0.18f * full),
                         nxui::Color(0.f, 0.f, 0.f, 0.f));

    const Info info = m_info ? m_info() : Info{};
    const nxui::Color white{1.f, 1.f, 1.f, ease};
    const nxui::Color soft{1.f, 1.f, 1.f, 0.80f * ease};

    // Battery, top right: the HOME's, in its very place (2.6): unlocking
    // leaves it where it was.
    m_batteryRect = nxui::Rect();
    if (textF && info.batteryPercent >= 0)
        m_batteryRect = battery_icon::draw(ren, m_batteryPlace.x, m_batteryPlace.y, info.batteryPercent,
                                           info.charging, m_chargeColor, m_batteryFont ? m_batteryFont : textF, full);

    if (pad > 0.001f)
        renderPad(ren, w, h, full * pad);
    m_mediaShown = false;
    if (ease <= 0.001f)
        return;

    // Date over the clock, centred on the clock's width.
    float y = 40.f + lift + drift * 0.3f;
    const float x = 72.f + drift;
    float clockW = 0.f;
    if (clockF && !m_timeStr.empty())
        clockW = clockF->measure(m_timeStr).x;
    if (textF && !m_dateStr.empty()) {
        const float ds = 0.88f;
        const nxui::Vec2 dsz = textF->measure(m_dateStr);
        const float dx = clockW > dsz.x * ds ? x + (clockW - dsz.x * ds) * 0.5f : x;
        ren.drawText(m_dateStr, {dx, y}, textF, soft, ds);
        y += dsz.y * ds - 4.f;
    }
    float clockLeft = x;
    if (clockF && !m_timeStr.empty()) {
        const nxui::Vec2 tsz = clockF->measure(m_timeStr);
        if (textF && !m_dateStr.empty()) {
            // A date wider than the clock: centre the clock under it instead.
            const float dw = textF->measure(m_dateStr).x * 0.88f;
            if (dw > tsz.x) clockLeft = x + (dw - tsz.x) * 0.5f;
        }
        ren.drawText(m_timeStr, {clockLeft, y}, clockF, white, 1.f);
        y += tsz.y + 18.f;
    }

    auto glassCard = [&](float cy, const std::string& head, const nxui::Color& headColor,
                         const std::string& body, float progress) {
        const float hs = 0.6f, bs = 0.8f;
        const float tw = std::min(520.f, textF->measure(body).x * bs);
        const float cardW = std::max(textF->measure(head).x * hs, tw) + 52.f;
        const nxui::Rect card{x, cy, cardW, progress >= 0.f ? 86.f : 74.f};
        ren.drawRoundedRect(card, nxui::Color(1.f, 1.f, 1.f, 0.13f * ease), 18.f);
        ren.drawText(head, {card.x + 22.f, card.y + 11.f}, textF, headColor, hs);
        ren.pushClipRect({card.x, card.y, card.width - 18.f, card.height});
        ren.drawText(body, {card.x + 22.f, card.y + 34.f}, textF, white, bs);
        ren.popClipRect();
        if (progress >= 0.f) {
            const nxui::Rect bar{card.x + 22.f, card.bottom() - 14.f, card.width - 44.f, 3.f};
            ren.drawRoundedRect(bar, nxui::Color(1.f, 1.f, 1.f, 0.22f * ease), 1.5f);
            ren.drawRoundedRect({bar.x, bar.y, bar.width * std::clamp(progress, 0.f, 1.f), bar.height}, white, 1.5f);
        }
        return card.bottom();
    };
    if (textF && !info.playingTitle.empty())
        y = glassCard(y, i18n.tr("cards.now_playing", "Now playing"), nxui::Color(0.55f, 0.95f, 0.65f, ease),
                      info.playingTitle, -1.f) + 12.f;
    m_mediaShown = false;
    for (auto& r : m_mediaRects) r = nxui::Rect();
    if (textF && !info.musicTitle.empty()) {
        // OmniLaunch-Mod: one clean player card, about as wide as the clock:
        // the song (gliding slowly when it does not fit), its progress, and
        // previous / play-pause / next inside the card.
        const float cardW = std::max(400.f, std::min(620.f, clockW + 8.f));
        const nxui::Rect card{x, y, cardW, 138.f};
        ren.drawRoundedRect(card, nxui::Color(1.f, 1.f, 1.f, 0.13f * ease), 20.f);
        ren.drawText(i18n.tr("cards.lock_music", "Music"), {card.x + 22.f, card.y + 12.f}, textF, soft, 0.6f);
        // Title: a slow back-and-forth glide with rests at both ends.
        const float ts = 0.82f;
        const float avail = card.width - 44.f;
        const float tw = textF->measure(info.musicTitle).x * ts;
        float off = 0.f;
        if (tw > avail) {
            const float travel = tw - avail;
            const float speed = 28.f; // px per second: slow enough to read
            const float move = travel / speed;
            const float cycle = 1.6f + move + 1.6f + move;
            const float t = std::fmod(m_animTime, cycle);
            off = t < 1.6f ? 0.f
                : t < 1.6f + move ? (t - 1.6f) * speed
                : t < 3.2f + move ? travel
                                  : travel - (t - 3.2f - move) * speed;
        }
        ren.pushClipRect({card.x + 22.f, card.y + 30.f, avail, 34.f});
        ren.drawText(info.musicTitle, {card.x + 22.f - off, card.y + 34.f}, textF, white, ts);
        ren.popClipRect();
        if (info.musicProgress >= 0.f) {
            const nxui::Rect bar{card.x + 22.f, card.y + 74.f, card.width - 44.f, 3.f};
            ren.drawRoundedRect(bar, nxui::Color(1.f, 1.f, 1.f, 0.22f * ease), 1.5f);
            ren.drawRoundedRect({bar.x, bar.y, bar.width * std::clamp(info.musicProgress, 0.f, 1.f), bar.height}, white,
                                1.5f);
        }
        // Controls, centred in the card.
        const float cy = card.y + 108.f;
        const float mid = card.x + card.width * 0.5f;
        const float bx[3] = {mid - 74.f, mid, mid + 74.f};
        for (int i = 0; i < 3; ++i) {
            const float r = i == 1 ? 24.f : 20.f;
            m_mediaRects[i] = {bx[i] - r, cy - r, r * 2.f, r * 2.f};
            ren.drawCircle({bx[i], cy}, r, nxui::Color(1.f, 1.f, 1.f, (i == 1 ? 0.24f : 0.12f) * ease), 32);
            const nxui::Color ic = white;
            if (i == 1) {
                if (info.musicPaused) {
                    ren.drawTriangle({bx[i] - 6.f, cy - 10.f}, {bx[i] - 6.f, cy + 10.f}, {bx[i] + 11.f, cy}, ic);
                } else {
                    ren.drawRoundedRect({bx[i] - 8.f, cy - 10.f, 5.5f, 20.f}, ic, 2.f);
                    ren.drawRoundedRect({bx[i] + 2.5f, cy - 10.f, 5.5f, 20.f}, ic, 2.f);
                }
            } else {
                const float dir = i == 0 ? -1.f : 1.f;
                for (int k = 0; k < 2; ++k) {
                    const float ox = bx[i] + dir * (k == 0 ? -4.f : 5.f);
                    ren.drawTriangle({ox - dir * 7.f, cy - 8.f}, {ox - dir * 7.f, cy + 8.f}, {ox + dir * 4.f, cy}, ic);
                }
            }
        }
        m_mediaShown = true;
    }

    // Unlock hint: plain text in the rounded face, a step brighter per press
    // with a soft swell on each one.
    if (textF) {
        const std::string hint = m_pinLength > 0 && !m_padModal
            ? i18n.tr("lock_screen.pin_hint", "Press any button to enter your PIN")
            : i18n.tr("lock_screen.hint", "Press the same button three times to unlock");
        const float pop = m_beadPop > 0.f ? std::sin((1.f - m_beadPop / kBeadPopDur) * 3.14159265f) : 0.f;
        const float scale = 0.82f * (1.f + 0.03f * pop);
        const nxui::Vec2 sz = textF->measure(hint);
        const float alpha = std::min(1.f, 0.62f + 0.16f * static_cast<float>(m_presses) + 0.1f * pop);
        ren.drawText(hint, {w * 0.5f - sz.x * scale * 0.5f + drift, h - 70.f - sz.y * scale * 0.5f + lift * 0.4f},
                     textF, nxui::Color(1.f, 1.f, 1.f, alpha * ease), scale);
    }
}
