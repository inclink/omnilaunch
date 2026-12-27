#pragma once
// OmniLaunch-Mod: a short "you have something" buzz on the controllers in
// use (the Joy-Con on the console, or whatever player 1 holds).
// It is played from update(); nothing blocks.

namespace rumble {

class Notifier {
public:
    /// One soft, low touch (a file arrived, an update was found, any notice...).
    /// Twice within 0.6 s counts once: a notice often buzzes and shows its island at once.
    void notify(float now);
    /// Main thread, every frame.
    void update(float now);
    ~Notifier();

private:
    void send(float amp);
    bool m_ready = false;
    bool m_failed = false;
    float m_startedAt = -1.f; // below 0: still
    int m_endings = 0;
    float m_lastAt = -10.f;
    bool m_permit = false;
};

} // namespace rumble
