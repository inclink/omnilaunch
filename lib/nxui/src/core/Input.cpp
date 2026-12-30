#include <nxui/core/Input.hpp>
#include <algorithm>
#include <cmath>

namespace nxui {

namespace {

constexpr float kScreenWidth = 1280.f;
constexpr float kScreenHeight = 720.f;
constexpr float kPointerCenterX = kScreenWidth * 0.5f;
constexpr float kPointerCenterY = kScreenHeight * 0.5f;
constexpr float kGyroDeadzone = 0.002f;
constexpr float kNavStickDisableThreshold = 0.30f;
constexpr float kRepeatDelay = 0.38f; // a held direction starts to repeat
constexpr float kRepeatRate = 0.10f;
constexpr uint64_t kDirections =
    static_cast<uint64_t>(Button::DUp) | static_cast<uint64_t>(Button::DDown) |
    static_cast<uint64_t>(Button::DLeft) | static_cast<uint64_t>(Button::DRight) |
    static_cast<uint64_t>(Button::LStickU) | static_cast<uint64_t>(Button::LStickD) |
    static_cast<uint64_t>(Button::LStickL) | static_cast<uint64_t>(Button::LStickR) |
    static_cast<uint64_t>(Button::RStickU) | static_cast<uint64_t>(Button::RStickD) |
    static_cast<uint64_t>(Button::RStickL) | static_cast<uint64_t>(Button::RStickR);

float applyGyroDeadzone(float value) {
    if (std::abs(value) <= kGyroDeadzone)
        return 0.f;

    return value;
}

} // namespace

void Input::initialize() {
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    // A home menu answers to whichever controller is in the player's hands,
    // not just to player 1.
    padInitializeAny(&m_pad);
    // Single Joy-Con are held sideways here, the way qlaunch does it. Without
    // this the system reports a lone left Joy-Con in its upright layout, where
    // it has a d-pad and no action buttons at all, so nothing can be confirmed.
    hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);
    hidInitializeTouchScreen();

    recenterVirtualPointer();
    m_prevUpdateTick = armGetSystemTick();

}

void Input::shutdown() {
    stopVirtualPointerSensors();
    m_virtualPointerEnabled = false;
}

void Input::startVirtualPointerSensors() {
    if (m_sixAxisRunning)
        return;

    m_hasHandheldSixAxis = R_SUCCEEDED(hidGetSixAxisSensorHandles(
        &m_handheldSixAxisHandle, 1, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld));
    m_hasFullKeySixAxis = R_SUCCEEDED(hidGetSixAxisSensorHandles(
        &m_fullKeySixAxisHandle, 1, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey));
    m_hasJoyDualSixAxis = R_SUCCEEDED(hidGetSixAxisSensorHandles(
        m_joyDualSixAxisHandles, 2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual));

    if (m_hasHandheldSixAxis)
        hidStartSixAxisSensor(m_handheldSixAxisHandle);
    if (m_hasFullKeySixAxis)
        hidStartSixAxisSensor(m_fullKeySixAxisHandle);
    if (m_hasJoyDualSixAxis) {
        hidStartSixAxisSensor(m_joyDualSixAxisHandles[0]);
        hidStartSixAxisSensor(m_joyDualSixAxisHandles[1]);
    }
    m_sixAxisRunning = m_hasHandheldSixAxis || m_hasFullKeySixAxis || m_hasJoyDualSixAxis;
}

void Input::stopVirtualPointerSensors() {
    if (!m_sixAxisRunning)
        return;
    if (m_hasHandheldSixAxis) {
        hidStopSixAxisSensor(m_handheldSixAxisHandle);
        m_hasHandheldSixAxis = false;
    }
    if (m_hasFullKeySixAxis) {
        hidStopSixAxisSensor(m_fullKeySixAxisHandle);
        m_hasFullKeySixAxis = false;
    }
    if (m_hasJoyDualSixAxis) {
        hidStopSixAxisSensor(m_joyDualSixAxisHandles[0]);
        hidStopSixAxisSensor(m_joyDualSixAxisHandles[1]);
        m_hasJoyDualSixAxis = false;
    }
    m_sixAxisRunning = false;
}

void Input::setVirtualPointerEnabled(bool enabled) {
    if (m_virtualPointerEnabled == enabled)
        return;
    m_virtualPointerEnabled = enabled;
    if (enabled)
        startVirtualPointerSensors();
    else
        stopVirtualPointerSensors();
}

void Input::setVirtualPointerShortcutsEnabled(bool enabled) {
    m_virtualPointerShortcutsEnabled = enabled;
    if (!enabled)
        setVirtualPointerEnabled(false);
}

void Input::recenterVirtualPointer() {
    m_virtualPointerX = kPointerCenterX;
    m_virtualPointerY = kPointerCenterY;
}

bool Input::readActiveSixAxisState(HidSixAxisSensorState& out) const {
    u32 styleSet = padGetStyleSet(&m_pad);
    if ((styleSet & HidNpadStyleTag_NpadHandheld) && m_hasHandheldSixAxis) {
        return hidGetSixAxisSensorStates(m_handheldSixAxisHandle, &out, 1) > 0;
    }

    if ((styleSet & HidNpadStyleTag_NpadFullKey) && m_hasFullKeySixAxis) {
        return hidGetSixAxisSensorStates(m_fullKeySixAxisHandle, &out, 1) > 0;
    }

    if ((styleSet & HidNpadStyleTag_NpadJoyDual) && m_hasJoyDualSixAxis) {
        u32 attributes = padGetAttributes(&m_pad);
        if ((attributes & HidNpadAttribute_IsRightConnected)
            && hidGetSixAxisSensorStates(m_joyDualSixAxisHandles[1], &out, 1) > 0) {
            return true;
        }
        if ((attributes & HidNpadAttribute_IsLeftConnected)
            && hidGetSixAxisSensorStates(m_joyDualSixAxisHandles[0], &out, 1) > 0) {
            return true;
        }
    }

    return false;
}

void Input::update() {
    uint64_t nowTick = armGetSystemTick();
    float dt = m_prevUpdateTick
        ? static_cast<float>(nowTick - m_prevUpdateTick) / static_cast<float>(armGetSystemTickFreq())
        : (1.f / 60.f);
    m_prevUpdateTick = nowTick;
    if (dt > 0.05f) dt = 1.f / 60.f;

    padUpdate(&m_pad);
    m_kDown = padGetButtonsDown(&m_pad);
    m_kUp   = padGetButtonsUp(&m_pad);
    m_kHeld = padGetButtons(&m_pad);

    // Any new press, of a direction or not, starts the wait again.
    m_kRepeat = 0;
    if (m_kDown != 0 || (m_kHeld & kDirections) == 0) {
        m_repeatIn = kRepeatDelay;
    } else if ((m_repeatIn -= dt) <= 0.f) {
        m_repeatIn = kRepeatRate;
        m_kRepeat = m_kHeld & kDirections;
    }

    // Analog sticks
    HidAnalogStickState ls = padGetStickPos(&m_pad, 0);
    HidAnalogStickState rs = padGetStickPos(&m_pad, 1);
    m_lx = ls.x / 32767.f;
    m_ly = ls.y / 32767.f;
    m_rx = rs.x / 32767.f;
    m_ry = rs.y / 32767.f;

    HidTouchScreenState tState = {};
    const int fingers = hidGetTouchScreenStates(&tState, 1) ? std::clamp<int>(tState.count, 0, 16) : 0;
    // The same finger from beginning to end: the console lists whoever is
    // left first, and what it moved would jump to the other one.
    int first = -1, second = -1;
    if (fingers == 0) {
        m_finger = -1;
        m_fingerGone = false;
    } else if (!m_fingerGone) {
        if (m_finger < 0) m_finger = tState.touches[0].finger_id;
        for (int i = 0; i < fingers; ++i) {
            if (static_cast<int64_t>(tState.touches[i].finger_id) == m_finger) first = i;
            else if (second < 0) second = i;
        }
        if (first < 0) m_fingerGone = true;
    }
    bool hardwareTouching = first >= 0;
    float hardwareTouchX = hardwareTouching ? tState.touches[first].x : m_touchX;
    float hardwareTouchY = hardwareTouching ? tState.touches[first].y : m_touchY;
    m_secondFinger = hardwareTouching && second >= 0;
    if (m_secondFinger) {
        m_touch2X = tState.touches[second].x;
        m_touch2Y = tState.touches[second].y;
    }

    // From an edge: back, or HOME. While it is not known, nobody sees it. A
    // button takes over from it.
    const bool finger = hardwareTouching;
    if (m_kDown != 0) m_edges.cancel();
    m_edges.feed(hardwareTouching, hardwareTouchX, hardwareTouchY, m_secondFinger, dt);
    m_secondFinger = m_secondFinger && hardwareTouching;
    if (m_edges.back()) m_kDown |= static_cast<uint64_t>(m_backAs);

    bool navInputUsed =
        isDown(Button::DLeft)  || isDown(Button::DRight) ||
        isDown(Button::DUp)    || isDown(Button::DDown)  ||
        isDown(Button::LStickL)|| isDown(Button::LStickR)||
        isDown(Button::LStickU)|| isDown(Button::LStickD)||
        isDown(Button::RStickL)|| isDown(Button::RStickR)||
        isDown(Button::RStickU)|| isDown(Button::RStickD)||
        std::abs(m_lx) >= kNavStickDisableThreshold ||
        std::abs(m_ly) >= kNavStickDisableThreshold ||
        std::abs(m_rx) >= kNavStickDisableThreshold ||
        std::abs(m_ry) >= kNavStickDisableThreshold;

    if (finger || navInputUsed) {
        setVirtualPointerEnabled(false);
    }

    if (m_virtualPointerShortcutsEnabled && isDown(Button::LStick)) {
        setVirtualPointerEnabled(!m_virtualPointerEnabled);
    }
    if (m_virtualPointerShortcutsEnabled && isDown(Button::RStick)) {
        recenterVirtualPointer();
    }

    if (m_virtualPointerEnabled) {
        HidSixAxisSensorState sixAxis = {};
        if (readActiveSixAxisState(sixAxis)) {
            float roll = applyGyroDeadzone(sixAxis.angular_velocity.z);
            float pitch = applyGyroDeadzone(sixAxis.angular_velocity.x);

            m_virtualPointerX = std::clamp(
                m_virtualPointerX - roll * m_virtualPointerSensitivity * dt,
                0.f, kScreenWidth - 1.f);
            m_virtualPointerY = std::clamp(
                m_virtualPointerY - pitch * m_virtualPointerSensitivity * dt,
                0.f, kScreenHeight - 1.f);
        }
    }

    m_wasTouching = m_touching;
    if (hardwareTouching) {
        m_touchX = hardwareTouchX;
        m_touchY = hardwareTouchY;
    } else if (m_virtualPointerEnabled) {
        m_touchX = m_virtualPointerX;
        m_touchY = m_virtualPointerY;
    }

    bool virtualTouching = !hardwareTouching
        && m_virtualPointerEnabled
        && (m_kHeld & static_cast<uint64_t>(Button::A));

    m_touching = hardwareTouching || virtualTouching;

    m_touchDown = (m_touching && !m_wasTouching);
    m_touchUp   = (!m_touching && m_wasTouching);

    if (m_touchDown) {
        m_touchStartX = m_touchX;
        m_touchStartY = m_touchY;
        m_touchStartTick = armGetSystemTick();
    }
}

float Input::touchDuration() const {
    uint64_t now = armGetSystemTick();
    return static_cast<float>(now - m_touchStartTick) / static_cast<float>(armGetSystemTickFreq());
}

bool Input::isDown(Button b) const { return m_kDown & static_cast<uint64_t>(b); }
bool Input::isUp(Button b)   const { return m_kUp   & static_cast<uint64_t>(b); }
bool Input::isHeld(Button b) const { return m_kHeld & static_cast<uint64_t>(b); }
bool Input::isStep(Button b) const { return (m_kDown | m_kRepeat) & static_cast<uint64_t>(b); }

bool Input::hasUserActivity() const {
    constexpr float kActivityStickThreshold = 0.08f;
    return m_kDown != 0 || m_kUp != 0 || m_touching || m_touchDown || m_touchUp || m_edges.holding()
        || m_virtualPointerEnabled
        || std::abs(m_lx) >= kActivityStickThreshold
        || std::abs(m_ly) >= kActivityStickThreshold
        || std::abs(m_rx) >= kActivityStickThreshold
        || std::abs(m_ry) >= kActivityStickThreshold;
}

} // namespace nxui
