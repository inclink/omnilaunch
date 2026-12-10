#include "core/HomeLed.hpp"
#include "core/DebugLog.hpp"
#include <algorithm>
#include <cstring>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace homeled {

#ifdef __SWITCH__
namespace {

HidsysNotificationLedPattern pattern(Mode mode) {
    HidsysNotificationLedPattern p;
    std::memset(&p, 0, sizeof(p));
    switch (mode) {
    case Mode::Breathing:
        // 100 ms steps: up to 40 % over 1.5 s, hold, down over 1.5 s, rest.
        p.baseMiniCycleDuration = 0x8;
        p.totalMiniCycles = 0x1;   // two mini cycles
        p.totalFullCycles = 0x0;   // forever
        p.startIntensity = 0x0;
        p.miniCycles[0] = {0x6, 0xF, 0x2, 0};
        p.miniCycles[1] = {0x0, 0xF, 0x5, 0};
        break;
    case Mode::Busy:
        // 25 ms steps: quick bright pulses, about two a second.
        p.baseMiniCycleDuration = 0x2;
        p.totalMiniCycles = 0x1;
        p.totalFullCycles = 0x0;
        p.startIntensity = 0x2;
        p.miniCycles[0] = {0xF, 0x6, 0x2, 0};
        p.miniCycles[1] = {0x2, 0x8, 0x4, 0};
        break;
    case Mode::Done:
        // Three full flashes, then the light rests off until Breathing again.
        p.baseMiniCycleDuration = 0x3;
        p.totalMiniCycles = 0x1;
        p.totalFullCycles = 0x3;
        p.startIntensity = 0x0;
        p.miniCycles[0] = {0xF, 0x2, 0x3, 0};
        p.miniCycles[1] = {0x0, 0x3, 0x3, 0};
        break;
    case Mode::Off:
    default:
        break; // all zero: off
    }
    return p;
}

} // namespace
#endif

Controller::~Controller() { off(); }

bool Controller::refreshPads(float now) {
#ifdef __SWITCH__
    if (now < m_nextPadCheck)
        return false;
    m_nextPadCheck = now + 2.f;
    HidsysUniquePadId ids[16];
    s32 total = 0;
    if (R_FAILED(hidsysGetUniquePadIds(ids, 16, &total)))
        return false;
    std::vector<std::uint64_t> pads;
    for (s32 i = 0; i < total && i < 16; ++i)
        pads.push_back(ids[i].id);
    std::sort(pads.begin(), pads.end());
    if (pads == m_pads)
        return false;
    m_pads = std::move(pads);
    return true; // a controller came or went: the pattern is set again
#else
    (void)now;
    return false;
#endif
}

void Controller::apply(Mode mode) {
#ifdef __SWITCH__
    const HidsysNotificationLedPattern p = pattern(mode);
    for (std::uint64_t id : m_pads) {
        HidsysUniquePadId pad{id};
        hidsysSetNotificationLedPattern(&p, pad); // controllers without the light refuse it: fine
    }
#else
    (void)mode;
#endif
    m_applied = mode;
}

void Controller::update(Mode want, float now) {
    if (m_failed)
        return;
    if (!m_ready) {
        if (want == Mode::Off)
            return; // nothing to do until it is first needed
#ifdef __SWITCH__
        if (R_FAILED(hidsysInitialize())) {
            m_failed = true;
            DebugLog::log("[homeled] hid:sys not available");
            return;
        }
#endif
        m_ready = true;
    }
    // "Done" plays once, then the light goes back to breathing.
    if (want == Mode::Done) {
        if (m_applied != Mode::Done)
            m_doneUntil = now + 1.6f;
    } else if (m_applied == Mode::Done && now < m_doneUntil && want == Mode::Breathing) {
        want = Mode::Done;
    }
    const bool padsChanged = refreshPads(now);
    if (want != m_applied || (padsChanged && want != Mode::Off))
        apply(want);
}

void Controller::off() {
    if (!m_ready)
        return;
    if (m_applied != Mode::Off)
        apply(Mode::Off);
#ifdef __SWITCH__
    hidsysExit();
#endif
    m_ready = false;
    m_pads.clear();
    m_nextPadCheck = 0.f;
}

} // namespace homeled
