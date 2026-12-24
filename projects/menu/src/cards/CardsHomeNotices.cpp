// CardsHomeActivity, notices (the island, their sound and vibration) and the charging animation.

#include "cards/CardsHomeActivity.hpp"
#include "home/HomeCore.hpp"
#include "core/DebugLog.hpp"
#include <sys/stat.h>
#include <cstring>
#include <algorithm>
#include <cmath>
#include <switch.h>
#include <sys/statvfs.h>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace cards {

// Ronda 81, parte 4: "No molestar" in the overlay's HOME menu leaves this
// file; while it is there the islands still show, without the sound, the
// controllers' buzz or the HOME light. Looked at every 2 s at most.
bool CardsHomeActivity::quietNow() {
    if (m_time - m_quietReadAt >= 2.f || m_quietReadAt > m_time) {
        m_quietReadAt = m_time;
        std::FILE* f = std::fopen("sdmc:/config/OmniLaunch/quiet.txt", "rb");
        const bool quiet = f != nullptr;
        if (f)
            std::fclose(f);
        if (quiet != m_quiet)
            DebugLog::log("[notices] do not disturb %s", quiet ? "on" : "off");
        m_quiet = quiet;
    }
    return m_quiet;
}

void CardsHomeActivity::showToast(const std::string& text, const char* icon) {
    const bool showing = m_time < m_toastUntil;
    if (showing && text == m_toast) {
        // The same notice again: it only stays longer (it bounced until 1.6).
        m_toastUntil = std::max(m_toastUntil, m_time + 2.f);
        return;
    }
    if (!showing)
        m_toastAt = m_time;
    m_toastFromW = m_toastW;
    m_toastChangedAt = showing ? m_time : -10.f;
    m_toast = text;
    m_toastIcon = icon ? icon : "";
    m_toastUntil = m_time + std::clamp(1.8f + 0.03f * static_cast<float>(text.size()), 2.2f, 4.5f);
    playNoticeSound(m_toastUntil);
    // Ronda 76: every island also taps the controllers (Ajustes › Vibrar con avisos).
    if (m_core.config().rumbleNotify && !m_lock.isLocked() && !m_leaving && !m_launching && !quietNow())
        m_rumble.notify(m_time);
}

// The owner's notice sound (OmniLaunch-Mod): with every island and every
// notice that also taps the controller. The music sinks until `until`.
void CardsHomeActivity::playNoticeSound(float until) {
    const auto& c = m_core.config();
    if (!c.cards.noticeSound || !m_audioStarted || m_lock.isLocked() || m_leaving || m_launching || quietNow())
        return;
    // A notice often taps and shows its island at once: one sound for both.
    if (m_time - m_noticeSoundAt >= 0.6f) {
        if (!m_audio.playNotice(c.sfxVolume))
            return;
        m_noticeSoundAt = m_time;
        m_noticeSounding = true;
    }
    m_noticeDuckUntil = std::max(m_noticeDuckUntil, until);
}

// The owner's two sounds (Prisma HOME/Sonidos/Cartuchos). Without them, as
// before: the usual one going in, none going out.
void CardsHomeActivity::playCartSound(bool in) {
    if (!m_audio.playCart(in) && in)
        m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::updateNoticeSound(float dt) {
    const bool under = m_time < m_noticeDuckUntil;
    if (!under && m_noticeSounding) {
        m_noticeSounding = false;
        m_audio.fadeOutNotice(450); // a long file ends with the island
    }
    const float want = under ? 0.35f : 1.f;
    const float now = m_audio.duck();
    if (now == want)
        return;
    const float step = dt * (under ? 5.f : 0.8f); // down at once, back up slowly
    m_audio.setDuck(under ? std::max(want, now - step) : std::min(want, now + step));
}

void CardsHomeActivity::notifyBuzz() {
    if (m_core.config().rumbleNotify && !m_lock.isLocked() && !quietNow())
        m_rumble.notify(m_time);
    playNoticeSound(m_time + 2.2f);
}

// Notices (OmniLaunch-Mod): a black island. Since 2.0 it comes out of the edge
// of the screen where the HOME button is, opens to fit its text (one or two
// lines), and goes back in there. Its edge shines as the light of that button.
void CardsHomeActivity::drawToast(nxui::Renderer& ren) {
    const float out = m_toastUntil + 0.38f;
    if (m_toast.empty() || m_time > out) {
        m_toastW = 0.f;
        return;
    }
    auto& f = m_chrome.labelFont();
    const bool hasIcon = !m_toastIcon.empty();
    const auto lines = m_chrome.wrap(f, m_toast, 720.f, 2);
    float textW = 0.f;
    for (const auto& l : lines) textW = std::max(textW, f.measure(l).x);
    const float lineH = 28.f;
    const float fullW = std::clamp(textW + 56.f + (hasIcon ? 34.f : 0.f), 180.f, 900.f);
    const float fullH = 28.f + lineH * static_cast<float>(std::max<std::size_t>(1, lines.size()));
    // A changed text: the island reshapes to it.
    const float ch = std::clamp((m_time - m_toastChangedAt) / 0.35f, 0.f, 1.f);
    const float w = m_toastFromW > 0.f && ch < 1.f ? m_toastFromW + (fullW - m_toastFromW) * nxui::Easing::outCubic(ch) : fullW;
    m_toastW = w;
    // It comes in as a small round one and opens; at the end it closes and
    // goes back. The text is inside it: shown as the island opens, never on
    // its own path.
    const float tin = std::clamp((m_time - m_toastAt) / 0.45f, 0.f, 1.f);
    const float tout = std::clamp((m_time - m_toastUntil) / 0.38f, 0.f, 1.f);
    const float drop = nxui::Easing::outCubic(std::min(1.f, tin * 1.6f)) * (1.f - nxui::Easing::inCubic(std::clamp(tout * 1.6f - 0.6f, 0.f, 1.f)));
    const float open = nxui::Easing::outCubic(std::clamp(tin * 1.4f - 0.3f, 0.f, 1.f)) * (1.f - nxui::Easing::outCubic(std::min(1.f, tout * 1.6f)));
    const float pillW = 44.f, pillH = 44.f; // round, as the button
    const float cw = pillW + (w - pillW) * open;
    const float chh = pillH + (fullH - pillH) * std::clamp(open, 0.f, 1.f);
    constexpr float kHomeY = 608.f, kSide = 16.f; // the HOME button, beside the screen
    const nxui::Rect box{1280.f + 14.f - (cw + 14.f + kSide) * drop, kHomeY - chh * 0.5f, cw, chh};
    if (box.x >= 1280.f)
        return;
    const float rad = std::min(chh, 46.f) * 0.5f;
    // The same rhythm as the light itself; without one (a controller that has
    // none, or the light turned off) it comes and goes with the island.
    const float led = m_homeLed.level(m_time);
    const float shine = std::clamp(led >= 0.f ? led : 0.8f * drop, 0.f, 1.f) * std::min(1.f, drop * 1.5f);
    ren.drawRoundedRect({box.x, box.y + 6.f, box.width, box.height}, {0.f, 0.f, 0.f, 0.30f}, rad);
    const nxui::Color light{0.84f, 0.92f, 1.f, 1.f}; // the button's: a cold white
    for (int i = 4; i >= 1; --i) {
        const float g = 2.f * static_cast<float>(i);
        ren.drawRoundedRect(box.expanded(g), light.withAlpha(0.085f * shine), rad + g);
    }
    ren.drawRoundedRect(box, {0.f, 0.f, 0.f, 1.f}, rad);
    ren.drawRoundedRectOutline(box, light.withAlpha(0.95f * shine), rad, 2.f);
    const float ta = std::clamp((open - 0.5f) / 0.5f, 0.f, 1.f);
    if (ta <= 0.f)
        return;
    // Laid out for the open island, clipped by the island as it is.
    const float fx = 1280.f - kSide - fullW;
    const float fy = box.y + (chh - fullH) * 0.5f;
    ren.pushClipRect(box.shrunk(4.f));
    float x = fx + 28.f;
    if (hasIcon) {
        const float iy = fy + fullH * 0.5f;
        if (m_toastIcon == "bolt") {
            const nxui::Color g = CardsChrome::chargeColor().withAlpha(ta);
            if (battery_icon::g_bolt && battery_icon::g_bolt->valid())
                ren.drawTexture(battery_icon::g_bolt, {std::round(x + 1.f), std::round(iy - 12.f), 16.f, 24.f}, g);
        } else {
            m_chrome.icon(ren, m_toastIcon.c_str(), x + 10.f, iy, 22.f, CardsChrome::kWhite.withAlpha(ta));
        }
        x += 34.f;
    }
    float y = fy + 14.f + lineH * 0.5f;
    for (const auto& l : lines) {
        const float lw = f.measure(l).x;
        const float lx = x + std::max(0.f, (fx + fullW - 28.f - x - lw) * 0.5f);
        m_chrome.textMid(ren, f, l, lx, y, CardsChrome::kWhite.withAlpha(ta));
        y += lineH;
    }
    ren.popClipRect();
}

void CardsHomeActivity::drawChargeAnim(nxui::Renderer& ren) {
    // OmniLaunch-Mod: the charger animation: light rings grow out of the
    // battery's edges and a soft glow; the notice comes down from the top.
    const float t = m_time - m_chargeAnimAt;
    constexpr float kTotal = 2.6f;
    if (t < 0.f || t > kTotal || m_status.batteryPercent < 0)
        return;
    const nxui::Color green = CardsChrome::chargeColor(); // soft green or white (setting)
    // On the lock screen the animation plays on the lock's own battery (it
    // is bigger and sits elsewhere); with the screen off, not at all.
    const bool onLock = m_lock.isLocked();
    if (onLock && m_lock.hidesScene())
        return;
    const nxui::Rect body = onLock ? m_lock.batteryRect() : m_chrome.batteryRect();
    const bool hasBody = body.width > 0.f;
    const nxui::Vec2 c{body.x + body.width * 0.5f, body.y + body.height * 0.5f};
    const float out = std::min(1.f, (kTotal - t) / 0.45f);

    if (hasBody) {
    // 1) Ripples: three rounded rings grow out of the battery and fade.
    for (int k = 0; k < 3; ++k) {
        const float rt = (t - 0.12f * static_cast<float>(k) - 0.05f) / 1.1f;
        if (rt <= 0.f || rt >= 1.f)
            continue;
        const float e = nxui::Easing::outCubic(rt);
        const float grow = 6.f + 30.f * e;
        const nxui::Rect ring{body.x - grow, body.y - grow * 0.62f, body.width + grow * 2.f, body.height + grow * 1.24f};
        ren.drawRoundedRectOutline(ring, green.withAlpha(0.55f * (1.f - rt)), ring.height * 0.5f, 2.f - rt);
    }
    // Soft glow behind the battery while it fills.
    const float glow = std::min(1.f, t / 0.25f) * out;
    for (int i = 0; i < 4; ++i)
        ren.drawRoundedRect({body.x - 6.f - i * 4.f, body.y - 4.f - i * 3.f, body.width + 12.f + i * 8.f,
                             body.height + 8.f + i * 6.f},
                            green.withAlpha(0.05f * glow), 14.f + i * 3.f);

    // 3) Bolt pop, on the battery itself.
    const float pop = std::clamp(t / 0.35f, 0.f, 1.f);
    const float ps = 1.f + 0.6f * std::sin(pop * 3.14159f);
    if (pop < 1.f) {
        const float bx = c.x, by = c.y;
        ren.drawCircle({bx, by}, 11.f * ps, green.withAlpha(0.25f * (1.f - pop)), 24);
    }

    }

}

} // namespace cards
