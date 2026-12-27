// The Music app: drawing it (the background, now playing, the library).
#include "cards/CardsMusicSheet.hpp"
#include "cards/CardsMusicLayout.hpp"
#include "cards/CardsScenes.hpp"
#include "cards/SongLibrary.hpp"
#include "core/AudioManager.hpp"
#include "core/Config.hpp"
#include "core/SongInfo.hpp"
#include "home/HomeAudio.hpp"
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

using namespace music;

namespace {
// The colours behind the player (Ronda 78): a 6x6 picture of the cover, each
// cell the average of a wide window around it (so the picture is already
// soft), a little more vivid and never bright enough to fight the text.
constexpr int kBlobN = 6;
nxui::DecodedImage makeBlob(const nxui::DecodedImage& src) {
    nxui::DecodedImage out;
    if (!src.valid())
        return out;
    out.width = out.height = kBlobN;
    out.rgba.assign(static_cast<std::size_t>(kBlobN * kBlobN * 4), 255);
    out.status = nxui::DecodeStatus::Ok;
    const int w = src.width, h = src.height;
    const int rx = std::max(1, static_cast<int>(w * 0.32f)), ry = std::max(1, static_cast<int>(h * 0.32f));
    const int step = std::max(1, std::min(w, h) / 64);
    for (int cy = 0; cy < kBlobN; ++cy)
        for (int cx = 0; cx < kBlobN; ++cx) {
            const int px = static_cast<int>((cx + 0.5f) / kBlobN * w), py = static_cast<int>((cy + 0.5f) / kBlobN * h);
            double sr = 0, sg = 0, sb = 0, sw = 0;
            for (int y = std::max(0, py - ry); y < std::min(h, py + ry); y += step)
                for (int x = std::max(0, px - rx); x < std::min(w, px + rx); x += step) {
                    const std::uint8_t* p = &src.rgba[(static_cast<std::size_t>(y) * w + x) * 4];
                    const float r = p[0] / 255.f, g = p[1] / 255.f, b = p[2] / 255.f;
                    const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
                    const float wgt = 0.2f + (mx - mn) * 1.6f;
                    sr += r * wgt; sg += g * wgt; sb += b * wgt; sw += wgt;
                }
            float r = sw > 0 ? static_cast<float>(sr / sw) : 0.2f;
            float g = sw > 0 ? static_cast<float>(sg / sw) : 0.2f;
            float b = sw > 0 ? static_cast<float>(sb / sw) : 0.25f;
            const float lum = 0.3f * r + 0.59f * g + 0.11f * b;
            r = std::clamp(lum + (r - lum) * 1.45f, 0.f, 1.f);
            g = std::clamp(lum + (g - lum) * 1.45f, 0.f, 1.f);
            b = std::clamp(lum + (b - lum) * 1.45f, 0.f, 1.f);
            const float mx = std::max({r, g, b, 0.001f});
            const float k = std::min(1.f, 0.70f / mx) * 0.88f;
            std::uint8_t* o = &out.rgba[static_cast<std::size_t>(cy * kBlobN + cx) * 4];
            o[0] = static_cast<std::uint8_t>(std::clamp(r * k, 0.f, 1.f) * 255.f);
            o[1] = static_cast<std::uint8_t>(std::clamp(g * k, 0.f, 1.f) * 255.f);
            o[2] = static_cast<std::uint8_t>(std::clamp(b * k, 0.f, 1.f) * 255.f);
            o[3] = 255;
        }
    return out;
}
} // namespace

void CardsMusicSheet::render(nxui::Renderer& ren, CardsChrome& chrome, const home::HomeAudio& service) const {
    if (!m_open)
        return;

    const AudioManager& audio = service.audio;
    const float a = easeOut(m_in);
    const float ring = 0.8f + 0.2f * std::sin(m_time * 5.f);
    const bool local = service.queue != home::HomeAudio::Queue::Home;
    const bool playing = local && audio.isPlaying() && !audio.isPaused();
    const nxui::Color white = CardsChrome::kWhite;
    const nxui::Color muted{1.f, 1.f, 1.f, 0.62f};
    const float dy = 14.f * (1.f - a); // the player settles in from a little below
    auto& tf = chrome.titleFont();
    auto& lf = chrome.labelFont();
    auto& pf = chrome.pillFont();
    auto& sf = chrome.smallFont();
    auto& i18n = nxui::I18n::instance();
    const bool motion = !m_cfg || m_cfg->cards.bgMotion;

    // The song's cover is uploaded here once decoded, with its colours.
    if (m_coverPending && !m_coverUploaded && m_coverJob.valid() &&
        m_coverJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        m_coverUploaded = true;
        if (m_coverPending->valid()) {
            // The cover's colour (OmniLaunch-Mod): an average that leans to
            // the vivid pixels, under the drifting colours.
            const auto& px = m_coverPending->rgba;
            double sr = 0, sg = 0, sb = 0, sw = 0;
            for (std::size_t i = 0; i + 3 < px.size(); i += 4 * 7) {
                const float r = px[i] / 255.f, g = px[i + 1] / 255.f, b = px[i + 2] / 255.f;
                const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
                const float wgt = 0.15f + (mx - mn) * 2.f + mx * 0.3f;
                sr += r * wgt; sg += g * wgt; sb += b * wgt; sw += wgt;
            }
            if (sw > 0.0)
                m_bgTarget = nxui::Color(static_cast<float>(sr / sw), static_cast<float>(sg / sw),
                                         static_cast<float>(sb / sw), 1.f);
            auto tex = std::make_unique<nxui::Texture>();
            if (tex->loadFromDecoded(ren.gpu(), ren, *m_coverPending)) {
                m_cover = std::move(tex);
                m_coverShownAt = m_time;
            }
            const nxui::DecodedImage blob = makeBlob(*m_coverPending);
            auto btex = std::make_unique<nxui::Texture>();
            if (blob.valid() && btex->loadFromDecoded(ren.gpu(), ren, blob)) {
                if (m_blob) {
                    m_blobOld = std::move(m_blob);
                    m_blobOldAt = m_time;
                }
                m_blob = std::move(btex);
                m_blobAt = m_time;
            }
        }
    }
    const float outK = m_coverOld ? 1.f - std::clamp((m_time - m_coverOldAt) / 0.3f, 0.f, 1.f) : 0.f;
    const float inK = m_cover && m_cover->valid()
        ? easeOut(std::clamp((m_time - m_coverShownAt) / 0.35f, 0.f, 1.f)) : 0.f;
    const bool hasCover = m_cover && m_cover->valid();

    // ── Backdrop: the song's colours, drifting slowly (Ronda 78) ──
    if (m_neonK < 1.f) {
        const nxui::Color want = hasCover ? m_bgTarget : nxui::Color(0.16f, 0.18f, 0.24f, 1.f);
        const float e = 0.06f;
        m_bgColor = nxui::Color(m_bgColor.r + (want.r - m_bgColor.r) * e, m_bgColor.g + (want.g - m_bgColor.g) * e,
                                m_bgColor.b + (want.b - m_bgColor.b) * e, 1.f);
        const nxui::Color c = m_bgColor;
        auto shade = [&](float f, float al) { return nxui::Color(c.r * f + 0.02f, c.g * f + 0.02f, c.b * f + 0.03f, al); };
        ren.drawGradientRect(kCard, shade(0.55f, a), shade(0.24f, a));
        const float t = motion ? m_time : 0.f;
        auto layers = [&](const nxui::Texture* tex, float al) {
            if (!tex || !tex->valid() || al <= 0.f) return;
            constexpr float n = static_cast<float>(kBlobN);
            // Two windows into the tiny picture, wandering on slow, different
            // paths; stretched over the screen they read as soft colour.
            const float wA = n - 2.2f, wB = n - 3.f;
            const float ax = 0.5f + (n - 1.f - wA) * (0.5f + 0.5f * std::sin(t * 0.11f));
            const float ay = 0.5f + (n - 1.f - wA) * (0.5f + 0.5f * std::sin(t * 0.083f + 1.3f));
            const float bx = 0.5f + (n - 1.f - wB) * (0.5f + 0.5f * std::sin(t * 0.067f + 2.4f));
            const float by = 0.5f + (n - 1.f - wB) * (0.5f + 0.5f * std::cos(t * 0.091f + 0.7f));
            ren.drawTextureSub(tex, {ax, ay, wA, wA}, kCard, white.withAlpha(al));
            ren.drawTextureSub(tex, {bx, by, wB, wB}, kCard, white.withAlpha(al * 0.5f));
        };
        const float blobIn = std::clamp((m_time - m_blobAt) / 0.8f, 0.f, 1.f);
        const float blobOut = m_blobOld ? 1.f - std::clamp((m_time - m_blobOldAt) / 0.8f, 0.f, 1.f) : 0.f;
        if (m_blobOld && blobOut > 0.f) layers(m_blobOld.get(), a * blobOut);
        if (hasCover) layers(m_blob.get(), a * blobIn);
        // Darker towards the bottom, and more so in the library (the text
        // stays easy to read on any cover).
        ren.drawGradientRect(kCard, {0.f, 0.f, 0.f, (0.16f + 0.22f * m_listK) * a},
                             {0.f, 0.f, 0.f, (0.40f + 0.18f * m_listK) * a});
    }
    // Or a scene (3.0), darker behind the library's lists. From one to another
    // it goes through the dark.
    if (m_neonK > 0.f) {
        scene::draw(ren, m_scene, {m_neonTravel, m_neonTime, std::clamp(m_bass * 1.3f, 0.f, 1.f), m_beat, std::clamp(m_treble * 1.6f, 0.f, 1.f), m_viz}, a * m_neonK);
        if (m_sceneDip > 0.f)
            ren.drawRect(kCard, {0.01f, 0.005f, 0.03f, smooth(m_sceneDip) * a * m_neonK});
        ren.drawRect(kCard, {0.03f, 0.01f, 0.07f, 0.72f * m_listK * a * m_neonK});
    }

    // What plays.
    const auto queueTracks = audio.tracks();
    const int now = audio.currentTrackIndex();
    const std::string nowPath = local ? audio.currentTrackPath() : std::string();
    std::string song = (!local || audio.currentTrackTitle().empty())
        ? i18n.tr("cards.music_stopped", "No music playing") : audio.currentTrackTitle();
    if (local && !nowPath.empty())
        song = titleOf({nowPath, song});
    if (song != m_titleShown) {
        m_titleShown = song;
        m_titleSince = m_time;
    }
    std::string sub = !local ? i18n.tr("cards.music_local_hint", "Choose a song")
        : service.queue == home::HomeAudio::Queue::Themes ? i18n.tr("cards.music_theme_source", "Theme music")
        : artistOf(nowPath) + "  \xe2\x80\x94  " + albumOf(nowPath);
    std::string count;
    if (local && now >= 0 && !queueTracks.empty()) {
        count = i18n.tr("cards.music_song_of", "Song {n} of {total}");
        count = replaceAll(replaceAll(count, "{n}", std::to_string(now + 1)), "{total}", std::to_string(queueTracks.size()));
    }
    const double length = local ? audio.trackDurationSeconds() : 0.0;
    const double at = m_scrub >= 0.0 ? m_scrub : (local ? audio.trackPositionSeconds() : 0.0);
    const float done = length > 0.0 ? std::clamp(static_cast<float>(at / length), 0.f, 1.f) : 0.f;

    const std::string tabNames[kLists] = {
        i18n.tr("cards.music_songs", "Songs"),
        i18n.tr("cards.music_albums", "Albums"),
        i18n.tr("cards.music_artists", "Artists"),
        i18n.tr("cards.music_favs", "Favourites"),
        i18n.tr("cards.music_top", "Most played"),
    };
    auto tabs = [&](float al) {
        // One capsule, the chosen list lit inside it (iOS segmented control);
        // the light glides to a new tab instead of jumping (Ronda 79).
        const nxui::Rect r0 = tabRect(0, dy), r4 = tabRect(kLists - 1, dy);
        const nxui::Rect whole{r0.x, r0.y, r4.right() - r0.x, r0.height};
        ren.drawRoundedRect(whole, {1.f, 1.f, 1.f, 0.10f * al}, whole.height * 0.5f);
        const float sw = r0.width;
        const nxui::Rect lit{r0.x + sw * m_tabPos, r0.y, sw, r0.height};
        ren.drawRoundedRect(lit.shrunk(3.f), {1.f, 1.f, 1.f, 0.88f * al}, (lit.height - 6.f) * 0.5f);
        for (int i = 0; i < kLists; ++i) {
            const nxui::Rect t = tabRect(i, dy);
            // Dark on the light, white elsewhere, blended as the light passes.
            const float on = std::clamp(1.f - std::abs(m_tabPos - static_cast<float>(i)), 0.f, 1.f);
            const nxui::Color ink{1.f - on, 1.f - on, 1.f - on, (0.88f + 0.12f * on) * al};
            const std::string label = chrome.fit(sf, tabNames[i], t.width - 16.f);
            chrome.textMid(ren, sf, label, t.x + (t.width - sf.measure(label).x) * 0.5f, t.y + t.height * 0.5f, ink);
        }
    };
    // Three bars that move with the music, as Apple Music marks the song that plays.
    auto bars = [&](float cx, float cy, float h, float al) {
        for (int b = 0; b < 3; ++b) {
            const float v = playing ? m_viz[4 + b * 9] : 0.12f;
            const float bh = std::max(3.f, h * (0.25f + 0.75f * std::clamp(v, 0.f, 1.f)));
            ren.drawRoundedRect({cx - 9.5f + b * 7.f, cy + h * 0.5f - bh, 4.5f, bh}, white.withAlpha(al), 2.f);
        }
    };

    const float k = m_listK; // 0 now playing, 1 library

    // The two screens barely overlap: the player is gone by the time the
    // library is half in (Ronda 79; drawn together they looked muddled).
    const float playerA = 1.f - smooth(k * 1.4f);
    const float libraryA = smooth((k - 0.15f) / 0.85f);

    // ── Now playing ──
    if (playerA > 0.f) {
        const Player p = playerAt(m_neonK);
        const float al = a * playerA;
        const float lift = -24.f * k; // it steps back as the library comes
        // The cover: full size while it plays, smaller while paused.
        const float sc = 0.84f + 0.16f * m_playK;
        const float side = p.art.width * sc;
        const nxui::Rect cv{p.art.x + (p.art.width - side) * 0.5f + m_artX, p.art.y + (p.art.height - side) * 0.5f + dy + lift, side, side};
        const float artA = al * (1.f - 0.75f * std::clamp(std::abs(m_artX) / p.art.width, 0.f, 1.f)); // fainter away from its place
        // Its shadow: deeper while it plays (the cover "lifts").
        for (int i = 0; i < 4; ++i) {
            const float grow = 6.f + i * 7.f;
            ren.drawRoundedRect({cv.x - grow * 0.5f, cv.y + 10.f + 8.f * m_playK + i * 2.f, cv.width + grow, cv.height + grow * 0.6f},
                                {0.f, 0.f, 0.f, (0.10f + 0.06f * m_playK - i * 0.022f) * artA}, 22.f + i * 4.f);
        }
        const bool coverComing = m_coverOld && m_coverPending && !m_coverUploaded;
        const float tileK = 1.f - (coverComing ? 1.f : std::max(inK, outK));
        if (tileK > 0.f) {
            ren.drawRoundedRect(cv, {0.20f, 0.22f, 0.28f, tileK * artA}, 18.f);
            chrome.icon(ren, "music", cv.x + cv.width * 0.5f, cv.y + cv.height * 0.5f, cv.width * 0.25f,
                        white.withAlpha(0.5f * tileK * artA));
        }
        if (m_coverOld && outK > 0.f)
            CardsChrome::drawCover(ren, m_coverOld.get(),
                                   {cv.x - m_artX + m_artOldX + static_cast<float>(m_artOldDir) * 200.f * easeOut(1.f - outK), cv.y, side, side},
                                   18.f, white.withAlpha(al * outK * (m_artOldDir != 0 ? 0.8f : 1.f)));
        if (m_cover && inK > 0.f)
            CardsChrome::drawCover(ren, m_cover.get(), cv, 18.f, white.withAlpha(artA * inK));

        // Name (bold), artist and album, the place in the list.
        const float y0 = dy + lift;
        drawMarquee(ren, tf, song, p.infoX, p.titleY + y0, p.infoW - 64.f, white.withAlpha(al), m_time - m_titleSince, true);
        // The heart: filled and pink for a favourite; it grows a little when it fills.
        if (local && !nowPath.empty()) {
            const bool fav = isFavorite(nowPath);
            const nxui::Vec2 h{p.heart().x, p.heart().y + y0};
            if (m_zone == 6 && !m_listOpen) {
                ren.drawCircle(h, 24.f, {1.f, 1.f, 1.f, 0.12f * al}, 32);
                ren.drawRoundedRectOutline({h.x - 27.f, h.y - 27.f, 54.f, 54.f}, CardsChrome::accent(ring * al), 27.f, 2.f);
            }
            const float pop = std::clamp((m_time - m_heartPopAt) / 0.32f, 0.f, 1.f);
            const float grow = fav ? 1.f + 0.28f * std::sin(pop * 3.14159f) : 1.f;
            chrome.icon(ren, fav ? "heart_fill" : "heart", h.x, h.y, 30.f * grow,
                        fav ? nxui::Color{1.f, 0.36f, 0.47f, al} : white.withAlpha(0.8f * al));
        }
        chrome.textMarquee(ren, lf, sub, p.infoX, p.artistY + y0, p.infoW, muted.withAlpha(al));
        if (!count.empty())
            chrome.textMid(ren, sf, count, p.infoX, p.countY + y0, white.withAlpha((0.38f + 0.24f * m_neonK) * al));

        // Progress: thin; thicker while chosen or dragged.
        {
            const float h = p.progress.height + 6.f * m_progK;
            const nxui::Rect bar{p.progress.x, p.progress.y + y0 + p.progress.height * 0.5f - h * 0.5f, p.progress.width, h};
            if (m_zone == 4 && !m_listOpen)
                ren.drawRoundedRectOutline(bar.expanded(7.f), CardsChrome::accent(ring * al), h * 0.5f + 7.f, 2.f);
            ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.22f * al}, h * 0.5f);
            if (length > 0.0)
                ren.drawRoundedRect({bar.x, bar.y, std::max(h, bar.width * done), h},
                                    white.withAlpha((0.75f + 0.2f * m_progK) * al), h * 0.5f);
            else if (playing) {
                const float sweep = std::fmod(m_time * 0.25f, 1.f);
                ren.drawRoundedRect({bar.x + (bar.width - 60.f) * sweep, bar.y, 60.f, h}, white.withAlpha(0.6f * al), h * 0.5f);
            }
            const std::string left = fmtTime(at);
            const std::string right = length > 0.0 ? "-" + fmtTime(std::max(0.0, length - at)) : std::string("-:--");
            const float ty = p.progress.y + y0 + 26.f;
            chrome.textMid(ren, sf, left, bar.x, ty, muted.withAlpha(al));
            chrome.textMid(ren, sf, right, bar.right() - sf.measure(right).x, ty, muted.withAlpha(al));
        }

        // Controls: big glyphs without circles; shuffle and repeat small at
        // the ends, on a soft square while on. The chosen one gets a platter.
        const char* glyphs[5] = {"shuffle", "prev", playing ? "pause" : "play", "next", "repeat"};
        for (int i = 0; i < 5; ++i) {
            const nxui::Vec2 b{p.controlX(i), p.controlsY + y0};
            const bool on = (i == 0 && audio.isShuffle()) || (i == 4 && (audio.isRepeat() || audio.isRepeatAll()));
            const float r = p.controlR(i);
            const bool focus = m_zone == 0 && m_col == i && !m_listOpen;
            if (on)
                ren.drawRoundedRect({b.x - 22.f, b.y - 22.f, 44.f, 44.f}, {1.f, 1.f, 1.f, 0.24f * al}, 12.f);
            if (focus) {
                const nxui::Rect ring0{b.x - r, b.y - r, r * 2.f, r * 2.f};
                ren.drawRoundedRect(ring0, {1.f, 1.f, 1.f, 0.12f * al}, r);
                ren.drawRoundedRectOutline(ring0.expanded(3.f), CardsChrome::accent(ring * al), r + 3.f, 2.5f);
            }
            const float size = i == 2 ? 58.f * p.size : (i == 1 || i == 3) ? 42.f * p.size : 26.f;
            const float dim = (i == 1 || i == 3) && !local ? 0.35f : (i == 0 || i == 4) && !on ? 0.6f : 1.f;
            chrome.icon(ren, glyphs[i], b.x, b.y, size, white.withAlpha(dim * al));
            if (i == 4 && audio.isRepeat()) {
                const nxui::Vec2 c{b.x + 15.f, b.y - 15.f};
                ren.drawCircle(c, 8.f, white.withAlpha(al), 20);
                chrome.textMid(ren, sf, "1", c.x - sf.measure("1").x * 0.5f, c.y, nxui::Color{0.f, 0.f, 0.f, al});
            }
        }

        // Volume: a quiet speaker at each end, the bar between.
        {
            const float v = std::clamp(m_cfg ? m_cfg->playerVolume : audio.volume(), 0.f, 1.f);
            const float h = p.volume.height + 6.f * m_volK;
            const nxui::Rect vol{p.volume.x, p.volume.y + y0 + p.volume.height * 0.5f - h * 0.5f, p.volume.width, h};
            if (m_zone == 1 && !m_listOpen)
                ren.drawRoundedRectOutline(vol.expanded(7.f), CardsChrome::accent(ring * al), h * 0.5f + 7.f, 2.f);
            chrome.icon(ren, "speaker", vol.x - 24.f, vol.y + h * 0.5f, 16.f, white.withAlpha(0.55f * al));
            chrome.icon(ren, "speaker", vol.right() + 26.f, vol.y + h * 0.5f, 24.f, white.withAlpha(0.8f * al));
            ren.drawRoundedRect(vol, {1.f, 1.f, 1.f, 0.22f * al}, h * 0.5f);
            ren.drawRoundedRect({vol.x, vol.y, std::max(h, vol.width * v), h}, white.withAlpha((0.75f + 0.2f * m_volK) * al),
                                h * 0.5f);
        }
        // The library: one button at the bottom left.
        {
            const nxui::Rect b{kLibButton.x, kLibButton.y + y0, kLibButton.width, kLibButton.height};
            const bool focus = m_zone == 3 && m_col == 0 && !m_listOpen;
            ren.drawRoundedRect(b, {1.f, 1.f, 1.f, (focus ? 0.20f : 0.12f) * al}, b.height * 0.5f);
            if (focus)
                ren.drawRoundedRectOutline(b.expanded(3.f), CardsChrome::accent(ring * al), b.height * 0.5f + 3.f, 2.f);
            chrome.icon(ren, "playlist", b.x + 30.f, b.y + b.height * 0.5f, 26.f, white.withAlpha(0.95f * al));
            const std::string label = chrome.fit(pf, i18n.tr("cards.music_library", "Library"), b.width - 64.f);
            chrome.textMid(ren, pf, label, b.x + 52.f, b.y + b.height * 0.5f, white.withAlpha(0.95f * al));
            // The background: its light has the colour of the scene.
            const nxui::Rect g{kLookButton.x, kLookButton.y + y0, kLookButton.width, kLookButton.height};
            const bool here = m_zone == 3 && m_col == 1 && !m_listOpen;
            ren.drawRoundedRect(g, {1.f, 1.f, 1.f, (here ? 0.20f : 0.12f) * al}, g.height * 0.5f);
            if (here)
                ren.drawRoundedRectOutline(g.expanded(3.f), CardsChrome::accent(ring * al), g.height * 0.5f + 3.f, 2.f);
            const nxui::Color lit = m_scene == scene::Waves ? nxui::Color{0.80f, 0.50f, 1.f, 1.f}
                                  : m_scene == scene::Record ? nxui::Color{0.40f, 0.90f, 1.f, 1.f} : nxui::Color{1.f, 0.70f, 0.38f, 1.f};
            chrome.icon(ren, "sun", g.x + g.width * 0.5f, g.y + g.height * 0.5f, 26.f,
                        nxui::Color{1.f - (1.f - lit.r) * m_neonK, 1.f - (1.f - lit.g) * m_neonK, 1.f - (1.f - lit.b) * m_neonK, (0.70f + 0.25f * m_neonK) * al});
        }
    }

    // ── Library ──
    if (libraryA > 0.f) {
        const float al = a * libraryA;
        const float slide = 30.f * (1.f - k); // it rises into place
        const auto& tracks = listTracks(service);
        const int items = static_cast<int>(tracks.size());
        const int current = playingRow(service);
        const bool grid = gridShown();
        const bool group = (m_list == List::Albums || m_list == List::Artists) && !m_album.empty();
        tabs(al);
        // A new tab, album or artist: its content fades in from the side it
        // comes from (or rises, the first time).
        const float swapK = easeOut((m_time - m_swapAt) / 0.28f);
        const float swapX = static_cast<float>(m_swapDir) * 40.f * (1.f - swapK);
        const float cal = al * (0.15f + 0.85f * swapK); // the content's alpha
        // The cover of an album or artist: the first of its songs that has one.
        auto groupCover = [&](const std::string& name, float* fade, bool large) -> const nxui::Texture* {
            const auto it = m_groupPaths.find(name);
            if (!m_lib || it == m_groupPaths.end()) return nullptr;
            int tries = 0;
            for (const auto& p : it->second) {
                if (++tries > 4) break;
                const nxui::Texture* tex = m_lib->cover(p, m_time, fade, large);
                if (tex) return tex;
                if (!m_lib->coverSettled(p, large)) return nullptr; // still loading
            }
            return nullptr;
        };
        auto placeholder = [&](const nxui::Rect& r, float radius, float alpha, bool person) {
            ren.drawRoundedRect(r, {0.24f, 0.26f, 0.32f, alpha}, radius);
            chrome.icon(ren, person ? "friends" : "music", r.x + r.width * 0.5f, r.y + r.height * 0.5f, r.width * 0.42f,
                        white.withAlpha(0.45f * alpha));
        };

        {
        // (The content uses its own alpha: it fades in after a change.)
        const float al = cal;
        const float sx = swapX;

        // The big title: the list, or the album / artist that is open.
        {
            const float ty = kHeadY + slide;
            std::string head = group ? m_album : tabNames[static_cast<int>(m_list)];
            float hx = kLibX + sx;
            if (group) {
                ren.drawTriangle({hx + 10.f, ty - 9.f}, {hx + 10.f, ty + 9.f}, {hx + 1.f, ty}, white.withAlpha(0.7f * al));
                hx += 24.f;
            }
            drawMarquee(ren, tf, head, hx, ty, kLibW * 0.62f, white.withAlpha(al), m_time, true);
            std::string right;
            if (m_multiShareK > 0.02f) {
                right = i18n.tr("cards.music_share_many", "Select songs to share") + "  \xc2\xb7  " +
                        std::to_string(m_multiShareSelection.size()) + "  \xc2\xb7  " +
                        i18n.tr("cards.music_share_many_hint", "A: mark · X: send · B: back");
            } else if (group) {
                std::string n = items == 1 ? i18n.tr("cards.music_count_one", "1 song")
                                           : replaceAll(i18n.tr("cards.music_count", "{n} songs"), "{n}", std::to_string(items));
                if (m_list == List::Albums && items > 0)
                    n = artistOf(tracks.front().path) + "  \xc2\xb7  " + n;
                right = n;
            } else if (!grid && items > 0 && m_list != List::Artists) {
                right = i18n.tr("cards.music_list_hint", "Y: options  ·  X: favourite");
            }
            if (!right.empty()) {
                const std::string fitR = chrome.fit(sf, right, kLibW * 0.36f);
                chrome.textMid(ren, sf, fitR, kLibX + sx + kLibW - sf.measure(fitR).x, ty + 2.f,
                               (m_multiShareK > 0.02f ? white : muted).withAlpha(al));
            }
        }

        if (items == 0) {
            const std::string msg = m_list == List::Favorites
                ? i18n.tr("cards.music_favs_empty", "No favourites. Press X on a song to add it.")
                : m_list == List::Top
                ? i18n.tr("cards.music_top_empty", "No songs played yet.")
                : i18n.tr("cards.music_empty_hint", "Copy MP3 files to Prisma HOME/Musica.");
            float ly = kListTop + 40.f + slide;
            for (const auto& line : chrome.wrap(lf, msg, kLibW - 40.f, 3)) {
                chrome.textMid(ren, lf, line, kLibX + sx + (kLibW - lf.measure(line).x) * 0.5f, ly, muted.withAlpha(al));
                ly += 32.f;
            }
        }

        ren.pushClipRect({kLibX - 12.f, kListTop - 6.f, kLibW + 24.f, kListBottom - kListTop + 8.f});
        if (grid) {
            // The chosen tile's ring glides from tile to tile.
            if (m_zone == 2 && items > 0) {
                const nxui::Rect hr{kLibX + sx + m_hlX, kListTop + 6.f + m_hlY - m_listScroll + slide, kTile, kTile};
                ren.drawRoundedRectOutline(hr.expanded(9.f), CardsChrome::accent(ring * al), 16.f, 2.5f);
            }
            for (int i = 0; i < items; ++i) {
                nxui::Rect r = tileRect(i, m_listScroll);
                r.y += slide;
                r.x += sx;
                if (r.y + kTileH < kListTop - 10.f || r.y > kListBottom) continue;
                const auto& t = tracks[static_cast<std::size_t>(i)];
                const bool chosen = m_zone == 2 && m_row == i;
                const nxui::Rect cr = chosen ? r.expanded(5.f) : r;
                float fade = 0.f;
                const nxui::Texture* tex = groupCover(t.title, &fade, true);
                ren.drawRoundedRect({cr.x + 2.f, cr.y + 8.f, cr.width - 4.f, cr.height}, {0.f, 0.f, 0.f, 0.22f * al}, 12.f);
                if (fade < 1.f) placeholder(cr, 10.f, al, false);
                if (tex) CardsChrome::drawCover(ren, tex, cr, 10.f, white.withAlpha(al * fade));
                const auto it = m_groupPaths.find(t.title);
                const bool here = it != m_groupPaths.end() &&
                                  std::find(it->second.begin(), it->second.end(), nowPath) != it->second.end();
                if (here && local) { // the album that plays
                    ren.drawCircle({cr.right() - 22.f, cr.bottom() - 22.f}, 16.f, {0.f, 0.f, 0.f, 0.55f * al}, 24);
                    bars(cr.right() - 22.f, cr.bottom() - 22.f, 14.f, al);
                }
                const float ny = r.bottom() + 22.f;
                if (chosen)
                    drawMarquee(ren, pf, t.title, r.x, ny, r.width, white.withAlpha(al), m_time - m_rowSince);
                else
                    chrome.textMid(ren, pf, chrome.fit(pf, t.title, r.width), r.x, ny, white.withAlpha(0.92f * al));
                if (it != m_groupPaths.end() && !it->second.empty())
                    chrome.textMid(ren, sf, chrome.fit(sf, artistOf(it->second.front()), r.width), r.x, ny + 24.f,
                                   muted.withAlpha(al));
            }
        } else {
            constexpr float kTailW = 120.f; // the heart and the length, in a fixed column
            // The chosen row's light glides from row to row.
            if (m_zone == 2 && items > 0) {
                const nxui::Rect hr{kLibX + sx, kListTop + m_hlY - m_listScroll + slide, kLibW, kRowH - 4.f};
                ren.drawRoundedRect(hr, {1.f, 1.f, 1.f, 0.12f * al}, 12.f);
                ren.drawRoundedRectOutline(hr, m_confirmDelete ? nxui::Color{1.f, 0.4f, 0.35f, ring * al}
                                                               : CardsChrome::accent(ring * al), 12.f, 2.f);
            }
            for (int i = 0; i < items; ++i) {
                nxui::Rect row = rowRect(i, m_listScroll);
                row.y += slide;
                row.x += sx;
                if (row.y + row.height < kListTop - 6.f || row.y > kListBottom) continue;
                const auto& t = tracks[static_cast<std::size_t>(i)];
                const bool groupRow = isAlbumRow(t);
                const bool isCurrent = i == current, chosen = m_zone == 2 && m_row == i;
                const bool shareSelected = m_multiShareK > 0.02f &&
                                           std::find(m_multiShareSelection.begin(), m_multiShareSelection.end(), t.path) !=
                                               m_multiShareSelection.end();
                if (shareSelected)
                    ren.drawRoundedRect(row, {0.24f, 0.58f, 0.92f, 0.16f * m_multiShareK}, 12.f);
                if (i + 1 < items && !chosen && !(m_zone == 2 && m_row == i + 1)) // hairline between rows, from the text on
                    ren.drawRect({row.x + 72.f, row.bottom() + 1.5f, row.width - 84.f, 1.f}, {1.f, 1.f, 1.f, 0.08f * al});
                const float cy = row.y + row.height * 0.5f;
                const nxui::Rect art{row.x + 10.f, cy - 24.f, 48.f, 48.f};
                float fade = 0.f;
                const nxui::Texture* tex = nullptr;
                if (groupRow) {
                    tex = groupCover(t.title, &fade, false);
                    // Artists in a circle, as Apple Music shows them.
                    if (fade < 1.f) placeholder(art, 24.f, al, true);
                    if (tex) CardsChrome::drawCover(ren, tex, art, 24.f, white.withAlpha(al * fade));
                } else {
                    if (m_lib) tex = m_lib->cover(t.path, m_time, &fade);
                    if (fade < 1.f) placeholder(art, 7.f, al, false);
                    if (tex) CardsChrome::drawCover(ren, tex, art, 7.f, white.withAlpha(al * fade));
                    if (isCurrent) { // the song that plays: bars over its cover
                        ren.drawRoundedRect(art, {0.f, 0.f, 0.f, 0.5f * al}, 7.f);
                        bars(art.x + art.width * 0.5f, art.y + art.height * 0.5f, 18.f, al);
                    }
                }
                const float textX = row.x + 72.f;
                const float textW = row.width - 72.f - kTailW - 10.f;
                const std::string name = titleOf(t);
                std::string line2;
                if (groupRow) {
                    const auto it = m_groupPaths.find(t.title);
                    const int n = it != m_groupPaths.end() ? static_cast<int>(it->second.size()) : 0;
                    line2 = n == 1 ? i18n.tr("cards.music_count_one", "1 song")
                                   : replaceAll(i18n.tr("cards.music_count", "{n} songs"), "{n}", std::to_string(n));
                } else if (m_list == List::Artists && group) {
                    line2 = albumOf(t.path);
                } else if (m_list == List::Albums && group) {
                    line2 = artistOf(t.path);
                } else {
                    line2 = artistOf(t.path) + "  \xc2\xb7  " + albumOf(t.path);
                }
                const nxui::Color titleColor = white.withAlpha((isCurrent ? 1.f : 0.94f) * al);
                if (chosen || isCurrent)
                    drawMarquee(ren, pf, name, textX, cy - 11.f, textW, titleColor, m_time - (chosen ? m_rowSince : m_titleSince));
                else
                    chrome.textMid(ren, pf, chrome.fit(pf, name, textW), textX, cy - 11.f, titleColor);
                chrome.textMid(ren, sf, chrome.fit(sf, line2, textW), textX, cy + 13.f, muted.withAlpha(al));

                if (groupRow) {
                    const float rx = row.right() - 22.f;
                    ren.drawTriangle({rx, cy - 7.f}, {rx, cy + 7.f}, {rx + 8.f, cy}, muted.withAlpha(al));
                    continue;
                }
                // Only the heart (Ronda 79): no mark for the menu music and no
                // play counts; those are the menu's business, not the owner's.
                const float tailX = row.right() - kTailW;
                if (isFavorite(t.path))
                    chrome.icon(ren, "heart_small", tailX + 12.f, cy, 16.f, nxui::Color{1.f, 0.36f, 0.47f, al});
                if (shareSelected) {
                    const nxui::Vec2 c{tailX + 40.f, cy};
                    ren.drawCircle(c, 9.f, CardsChrome::accent(al * m_multiShareK), 24);
                    ren.drawTriangle({c.x - 5.f, c.y}, {c.x - 1.f, c.y + 4.f}, {c.x + 6.f, c.y - 5.f},
                                     CardsChrome::kWhite.withAlpha(al * m_multiShareK));
                }
                std::string tail;
                if (m_lib) {
                    const auto e = m_lib->get(t.path);
                    if (e->ready.load(std::memory_order_acquire)) tail = songinfo::label(e->seconds);
                }
                if (!tail.empty())
                    chrome.textMid(ren, sf, tail, row.right() - 16.f - sf.measure(tail).x, cy, muted.withAlpha(al));
            }
        }
        ren.popClipRect();
        }

        // The song that plays, in a compact bar at the bottom (Apple Music's
        // mini player): its cover and name, previous, play / pause, next.
        {
            const nxui::Rect bar{kBar.x, kBar.y + slide, kBar.width, kBar.height};
            ren.drawRoundedRect({bar.x, bar.y + 6.f, bar.width, bar.height}, {0.f, 0.f, 0.f, 0.22f * al}, 22.f);
            ren.drawRoundedRect(bar, {0.10f, 0.11f, 0.14f, 0.86f * al}, 22.f);
            ren.drawRoundedRectOutline(bar, {1.f, 1.f, 1.f, 0.10f * al}, 22.f, 1.f);
            const home::HomeAudio::Song s = service.song();
            const nxui::Rect art{bar.x + 12.f, bar.y + 10.f, 52.f, 52.f};
            float fade = 0.f;
            const nxui::Texture* tex = s.any && m_lib ? m_lib->cover(s.path, m_time, &fade) : nullptr;
            if (fade < 1.f) placeholder(art, 8.f, al, false);
            if (tex) CardsChrome::drawCover(ren, tex, art, 8.f, white.withAlpha(al * fade));
            const float tx = art.right() + 14.f, tw = barButton(1).x - 36.f - tx;
            if (m_zone == 5 && m_col == 0)
                ren.drawRoundedRectOutline({bar.x + 4.f, bar.y + 4.f, tw + (tx - bar.x), bar.height - 8.f},
                                           CardsChrome::accent(ring * al), 18.f, 2.f);
            if (s.any) {
                drawMarquee(ren, pf, titleOf({s.path, s.title}), tx, bar.y + 25.f, tw, white.withAlpha(al), m_time - m_titleSince);
                chrome.textMid(ren, sf, chrome.fit(sf, artistOf(s.path), tw), tx, bar.y + 49.f, muted.withAlpha(al));
                if (s.duration > 0.0) { // a hairline of progress along the bottom edge
                    const float p = static_cast<float>(std::clamp(s.position / s.duration, 0.0, 1.0));
                    const float lx = bar.x + 22.f, lw = bar.width - 44.f;
                    ren.drawRect({lx, bar.bottom() - 3.f, lw, 2.f}, {1.f, 1.f, 1.f, 0.12f * al});
                    ren.drawRect({lx, bar.bottom() - 3.f, lw * p, 2.f}, white.withAlpha(0.7f * al));
                }
            } else {
                chrome.textMid(ren, pf, chrome.fit(pf, i18n.tr("cards.mini_none", "Nothing playing"), tw), tx, bar.y + 25.f,
                               white.withAlpha(0.85f * al));
                chrome.textMid(ren, sf, chrome.fit(sf, i18n.tr("cards.mini_pick", "Choose a song"), tw), tx, bar.y + 49.f,
                               muted.withAlpha(al));
            }
            const bool barPlaying = s.any && !s.paused && playing;
            for (int c = 1; c <= 3; ++c) {
                nxui::Vec2 b = barButton(c);
                b.y += slide;
                if (m_zone == 5 && m_col == c) {
                    ren.drawCircle(b, 26.f, {1.f, 1.f, 1.f, 0.14f * al}, 32);
                    ren.drawRoundedRectOutline({b.x - 29.f, b.y - 29.f, 58.f, 58.f}, CardsChrome::accent(ring * al), 29.f, 2.f);
                }
                const char* g = c == 1 ? "prev" : c == 2 ? (barPlaying ? "pause" : "play") : "next";
                chrome.icon(ren, g, b.x, b.y, c == 2 ? 32.f : 26.f, white.withAlpha((c != 2 && !s.any ? 0.4f : 1.f) * al));
            }
        }

        if (m_trackMenuK > 0.02f && m_row >= 0 && m_row < items &&
            !isAlbumRow(tracks[static_cast<std::size_t>(m_row)])) {
            const float menuK = easeOut(m_trackMenuK);
            const float scale = 0.94f + 0.06f * menuK;
            const float menuW = 380.f * scale, menuH = 292.f * scale;
            const nxui::Rect menu{640.f - menuW * 0.5f, 380.f - menuH * 0.5f + 20.f * (1.f - menuK), menuW, menuH};
            const auto& songPath = tracks[static_cast<std::size_t>(m_row)].path;
            const std::string actions[] = {
                i18n.tr(isFavorite(songPath) ? "cards.music_action_unfavorite" : "cards.music_action_favorite",
                        isFavorite(songPath) ? "Remove from favourites" : "Add to favourites"),
                i18n.tr(isMenuTrack(songPath) ? "cards.music_action_menu_off" : "cards.music_action_menu_on",
                        isMenuTrack(songPath) ? "Stop using as menu music" : "Use as menu music"),
                i18n.tr("cards.music_action_share", "Share this song"),
                i18n.tr("cards.music_action_share_many", "Choose multiple songs"),
                i18n.tr("cards.music_action_delete", "Delete song"),
            };
            ren.drawRect(kCard, {0.f, 0.f, 0.f, 0.35f * al * menuK});
            ren.drawRoundedRect(menu, {0.10f, 0.11f, 0.14f, 0.97f * al * menuK}, 20.f);
            ren.drawRoundedRectOutline(menu, {1.f, 1.f, 1.f, 0.14f * al * menuK}, 20.f, 1.f);
            for (int i = 0; i < 5; ++i) {
                const nxui::Rect item{menu.x + 10.f * scale, menu.y + 8.f * scale + 55.f * scale * i,
                                      menu.width - 20.f * scale, 50.f * scale};
                if (i == m_trackAction)
                    ren.drawRoundedRect(item, CardsChrome::accent(0.23f * al * menuK), 12.f);
                else if (i > 0)
                    ren.drawRect({item.x + 12.f, item.y - 3.f, item.width - 24.f, 1.f}, {1.f, 1.f, 1.f, 0.07f * al * menuK});
                const bool disabled = i == 4 && !home::HomeAudio::isCustomTrack(songPath);
                const nxui::Color ink = disabled ? muted.withAlpha(0.45f * al * menuK)
                                      : i == 4 ? nxui::Color{1.f, 0.42f, 0.42f, al * menuK} : white.withAlpha(al * menuK);
                chrome.textMarquee(ren, sf, actions[i], item.x + 16.f, item.y + item.height * 0.5f, item.width - 32.f, ink);
            }
        }
    }

    // (No button hints: the player reads as Apple Music's, controls only.)

    // A short message (favourite, delete confirmation, …), just above the bottom.
    if (!m_toast.empty()) {
        const float ta = std::clamp(m_toastTime / 0.3f, 0.f, 1.f) * a;
        const float tw = std::min(900.f, sf.measure(m_toast).x + 40.f);
        const nxui::Rect box{640.f - tw * 0.5f, 576.f, tw, 36.f};
        ren.drawRoundedRect(box, {0.f, 0.f, 0.f, 0.72f * ta}, 18.f);
        const std::string text = chrome.fit(sf, m_toast, tw - 30.f);
        chrome.textMid(ren, sf, text, box.x + (tw - sf.measure(text).x) * 0.5f, box.y + 18.f, white.withAlpha(ta));
    }
}

} // namespace cards
