// Prisma overlay (Ronda 80): what it shows above the games.
//
// The volume island and the power menu, drawn with the same look as the
// menu (CardsHomeNotices::drawToast and CardsHomePower::drawPower). Plain
// state and drawing, no libnx: tools/overlay_test draws these on the PC.
#pragma once
#include "draw.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace ovl {

struct Texts {
    std::string powerTitle, sleep, reboot, off, sleepAbout, rebootAbout, offAbout;
    std::string gamesClose, cancel, select, back;
    bool spanish = true;
    // "¿Apagar?" / "Turn off?"
    std::string ask(const std::string& what) const { return (spanish ? "\u00BF" : "") + what + "?"; }
};
Texts textsFor(bool spanish);

struct Assets {
    Font font;
    Image speaker, power, moon, restart, powerTile;
    Color accent{0.36f, 0.68f, 1.f, 1.f};
    Texts text = textsFor(true);
};

// A part of the screen that needs drawing this frame (whole pixels).
struct Region {
    int x = 0, y = 0, w = 0, h = 0;
};

// ── Volume ─────────────────────────────────────────────────────────────────
class VolumeIsland {
public:
    // Seconds on screen after the last change.
    static constexpr float kHold = 1.6f;
    void changed(float now, int level, int max);
    bool visible(float now) const;
    Region region() const;
    void draw(Canvas& c, const Assets& a, float now) const;
    void hide() { m_at = -100.f; m_until = -100.f; }

private:
    float m_at = -100.f, m_until = -100.f, m_bumpAt = -100.f;
    float m_from = 0.f, m_changedAt = -100.f; // the bar slides to the new level
    int m_level = 0, m_max = 15;
};

// ── Power menu ─────────────────────────────────────────────────────────────
enum class PowerAction { None, Sleep, Reboot, Off, Close };

struct PadInput {
    bool left = false, right = false, up = false, down = false, a = false, b = false;
    bool touchDown = false; // a finger touched the screen this frame
    float tx = 0.f, ty = 0.f;
};

class PowerMenu {
public:
    void open(float now);
    void close(float now);
    bool isOpen() const { return m_open; }
    bool visible(float now) const;
    // How much of the screen behind is darkened (0 to 1).
    float dim(float now) const;
    std::vector<Region> regions(float now) const;
    void draw(Canvas& c, const Assets& a, float now) const;
    PowerAction input(const PadInput& in, float now);

private:
    float alpha(float now) const;
    Rect card(float now) const;
    Rect tile(int i, const Rect& card) const;
    Rect button(int i, const Rect& card) const;

    bool m_open = false;
    float m_openedAt = -100.f, m_closedAt = -100.f;
    int m_sel = 0;
    // Restart and turn off ask first, as in the menu: -1 = not asking.
    int m_ask = -1, m_askSel = 0;
    float m_askAt = -100.f, m_selAt = -100.f;
};

// One frame of the layer: the darkened screen (or nothing) and every part
// that shows. Returns whether anything is on screen.
bool renderFrame(std::uint16_t* fb, int stride, Canvas& canvas, const Assets& assets, const VolumeIsland& volume,
                 const PowerMenu& power, float now);

namespace ease {
float outCubic(float t);
float inCubic(float t);
float outBack(float t);
} // namespace ease

} // namespace ovl
