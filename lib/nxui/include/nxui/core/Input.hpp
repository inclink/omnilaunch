#pragma once
#include <switch.h>
#include <nxui/core/EdgeSwipe.hpp>
#include <cmath>
#include <cstdint>

namespace nxui {

enum class Button : uint64_t {
    A      = HidNpadButton_A,
    B      = HidNpadButton_B,
    X      = HidNpadButton_X,
    Y      = HidNpadButton_Y,
    Plus   = HidNpadButton_Plus,
    Minus  = HidNpadButton_Minus,
    DLeft  = HidNpadButton_Left,
    DRight = HidNpadButton_Right,
    DUp    = HidNpadButton_Up,
    DDown  = HidNpadButton_Down,
    L      = HidNpadButton_L,
    R      = HidNpadButton_R,
    ZL     = HidNpadButton_ZL,
    ZR     = HidNpadButton_ZR,
    LStick = HidNpadButton_StickL,
    RStick = HidNpadButton_StickR,
    LStickL = HidNpadButton_StickLLeft,
    LStickR = HidNpadButton_StickLRight,
    LStickU = HidNpadButton_StickLUp,
    LStickD = HidNpadButton_StickLDown,
    RStickL = HidNpadButton_StickRLeft,
    RStickR = HidNpadButton_StickRRight,
    RStickU = HidNpadButton_StickRUp,
    RStickD = HidNpadButton_StickRDown,
};

class Input {
public:
    void initialize();
    void shutdown();
    void update();

    bool isDown(Button b)     const;   // Pressed this frame
    bool isUp(Button b)       const;   // Released this frame
    bool isHeld(Button b)     const;   // Currently held
    // For moving through a list: pressed this frame, or a direction held long
    // enough to repeat. Only directions repeat (D-pad and both sticks).
    bool isStep(Button b)     const;
    bool isRepeating()        const { return m_kRepeat != 0; } // this frame's step is a repeat, not a press

    // Analog sticks (normalized −1..+1)
    float leftStickX()  const { return m_lx; }
    float leftStickY()  const { return m_ly; }
    float rightStickX() const { return m_rx; }
    float rightStickY() const { return m_ry; }

    // Touch screen (first touch point)
    bool  isTouching()   const { return m_touching; }
    bool  touchDown()    const { return m_touchDown; }   // Just started touching
    bool  touchUp()      const { return m_touchUp; }     // Just released
    float touchX()       const { return m_touchX; }
    float touchY()       const { return m_touchY; }
    float touchStartX()  const { return m_touchStartX; } // Where the touch began
    float touchStartY()  const { return m_touchStartY; }
    float touchDeltaX()  const { return m_touchX - m_touchStartX; }
    float touchDeltaY()  const { return m_touchY - m_touchStartY; }
    // The second finger, while the first one is still there (pinch).
    bool  twoFingers()   const { return m_touching && m_secondFinger; }
    float touch2X()      const { return m_touch2X; }
    float touch2Y()      const { return m_touch2Y; }
    float touchDuration() const;  // seconds since touch began (valid on touchUp)

    /// The finger left where it came down: a press on what is there. One that
    /// slid somewhere else is not.
    bool  tapped()       const { return m_touchUp && std::abs(touchDeltaX()) <= 22.f && std::abs(touchDeltaY()) <= 22.f; }
    /// A finger from the edge of the screen (4.8). Back is a press of `backAs`.
    EdgeSwipe& edges() { return m_edges; }
    const EdgeSwipe& edges() const { return m_edges; }
    void  setBackAs(Button b) { m_backAs = b; }

    bool  virtualPointerEnabled() const { return m_virtualPointerEnabled; }
    bool  hasUserActivity() const;
    float virtualPointerX() const { return m_virtualPointerX; }
    float virtualPointerY() const { return m_virtualPointerY; }
    float virtualPointerSensitivity() const { return m_virtualPointerSensitivity; }
    void  setVirtualPointerSensitivity(float sensitivity) { m_virtualPointerSensitivity = sensitivity; }
    void  setVirtualPointerShortcutsEnabled(bool enabled);
    bool  virtualPointerShortcutsEnabled() const { return m_virtualPointerShortcutsEnabled; }
    bool  pointerConsumesButton(Button b) const {
        return b == Button::A && m_virtualPointerEnabled;
    }

private:
    void recenterVirtualPointer();
    void startVirtualPointerSensors();
    void stopVirtualPointerSensors();
    void setVirtualPointerEnabled(bool enabled);
    bool readActiveSixAxisState(HidSixAxisSensorState& out) const;

    PadState m_pad{};
    HidSixAxisSensorHandle m_handheldSixAxisHandle{};
    HidSixAxisSensorHandle m_fullKeySixAxisHandle{};
    HidSixAxisSensorHandle m_joyDualSixAxisHandles[2]{};
    uint64_t m_kDown = 0;
    uint64_t m_kUp   = 0;
    uint64_t m_kHeld = 0;
    uint64_t m_kRepeat = 0;
    float m_repeatIn = 0.f;
    float m_lx = 0, m_ly = 0;
    float m_rx = 0, m_ry = 0;
    bool  m_hasHandheldSixAxis = false;
    bool  m_hasFullKeySixAxis  = false;
    bool  m_hasJoyDualSixAxis  = false;
    bool  m_sixAxisRunning = false;
    bool  m_virtualPointerEnabled = false;
    bool  m_virtualPointerShortcutsEnabled = true;
    float m_virtualPointerX = 640.f;
    float m_virtualPointerY = 360.f;
    float m_virtualPointerSensitivity = 7000.f;
    bool  m_touching    = false;
    bool  m_wasTouching = false;
    bool  m_touchDown   = false;
    bool  m_touchUp     = false;
    float m_touchX = 0, m_touchY = 0;
    float m_touchStartX = 0, m_touchStartY = 0;
    int64_t m_finger = -1;        // the one followed, as the console numbers it
    bool  m_fingerGone = false;   // it left before the others: nothing until all are up
    bool  m_secondFinger = false;
    float m_touch2X = 0, m_touch2Y = 0;
    EdgeSwipe m_edges;
    Button m_backAs = Button::B;
    uint64_t m_prevUpdateTick = 0;
    uint64_t m_touchStartTick = 0;
};

} // namespace nxui
