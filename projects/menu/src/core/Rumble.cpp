#include "core/Rumble.hpp"
#include "core/DebugLog.hpp"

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
}

void Notifier::send(float amp) {
#ifdef __SWITCH__
    const HidVibrationValue v{amp, 160.f, amp * 0.8f, 320.f};
    for (int i = 0; i < g_count; ++i)
        hidSendVibrationValue(g_handles[i], &v);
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
        add(2, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld);
        add(2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual);
        add(2, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey);
        add(1, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyLeft);
        add(1, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyRight);
        if (g_count == 0) {
            m_failed = true;
            DebugLog::log("[rumble] no vibration devices");
            return;
        }
#endif
        m_ready = true;
    }
    // Tap, pause, tap: short and soft.
    m_steps = {{now, 0.45f}, {now + 0.07f, 0.f}, {now + 0.16f, 0.35f}, {now + 0.23f, 0.f}, {now + 0.28f, 0.f}};
    update(now);
}

void Notifier::update(float now) {
    if (m_steps.empty())
        return;
    while (!m_steps.empty() && m_steps.front().at <= now) {
        m_level = m_steps.front().amp;
        m_steps.erase(m_steps.begin());
    }
    // Again in every frame while it lasts: a controller may miss a single one.
    send(m_level);
}

} // namespace rumble
