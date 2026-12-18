#pragma once
// OmniLaunch-Mod: a short "you have something" buzz on the controllers in
// use (the Joy-Con on the console, or whatever player 1 holds).
// A pattern is a few on/off steps played from update(); nothing blocks.

#include <vector>

namespace rumble {

class Notifier {
public:
    /// Two short taps (a file arrived, an update was found, any notice...).
    /// Twice within 0.6 s counts once: a notice often buzzes and shows its island at once.
    void notify(float now);
    /// Main thread, every frame.
    void update(float now);
    ~Notifier();

private:
    void send(float amp);
    bool m_ready = false;
    bool m_failed = false;
    struct Step { float at; float amp; };
    std::vector<Step> m_steps;
    float m_level = 0.f;
    float m_lastAt = -10.f;
    bool m_permit = false;
};

} // namespace rumble
