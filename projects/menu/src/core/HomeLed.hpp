#pragma once
// OmniLaunch-Mod: the light ring of the HOME button (right Joy-Con, Pro
// Controller and other controllers that have one). The patterns run in the
// controller itself, so the menu only says which one to play; nothing is
// drawn or timed per frame here. The console and a Switch Lite have no such
// light: then this does nothing.

#include <cstdint>
#include <vector>

namespace homeled {

enum class Mode {
    Off,       // light off
    Breathing, // slow, soft breathing: Receive files is listening
    Busy,      // quick bright pulses: a transfer is asked for or coming in
    Done,      // three bright flashes: files arrived (then back to Breathing)
    // Ronda 75: with the island of a notice. It springs up as the island
    // opens (a peak, a dip, settled), stays lit while the notice is there,
    // then fades as it goes. The menu switches between the three in time.
    NoticeIn,
    NoticeHold,
    NoticeOut,
    Unseen,    // 2.6: a short flash now and then, a notice came with nobody there
};
/// How long NoticeIn and NoticeOut take, in seconds.
constexpr float kNoticeInTime = 0.42f;
constexpr float kNoticeOutTime = 0.75f;
/// One breath (Breathing), in seconds.
constexpr float kBreath = 3.0375f;

class Controller {
public:
    ~Controller();
    /// Main thread, every frame: cheap unless the mode or the controllers change.
    void update(Mode want, float now);
    /// How bright the light is now (0..1), from the pattern it was given;
    /// below 0 when there is none. The island's edge shines with it.
    float level(float now) const;
    /// Light off at once (leaving the menu, service stopped).
    void off();

private:
    void apply(Mode mode);
    bool refreshPads(float now);
    bool m_ready = false;
    bool m_failed = false;
    Mode m_applied = Mode::Off;
    float m_appliedAt = 0.f;
    float m_doneUntil = -1.f;
    float m_nextPadCheck = 0.f;
    std::vector<std::uint64_t> m_pads;
};

} // namespace homeled
