// Mini player (OmniLaunch-Mod): L + R together on the HOME drop a small player
// from the top of the screen with a soft spring. It shows the song's cover,
// its name and progress, and four round controls picked with left / right and
// A: previous, play / pause, next, and the Music app. L / R also skip, B
// closes it. While it is open the controller drives only it.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMusicSheet.hpp"
#include "cards/CardsPages.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <algorithm>
#include <cmath>
#include <random>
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
    m_miniFocus = 2; // play / pause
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
    const bool local = service.song().any;
    // The buttons that opened it must be let go first.
    if (m_time - m_miniOpenAt < 0.15f) {
        m_miniTouchedAt = m_time;
        return;
    }
    // Left alone, it goes away by itself (OmniLaunch-Mod).
    if (home::anyInputHeld(in) || in.isTouching())
        m_miniTouchedAt = m_time;
    else if (m_time - m_miniTouchedAt > 6.f) {
        closeMiniPlayer();
        return;
    }
    // Y: the Music app (it was a sixth button).
    if (in.isDown(B::Y)) {
        m_mini = false;
        m_audio.playSfx(Sfx::ModalShow);
        openMusicSheet();
        return;
    }
    if (in.isDown(B::B) || in.isDown(B::Plus)) {
        closeMiniPlayer();
        return;
    }
    // Controls (OmniLaunch-Mod): 0 shuffle, 1 previous, 2 play / pause,
    // 3 next, 4 repeat; Y opens the Music app.
    auto press = [&](int which) {
        m_miniPressed = which;
        m_miniPressAt = m_time;
        auto& cfg = m_core.config();
        switch (which) {
        case 0:
            m_audio.setShuffle(!m_audio.isShuffle());
            cfg.customBgmShuffle = m_audio.isShuffle();
            break;
        case 1:
            if (local && (!service.hasParked() || service.unpark(m_core.config(), true))) m_audio.previousTrack();
            break;
        case 2:
            if (!local) {
                m_mini = false;
                openMusicSheet(); // nothing of yours playing: choose a song
                return;
            }
            if (service.hasParked()) service.unpark(m_core.config(), true); // where it was
            else if (m_audio.isPaused()) m_audio.resume();
            else m_audio.pause();
            break;
        case 3:
            if (local && (!service.hasParked() || service.unpark(m_core.config(), true))) m_audio.nextTrack();
            break;
        case 4:
            // Off -> the whole list -> this song -> off (as the Music app).
            if (m_audio.isRepeat()) {
                m_audio.setRepeat(false);
                m_audio.setRepeatAll(false);
            } else if (m_audio.isRepeatAll()) {
                m_audio.setRepeatAll(false);
                m_audio.setRepeat(true);
            } else {
                m_audio.setRepeatAll(true);
            }
            cfg.bgmRepeat = m_audio.isRepeat();
            cfg.playerRepeatAll = m_audio.isRepeatAll();
            break;
        case 5:
            m_mini = false;
            openMusicSheet();
            return;
        }
        m_audio.playSfx(Sfx::Navigate);
    };
    const bool l = in.isDown(B::DLeft) || in.isDown(B::LStickL);
    const bool r = in.isDown(B::DRight) || in.isDown(B::LStickR);
    if (l || r) {
        const int next = std::clamp(m_miniFocus + (l ? -1 : 1), 0, 4);
        if (next != m_miniFocus) {
            m_miniFocus = next;
            m_audio.playSfx(Sfx::Navigate);
        }
        return;
    }
    if (in.isDown(B::A)) {
        press(m_miniFocus);
        return;
    }
    // L + R again closes it (the same press that opened it). ZL / ZR change
    // the song without moving the focus. (OmniLaunch-Mod)
    if ((in.isDown(B::L) && in.isHeld(B::R)) || (in.isDown(B::R) && in.isHeld(B::L))) {
        closeMiniPlayer();
        return;
    }
    if (in.isDown(B::ZL)) { press(1); return; }
    if (in.isDown(B::ZR)) { press(3); return; }
    // Everything else stays with the player: nothing moves behind it.
}

void CardsHomeActivity::drawMiniPlayer(nxui::Renderer& ren) {
    if (m_mini && (m_leaving || m_launching || m_lock.isLocked()))
        m_mini = false;
    // Spring with a little overshoot: it drops in and settles.
    const float dt = std::clamp(m_time - m_miniLastT, 0.f, 0.05f);
    m_miniLastT = m_time;
    {
        const float target = m_mini ? 1.f : 0.f;
        const float kK = m_mini ? 190.f : 420.f, kD = m_mini ? 17.f : 34.f; // it leaves quicker than it comes
        m_miniV += ((target - m_miniK) * kK - m_miniV * kD) * dt;
        m_miniK += m_miniV * dt;
        if (!m_mini && m_miniK < 0.03f) {
            m_miniK = 0.f;
            m_miniV = 0.f;
        }
    }
    if (m_miniK <= 0.f && m_musicIdleT <= 0.f)
        return; // the music screen uses the song's cover too
    const float k = m_miniK;               // may overshoot a little past 1
    const float a = std::clamp(k, 0.f, 1.f); // fades

    auto& service = m_core.audioServices();
    const auto song = service.song(); // paused, it is still shown here while the menu music plays
    const bool local = song.any;
    const bool paused = song.paused;
    auto& tr = nxui::I18n::instance();

    // The song's cover: decoded on the pool, uploaded here.
    const std::string& path = song.path;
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
    if (m_miniK <= 0.f)
        return;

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
    // Y: the Music app, a hint in the top right corner, inside the panel
    // (it overflowed at the end of the buttons). The title leaves it room.
    float titleW = tw;
    {
        const std::string g = ui::glyph::button(nxui::Button::Y);
        const std::string label = tr.tr("cards.music_title", "Music");
        const nxui::Vec2 gm = m_fontIcons.measure(g);
        const float hintW = gm.x + 6.f + sf.measure(label).x;
        const float hx = x + W - 24.f - hintW;
        ren.drawText(g, {hx, y + 36.f - gm.y * 0.5f}, &m_fontIcons, dim);
        m_chrome.textMid(ren, sf, label, hx + gm.x + 6.f, y + 36.f, dim);
        titleW = std::max(60.f, hx - 16.f - tx);
    }
    if (local) {
        m_chrome.textMarquee(ren, tf, song.title, tx, y + 36.f, titleW, white);
        m_chrome.textMid(ren, sf, paused ? tr.tr("cards.mini_paused", "Paused") : tr.tr("cards.mini_playing", "Playing"),
                         tx, y + 64.f, dim);
        // Progress.
        const double pos = song.position, dur = song.duration;
        const float p = dur > 0.0 ? static_cast<float>(std::clamp(pos / dur, 0.0, 1.0)) : 0.f;
        const float by = y + 88.f;
        ren.drawRoundedRect({tx, by, tw, 4.f}, {1.f, 1.f, 1.f, 0.16f * a}, 2.f);
        ren.drawRoundedRect({tx, by, std::max(4.f, tw * p), 4.f}, white, 2.f);
        const std::string l = clockText(pos), r = clockText(dur);
        m_chrome.textMid(ren, sf, l, tx, by + 16.f, dim);
        m_chrome.textMid(ren, sf, r, tx + tw - sf.measure(r).x, by + 16.f, dim);
    } else {
        m_chrome.textMarquee(ren, tf, tr.tr("cards.mini_none", "Nothing playing"), tx, y + 40.f, titleW, white);
        m_chrome.textMarquee(ren, sf, tr.tr("cards.mini_pick", "Play opens your music to choose a song"), tx, y + 70.f, tw, dim);
    }

    // Controls: shuffle, previous, play / pause, next, repeat, and the
    // Music app; the focused one has a white ring, a short flash on press.
    const float rowY = y + H - 32.f;
    const float mid = tx + tw * 0.5f - 30.f;
    auto flash = [&](int i) {
        return m_miniPressed == i ? std::max(0.f, 1.f - (m_time - m_miniPressAt) / 0.25f) : 0.f;
    };
    auto button = [&](float cx, float r, int i, bool enabled, bool on = false) {
        const float f = flash(i);
        const bool focus = m_miniFocus == i;
        const nxui::Color fill = on ? CardsChrome::accent((0.45f + 0.25f * f) * a)
                                    : nxui::Color{1.f, 1.f, 1.f, ((focus ? 0.24f : 0.10f) + 0.25f * f) * a * (enabled ? 1.f : 0.5f)};
        ren.drawCircle({cx, rowY}, r + 2.f * f, fill, 32);
        if (focus) {
            const float pulse = 0.75f + 0.25f * std::sin(m_time * 4.f);
            ren.drawRoundedRectOutline({cx - r - 4.f, rowY - r - 4.f, (r + 4.f) * 2.f, (r + 4.f) * 2.f},
                                       CardsChrome::kWhite.withAlpha(pulse * a), r + 4.f, 2.f);
        }
        return CardsChrome::kWhite.withAlpha(a * (enabled ? 1.f : 0.4f));
    };
    {
        const float cx = mid - 124.f; // shuffle
        const nxui::Color ink = button(cx, 16.f, 0, true, m_audio.isShuffle());
        m_chrome.icon(ren, "shuffle", cx, rowY, 18.f, ink);
    }
    {
        const float cx = mid - 62.f; // previous
        const nxui::Color ink = button(cx, 18.f, 1, local);
        ren.drawRect({cx - 8.f, rowY - 7.f, 3.f, 14.f}, ink);
        ren.drawTriangle({cx + 7.f, rowY - 7.f}, {cx + 7.f, rowY + 7.f}, {cx - 5.f, rowY}, ink);
    }
    {
        const float cx = mid; // play / pause
        const nxui::Color ink = button(cx, 22.f, 2, true);
        if (local && !paused) {
            ren.drawRoundedRect({cx - 8.f, rowY - 9.f, 5.f, 18.f}, ink, 1.5f);
            ren.drawRoundedRect({cx + 3.f, rowY - 9.f, 5.f, 18.f}, ink, 1.5f);
        } else {
            ren.drawTriangle({cx - 6.f, rowY - 10.f}, {cx - 6.f, rowY + 10.f}, {cx + 10.f, rowY}, ink);
        }
    }
    {
        const float cx = mid + 62.f; // next
        const nxui::Color ink = button(cx, 18.f, 3, local);
        ren.drawRect({cx + 5.f, rowY - 7.f, 3.f, 14.f}, ink);
        ren.drawTriangle({cx - 7.f, rowY - 7.f}, {cx - 7.f, rowY + 7.f}, {cx + 5.f, rowY}, ink);
    }
    {
        const float cx = mid + 124.f; // repeat (a small 1 for "this song")
        const bool on = m_audio.isRepeat() || m_audio.isRepeatAll();
        const nxui::Color ink = button(cx, 16.f, 4, true, on);
        m_chrome.icon(ren, "repeat", cx, rowY, 18.f, ink);
        if (m_audio.isRepeat()) {
            ren.drawCircle({cx + 12.f, rowY - 12.f}, 7.f, CardsChrome::accent(a), 16);
            m_chrome.textMid(ren, sf, "1", cx + 12.f - sf.measure("1").x * 0.5f, rowY - 12.f, white);
        }
    }
}

} // namespace cards

namespace cards {

// Music screen (OmniLaunch-Mod): with music playing and nothing touched for
// a while, the menu steps aside. The wave fills the bottom; behind it the
// covers of the games drift slowly by, or the screen is plain black. The
// song's cover and name sit on the left.
void CardsHomeActivity::drawMusicScreen(nxui::Renderer& ren) {
    const float t = m_musicIdleT;
    const float a = t * t * (3.f - 2.f * t);
    const int mode = m_core.config().cards.musicScreen;
    // Fully black: nothing of the menu shows through (OmniLaunch-Mod).
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, a});
    // The wave sits low; the song sits above it, the covers above that.
    const float waveH = 130.f;
    const float songY = 432.f; // under the pictures, above the wave
    if (mode == 1) {
        // Two rows of covers drifting in opposite directions: installed
        // games picked at random, each row its own (OmniLaunch-Mod).
        // The pictures: every game cover loaded (all pages) and the tiles of
        // this page, each one once; dealt at random to the two rows, so no
        // row shows the same picture twice (OmniLaunch-Mod).
        // The games' own icons only (OmniLaunch-Mod): no box art, no system
        // apps, no homebrew. The list of titles is shuffled once; their icons
        // are looked up each frame, so ones still loading join as they come
        // and one freed meanwhile is just skipped.
        if (m_idleTex.empty()) {
            std::vector<std::pair<std::uint64_t, int>> pool;
            for (int i = 0; i < m_catalog.count(); ++i) {
                const auto& e = m_catalog.at(i);
                if (e.system || e.isHomebrew || e.needsDownload || pages::isSystemId(e.app.titleId))
                    continue;
                pool.push_back({e.app.titleId, 1});
            }
            std::mt19937 rng(static_cast<unsigned>(m_time * 1000.f) ^ 0x5eedu);
            std::shuffle(pool.begin(), pool.end(), rng);
            // Just as many as fill both rows with no gap and no repeat on
            // screen: 9 a row (tiles 202 px apart, the screen 1280). Chosen
            // once; only these icons are loaded while it is up.
            if (pool.size() > 18) pool.resize(18);
            m_idleTex = std::move(pool);
            m_idleFade.assign(m_idleTex.size(), 0.f);
        }
        std::vector<const nxui::Texture*> rows[2];
        {
            // Each game keeps its place (row and slot) from the start: one
            // still loading leaves its slot empty and fades in there, so
            // nothing jumps from row to row as the icons arrive.
            std::size_t k = 0;
            for (const auto& [id, kind] : m_idleTex) {
                (void)kind;
                const int at = m_catalog.indexOf(id);
                const nxui::Texture* t = at >= 0 && m_catalog.at(at).icon ? m_catalog.at(at).icon.get() : nullptr;
                rows[k++ % 2].push_back(t && t->valid() ? t : nullptr);
            }
        }
        // Square icons in fixed places: one still loading keeps its place empty
        // and fades in there, so the rows never jump. The space after the last
        // one is part of the pattern: the first one does not touch it.
        constexpr float kS = 184.f, kGap = 18.f, kTop = 16.f;
        const float fadeStep = std::clamp(m_time - m_idleDrawAt, 0.f, 0.1f) / 0.45f;
        m_idleDrawAt = m_time;
        m_idleFade.resize(m_idleTex.size(), 0.f);
        for (int row = 0; row < 2; ++row) {
            const std::size_t n = rows[row].size();
            if (n == 0) continue;
            for (std::size_t i = 0; i < n; ++i) {
                float& k = m_idleFade[i * 2 + static_cast<std::size_t>(row)];
                k = rows[row][i] ? std::min(1.f, k + fadeStep) : 0.f;
            }
            const float span = static_cast<float>(n) * (kS + kGap);
            const float y = kTop + static_cast<float>(row) * (kS + kGap);
            const float dir = row == 0 ? -1.f : 1.f;
            float off = std::fmod(m_time * 14.f * dir, span);
            if (off > 0.f) off -= span;
            for (float x = off; x < 1280.f; x += span)
                for (std::size_t i = 0; i < n; ++i) {
                    const float cx = x + static_cast<float>(i) * (kS + kGap);
                    const float k = m_idleFade[i * 2 + static_cast<std::size_t>(row)];
                    if (k > 0.f && cx + kS >= 0.f && cx <= 1280.f)
                        CardsChrome::drawCover(ren, rows[row][i], {cx, y, kS, kS}, 16.f, {1.f, 1.f, 1.f, 0.28f * a * k});
                }
        }
        // A short shade just under the lower row (it barely touches it).
        const float rowsBottom = kTop + 2.f * kS + kGap;
        ren.drawGradientRect({0.f, rowsBottom - 40.f, 1280.f, 56.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, a});
    }
    // Only the wave: no glow band behind it.
    if (m_waveVis > 0.f)
        CardsChrome::drawWave(ren, m_wave, m_wavePeak, AudioManager::kBands, waveH, waveColor(),
                              m_core.config().waveStyle, m_waveVis * a, false);
    // The song: cover and name, left, above the wave.
    const nxui::Color white{1.f, 1.f, 1.f, a};
    const float x = 64.f;
    float tx = x;
    if (m_miniCover && m_miniCover->valid()) {
        CardsChrome::drawCover(ren, m_miniCover.get(), {x, songY, 140.f, 140.f}, 18.f, white);
        tx += 164.f;
    }
    if (!m_status.localSong.empty())
        m_chrome.textMarquee(ren, m_chrome.titleFont(), m_status.localSong, tx, songY + 70.f, 1280.f - tx - 64.f, white);
}

} // namespace cards
