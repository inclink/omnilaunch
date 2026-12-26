#pragma once
#include <nxui/core/Types.hpp>
#include <nxui/Theme.hpp>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace nxui {
class Renderer;
class Font;
class Input;
}

/// Wake lock screen for the home menu, in the shape the console's own lock has:
/// the scene goes behind a scrim, the clock is the only thing still worth
/// reading, and getting back in costs three presses of one button so a
/// controller in a bag cannot do it by accident.
///
/// It is not something the owner configures, and it has no idle countdown of
/// its own. The console suspends on its own sleep plan and this is what greets
/// the owner on the other side, exactly as the stock home menu behaves. Locking
/// a console that is still awake would only light the panel and drain the
/// battery in front of a suspend that was already coming.
///
/// It does own the idle count that asks for that suspend, because it already
/// has the activity detector that count needs.
///
/// Presentation and input only. Locking and unlocking are reported through the
/// callbacks so the sound, the voice announcement, and anything else the app
/// wants to do stay with the app.
class LockScreen {
public:
    /// Presses of the same button needed to get back in.
    static constexpr int kUnlockPresses = 3;

    /// Idle delay before the console is asked to genuinely suspend, in
    /// seconds; negative means never. The value comes from the console's own
    /// handheld or docked sleep plan and is pushed in by the app, because
    /// reading system settings is not this widget's job.
    void setSleepDelaySeconds(float seconds);
    /// Asked for once when the sleep delay expires. Only the app knows how to
    /// reach the daemon that owns the real sleep sequence.
    void onSleepRequested(std::function<void()> cb) { m_sleepCb = std::move(cb); }
    /// Restarts the suspend countdown, so waking a console that just slept on
    /// its own does not immediately ask it to sleep again.
    void resetSleepCountdown();

    void setFonts(nxui::Font* clockFont, nxui::Font* captionFont) {
        m_clockFont = clockFont;
        m_captionFont = captionFont;
    }
    void setTheme(const nxui::Theme* theme) { m_theme = theme; }
    void setUse12HourClock(bool enabled) { m_use12Hour = enabled; }

    /// PS5-style skin (OmniLaunch-Mod). When a backdrop is set it replaces the
    /// theme scrim (called with the fade alpha), and the info lines are shown:
    /// battery top right and a "now playing" card for a suspended title.
    struct Info {
        int batteryPercent = -1;
        bool charging = false;
        std::string playingTitle; // empty = no title running
        std::string musicTitle;   // the owner's song playing, empty = none
        float musicProgress = -1.f; // 0..1, < 0 unknown
        bool musicPaused = false;
    };
    /// Music controls on the lock screen (OmniLaunch-Mod): -1 previous,
    /// 0 play/pause, +1 next. L / R and touch on the widget; they are then
    /// not counted as unlock presses.
    void setMediaControl(std::function<void(int)> fn) { m_media = std::move(fn); }
    void setDim(float d) { m_dim = d; }
    void setBackdrop(std::function<void(nxui::Renderer&, float)> fn) { m_backdrop = std::move(fn); }
    void setInfo(std::function<Info()> fn) { m_info = std::move(fn); }
    /// Rounded faces for the PS5 skin (clock, and date / hint text).
    /// Where HOME draws its battery (left edge, middle) and with which font.
    void setBattery(nxui::Vec2 place, nxui::Font* font) { m_batteryPlace = place; m_batteryFont = font; }
    void setPs5Fonts(nxui::Font* clock, nxui::Font* text) { m_ps5Clock = clock; m_ps5Text = text; }

    void onLocked(std::function<void()> cb)   { m_lockedCb = std::move(cb); }
    void onUnlocked(std::function<void()> cb) { m_unlockedCb = std::move(cb); }
    /// After the unlock animation has finished (the menu is fully visible).
    void onReleased(std::function<void()> cb) { m_releasedCb = std::move(cb); }
    /// Every press that is not the third one, so the app can click.
    void onProgress(std::function<void()> cb) { m_progressCb = std::move(cb); }

    bool isLocked() const { return m_state != State::Open; }
    /// OmniLaunch-Mod: where the PS5 lock screen drew its battery last frame
    /// (empty when it did not), so the charger animation plays on it.
    const nxui::Rect& batteryRect() const { return m_batteryRect; }
    void setChargeColor(const nxui::Color& c) { m_chargeColor = c; }
    /// True once the scrim is opaque enough that the scene behind it is not
    /// worth drawing. Kept separate from isLocked() so the fade still shows it.
    bool hidesScene() const {
        return m_state == State::Locked && m_fade >= 0.995f && m_wakeDisplaySeconds <= 0.f;
    }

    void lockNow();
    /// Skips the fade-in (OmniLaunch-Mod: the menu opened just to show the lock).
    /// It comes up out of black.
    void showInstant() {
        if (m_state == State::Locked) { m_fade = 1.f; m_reveal = 1.f; }
    }
    /// The console is going to sleep: straight to the black frame, so nothing
    /// of the HOME or the game is left on screen for the wake to show.
    void goDark();
    bool fullyShown() const { return m_state == State::Locked && m_fade >= 0.995f; }
    /// Unlock immediately for a system-owned gesture such as HOME. Unlike the
    /// ordinary button sequence, the gesture has already been authenticated by
    /// the console's system layer.
    void unlockNow();

    /// PIN (widgets/LockPin.hpp). `length` 0 = none: the three presses unlock.
    /// Otherwise any press brings up the keypad, and `check` decides.
    void setPin(std::size_t length, std::function<bool(const std::string&)> check);
    bool pinActive() const { return m_pinLength > 0; }
    /// HOME arrived while locked. Returns true when it unlocked (no PIN).
    bool homePressed();
    /// The keypad on its own, from Settings: choose a PIN (typed twice) or
    /// confirm the current one. `done` gets the PIN, or "" when cancelled.
    void askNewPin(std::function<void(const std::string&)> done);
    void askCurrentPin(std::function<void(const std::string&)> done);
    /// A digit that was wrong (the app plays a sound).
    void onRejected(std::function<void()> cb) { m_rejectedCb = std::move(cb); }
    /// Makes the locked UI visible after Horizon wakes the console. It does not
    /// unlock or count as one of the three required button presses.
    /// `seconds` is how long it stays lit untouched; 0 = the usual time.
    void showAfterSystemWake(float seconds = 0.f);
    /// Cancels the lock without an unlock report.
    void reset();

    /// `sleepSuppressed` covers the moments where counting towards a suspend
    /// is wrong: a title is running, or the owner is in the middle of something
    /// the menu started itself. The menu's own black low-power frame is
    /// deliberately not one of them, or a locked console would sit lit forever
    /// waiting for a sleep that never comes.
    void update(float dt, nxui::Input& input, bool sleepSuppressed);
    void render(nxui::Renderer& ren);

private:
    enum class State { Open, Locked, Releasing };

    bool  consumeActivity(nxui::Input& input);
    std::uint64_t pressedUnlockButton(nxui::Input& input) const;
    void  updateClock(float dt);
    void  beginRelease();

    State m_state = State::Open;
    float m_fade = 0.f;

    // Suspend countdown. It keeps running while the lock screen is already up:
    // being locked is not being busy.
    float m_sleepDelay = -1.f;
    float m_sleepIdle = 0.f;
    float m_sleepCooldown = 0.f;

    // Input is ignored for a moment after locking. Without this the very button
    // press that chose Lock Now is still down on the next frame and is counted
    // as the first of the three presses needed to get back out.
    float m_inputGrace = 0.f;

    // Which button is being repeated, as a raw HID mask so any button the pad
    // reports can be the one; 0 while no sequence is in progress.
    std::uint64_t m_sequenceButton = 0;
    int   m_presses = 0;
    float m_sequenceAge = 0.f;
    float m_beadPop = 0.f;
    // First physical button after black low-power screen only reveals UI.
    float m_wakeDisplaySeconds = 0.f;

    // Slow travel of the whole composition. A lock screen is the one place in
    // this menu that can hold a bright, unchanging shape for hours, which is
    // the condition panels burn in under.
    float m_driftPhase = 0.f;
    mutable nxui::Rect m_batteryRect{};
    float m_animTime = 0.f; // marquee of the song title
    nxui::Color m_chargeColor{0.47f, 0.84f, 0.58f, 1.f};

    std::string m_timeStr;
    std::string m_dateStr;
    float m_clockTimer = 1.f;
    bool  m_use12Hour = false;

    nxui::Font* m_clockFont = nullptr;
    nxui::Font* m_captionFont = nullptr;
    const nxui::Theme* m_theme = nullptr;

    std::function<void()> m_lockedCb;
    std::function<void()> m_unlockedCb;
    std::function<void()> m_releasedCb;
    std::function<void()> m_progressCb;
    std::function<void()> m_sleepCb;
    std::function<void(nxui::Renderer&, float)> m_backdrop;
    std::function<Info()> m_info;
    nxui::Font* m_ps5Clock = nullptr;
    std::function<void(int)> m_media;
    float m_dim = 0.45f;
    mutable nxui::Rect m_mediaRects[3]{};
    mutable bool m_mediaShown = false;
    bool handleMedia(nxui::Input& input);
    nxui::Font* m_ps5Text = nullptr;
    nxui::Font* m_batteryFont = nullptr;
    nxui::Vec2 m_batteryPlace{1177.f, 40.f};
    void renderPs5(nxui::Renderer& ren, float w, float h, float ease, float drift);

    // PIN keypad.
    enum class Pad { Unlock, Verify, Create, Confirm };
    Pad m_pad = Pad::Unlock;
    bool m_padOpen = false;
    bool m_padModal = false;    // opened from Settings, not a real lock
    bool m_modalLeaving = false;
    float m_padT = 0.f;         // 0 = clock, 1 = keypad
    float m_padIdle = 0.f;
    std::size_t m_pinLength = 0;
    std::function<bool(const std::string&)> m_pinCheck;
    std::function<void(const std::string&)> m_padDone;
    std::function<void()> m_rejectedCb;
    std::string m_pinEntry, m_pinFirst;
    bool m_pinMismatch = false;
    bool m_pinWrong = false; // the last one was not it // the second PIN was not the first one
    float m_pinShake = 0.f;
    int m_pinFails = 0;
    float m_pinWait = 0.f;      // seconds left before another try
    int m_padFocus = 4;         // 0-8 digits 1-9, 9 OK, 10 zero, 11 delete
    bool m_padTouchMode = false;
    float m_keyPress[12]{};     // 1 -> 0 flash of each key
    float m_reveal = 0.f;       // 1 -> 0: coming up out of black

    void reveal();
    void openPad(Pad pad);
    void openModal(Pad pad, std::function<void(const std::string&)> done);
    void closeModal(const std::string& pin);
    void updatePad(float dt, nxui::Input& input);
    void pressKey(int key);
    bool keyEnabled(int key) const;
    void rejectPin();
    static nxui::Rect keyRect(int key);
    void renderPad(nxui::Renderer& ren, float w, float h, float alpha);
};
