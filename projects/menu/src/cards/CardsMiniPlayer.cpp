// Mini player (OmniLaunch-Mod): L + R together on the HOME bring up a small
// player. Ronda 78: a bar that rises from the bottom with a soft spring, as
// Apple Music's: the song's cover, name and artist, a hairline of progress.
// Ronda 79: heart, previous, play / pause and next (left / right and A, or
// the finger). ZL / ZR change the song, Y opens the Music app, B closes it.
// While it is open the controller drives only it.

#include "cards/Ps3Background.hpp"
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMusicSheet.hpp"
#include "cards/SongLibrary.hpp"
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

} // namespace

void CardsHomeActivity::openMiniPlayer() {
    if (m_mini)
        return;
    m_mini = true;
    m_miniOpenAt = m_time;
    m_miniPressed = -1;
    m_miniFocus = 2; // play / pause (3 is next)
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::closeMiniPlayer() {
    if (!m_mini)
        return;
    m_mini = false;
    m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::miniPress(int which) {
    auto& service = m_core.audioServices();
    const bool local = service.song().any;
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
    case 6:
        // The song that plays, in or out of the favourites (the same list
        // as the Music app's).
        if (local && !service.song().path.empty()) {
            if (CardsMusicSheet::toggleFavoriteSong(cfg, service.song().path)) {
                m_miniHeartAt = m_time;
                m_audio.playSfx(Sfx::ThemeToggle);
            } else {
                m_audio.playSfx(Sfx::ToggleOff);
            }
            saveConfig("music favourite");
        }
        return;
    }
    m_audio.playSfx(Sfx::Navigate);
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
    // The finger (3.2: with the player open only the buttons were read here,
    // and its own touch was never asked).
    if (handleMiniPlayerTouch())
        return;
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
    // 3 next, 4 repeat, 6 heart; Y opens the Music app.
    auto press = [&](int which) { miniPress(which); };
    const bool l = in.isDown(B::DLeft) || in.isDown(B::LStickL);
    const bool r = in.isDown(B::DRight) || in.isDown(B::LStickR);
    if (l || r) {
        // Left to right: heart, previous, play / pause, next.
        static constexpr int kOrder[4] = {6, 1, 2, 3};
        int at = 2;
        for (int i = 0; i < 4; ++i)
            if (kOrder[i] == m_miniFocus) at = i;
        const int next = kOrder[std::clamp(at + (l ? -1 : 1), local ? 0 : 2, local ? 3 : 2)];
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

// The finger (Ronda 79): a tap on a button presses it, a tap on the song
// opens the Music app, a tap anywhere else closes the player. It used to
// look for the player at the top of the screen, where it no longer is.
bool CardsHomeActivity::handleMiniPlayerTouch() {
    auto& in = app().input();
    if (!in.touchUp() && !in.touchDown() && !in.isTouching())
        return false;
    m_miniTouchedAt = m_time;
    if (!in.touchUp())
        return true; // acts when the finger lifts
    const float x = in.touchX(), y = in.touchY();
    if (m_time - m_miniOpenAt < 0.15f)
        return true;
    if (!m_miniBox.expanded(8.f).contains(x, y)) {
        closeMiniPlayer();
        return true;
    }
    auto& service = m_core.audioServices();
    const bool local = service.song().any;
    static constexpr int kIds[4] = {6, 1, 2, 3};
    const float cy = m_miniBox.y + m_miniBox.height * 0.5f;
    for (int i = local ? 0 : 2; i < 4; ++i)
        if (std::hypot(x - m_miniBtnX[i], y - cy) < 30.f) {
            m_miniFocus = kIds[i];
            miniPress(kIds[i]); // as A on it
            return true;
        }
    if (x < m_miniBtnX[local ? 0 : 2] - 34.f || x > m_miniBtnX[3] + 34.f) { // the song itself, or "Music": the Music app
        m_mini = false;
        m_audio.playSfx(Sfx::ModalShow);
        openMusicSheet();
    }
    return true;
}

void CardsHomeActivity::drawMiniPlayer(nxui::Renderer& ren) {
    if (m_mini && (m_leaving || m_launching || m_lock.isLocked()))
        m_mini = false;
    // A spring that settles without going past its place.
    const float dt = std::clamp(m_time - m_miniLastT, 0.f, 0.05f);
    m_miniLastT = m_time;
    {
        const float target = m_mini ? 1.f : 0.f;
        const float kK = m_mini ? 190.f : 420.f, kD = m_mini ? 27.6f : 41.f; // it leaves quicker than it comes
        m_miniV += ((target - m_miniK) * kK - m_miniV * kD) * dt;
        m_miniK += m_miniV * dt;
        if (!m_mini && m_miniK < 0.03f) {
            m_miniK = 0.f;
            m_miniV = 0.f;
        }
    }
    if (m_miniK <= 0.f && m_musicIdleT <= 0.f)
        return; // the music screen uses the song's cover too
    const float k = m_miniK;               // 0 away, 1 in its place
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
                        *img = decodeCover(bytes.data(), bytes.size(), 256); // smooth, not jagged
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
    ren.drawGradientRect({0.f, 360.f, 1280.f, 360.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.42f * a});

    const float W = 720.f, H = 88.f;
    const float x = 640.f - W * 0.5f;
    const float y = 720.f + 20.f - (H + 20.f + 28.f) * k; // rises from below the screen
    const nxui::Rect box{x, y, W, H};
    // Soft shadow, glass, a thin light edge.
    for (int i = 0; i < 4; ++i)
        ren.drawRoundedRect(box.expanded(4.f + i * 5.f), {0.f, 0.f, 0.f, (0.10f - i * 0.022f) * a}, 26.f + i * 5.f);
    ren.drawRoundedRect(box, {0.09f, 0.10f, 0.13f, 0.94f * a}, 26.f);
    ren.drawRoundedRectOutline(box, {1.f, 1.f, 1.f, 0.10f * a}, 26.f, 1.f);

    m_miniBox = box;
    // Cover at the edge (a soft note when there is none). The library's small
    // cover: the bigger one would look jagged this small (Ronda 79).
    const float cs = 60.f;
    const nxui::Rect cover{x + 14.f, y + (H - cs) * 0.5f, cs, cs};
    float coverIn = 0.f;
    const nxui::Texture* small = local && !path.empty() ? m_songs.cover(path, m_time, &coverIn) : nullptr;
    if (small) {
        ren.drawRoundedRect(cover, {0.16f, 0.18f, 0.24f, a}, 10.f);
        CardsChrome::drawCover(ren, small, cover, 10.f, CardsChrome::kWhite.withAlpha(a * coverIn));
    } else {
        ren.drawRoundedRect(cover, {0.22f, 0.24f, 0.30f, a}, 10.f);
        m_chrome.icon(ren, "music", cover.x + cs * 0.5f, cover.y + cs * 0.5f, cs * 0.45f, CardsChrome::kWhite.withAlpha(0.6f * a));
    }

    auto& tf = m_chrome.pillFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{0.80f, 0.83f, 0.90f, 0.72f * a};
    // Right end: play / pause, next, and a quiet Y Music hint.
    const float rowY = y + H * 0.5f;
    float hintX;
    {
        const std::string g = ui::glyph::button(nxui::Button::Y);
        const std::string label = tr.tr("cards.music_title", "Music");
        const nxui::Vec2 gm = m_fontIcons.measure(g);
        const float hintW = gm.x + 6.f + sf.measure(label).x;
        hintX = x + W - 22.f - hintW;
        ren.drawText(g, {hintX, rowY - gm.y * 0.5f}, &m_fontIcons, dim);
        m_chrome.textMid(ren, sf, label, hintX + gm.x + 6.f, rowY, dim);
    }
    const float nextX = hintX - 44.f, playX = nextX - 60.f, prevX = playX - 60.f, heartX = prevX - 62.f;
    m_miniBtnX[0] = heartX;
    m_miniBtnX[1] = prevX;
    m_miniBtnX[2] = playX;
    m_miniBtnX[3] = nextX;
    const float tx = cover.right() + 16.f, tw = std::max(60.f, (local ? heartX : playX) - 40.f - tx);
    if (local) {
        // The name and artist from the tags when the file has them (Ronda 78).
        std::string title = song.title, artist;
        if (!path.empty()) {
            const auto e = m_songs.get(path);
            if (e->ready.load(std::memory_order_acquire)) {
                if (!e->title.empty()) title = e->title;
                artist = e->artist;
            }
        }
        if (artist.empty())
            artist = paused ? tr.tr("cards.mini_paused", "Paused") : tr.tr("cards.mini_playing", "Playing");
        else if (paused)
            artist = tr.tr("cards.mini_paused", "Paused") + "  \xc2\xb7  " + artist;
        m_chrome.textMarquee(ren, tf, title, tx, rowY - 12.f, tw, white);
        m_chrome.textMarquee(ren, sf, artist, tx, rowY + 13.f, tw, dim);
        // A hairline of progress along the bottom edge.
        const double pos = song.position, dur = song.duration;
        if (dur > 0.0) {
            const float p = static_cast<float>(std::clamp(pos / dur, 0.0, 1.0));
            const float lx = x + 26.f, lw = W - 52.f;
            ren.drawRect({lx, y + H - 4.f, lw, 2.f}, {1.f, 1.f, 1.f, 0.12f * a});
            ren.drawRect({lx, y + H - 4.f, lw * p, 2.f}, CardsChrome::kWhite.withAlpha(0.7f * a));
        }
    } else {
        m_chrome.textMarquee(ren, tf, tr.tr("cards.mini_none", "Nothing playing"), tx, rowY - 12.f, tw, white);
        m_chrome.textMarquee(ren, sf, tr.tr("cards.mini_pick", "Choose a song"), tx, rowY + 13.f, tw, dim);
    }

    // Play / pause and next: glyphs without circles; the chosen one sits on a
    // soft platter with a white ring, a short flash on press.
    auto button = [&](float cx, int i, bool enabled) {
        const float f = m_miniPressed == i ? std::max(0.f, 1.f - (m_time - m_miniPressAt) / 0.25f) : 0.f;
        if (m_miniFocus == i) {
            const float pulse = 0.75f + 0.25f * std::sin(m_time * 4.f);
            ren.drawCircle({cx, rowY}, 25.f + 2.f * f, {1.f, 1.f, 1.f, (0.14f + 0.2f * f) * a}, 32);
            ren.drawRoundedRectOutline({cx - 28.f, rowY - 28.f, 56.f, 56.f}, CardsChrome::kWhite.withAlpha(pulse * a), 28.f, 2.f);
        } else if (f > 0.f) {
            ren.drawCircle({cx, rowY}, 25.f, {1.f, 1.f, 1.f, 0.2f * f * a}, 32);
        }
        return CardsChrome::kWhite.withAlpha(a * (enabled ? 1.f : 0.4f));
    };
    if (local) {
        const bool fav = CardsMusicSheet::favoriteSong(m_core.config(), path);
        const float pop = std::clamp((m_time - m_miniHeartAt) / 0.32f, 0.f, 1.f);
        const float grow = fav ? 1.f + 0.28f * std::sin(pop * 3.14159f) : 1.f;
        const nxui::Color base = button(heartX, 6, true);
        m_chrome.icon(ren, fav ? "heart_fill" : "heart", heartX, rowY, 26.f * grow,
                      fav ? nxui::Color{1.f, 0.36f, 0.47f, base.a} : base.withAlpha(base.a * 0.85f));
    }
    m_chrome.icon(ren, "prev", prevX, rowY, 26.f, button(prevX, 1, local));
    m_chrome.icon(ren, local && !paused ? "pause" : "play", playX, rowY, 32.f, button(playX, 2, true));
    m_chrome.icon(ren, "next", nextX, rowY, 26.f, button(nextX, 3, local));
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
    // Or the waves of the menu, a little darker where the song is (4.5).
    if (mode == 3 && !m_core.config().safeMode() && ps3bg::draw(ren, a, true))
        ren.drawGradientRect({0.f, 340.f, 1280.f, 380.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.45f * a});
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
