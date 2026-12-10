#pragma once
// OmniLaunch-Mod: a short "you have something" buzz on the controllers in
// use (handheld Joy-Con, a pair of Joy-Con or a Pro Controller as player 1).
// A pattern is a few on/off steps played from update(); nothing blocks.

#include <vector>

namespace rumble {

class Notifier {
public:
    /// Two soft taps (a file arrived, an update was found...).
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
};

} // namespace rumble
