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
    // Smoothness: the light never drops to fully off while it breathes, and
    // each swing is split into several mini cycles, each one fading over many
    // PWM steps. A single 0 -> peak -> 0 cycle read as "on, off, on".
    HidsysNotificationLedPattern p;
    std::memset(&p, 0, sizeof(p));
    // The controller cuts the last mini cycle of a pattern to one instant (4.7:
    // libnx's own example says "Last one 12.5ms" and leaves one to spare). The
    // way down of the breath was that last one: it rose little by little and
    // dropped at once. So each pattern ends with one more that only stays there.
    auto end = [&p](int n) {
        n = std::clamp(n, 1, 15);
        p.miniCycles[n] = {p.miniCycles[n - 1].ledIntensity, 0, 0, 0};
        p.totalMiniCycles = static_cast<u8>(n);
    };
    auto ramp = [&p, &end](const u8* levels, int n, u8 steps, u8 hold) {
        for (int k = 0; k < n && k < 15; ++k)
            p.miniCycles[k] = {levels[k], steps, hold, 0};
        end(n);
    };
    switch (mode) {
    case Mode::Breathing: {
        // 2.9: libnx's own breathing example (notification_led): up in 1.5 s,
        // down in 1.5 s, 15 fading steps each, forever. The ten small steps of
        // before (up to 8 of 15) did not light it on the owner's controllers.
        p.baseMiniCycleDuration = 0x8; // 100 ms
        p.totalFullCycles = 0x0;       // forever
        p.startIntensity = 0x2;
        p.miniCycles[0] = {0xF, 0xF, 0x0, 0};
        p.miniCycles[1] = {0x2, 0xF, 0x0, 0};
        end(2);
        break;
    }
    case Mode::Busy: {
        // Quicker, brighter waves (about one a second), still faded.
        static const u8 lv[] = {0x5, 0xA, 0xF, 0xA, 0x5, 0x3};
        p.baseMiniCycleDuration = 0x2; // 25 ms
        p.totalFullCycles = 0x0;
        p.startIntensity = 0x3;
        ramp(lv, 6, 0x6, 0x1);
        break;
    }
    case Mode::Done: {
        // Three smooth bright swells, then it rests until Breathing again.
        static const u8 lv[] = {0x8, 0xF, 0x8, 0x2};
        p.baseMiniCycleDuration = 0x2;
        p.totalFullCycles = 0x3;
        p.startIntensity = 0x1;
        ramp(lv, 4, 0x6, 0x2);
        break;
    }
    case Mode::NoticeIn: {
        // As the island: up past its size, back a little, settled (~0.42 s).
        // The last level is held long: the menu sets NoticeHold before it ends.
        static const u8 lv[] = {0x7, 0xF, 0xA, 0xC};
        static const u8 steps[] = {0x3, 0x4, 0x4, 0x5};
        p.baseMiniCycleDuration = 0x2; // 25 ms
        p.totalFullCycles = 0x1;
        p.startIntensity = 0x0;
        for (int k = 0; k < 4; ++k)
            p.miniCycles[k] = {lv[k], steps[k], static_cast<u8>(k == 3 ? 0xF : 0x0), 0};
        end(4);
        break;
    }
    case Mode::NoticeHold: {
        // Lit, steady, for as long as the notice is shown. Ronda 76: the
        // "no base duration" form of hidsys.h only flashed once on the
        // owner's controllers, so this is an endless pattern whose every
        // step is the same level: nothing ever changes, so it never blinks.
        p.baseMiniCycleDuration = 0xF; // 187.5 ms
        p.totalFullCycles = 0x0;       // forever
        p.startIntensity = 0xC;
        p.miniCycles[0] = {0xC, 0x0, 0xF, 0};
        p.miniCycles[1] = {0xC, 0x0, 0xF, 0};
        end(2);
        break;
    }
    case Mode::Unseen: {
        // One soft flash about every four seconds, until a button is pressed.
        p.baseMiniCycleDuration = 0x8; // 100 ms
        p.totalFullCycles = 0x0;
        p.startIntensity = 0x0;
        p.miniCycles[0] = {0xC, 0x3, 0x1, 0};
        p.miniCycles[1] = {0x0, 0x5, 0xF, 0};
        p.miniCycles[2] = {0x0, 0x0, 0xF, 0};
        end(3);
        break;
    }
    case Mode::NoticeOut: {
        // Away little by little as the island draws back up (~0.7 s).
        static const u8 lv[] = {0x9, 0x6, 0x3, 0x1, 0x0};
        p.baseMiniCycleDuration = 0x2;
        p.totalFullCycles = 0x1;
        p.startIntensity = 0xC;
        ramp(lv, 5, 0x5, 0x0);
        p.miniCycles[4].finalStepDuration = 0xF;
        break;
    }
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
    int took = 0;
    Result last = 0;
    for (std::uint64_t id : m_pads) {
        HidsysUniquePadId pad{id};
        const Result rc = hidsysSetNotificationLedPattern(&p, pad); // controllers without the light refuse it: fine
        if (R_SUCCEEDED(rc)) ++took;
        else last = rc;
    }
    if (mode == Mode::Breathing && m_applied != mode)
        DebugLog::log("[homeled] breathing: %d of %d controllers took it (last refusal 0x%X)", took,
                      static_cast<int>(m_pads.size()), last);
#else
    (void)mode;
#endif
    m_applied = mode;
}

float Controller::level(float now) const {
    if (!m_ready || m_applied == Mode::Off || m_pads.empty())
        return -1.f;
#ifdef __SWITCH__
    const HidsysNotificationLedPattern p = pattern(m_applied);
    const float unit = 0.0125f * static_cast<float>(p.baseMiniCycleDuration);
    const int n = p.totalMiniCycles + 1;
    float whole = 0.f;
    for (int k = 0; k < n; ++k)
        whole += unit * static_cast<float>(p.miniCycles[k].transitionSteps + p.miniCycles[k].finalStepDuration);
    float t = std::max(0.f, now - m_appliedAt);
    float from = static_cast<float>(p.startIntensity) / 15.f;
    const float last = static_cast<float>(p.miniCycles[n - 1].ledIntensity) / 15.f;
    if (whole <= 0.f)
        return last;
    const int turn = static_cast<int>(t / whole);
    if (p.totalFullCycles != 0 && turn >= p.totalFullCycles)
        return last;
    if (turn > 0)
        from = last;
    t -= whole * static_cast<float>(turn);
    for (int k = 0; k < n; ++k) {
        const float to = static_cast<float>(p.miniCycles[k].ledIntensity) / 15.f;
        const float fade = unit * static_cast<float>(p.miniCycles[k].transitionSteps);
        if (t < fade)
            return from + (to - from) * t / fade;
        t -= fade + unit * static_cast<float>(p.miniCycles[k].finalStepDuration);
        from = to;
        if (t < 0.f)
            break;
    }
    return from;
#else
    (void)now;
    return -1.f;
#endif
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
            m_doneUntil = now + 2.2f;
    } else if (m_applied == Mode::Done && now < m_doneUntil && want == Mode::Breathing) {
        want = Mode::Done;
    }
    const bool padsChanged = refreshPads(now);
    // Breathing lasts for hours: said again now and then, always at the end of a
    // breath so it is not seen, in case something else put the light out.
    const bool again = want == Mode::Breathing && m_applied == want && now - m_appliedAt >= kBreath * 10.f;
    if (want != m_applied || again || (padsChanged && want != Mode::Off)) {
        apply(want);
        m_appliedAt = now;
    }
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
