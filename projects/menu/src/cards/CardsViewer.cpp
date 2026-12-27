// OmniLaunch-Mod (Prisma HOME 2.2): looking at one photo or video of the
// Gallery. It grows from its tile to the whole screen and goes back into it,
// with nothing on top: the buttons show with a tap (or A on a photo, Y on
// either) and leave by themselves. The pictures follow the finger from one to
// the next, and the 320-pixel thumbnail stands in until the full one is ready,
// so there is never an empty screen. With the fingers (3.1): two bring it
// closer, two taps too, pulling it down closes it (it comes along, smaller),
// and it lets go with their speed. Below, the row of small ones.
#include "CardsHomeActivity.hpp"
#include "CardsHomeShared.hpp"
#include "video/VideoPlayer.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/ThreadPool.hpp>

#include <algorithm>
#include <cmath>
#include <set>

namespace cards {

namespace {
using B = nxui::Button;
constexpr float kOpenIn = 0.30f, kCloseIn = 0.26f; // seconds
constexpr float kNextGap = 24.f;                   // between one picture and the next
constexpr float kBarFor = 3.f;                     // the buttons leave after this
constexpr float kMostZoom = 4.f;
const nxui::Rect kScreen{0.f, 0.f, 1280.f, 720.f};
const nxui::Rect kBack{32.f, 26.f, 132.f, 42.f};
const nxui::Rect kDelete{1280.f - 32.f - 142.f, 26.f, 142.f, 42.f};
const nxui::Rect kSend{1280.f - 32.f - 142.f * 2.f - 12.f, 26.f, 142.f, 42.f};
const nxui::Rect kSet{1280.f - 32.f - 142.f, 26.f, 142.f, 42.f};
const nxui::Rect kSeek{140.f, 654.f, 1000.f, 6.f}; // where a video goes
constexpr float kStripY = 652.f, kStripW = 74.f, kStripH = 42.f, kStripGap = 6.f; // the small ones below a photo
constexpr float kTapZoom = 2.5f;

float smooth(float k) { return k * k * (3.f - 2.f * k); }

std::string timeLabel(double seconds) {
    const int total = std::max(0, static_cast<int>(seconds));
    char text[24];
    std::snprintf(text, sizeof(text), "%d:%02d", total / 60, total % 60);
    return text;
}

// The whole picture, as big as the screen lets it be.
nxui::Vec2 fitted(const nxui::Texture* tex) {
    if (!tex || tex->width() <= 0 || tex->height() <= 0)
        return {1280.f, 720.f};
    const float w = static_cast<float>(tex->width()), h = static_cast<float>(tex->height());
    // A capture is 16:9 give or take a pixel: the screen exactly.
    if (std::abs(w / h - 16.f / 9.f) < 0.02f)
        return {1280.f, 720.f};
    const float s = std::min(1280.f / w, 720.f / h);
    return {w * s, h * s};
}
} // namespace

bool CardsHomeActivity::viewerCovers() const {
    return m_sharePreviewK >= 1.f && m_viewDropY == 0.f && m_viewDropX == 0.f && m_sharePreviewDrawIndex >= 0 &&
           m_sharePreviewDrawIndex < static_cast<int>(m_shots.size());
}

void CardsHomeActivity::showViewerBar() {
    m_viewBarUntil = m_time + kBarFor;
}

// `step`: from the one next to it (-1/1), sliding; 0 from the grid.
void CardsHomeActivity::openSharePreview(int index, int step) {
    if (index < 0 || index >= static_cast<int>(m_shots.size()))
        return;
    if (step != 0 && m_sharePreview >= 0) {
        m_viewX += static_cast<float>(step);
        m_viewOldTex = std::move(m_sharePreviewTex);
        m_viewOldIndex = m_sharePreview;
    } else {
        resetViewerTouch();
        m_viewOldIndex = -1;
        m_viewBarUntil = 0.f;
        m_viewStrip = static_cast<float>(index);
        closeGalleryPlayer();
    }
    m_sharePreview = index;
    m_sharePreviewDrawIndex = index;
    m_shareFocus = index; // closing it leaves the grid here
    m_shareZoom = 1.f;
    m_viewZoom = 1.f;
    m_sharePanX = m_sharePanY = m_viewPanX = m_viewPanY = 0.f;
    m_viewPanVX = m_viewPanVY = 0.f;
    m_sharePreviewJobIndex = -1;
    m_sharePreviewImg.reset();
    m_sharePreviewTex.reset();
    m_sharePreviewFailed = false;
    m_viewReadyAt = -1.f;
    m_viewOpenedAt = m_time;
    m_viewSettled = false;
    const auto& shot = m_shots[static_cast<std::size_t>(index)];
    if (m_galleryVideoPlayer) // the one it leaves stays still while it slides away
        m_galleryVideoPlayer->setPaused(true);
    if (shot.video) {
        if (step == 0)
            settleViewer();
        return;
    }

    const std::string path = shot.path;
    if (const auto it = m_viewNext.find(path); it != m_viewNext.end()) { // it was being prepared
        m_sharePreviewImg = it->second.img;
        m_sharePreviewJob = std::move(it->second.job);
        m_sharePreviewJobIndex = index;
        m_viewNext.erase(it);
        return;
    }
    m_sharePreviewImg = std::make_shared<nxui::DecodedImage>();
    auto img = m_sharePreviewImg;
    try {
        m_sharePreviewJobIndex = index;
        m_sharePreviewJob = m_core.threadPool().submit([img, path]() {
            *img = nxui::Texture::decodeFile(path, 1600);
        });
    } catch (const std::exception& e) {
        m_sharePreviewFailed = true;
        DebugLog::log("[share] couldn't schedule preview: %s", e.what());
    }
}

// The photos at both sides, decoded beforehand: the next one is there, sharp,
// as it comes in. Only the console's own, which are never big.
void CardsHomeActivity::prepareNeighbours() {
    std::set<std::string> keep;
    for (const int step : {1, -1}) {
        const int i = m_sharePreview + step;
        if (m_sharePreview < 0 || i < 0 || i >= static_cast<int>(m_shots.size())) continue;
        const auto& shot = m_shots[static_cast<std::size_t>(i)];
        if (shot.video || shot.received || shot.audio) continue;
        keep.insert(shot.path);
        if (m_viewNext.count(shot.path)) continue;
        ViewNext next;
        next.img = std::make_shared<nxui::DecodedImage>();
        try {
            next.job = m_core.threadPool().submit([img = next.img, path = shot.path]() { *img = nxui::Texture::decodeFile(path, 1600); });
            m_viewNext.emplace(shot.path, std::move(next));
        } catch (...) {
            break;
        }
    }
    std::erase_if(m_viewNext, [&keep](const auto& e) { return !keep.count(e.first); });
}

void CardsHomeActivity::resetViewerTouch() {
    m_viewHold = Hold::None;
    m_viewX = 0.f;
    m_viewDropX = m_viewDropY = 0.f;
    m_viewPanVX = m_viewPanVY = 0.f;
    m_viewTapAt = -10.f;
    m_viewFingerX.stop();
    m_viewFingerY.stop();
    m_viewOldTex.reset();
}

// The picture is in its place: the video starts, the one it left goes.
void CardsHomeActivity::settleViewer() {
    m_viewSettled = true;
    prepareNeighbours();
    m_viewOldTex.reset();
    m_viewOldIndex = -1;
    if (m_sharePreview < 0 || m_sharePreview >= static_cast<int>(m_shots.size()))
        return;
    const auto& shot = m_shots[static_cast<std::size_t>(m_sharePreview)];
    if (!shot.video) {
        stopGalleryVideo();
        return;
    }
    if (m_galleryVideoPlayer && m_viewPlayerIndex == m_sharePreview) { // back to it before it left
        m_galleryVideoPlayer->setPaused(false);
        return;
    }
    closeGalleryPlayer(); // from one video to the next the music stays paused
    m_viewPlayerIndex = m_sharePreview;
    m_galleryVideoPlayer = std::make_shared<switchu::video::VideoPlayer>();
    if (!m_galleryVideoPlayer->open(shot.path, false, true)) {
        stopGalleryVideo();
        m_sharePreviewFailed = true;
        return;
    }
    if (m_audio.isPlaying() && !m_audio.isPaused()) {
        m_audio.pause();
        m_galleryPausedMusic = true;
    }
    // The player's volume, read here (the sound runs on its own thread).
    const float gain = std::clamp(m_core.config().playerVolume, 0.f, 1.f);
    m_audio.setExternalSource([player = m_galleryVideoPlayer.get(), gain](Sint16* out, int frames) {
        player->mixAudio(out, frames, gain);
    });
}

void CardsHomeActivity::closeSharePreview() {
    m_sharePreview = -1;
    m_sharePreviewJobIndex = -1;
    m_viewHold = Hold::None;
    m_viewNext.clear();
    m_viewBarUntil = 0.f;
    if (m_galleryVideoPlayer) // it goes back into its tile as it is, then it closes
        m_galleryVideoPlayer->setPaused(true);
}

void CardsHomeActivity::updateViewer(float dt) {
    dt = std::min(dt, 0.05f);
    const bool open = m_sharePreview >= 0;
    m_sharePreviewK = std::clamp(m_sharePreviewK + (open ? dt / kOpenIn : -dt / kCloseIn), 0.f, 1.f);
    if (m_sharePreviewDrawIndex < 0)
        return;
    if (m_viewHold == Hold::Row || m_viewX == 0.f)
        m_viewAlone = false;
    if (m_viewHold != Hold::Row && m_time >= m_viewHeldUntil) {
        m_viewX *= std::exp(-dt * (m_viewAlone ? 9.f : 13.f));
        if (std::abs(m_viewX) < 0.002f)
            m_viewX = 0.f;
    }
    if (open && m_viewHold != Hold::Drop) { // let go before it was enough: back to its place
        const float k = std::exp(-dt * 14.f);
        m_viewDropX = std::abs(m_viewDropX) < 0.5f ? 0.f : m_viewDropX * k;
        m_viewDropY = std::abs(m_viewDropY) < 0.5f ? 0.f : m_viewDropY * k;
    }
    // How close and where, together: what is under the fingers (or in the
    // middle) does not move while the rest grows around it.
    if (m_viewHold == Hold::Pinch || m_viewHold == Hold::Pan) {
        m_viewZoom = m_shareZoom;
        m_viewPanX = m_sharePanX;
        m_viewPanY = m_sharePanY;
    } else {
        if (std::hypot(m_viewPanVX, m_viewPanVY) > 20.f) { // it glides after the finger
            m_sharePanX += m_viewPanVX * dt;
            m_sharePanY += m_viewPanVY * dt;
            const float slow = std::exp(-dt / 0.26f);
            m_viewPanVX *= slow;
            m_viewPanVY *= slow;
        }
        const nxui::Vec2 size = fitted(m_sharePreviewTex.get());
        const float mostX = std::max(0.f, (size.x * m_shareZoom - 1280.f) * 0.5f), mostY = std::max(0.f, (size.y * m_shareZoom - 720.f) * 0.5f);
        m_sharePanX = std::clamp(m_sharePanX, -mostX, mostX);
        m_sharePanY = std::clamp(m_sharePanY, -mostY, mostY);
        const float k = 1.f - std::exp(-dt * 16.f);
        m_viewZoom += (m_shareZoom - m_viewZoom) * k;
        m_viewPanX += (m_sharePanX - m_viewPanX) * k;
        m_viewPanY += (m_sharePanY - m_viewPanY) * k;
        if (std::abs(m_shareZoom - m_viewZoom) < 0.002f && std::abs(m_sharePanX - m_viewPanX) + std::abs(m_sharePanY - m_viewPanY) < 0.3f) {
            m_viewZoom = m_shareZoom;
            m_viewPanX = m_sharePanX;
            m_viewPanY = m_sharePanY;
        }
    }
    if (m_viewHold != Hold::Strip)
        m_viewStrip += (static_cast<float>(m_sharePreviewDrawIndex) - m_viewStrip) * (1.f - std::exp(-dt * 12.f));
    const bool ended = m_galleryVideoPlayer && m_viewPlayerIndex == m_sharePreview && m_galleryVideoPlayer->hasEnded();
    const bool bar = open && m_shareStage == 0 && (m_time < m_viewBarUntil || ended || m_sharePickBg != 0);
    m_viewBarK = std::clamp(m_viewBarK + (bar ? dt / 0.18f : -dt / 0.22f), 0.f, 1.f);
    if (open && !m_viewSettled && std::abs(m_viewX) < 0.03f && m_viewHold != Hold::Row && m_viewHold != Hold::Strip)
        settleViewer();
    if (open && m_viewReadyAt < 0.f) {
        const nxui::Texture* frame = m_galleryVideoPlayer && m_viewPlayerIndex == m_sharePreview
            ? m_galleryVideoPlayer->texture() : nullptr;
        if (m_sharePreviewTex || (frame && frame->valid()))
            m_viewReadyAt = m_time;
    }
    if (!open && m_sharePreviewK <= 0.f) { // back in its tile
        m_sharePreviewDrawIndex = -1;
        m_sharePreviewTex.reset();
        resetViewerTouch();
        m_viewNext.clear();
        m_viewOldIndex = -1;
        stopGalleryVideo();
    }
}

void CardsHomeActivity::toggleGalleryVideo() {
    if (!m_galleryVideoPlayer)
        return;
    if (m_galleryVideoPlayer->hasEnded()) { // again from the start
        m_galleryVideoPlayer->setPaused(false);
        m_galleryVideoPlayer->seek(0.0);
        return;
    }
    m_galleryVideoPlayer->setPaused(!m_galleryVideoPlayer->isPaused());
}

void CardsHomeActivity::handleViewerInput() {
    auto& in = app().input();
    const int n = static_cast<int>(m_shots.size());
    if (m_sharePreview < 0 || m_sharePreview >= n) // going back into its tile
        return;
    if (m_time < m_viewHeldUntil) // the deleted one is still leaving
        return;
    const bool video = m_shots[static_cast<std::size_t>(m_sharePreview)].video;
    const bool ready = video && m_galleryVideoPlayer && m_viewPlayerIndex == m_sharePreview;
    const auto browse = [this, n](int step) {
        const int to = std::clamp(m_sharePreview + step, 0, n - 1);
        if (to != m_sharePreview)
            openSharePreview(to, step);
    };
    const auto remove = [this]() {
        requestGalleryDelete();
        if (m_galleryDeleteConfirm)
            m_audio.playSfx(Sfx::ModalShow);
    };
    const auto keepInside = [this](float loose = 0.f) {
        const nxui::Vec2 size = fitted(m_sharePreviewTex.get());
        const float mostX = std::max(0.f, (size.x * m_shareZoom - 1280.f) * 0.5f) + loose;
        const float mostY = std::max(0.f, (size.y * m_shareZoom - 720.f) * 0.5f) + loose;
        m_sharePanX = std::clamp(m_sharePanX, -mostX, mostX);
        m_sharePanY = std::clamp(m_sharePanY, -mostY, mostY);
    };
    const bool strip = !video && m_viewBarK > 0.5f && n > 1;

    if (in.touchDown()) {
        m_shareRing = false; // the grid it goes back to is under the finger too
        m_shareFree = true;
        m_viewStartX = in.touchX();
        m_viewStartY = in.touchY();
        m_sharePanX = m_viewPanX; // it stops where it is
        m_sharePanY = m_viewPanY;
        m_viewPanVX = m_viewPanVY = 0.f;
        m_viewPanFromX = m_sharePanX;
        m_viewPanFromY = m_sharePanY;
        m_viewFingerX.down(m_viewStartX, m_time);
        m_viewFingerY.down(m_viewStartY, m_time);
        // On the line of a video, the finger moves the video; on the small ones, their row.
        m_viewHold = ready && m_viewBarK > 0.5f && std::abs(m_viewStartY - kSeek.y) < 30.f ? Hold::Seek
                   : strip && std::abs(m_viewStartY - kStripY) < 34.f ? Hold::Strip : Hold::Wait;
        if (m_viewHold == Hold::Strip) m_viewPanFromX = m_viewStrip;
    }
    if (in.isTouching() || in.touchUp()) {
        if (m_viewHold == Hold::None) // the touch that opened it
            return;
        const float x = in.touchX(), y = in.touchY();
        const float dx = x - m_viewStartX, dy = y - m_viewStartY;
        float unused = 0.f;
        m_viewFingerX.drag(x, m_time, unused, 0.f); // only to know how fast it goes
        m_viewFingerY.drag(y, m_time, unused, 0.f);
        // Two fingers: what is between them stays between them.
        if (in.isTouching() && in.twoFingers() && !video && (m_viewHold == Hold::Wait || m_viewHold == Hold::Pan || m_viewHold == Hold::Pinch)) {
            const float len = std::max(30.f, std::hypot(in.touch2X() - x, in.touch2Y() - y));
            const float mx = (x + in.touch2X()) * 0.5f, my = (y + in.touch2Y()) * 0.5f;
            if (m_viewHold != Hold::Pinch) {
                m_viewHold = Hold::Pinch;
                m_viewPinchLen = len;
                m_viewPinchZoom = m_shareZoom = m_viewZoom;
                m_viewPinchX = (mx - 640.f - m_sharePanX) / m_shareZoom;
                m_viewPinchY = (my - 360.f - m_sharePanY) / m_shareZoom;
            }
            float zoom = m_viewPinchZoom * len / m_viewPinchLen;
            if (zoom < 1.f) zoom = 1.f - (1.f - zoom) * 0.45f; // past both ends it resists
            if (zoom > kMostZoom) zoom = kMostZoom + (zoom - kMostZoom) * 0.25f;
            m_shareZoom = std::clamp(zoom, 0.7f, kMostZoom + 0.8f);
            m_sharePanX = mx - 640.f - m_viewPinchX * m_shareZoom;
            m_sharePanY = my - 360.f - m_viewPinchY * m_shareZoom;
            return;
        }
        if (m_viewHold == Hold::Pinch) {
            if (in.isTouching() && m_shareZoom > 1.02f) { // one is left: it goes on moving it
                m_viewHold = Hold::Pan;
                m_viewStartX = x;
                m_viewStartY = y;
                m_viewPanFromX = m_sharePanX;
                m_viewPanFromY = m_sharePanY;
            } else {
                m_shareZoom = m_shareZoom < 1.05f ? 1.f : std::min(m_shareZoom, kMostZoom);
                keepInside();
                m_viewHold = Hold::None;
            }
            return;
        }
        if (m_viewHold == Hold::Seek) {
            showViewerBar();
            if (in.touchUp()) {
                m_viewHold = Hold::None;
                if (ready && m_galleryVideoPlayer->duration() > 0.0)
                    m_galleryVideoPlayer->seek(std::clamp((x - kSeek.x) / kSeek.width, 0.f, 1.f) * m_galleryVideoPlayer->duration());
            }
            return;
        }
        if (m_viewHold == Hold::Strip) {
            showViewerBar();
            constexpr float step = kStripW + kStripGap;
            if (std::abs(dx) > 8.f) {
                const float at = std::clamp(m_viewPanFromX - dx / step, 0.f, static_cast<float>(n - 1));
                m_viewStrip = at;
                if (const int to = static_cast<int>(std::lround(at)); to != m_sharePreview) {
                    openSharePreview(to, to > m_sharePreview ? 1 : -1);
                    m_viewX = 0.f; // straight to it, as the finger passes
                    m_viewOldTex.reset();
                }
            } else if (in.touchUp()) { // a tap on one of them
                const int to = std::clamp(static_cast<int>(std::lround(m_viewStrip + (x - 640.f) / step)), 0, n - 1);
                if (to != m_sharePreview) openSharePreview(to, to > m_sharePreview ? 1 : -1);
            }
            if (in.touchUp()) m_viewHold = Hold::None;
            return;
        }
        if (m_viewHold == Hold::Wait && std::hypot(dx, dy) > 12.f) {
            // Which way it goes is decided once; and from here, without a jump.
            m_viewHold = m_shareZoom > 1.f ? Hold::Pan : std::abs(dx) > std::abs(dy) ? Hold::Row : Hold::Drop;
            m_viewStartX = x;
            m_viewStartY = y;
            if (m_viewHold == Hold::Row) m_viewPanFromX = m_viewX;
            if (in.isTouching()) return;
        }
        if (in.isTouching()) {
            if (m_viewHold == Hold::Pan) {
                m_sharePanX = m_viewPanFromX + dx;
                m_sharePanY = m_viewPanFromY + dy;
                keepInside(60.f);
            } else if (m_viewHold == Hold::Row) {
                const float at = m_viewPanFromX + dx / (1280.f + kNextGap);
                const bool none = at > 0.f ? m_sharePreview == 0 : m_sharePreview == n - 1;
                m_viewX = at * (none ? 0.28f : 1.f); // nothing further: it resists
            } else if (m_viewHold == Hold::Drop) {
                m_viewDropX = dx * 0.85f;
                m_viewDropY = dy > 0.f ? dy : dy * 0.35f;
                m_viewBarUntil = 0.f;
            }
            return;
        }
        // Let go.
        const Hold was = m_viewHold;
        m_viewHold = Hold::None;
        m_viewFingerX.up(m_time);
        m_viewFingerY.up(m_time);
        const float vx = -m_viewFingerX.speed(), vy = -m_viewFingerY.speed(); // as the finger went
        m_viewFingerX.stop();
        m_viewFingerY.stop();
        if (was == Hold::Pan) {
            m_viewPanVX = vx;
            m_viewPanVY = vy;
            return;
        }
        if (was == Hold::Row) {
            if (m_viewX < 0.f && (vx < -450.f || (m_viewX < -0.30f && vx < 250.f))) browse(1);
            else if (m_viewX > 0.f && (vx > 450.f || (m_viewX > 0.30f && vx > -250.f))) browse(-1);
            return;
        }
        if (was == Hold::Drop) {
            if (m_viewDropY > 40.f && (vy > 700.f || (m_viewDropY > 130.f && vy > -200.f))) closeSharePreview();
            return;
        }
        if (was != Hold::Wait)
            return;
        if (m_viewBarK > 0.5f) {
            if (kBack.contains(x, y)) { closeSharePreview(); return; }
            if (m_sharePickBg) {
                if (kSet.contains(x, y)) { pickBackground(m_sharePreview); return; }
            } else {
                if ((m_shareAlbumMode ? kSend : kDelete).contains(x, y)) { beginShareSend(m_sharePreview); return; }
                if (m_shareAlbumMode && kDelete.contains(x, y)) { remove(); return; }
            }
            if (ready && std::hypot(x - 640.f, y - 360.f) < 80.f) {
                toggleGalleryVideo();
                showViewerBar();
                return;
            }
        }
        // Two taps in the same place: closer there, or whole again.
        if (!video && m_time - m_viewTapAt < 0.32f && std::hypot(x - m_viewTapX, y - m_viewTapY) < 60.f) {
            m_viewTapAt = -10.f;
            m_viewBarUntil = 0.f;
            if (m_shareZoom > 1.02f) {
                m_shareZoom = 1.f;
                m_sharePanX = m_sharePanY = 0.f;
            } else {
                m_sharePanX = (x - 640.f) * (1.f - kTapZoom);
                m_sharePanY = (y - 360.f) * (1.f - kTapZoom);
                m_shareZoom = kTapZoom;
                keepInside();
            }
            return;
        }
        m_viewTapAt = m_time;
        m_viewTapX = x;
        m_viewTapY = y;
        if (m_time < m_viewBarUntil && m_viewBarK > 0.5f) m_viewBarUntil = 0.f;
        else showViewerBar();
        return;
    }
    if (in.isDown(B::A) || in.isDown(B::Y) || in.isDown(B::X) || in.isDown(B::DLeft) || in.isDown(B::DRight) || in.isDown(B::LStickL) || in.isDown(B::LStickR)) {
        m_shareRing = true;
        m_shareFree = false;
    }

    if (in.isDown(B::B)) { closeSharePreview(); return; }
    if (m_sharePickBg && in.isDown(B::A)) { pickBackground(m_sharePreview); return; }
    if (!m_sharePickBg && in.isDown(B::X)) { beginShareSend(m_sharePreview); return; }
    if (!m_sharePickBg && m_shareAlbumMode && in.isDown(B::Minus)) { remove(); return; }
    if (in.isDown(B::Y) || (!video && in.isDown(B::A))) {
        if (m_time < m_viewBarUntil) m_viewBarUntil = 0.f;
        else showViewerBar();
        return;
    }
    const bool zoomed = m_shareZoom > 1.f;
    if (in.isDown(B::DLeft) || (!zoomed && in.isDown(B::LStickL))) { browse(-1); return; }
    if (in.isDown(B::DRight) || (!zoomed && in.isDown(B::LStickR))) { browse(1); return; }
    if (video) {
        if (!ready) return;
        if (in.isDown(B::A)) {
            toggleGalleryVideo();
            showViewerBar();
        } else if (in.isDown(B::L) || in.isDown(B::R)) {
            m_galleryVideoPlayer->seek(m_galleryVideoPlayer->position() + (in.isDown(B::L) ? -5.0 : 5.0));
            showViewerBar();
        }
        return;
    }
    // A photo: the right stick (or L/R) brings it closer, the left one moves it.
    float closer = std::abs(in.rightStickY()) > 0.2f ? in.rightStickY() : 0.f;
    if (in.isHeld(B::R) || in.isHeld(B::ZR)) closer += 1.f;
    if (in.isHeld(B::L) || in.isHeld(B::ZL)) closer -= 1.f;
    if (closer != 0.f) {
        const float before = m_shareZoom;
        m_shareZoom = std::clamp(m_shareZoom * std::exp(std::clamp(closer, -1.f, 1.f) * 1.7f * m_inputDt), 1.f, kMostZoom);
        if (m_shareZoom < 1.01f && closer < 0.f)
            m_shareZoom = 1.f;
        m_sharePanX *= m_shareZoom / before; // what is in the middle stays there
        m_sharePanY *= m_shareZoom / before;
    }
    if (zoomed) {
        const float lx = in.leftStickX(), ly = in.leftStickY();
        if (std::hypot(lx, ly) > 0.2f) {
            m_sharePanX -= lx * 900.f * m_inputDt;
            m_sharePanY += ly * 900.f * m_inputDt;
        }
    }
    keepInside();
}

// One picture of the row, `x` screens away from the middle.
void CardsHomeActivity::drawViewerItem(nxui::Renderer& ren, int i, float x, float k, float a) {
    if (i < 0 || i >= static_cast<int>(m_shots.size()))
        return;
    const auto& shot = m_shots[static_cast<std::size_t>(i)];
    const bool main = i == m_sharePreviewDrawIndex;
    const auto it = m_shareThumbs.find(i);
    const nxui::Texture* under = it != m_shareThumbs.end() && it->second.tex ? it->second.tex.get() : nullptr;
    const nxui::Texture* pic = nullptr;
    if (shot.video) {
        if (m_galleryVideoPlayer && m_viewPlayerIndex == i)
            pic = m_galleryVideoPlayer->texture();
    } else if (main) {
        pic = m_sharePreviewTex.get();
    } else if (i == m_viewOldIndex) {
        pic = m_viewOldTex.get();
    }
    if (pic && !pic->valid())
        pic = nullptr;
    const float in = !pic ? 0.f : !main ? 1.f : m_viewReadyAt < 0.f ? 0.f : std::clamp((m_time - m_viewReadyAt) / 0.16f, 0.f, 1.f);

    const nxui::Vec2 size = fitted(pic ? pic : under);
    const float zoom = main ? m_viewZoom : 1.f;
    // Pulled down, it gets smaller and goes with the finger.
    const float drop = main ? 1.f - 0.45f * std::clamp(std::abs(m_viewDropY) / 720.f, 0.f, 1.f) : 1.f;
    const nxui::Rect full{640.f - size.x * zoom * drop * 0.5f + (main ? m_viewPanX + m_viewDropX : 0.f),
                          360.f - size.y * zoom * drop * 0.5f + (main ? m_viewPanY + m_viewDropY : 0.f), size.x * zoom * drop, size.y * zoom * drop};
    const nxui::Rect tile = shareTileRect(i, m_shareScroll);
    const auto mix = [k](float from, float to) { return from + (to - from) * k; };
    const nxui::Rect r{mix(tile.x, full.x) + x * (1280.f + kNextGap), mix(tile.y, full.y),
                       mix(tile.width, full.width), mix(tile.height, full.height)};
    if (main) m_viewRect = r;
    const float radius = std::max(10.f * (1.f - k), 60.f * (1.f - drop));
    if (in < 1.f) {
        if (under)
            CardsChrome::drawCover(ren, under, r, radius, {1.f, 1.f, 1.f, a});
        else
            ren.drawRoundedRect(r, {0.14f * (1.f - k), 0.16f * (1.f - k), 0.21f * (1.f - k), a}, radius);
    }
    if (pic && in > 0.f)
        CardsChrome::drawCover(ren, pic, r, radius, {1.f, 1.f, 1.f, in * a});
    if (!main || pic || k < 1.f)
        return;
    auto& t = nxui::I18n::instance();
    if (m_sharePreviewFailed) {
        const std::string why = shot.video ? t.tr("cards.gallery_video_failed", "The video could not be played.")
                                           : t.tr("cards.share_thumb_failed", "Preview unavailable");
        auto& f = m_chrome.labelFont();
        const float w = f.measure(why).x;
        ren.drawRoundedRect({640.f - w * 0.5f - 24.f, 336.f, w + 48.f, 48.f}, {0.f, 0.f, 0.f, 0.6f * a}, 24.f);
        m_chrome.textMid(ren, f, why, 640.f - w * 0.5f, 360.f, CardsChrome::kWhite.withAlpha(a));
    } else if (m_time - m_viewOpenedAt > 0.8f) { // it takes a while: three dots
        const float show = std::min(1.f, (m_time - m_viewOpenedAt - 0.8f) / 0.3f) * a;
        for (int d = 0; d < 3; ++d) {
            const float ph = std::sin(m_time * 4.f - static_cast<float>(d) * 0.8f) * 0.5f + 0.5f;
            ren.drawCircle({620.f + 20.f * static_cast<float>(d), 360.f}, 4.5f + 1.5f * ph,
                           CardsChrome::kWhite.withAlpha((0.3f + 0.6f * ph) * show), 16);
        }
    }
}

void CardsHomeActivity::drawViewer(nxui::Renderer& ren, float a) {
    const int n = static_cast<int>(m_shots.size());
    if (m_sharePreviewDrawIndex < 0 || m_sharePreviewDrawIndex >= n || m_sharePreviewK <= 0.f)
        return;
    const float k = smooth(m_sharePreviewK);
    ren.drawRect(kScreen, {0.f, 0.f, 0.f, k * a * (1.f - 0.85f * std::clamp(std::abs(m_viewDropY) / 420.f, 0.f, 1.f))});
    if (m_viewX != 0.f && !m_viewAlone)
        drawViewerItem(ren, m_sharePreviewDrawIndex + (m_viewX > 0.f ? -1 : 1), m_viewX + (m_viewX > 0.f ? -1.f : 1.f), 1.f, a * k);
    drawViewerItem(ren, m_sharePreviewDrawIndex, m_viewX, k, a);

    const float b = smooth(m_viewBarK) * k * a;
    if (b <= 0.f)
        return;
    auto& t = nxui::I18n::instance();
    auto& sf = m_chrome.smallFont();
    const bool video = m_shots[static_cast<std::size_t>(m_sharePreviewDrawIndex)].video;
    const nxui::Color white = CardsChrome::kWhite.withAlpha(b);
    ren.drawGradientRect({0.f, 0.f, 1280.f, 120.f}, {0.f, 0.f, 0.f, 0.62f * b}, {0.f, 0.f, 0.f, 0.f});
    ren.drawGradientRect({0.f, 590.f, 1280.f, 130.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.7f * b});
    const auto pill = [&](const nxui::Rect& r, const std::string& label) {
        ren.drawRoundedRect(r, {0.10f, 0.11f, 0.14f, 0.72f * b}, r.height * 0.5f);
        ren.drawRoundedRectOutline(r, {1.f, 1.f, 1.f, 0.18f * b}, r.height * 0.5f, 1.f);
        const std::string s = m_chrome.fit(sf, label, r.width - 20.f);
        m_chrome.textMid(ren, sf, s, r.x + (r.width - sf.measure(s).x) * 0.5f, r.y + r.height * 0.5f, white);
    };
    const auto key = [this](const char* k2) { return m_shareRing ? std::string(k2) + ": " : std::string(); }; // only for who uses the buttons
    pill(kBack, key("B") + t.tr("cards.gallery_back", "Back"));
    if (m_sharePickBg) {
        pill(kSet, key("A") + t.tr("cards.gallery_set", "Set"));
    } else {
        pill(m_shareAlbumMode ? kSend : kDelete, key("X") + t.tr("cards.share_send", "Send"));
        if (m_shareAlbumMode)
            pill(kDelete, key("-") + t.tr("cards.gallery_delete", "Delete"));
    }
    { // What it is: its game, and when.
        auto& lf = m_chrome.labelFont();
        const auto& shot = m_shots[static_cast<std::size_t>(m_sharePreviewDrawIndex)];
        std::string when = galleryDate(shot.date);
        if (!shot.received && shot.name.size() > 16 && shot.name[16] == '-')
            when += "  \u00B7  " + shot.name.substr(8, 2) + ":" + shot.name.substr(10, 2);
        const std::string what = shot.game > 1 ? m_chrome.fit(lf, albumGameName(shot.game), 520.f) : std::string();
        if (!what.empty()) m_chrome.textMid(ren, lf, what, 640.f - lf.measure(what).x * 0.5f, 36.f, white);
        m_chrome.textMid(ren, sf, when, 640.f - sf.measure(when).x * 0.5f, what.empty() ? 47.f : 62.f, {1.f, 1.f, 1.f, 0.72f * b});
    }
    std::string hint;
    if (video) {
        if (m_galleryVideoPlayer && m_viewPlayerIndex == m_sharePreviewDrawIndex && !m_sharePreviewFailed) {
            const nxui::Vec2 c{640.f, 360.f};
            ren.drawCircle(c, 46.f, {0.f, 0.f, 0.f, 0.55f * b}, 40);
            if (m_galleryVideoPlayer->isPaused() || m_galleryVideoPlayer->hasEnded()) {
                ren.drawTriangle({c.x - 13.f, c.y - 20.f}, {c.x - 13.f, c.y + 20.f}, {c.x + 21.f, c.y}, white);
            } else {
                ren.drawRoundedRect({c.x - 16.f, c.y - 18.f, 10.f, 36.f}, white, 3.f);
                ren.drawRoundedRect({c.x + 6.f, c.y - 18.f, 10.f, 36.f}, white, 3.f);
            }
            const double whole = m_galleryVideoPlayer->duration();
            if (whole > 0.0) {
                double at = std::clamp(m_galleryVideoPlayer->position(), 0.0, whole);
                if (m_galleryVideoPlayer->hasEnded()) at = whole;
                if (m_viewHold == Hold::Seek) // where the finger is
                    at = std::clamp((app().input().touchX() - kSeek.x) / kSeek.width, 0.f, 1.f) * whole;
                const float f = static_cast<float>(at / whole);
                ren.drawRoundedRect(kSeek, {1.f, 1.f, 1.f, 0.30f * b}, 3.f);
                ren.drawRoundedRect({kSeek.x, kSeek.y, std::max(6.f, kSeek.width * f), kSeek.height}, white, 3.f);
                ren.drawCircle({kSeek.x + kSeek.width * f, kSeek.y + 3.f}, m_viewHold == Hold::Seek ? 11.f : 8.f, white, 24);
                const std::string left = timeLabel(at), right = timeLabel(whole);
                m_chrome.textWords(ren, sf, left, kSeek.x - 18.f - sf.measure(left).x, kSeek.y + 3.f, white);
                m_chrome.textWords(ren, sf, right, kSeek.right() + 18.f, kSeek.y + 3.f, white);
            }
            hint = t.tr("cards.gallery_video_hint", "A: pause  ·  L/R: 5 seconds");
        }
    } else if (n > 1) {
        // The row of small ones, with this one bigger in the middle.
        const int middle = static_cast<int>(m_viewStrip);
        for (int i = std::max(0, middle - 9); i <= std::min(n - 1, middle + 9); ++i) {
            const float off = static_cast<float>(i) - m_viewStrip, near = std::clamp(1.f - std::abs(off), 0.f, 1.f);
            const float w = kStripW * (1.f + 0.22f * near), h = kStripH * (1.f + 0.22f * near);
            const float cx = 640.f + off * (kStripW + kStripGap) + std::clamp(off, -1.f, 1.f) * 10.f;
            const nxui::Rect r{cx - w * 0.5f, kStripY - h * 0.5f, w, h};
            const float edge = std::clamp((620.f - std::abs(cx - 640.f)) / 160.f, 0.f, 1.f) * b;
            ren.drawRoundedRect(r, {0.16f, 0.17f, 0.21f, edge}, 7.f);
            if (const auto it = m_shareThumbs.find(i); it != m_shareThumbs.end() && it->second.tex)
                CardsChrome::drawCover(ren, it->second.tex.get(), r, 7.f, {1.f, 1.f, 1.f, edge * (0.62f + 0.38f * near)});
            if (near > 0.f) ren.drawRoundedRectOutline(r.expanded(1.5f), {1.f, 1.f, 1.f, 0.9f * near * b}, 8.f, 2.f);
        }
    }
    if (!video) {
        hint = !m_shareRing ? std::string() : m_shareZoom > 1.f ? t.tr("cards.gallery_zoom_hint", "Right stick: zoom  ·  Left stick: move")
                                 : t.tr("cards.gallery_photo_hint", "Right stick: zoom");
    }
    if (!hint.empty())
        m_chrome.textMid(ren, sf, hint, 640.f - sf.measure(hint).x * 0.5f, 699.f, {1.f, 1.f, 1.f, 0.7f * b});
}

} // namespace cards
