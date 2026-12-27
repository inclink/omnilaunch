#include "core/Rumble.hpp"
#include "core/DebugLog.hpp"
#include <algorithm>
#include <cmath>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace rumble {

#ifdef __SWITCH__
namespace {
// Everything that may be in someone's hands: the Joy-Con on the console, and
// player 1 as a pair, a Pro Controller or a single Joy-Con. Sending to a
// device that is not connected is harmless, and each one goes on its own: in
// a single call, one that is refused would silence the rest.
HidVibrationDeviceHandle g_handles[8];
int g_count = 0;

void add(int n, HidNpadIdType id, HidNpadStyleTag style) {
    const Result rc = hidInitializeVibrationDevices(g_handles + g_count, n, id, style);
    if (R_SUCCEEDED(rc))
        g_count += n;
    else
        DebugLog::log("[rumble] id=%d style=0x%x rc=0x%x", static_cast<int>(id), static_cast<unsigned>(style), rc);
}
}
#endif

Notifier::~Notifier() {
    if (m_ready)
        send(0.f);
#ifdef __SWITCH__
    if (m_permit)
        hidEndPermitVibrationSession();
#endif
}

void Notifier::send(float amp) {
#ifdef __SWITCH__
    // Only the low motor voice: the high one (320 Hz) is what sings in the
    // plastic of a Joy-Con, more than it is felt.
    const HidVibrationValue v{amp, 160.f, 0.f, 320.f};
    for (int i = 0; i < g_count; ++i)
        hidSendVibrationValue(g_handles[i], &v);
#else
    (void)amp;
#endif
}

void Notifier::notify(float now) {
    if (now - m_lastAt < 0.6f)
        return;
    m_lastAt = now;
#ifdef __SWITCH__
    // Ronda 76: read again on every notice. Controllers come and go (docked,
    // a Pro Controller turned on) and a list from the first notice missed them.
    g_count = 0;
    add(2, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld);
    add(2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual);
    add(2, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey);
    add(1, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyLeft);
    add(1, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyRight);
    if (g_count == 0) {
        if (!m_failed)
            DebugLog::log("[rumble] no vibration devices");
        m_failed = true;
        return;
    }
    m_failed = false;
    // As in Mandos (Ronda 68): while it buzzes, the menu is allowed to.
    // Without it the controllers in handheld mode stayed still.
    if (!m_permit)
        m_permit = R_SUCCEEDED(hidBeginPermitVibrationSession());
#endif
    m_ready = true;
    m_startedAt = now;
    m_endings = 0;
    update(now);
}

void Notifier::update(float now) {
    if (m_startedAt < 0.f)
        return;
    // One touch that swells and goes: the motor of a Joy-Con is a weight on a
    // spring, and starting or stopping it at once makes it knock on the case.
    constexpr float kLasts = 0.17f, kPeak = 0.26f;
    const float t = std::clamp((now - m_startedAt) / kLasts, 0.f, 1.f);
    const float swell = std::sin(3.14159265f * std::sqrt(t)); // quicker up than down
    // Again in every frame while it lasts: a controller may miss a single one.
    send(t < 1.f ? kPeak * swell * swell : 0.f);
    if (t < 1.f || ++m_endings < 3) // "still" is said three times
        return;
    m_startedAt = -1.f;
#ifdef __SWITCH__
    if (m_permit) {
        hidEndPermitVibrationSession();
        m_permit = false;
    }
#endif
}

} // namespace rumble
