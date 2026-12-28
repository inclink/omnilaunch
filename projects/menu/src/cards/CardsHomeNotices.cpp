// CardsHomeActivity, notices (the island, their sound and vibration) and the charging animation.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsNoticeBlob.hpp"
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
    m_toastArt = nullptr;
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

// Notices (OmniLaunch-Mod). Since 2.1 a drop: a circle as big as the HOME
// button swells out of the edge of the screen beside it, opens to fit its text
// (one or two lines) and goes back in, always joined to the edge. Its outline
// shines blue, as the light of that button and with it. Or, if the owner
// prefers, an island that drops from the top (Ajustes › Notificaciones).
void CardsHomeActivity::drawToast(nxui::Renderer& ren) {
    namespace blob = switchu::blob;
    if (m_toast.empty() || m_time > m_toastUntil + blob::kOut) {
        m_toastW = 0.f;
        return;
    }
    const float size = static_cast<float>(blob::kSize);
    auto& f = m_chrome.labelFont();
    const bool hasIcon = !m_toastIcon.empty();
    const float iconW = m_toastArt ? 62.f : hasIcon ? 34.f : 0.f;
    const auto lines = m_chrome.wrap(f, m_toast, 720.f, 2);
    float textW = 0.f;
    for (const auto& l : lines) textW = std::max(textW, f.measure(l).x);
    const float lineH = 28.f;
    const float fullW = std::clamp(textW + 56.f + iconW, 180.f, 900.f);
    const float fullH = 28.f + lineH * static_cast<float>(std::max<std::size_t>(1, lines.size()));
    // A changed text: the island reshapes to it.
    const float ch = std::clamp((m_time - m_toastChangedAt) / 0.35f, 0.f, 1.f);
    const float w = m_toastFromW > 0.f && ch < 1.f ? m_toastFromW + (fullW - m_toastFromW) * nxui::Easing::outCubic(ch) : fullW;
    m_toastW = w;
    const float t = m_time - m_toastAt, hold = std::max(0.f, m_toastUntil - m_toastAt - blob::kIn);
    const blob::Motion m = blob::motion(t, hold);
    const float open = m.open, ta = std::clamp((open - 0.5f) / 0.5f, 0.f, 1.f);
    nxui::Rect box; // the island as it is now
    float fx = 0.f; // where its content begins
    if (m_core.config().cards.noticesTop) {
        // From the top (4.1), as the volume and the power menu: a small pill drops and opens.
        constexpr float kPillW = 110.f, kPillH = 34.f, kTop = 12.f;
        const float bw = kPillW + (w - kPillW) * open, bh = kPillH + (fullH - kPillH) * open;
        box = {640.f - bw * 0.5f, -bh - 8.f + (bh + 8.f + kTop) * m.out, bw, bh};
        const float rad = std::min(bh, 46.f) * 0.5f;
        ren.drawRoundedRect({box.x - 2.f, box.y + 6.f, bw + 4.f, bh}, {0.f, 0.f, 0.f, 0.28f * m.out}, rad);
        ren.drawRoundedRect(box, {0.f, 0.f, 0.f, 1.f}, rad);
        fx = 640.f - fullW * 0.5f;
    } else {
        const blob::Shape shape = blob::shape(m, size, w, fullH);
        // The same rhythm as the light itself; without one (a controller that has
        // none, or the light turned off) what it would do.
        const float led = m_homeLed.level(m_time), midY = static_cast<float>(blob::kHeight);
        drawNoticeBlob(ren, shape, midY, false, std::clamp(led >= 0.f ? led : blob::homeLight(t, blob::kIn + hold), 0.f, 1.f));
        box = {1280.f - shape.d1, midY - shape.half, shape.d1 - shape.d0, shape.half * 2.f};
        fx = 1280.f - blob::gapOf(size) - fullW;
    }
    if (ta <= 0.f)
        return;
    // Laid out for the open island, clipped by the island as it is.
    const float fy = box.y + (box.height - fullH) * 0.5f;
    ren.pushClipRect(box.shrunk(4.f));
    float x = fx + 28.f;
    if (hasIcon) {
        const float iy = fy + fullH * 0.5f;
        if (m_toastArt) {
            m_toastArt(ren, x + 20.f, iy, ta);
        } else if (m_toastIcon == "bolt") {
            const nxui::Color g = CardsChrome::chargeColor().withAlpha(ta);
            if (battery_icon::g_bolt && battery_icon::g_bolt->valid())
                ren.drawTexture(battery_icon::g_bolt, {std::round(x + 1.f), std::round(iy - 12.f), 16.f, 24.f}, g);
        } else {
            m_chrome.icon(ren, m_toastIcon.c_str(), x + 10.f, iy, 22.f, CardsChrome::kWhite.withAlpha(ta));
        }
        x += iconW;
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
