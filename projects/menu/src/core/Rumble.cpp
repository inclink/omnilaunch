#include "core/Rumble.hpp"
#include "core/DebugLog.hpp"

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace rumble {

#ifdef __SWITCH__
namespace {
// Handheld (two handles), player 1 as a Joy-Con pair (two) or a Pro
// Controller (one). Sending to a device that is not connected is harmless.
HidVibrationDeviceHandle g_handles[5];
int g_count = 0;
}
#endif

Notifier::~Notifier() {
    if (m_ready)
        send(0.f);
}

void Notifier::send(float amp) {
#ifdef __SWITCH__
    HidVibrationValue v[5];
    for (int i = 0; i < g_count; ++i)
        v[i] = {amp, 160.f, amp * 0.8f, 320.f};
    if (g_count > 0)
        hidSendVibrationValues(g_handles, v, g_count);
#else
    (void)amp;
#endif
}

void Notifier::notify(float now) {
    if (m_failed)
        return;
    if (!m_ready) {
#ifdef __SWITCH__
        g_count = 0;
        if (R_SUCCEEDED(hidInitializeVibrationDevices(g_handles, 2, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld)))
            g_count += 2;
        if (R_SUCCEEDED(hidInitializeVibrationDevices(g_handles + g_count, 2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual)))
            g_count += 2;
        if (R_SUCCEEDED(hidInitializeVibrationDevices(g_handles + g_count, 1, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey)))
            g_count += 1;
        if (g_count == 0) {
            m_failed = true;
            DebugLog::log("[rumble] no vibration devices");
            return;
        }
#endif
        m_ready = true;
    }
    // Tap, pause, tap: short and soft.
    m_steps = {{now, 0.45f}, {now + 0.07f, 0.f}, {now + 0.16f, 0.35f}, {now + 0.23f, 0.f}};
    update(now);
}

void Notifier::update(float now) {
    while (!m_steps.empty() && m_steps.front().at <= now) {
        send(m_steps.front().amp);
        m_steps.erase(m_steps.begin());
    }
}

} // namespace rumble
