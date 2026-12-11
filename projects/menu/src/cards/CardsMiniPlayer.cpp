// Mini player (OmniLaunch-Mod): L or R on the HOME drops a small player from
// the top of the screen with a soft spring. It shows the song's cover, its
// name and progress, and three round controls: L previous, A play / pause,
// R next. B closes it. While it is open the controller drives only it.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMusicSheet.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace cards {

namespace {

std::string clockText(double s) {
    if (!(s >= 0.0) || s > 360000.0)
        return "--:--";
    const int t = static_cast<int>(s);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d:%02d", t / 60, t % 60);
    return buf;
}

} // namespace

void CardsHomeActivity::openMiniPlayer() {
    if (m_mini)
        return;
    m_mini = true;
    m_miniOpenAt = m_time;
    m_miniPressed = -1;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::closeMiniPlayer() {
    if (!m_mini)
        return;
    m_mini = false;
    m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::handleMiniPlayerInput() {
    auto& in = app().input();
    using B = nxui::Button;
    auto& service = m_core.audioServices();
    const bool local = service.queue != home::HomeAudio::Queue::Home && m_audio.isPlaying();
    // The button that opened it must be let go first.
    if (m_time - m_miniOpenAt < 0.12f)
        return;
    if (in.isDown(B::B) || in.isDown(B::DUp) || in.isDown(B::LStickU) || in.isDown(B::Plus)) {
        closeMiniPlayer();
        return;
    }
    if (in.isDown(B::A)) {
        if (!local) {
            // Nothing of yours playing: open the music player instead.
            m_mini = false;
            openMusicSheet();
            return;
        }
        if (m_audio.isPaused())
            m_audio.resume();
        else
            m_audio.pause();
        m_miniPressed = 1;
        m_miniPressAt = m_time;
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    if (local && (in.isDown(B::L) || in.isDown(B::DLeft))) {
        m_audio.previousTrack();
        m_miniPressed = 0;
        m_miniPressAt = m_time;
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    if (local && (in.isDown(B::R) || in.isDown(B::DRight))) {
        m_audio.nextTrack();
        m_miniPressed = 2;
        m_miniPressAt = m_time;
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    // Everything else stays with the player: nothing moves behind it.
}

void CardsHomeActivity::drawMiniPlayer(nxui::Renderer& ren) {
    if (m_mini && (m_leaving || m_launching || m_lock.isLocked() || overlayActive()))
        m_mini = false;
    // Spring with a little overshoot: it drops in and settles.
    const float dt = std::clamp(m_time - m_miniLastT, 0.f, 0.05f);
    m_miniLastT = m_time;
    {
        const float target = m_mini ? 1.f : 0.f;
        const float kK = m_mini ? 190.f : 260.f, kD = m_mini ? 17.f : 30.f;
        m_miniV += ((target - m_miniK) * kK - m_miniV * kD) * dt;
        m_miniK += m_miniV * dt;
        if (!m_mini && m_miniK < 0.002f) {
            m_miniK = 0.f;
            m_miniV = 0.f;
        }
    }
    if (m_miniK <= 0.f)
        return;
    const float k = m_miniK;               // may overshoot a little past 1
    const float a = std::clamp(k, 0.f, 1.f); // fades

    auto& service = m_core.audioServices();
    const bool local = service.queue != home::HomeAudio::Queue::Home && m_audio.isPlaying();
    const bool paused = local && m_audio.isPaused();
    auto& tr = nxui::I18n::instance();

    // The song's cover: decoded on the pool, uploaded here.
    const std::string path = local ? m_audio.currentTrackPath() : std::string();
    if (path != m_miniCoverFor &&
        !(m_miniCoverJob.valid() && m_miniCoverJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)) {
        m_miniCoverFor = path;
        m_miniCover.reset();
        m_miniCoverImg.reset();
        if (!path.empty()) {
            auto img = std::make_shared<nxui::DecodedImage>();
            m_miniCoverImg = img;
            try {
                m_miniCoverJob = m_core.threadPool().submit([img, path]() {
                    std::vector<std::uint8_t> bytes;
                    if (readSongCoverFile(path, bytes) && !bytes.empty())
                        *img = nxui::Texture::decodeMemory(bytes.data(), bytes.size(), 256);
                });
            } catch (...) {
                m_miniCoverImg.reset();
            }
        }
    }
    if (m_miniCoverImg && m_miniCoverJob.valid() &&
        m_miniCoverJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        m_miniCoverJob.get();
        if (m_miniCoverImg->valid()) {
            auto tex = std::make_unique<nxui::Texture>();
            if (tex->loadFromDecoded(ren.gpu(), ren, *m_miniCoverImg)) {
                m_miniCover = std::move(tex);
                m_miniCoverAt = m_time;
            }
        }
        m_miniCoverImg.reset();
    }

    // Dim the HOME behind a little, so the player reads as on top.
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.34f * a});

    const float W = 600.f, H = 172.f;
    const float x = 640.f - W * 0.5f;
    const float y = -H - 20.f + (H + 20.f + 22.f) * k; // drops from above the screen
    const nxui::Rect box{x, y, W, H};
    // Soft shadow, glass, a thin light edge.
    for (int i = 0; i < 4; ++i)
        ren.drawRoundedRect(box.expanded(4.f + i * 5.f), {0.f, 0.f, 0.f, (0.10f - i * 0.022f) * a}, 30.f + i * 5.f);
    ren.drawRoundedRect(box, {0.07f, 0.08f, 0.11f, 0.93f * a}, 30.f);
    ren.drawRoundedRectOutline(box, {1.f, 1.f, 1.f, 0.10f * a}, 30.f, 1.f);

    // Cover at the edge (a soft note when there is none).
    const float cs = H - 36.f;
    const nxui::Rect cover{x + 18.f, y + 18.f, cs, cs};
    if (m_miniCover && m_miniCover->valid()) {
        const float in = std::clamp((m_time - m_miniCoverAt) / 0.3f, 0.f, 1.f);
        ren.drawRoundedRect(cover, {0.16f, 0.18f, 0.24f, a}, 18.f);
        ren.drawTextureRounded(m_miniCover.get(), cover, 18.f, CardsChrome::kWhite.withAlpha(a * in));
    } else {
        ren.drawRoundedRect(cover, {0.18f, 0.21f, 0.30f, a}, 18.f);
        // A drawn eighth note.
        const float cx = cover.x + cs * 0.5f, cy = cover.y + cs * 0.5f;
        const nxui::Color ink = CardsChrome::kWhite.withAlpha(0.75f * a);
        ren.drawCircle({cx - 9.f, cy + 16.f}, 11.f, ink, 24);
        ren.drawRect({cx, cy - 26.f, 4.f, 44.f}, ink);
        ren.drawTriangle({cx + 4.f, cy - 26.f}, {cx + 22.f, cy - 14.f}, {cx + 4.f, cy - 10.f}, ink);
    }

    const float tx = cover.right() + 22.f, tw = x + W - 24.f - tx;
    auto& tf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{0.80f, 0.83f, 0.90f, 0.75f * a};
    if (local) {
        const std::string title = m_chrome.fit(tf, m_audio.currentTrackTitle(), tw);
        m_chrome.textMid(ren, tf, title, tx, y + 36.f, white);
        m_chrome.textMid(ren, sf, paused ? tr.tr("cards.mini_paused", "Paused") : tr.tr("cards.mini_playing", "Playing"),
                         tx, y + 64.f, dim);
        // Progress.
        const double pos = m_audio.trackPositionSeconds(), dur = m_audio.trackDurationSeconds();
        const float p = dur > 0.0 ? static_cast<float>(std::clamp(pos / dur, 0.0, 1.0)) : 0.f;
        const float by = y + 88.f;
        ren.drawRoundedRect({tx, by, tw, 4.f}, {1.f, 1.f, 1.f, 0.16f * a}, 2.f);
        ren.drawRoundedRect({tx, by, std::max(4.f, tw * p), 4.f}, white, 2.f);
        const std::string l = clockText(pos), r = clockText(dur);
        m_chrome.textMid(ren, sf, l, tx, by + 16.f, dim);
        m_chrome.textMid(ren, sf, r, tx + tw - sf.measure(r).x, by + 16.f, dim);
    } else {
        m_chrome.textMid(ren, tf, tr.tr("cards.mini_none", "Nothing playing"), tx, y + 44.f, white);
        m_chrome.textMid(ren, sf, tr.tr("cards.mini_open", "A opens your music"), tx, y + 74.f, dim);
    }

    // Controls: L previous, A play / pause, R next, each a round glass button
    // with its button glyph beside it; a short flash when pressed.
    const float rowY = y + H - 32.f;
    const float mid = tx + tw * 0.5f;
    auto flash = [&](int i) {
        return m_miniPressed == i ? std::max(0.f, 1.f - (m_time - m_miniPressAt) / 0.25f) : 0.f;
    };
    auto button = [&](float cx, float r, int i, bool enabled) {
        const float f = flash(i);
        ren.drawCircle({cx, rowY}, r + 2.f * f, {1.f, 1.f, 1.f, (0.12f + 0.25f * f) * a * (enabled ? 1.f : 0.5f)}, 32);
        return CardsChrome::kWhite.withAlpha(a * (enabled ? 1.f : 0.4f));
    };
    {
        // Previous.
        const float cx = mid - 70.f;
        const nxui::Color ink = button(cx, 18.f, 0, local);
        ren.drawRect({cx - 8.f, rowY - 7.f, 3.f, 14.f}, ink);
        ren.drawTriangle({cx + 7.f, rowY - 7.f}, {cx + 7.f, rowY + 7.f}, {cx - 5.f, rowY}, ink);
    }
    {
        // Play / pause (bigger).
        const float cx = mid;
        const nxui::Color ink = button(cx, 23.f, 1, true);
        if (local && !paused) {
            ren.drawRoundedRect({cx - 8.f, rowY - 9.f, 5.f, 18.f}, ink, 1.5f);
            ren.drawRoundedRect({cx + 3.f, rowY - 9.f, 5.f, 18.f}, ink, 1.5f);
        } else {
            ren.drawTriangle({cx - 6.f, rowY - 10.f}, {cx - 6.f, rowY + 10.f}, {cx + 10.f, rowY}, ink);
        }
    }
    {
        // Next.
        const float cx = mid + 70.f;
        const nxui::Color ink = button(cx, 18.f, 2, local);
        ren.drawRect({cx + 5.f, rowY - 7.f, 3.f, 14.f}, ink);
        ren.drawTriangle({cx - 7.f, rowY - 7.f}, {cx - 7.f, rowY + 7.f}, {cx + 5.f, rowY}, ink);
    }
    // Button glyphs next to the controls, and B to close at the right.
    auto glyphAt = [&](nxui::Button b, float gx, float gy, float alpha) {
        const std::string g = ui::glyph::button(b);
        const nxui::Vec2 m = m_fontIcons.measure(g);
        const float s = 0.8f;
        ren.drawText(g, {gx - m.x * s * 0.5f, gy - m.y * s * 0.5f}, &m_fontIcons, CardsChrome::kWhite.withAlpha(alpha),
                     s);
    };
    if (local) {
        glyphAt(nxui::Button::L, mid - 112.f, rowY, 0.55f * a);
        glyphAt(nxui::Button::R, mid + 112.f, rowY, 0.55f * a);
    }
    glyphAt(nxui::Button::A, mid + 36.f, rowY + 16.f, 0.55f * a);
    {
        const std::string close = tr.tr("hint.close", "Close");
        const float cxr = x + W - 24.f - sf.measure(close).x;
        m_chrome.textMid(ren, sf, close, cxr, y + 22.f, dim);
        glyphAt(nxui::Button::B, cxr - 16.f, y + 22.f, 0.7f * a);
    }
}

} // namespace cards
