// Send captures (OmniLaunch-Mod): the console's screenshots and videos from
// the Album (Nintendo/Album on the micro SD card) to a phone or a computer
// with LocalSend on the same Wi-Fi.
//
// Three steps on one full-screen page: choose the captures (A marks, X
// sends), choose the device (the ones LocalSend announces on the network),
// then the transfer, with its progress, until the other side has them.
// The listing and the thumbnails are made on the pool; the transfer runs on
// its own worker (localsend::sendFiles).

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "localsend/LocalSendSender.hpp"
#include "localsend/LocalSendServer.hpp"
#include "video/VideoPlayer.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>

namespace cards {

namespace {
constexpr const char* kAlbum = "sdmc:/Nintendo/Album";
constexpr int kCols = 4;
constexpr float kTileW = 270.f, kTileH = 152.f, kGap = 18.f;
constexpr float kGridX = (1280.f - (kTileW * kCols + kGap * (kCols - 1))) * 0.5f;
constexpr float kGridTop = 144.f, kGridBottom = 700.f;
constexpr int kMaxThumbs = 40;
const nxui::Rect kSendButton{1280.f - 60.f - 220.f, 40.f, 220.f, 48.f};
const nxui::Rect kAlbumSendButton{1280.f - 46.f - 142.f, 42.f, 142.f, 38.f};
const nxui::Rect kDevicePanel{290.f, 120.f, 700.f, 480.f};

nxui::Rect tileRect(int i, float scroll) {
    const int row = i / kCols, col = i % kCols;
    return {kGridX + static_cast<float>(col) * (kTileW + kGap),
            kGridTop + static_cast<float>(row) * (kTileH + kGap) - scroll, kTileW, kTileH};
}

nxui::Rect albumFilterRect(int i) {
    return {48.f + 132.f * static_cast<float>(i), 96.f, 120.f, 34.f};
}

std::string fileSizeLabel(std::uint64_t size) {
    char text[32];
    if (size >= (1ULL << 30))
        std::snprintf(text, sizeof(text), "%.1f GB", static_cast<double>(size) / (1ULL << 30));
    else if (size >= (1ULL << 20))
        std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(size) / (1ULL << 20));
    else
        std::snprintf(text, sizeof(text), "%.0f KB", static_cast<double>(size) / 1024.0);
    return text;
}

std::string timeLabel(double seconds) {
    const int total = std::max(0, static_cast<int>(seconds));
    char text[24];
    std::snprintf(text, sizeof(text), "%d:%02d", total / 60, total % 60);
    return text;
}

std::string audioMime(const std::string& path) {
    std::string ext = std::filesystem::path(path).extension().string();
    for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext == ".mp3") return "audio/mpeg";
    if (ext == ".m4a") return "audio/mp4";
    if (ext == ".aac") return "audio/aac";
    if (ext == ".ogg" || ext == ".oga") return "audio/ogg";
    if (ext == ".flac") return "audio/flac";
    if (ext == ".wav") return "audio/wav";
    return "application/octet-stream";
}
} // namespace


void CardsHomeActivity::openShare(bool albumMode) {
    if (m_shareOpen)
        return;
    m_shareOpen = true;
    m_shareAlbumMode = albumMode;
    m_shareMusicMode = false;
    m_shareStage = 0;
    m_shareFocus = 0;
    m_sharePreview = -1;
    m_sharePreviewDrawIndex = -1;
    m_sharePreviewJobIndex = -1;
    m_sharePreviewK = 0.f;
    m_shareTouching = false;
    m_shareScroll = 0.f;
    m_shareSel.clear();
    m_shots.clear();
    m_albumShots.clear();
    m_albumFilter = AlbumFilter::All;
    m_shareThumbs.clear();
    m_sharePreviewImg.reset();
    m_sharePreviewTex.reset();
    stopGalleryVideo();
    m_sharePreviewFailed = false;
    m_sharePeerFocus = 0;
    m_shareStartedServer = false;
    m_topZone = false;
    m_panelZone = false;
    // The list of captures, made on the pool (the Album can hold hundreds).
    try {
        m_shotsFound = std::make_shared<std::vector<ShareShot>>();
        auto found = m_shotsFound;
        m_shotList = m_core.threadPool().submit([found]() {
            auto& out = *found;
            std::error_code ec;
            for (auto it = std::filesystem::recursive_directory_iterator(kAlbum, ec);
                 !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
                if (!it->is_regular_file(ec)) continue;
                std::string ext = it->path().extension().string();
                for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (ext != ".jpg" && ext != ".mp4") continue;
                ShareShot s;
                s.path = it->path().string();
                s.name = it->path().filename().string();
                s.video = ext == ".mp4";
                const auto size = it->file_size(ec);
                if (ec)
                    continue;
                s.size = static_cast<std::uint64_t>(size);
                out.push_back(std::move(s));
            }
            // Album names start with the date and time: newest first.
            std::sort(out.begin(), out.end(), [](const ShareShot& a, const ShareShot& b) {
                return a.name != b.name ? a.name > b.name : a.path > b.path;
            });
        });
    } catch (const std::exception& e) {
        DebugLog::log("[share] couldn't schedule Album scan: %s", e.what());
    }
    if (!albumMode)
        startShareDiscovery();
    m_audio.playSfx(Sfx::ModalShow);
    m_waitRelease = true;
}

void CardsHomeActivity::applyAlbumFilter() {
    if (!m_shareAlbumMode)
        return;
    m_shots.clear();
    for (const auto& shot : m_albumShots) {
        if (m_albumFilter == AlbumFilter::All ||
            (m_albumFilter == AlbumFilter::Photos && !shot.video) ||
            (m_albumFilter == AlbumFilter::Videos && shot.video))
            m_shots.push_back(shot);
    }
    m_shareSel.assign(m_shots.size(), 0);
    m_shareFocus = 0;
    m_shareScroll = 0.f;
    m_shareThumbs.clear();
    m_sharePreview = -1;
    m_sharePreviewDrawIndex = -1;
    m_sharePreviewJobIndex = -1;
    m_sharePreviewImg.reset();
    m_sharePreviewTex.reset();
    m_sharePreviewFailed = false;
    stopGalleryVideo();
}

void CardsHomeActivity::stopGalleryVideo() {
    if (m_galleryVideoPlayer) {
        m_galleryVideoPlayer->close();
        m_galleryVideoPlayer.reset();
    }
}

void CardsHomeActivity::openMusicShare(const std::vector<std::string>& paths) {
    if (m_shareOpen)
        return;
    std::vector<ShareShot> songs;
    songs.reserve(paths.size());
    for (const auto& path : paths) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec) || ec) {
            DebugLog::log("[share] music file unavailable: %s", path.c_str());
            continue;
        }
        const auto size = std::filesystem::file_size(path, ec);
        if (ec) {
            DebugLog::log("[share] couldn't read music file size: %s", path.c_str());
            continue;
        }
        ShareShot shot;
        shot.path = path;
        shot.name = std::filesystem::path(path).filename().string();
        shot.audio = true;
        shot.size = static_cast<std::uint64_t>(size);
        songs.push_back(std::move(shot));
    }
    if (songs.empty()) {
        showToast(nxui::I18n::instance().tr("cards.music_share_unavailable",
                                             "The selected song files are unavailable."));
        return;
    }
    m_shareOpen = true;
    m_shareAlbumMode = false;
    m_shareMusicMode = true;
    m_shareStage = 1;
    m_shareFocus = 0;
    m_sharePreview = -1;
    m_sharePreviewDrawIndex = -1;
    m_sharePreviewJobIndex = -1;
    m_shareScroll = 0.f;
    m_sharePreviewK = 0.f;
    m_shareTouching = false;
    m_shareSel.assign(songs.size(), 1);
    m_shots = std::move(songs);
    m_shareThumbs.clear();
    m_sharePreviewImg.reset();
    m_sharePreviewTex.reset();
    m_sharePreviewFailed = false;
    m_sharePeerFocus = 0;
    m_shareStartedServer = false;
    m_topZone = false;
    m_panelZone = false;
    startShareDiscovery();
    m_audio.playSfx(Sfx::ModalShow);
    m_waitRelease = true;
}

void CardsHomeActivity::startShareDiscovery() {
    if (!m_receiver)
        m_receiver = std::make_unique<localsend::Server>();
    if (!m_receiver->running()) {
        m_shareStartedServer = true;
        m_receiver->start(nxui::I18n::instance().tr("cards.receive_alias", "Nintendo Switch"));
    }
    m_receiver->announceNow();
    m_shareAnnounceAt = m_time;
}

void CardsHomeActivity::openSharePreview(int index) {
    if (index < 0 || index >= static_cast<int>(m_shots.size()))
        return;
    m_sharePreview = index;
    m_sharePreviewDrawIndex = index;
    m_sharePreviewJobIndex = -1;
    m_sharePreviewImg.reset();
    m_sharePreviewTex.reset();
    m_sharePreviewFailed = false;
    const auto& shot = m_shots[static_cast<std::size_t>(index)];
    if (shot.video) {
        stopGalleryVideo();
        m_galleryVideoPlayer = std::make_shared<switchu::video::VideoPlayer>();
        if (!m_galleryVideoPlayer->open(shot.path, false, false)) {
            m_galleryVideoPlayer.reset();
            m_sharePreviewFailed = true;
        }
        return;
    }
    stopGalleryVideo();

    m_sharePreviewImg = std::make_shared<nxui::DecodedImage>();
    auto img = m_sharePreviewImg;
    const std::string path = shot.path;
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

void CardsHomeActivity::closeShare() {
    if (!m_shareOpen)
        return;
    if (m_sendJob && !m_sendJob->finished.load())
        m_sendJob->cancel.store(true);
    m_shareOpen = false;
    m_sharePreview = -1;
    stopGalleryVideo();
    if (m_shareStartedServer && m_receiver && !m_core.config().receiveInBackground)
        m_receiver->stop();
    m_shareStartedServer = false;
    m_shareMusicMode = false;
    m_shareAlbumMode = false;
    m_audio.playSfx(Sfx::ModalHide);
    m_waitRelease = true;
}

void CardsHomeActivity::startShareSend(int peerIndex) {
    if (!m_receiver)
        return;
    const auto peers = m_receiver->peers();
    if (peerIndex < 0 || peerIndex >= static_cast<int>(peers.size()))
        return;
    std::vector<localsend::SendFile> files;
    for (std::size_t i = 0; i < m_shots.size(); ++i) {
        if (i >= m_shareSel.size() || !m_shareSel[i]) continue;
        const auto& s = m_shots[i];
        files.push_back({s.path, s.name, s.audio ? audioMime(s.path) : s.video ? "video/mp4" : "image/jpeg", s.size});
    }
    if (files.empty())
        return;
    m_sendJob = std::make_shared<localsend::SendJob>();
    m_sendPeer = peers[static_cast<std::size_t>(peerIndex)].alias;
    auto job = m_sendJob;
    const localsend::Peer peer = peers[static_cast<std::size_t>(peerIndex)];
    const std::string alias = m_receiver->alias(), fp = m_receiver->fingerprint();
    try {
        m_sendFuture = m_core.threadPool().submit([job, peer, files, alias, fp]() {
            try {
                localsend::sendFiles(peer, files, alias, fp, *job);
            } catch (...) {
                job->state.store(localsend::SendJob::State::Failed);
            }
            job->finished.store(true);
        });
    } catch (...) {
        m_sendJob.reset();
        return;
    }
    m_shareStage = 2;
    m_audio.playSfx(Sfx::ModalShow);
}

int CardsHomeActivity::shareSelectedCount() const {
    return static_cast<int>(std::count(m_shareSel.begin(), m_shareSel.end(), 1));
}

void CardsHomeActivity::pollShare() {
    if (m_shotList.valid() && m_shotList.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try { m_shotList.get(); } catch (...) {}
        if (m_shareOpen && !m_shareMusicMode) {
            std::vector<ShareShot> scanned = m_shotsFound ? std::move(*m_shotsFound) : std::vector<ShareShot>{};
            if (m_shareAlbumMode) {
                m_albumShots = std::move(scanned);
                applyAlbumFilter();
            } else {
                m_shots = std::move(scanned);
                m_shareSel.assign(m_shots.size(), 0);
            }
        }
        m_shotsFound.reset();
        if (m_shareOpen && !m_shareMusicMode) {
            DebugLog::log("[share] %zu captures", m_shareAlbumMode ? m_albumShots.size() : m_shots.size());
        }
    }
    if (m_shareOpen && m_sharePreview >= 0 && m_galleryVideoPlayer &&
        m_sharePreview < static_cast<int>(m_shots.size()) &&
        m_shots[static_cast<std::size_t>(m_sharePreview)].video) {
        m_galleryVideoPlayer->tick(app().gpu(), app().renderer());
        if (!m_sharePreviewFailed && !m_galleryVideoPlayer->isOpened() &&
            m_galleryVideoPlayer->failedPath() == m_shots[static_cast<std::size_t>(m_sharePreview)].path) {
            m_sharePreviewFailed = true;
            DebugLog::log("[gallery] video playback failed: %s",
                          m_shots[static_cast<std::size_t>(m_sharePreview)].path.c_str());
        }
    }
    // The transfer, also after the page closed: a notice when it ends.
    if (m_sendJob && m_sendJob->finished.load()) {
        using S = localsend::SendJob::State;
        auto& t = nxui::I18n::instance();
        const S st = m_sendJob->state.load();
        const int n = m_sendJob->files.load();
        if (st == S::Done) {
            showToast(t.tr("cards.share_sent", "Sent to") + " " + m_sendPeer + ": " + std::to_string(n) + " " +
                          (n == 1 ? t.tr("cards.receive_file", "file") : t.tr("cards.receive_files", "files")),
                      "download");
            m_audio.playSfx(Sfx::ConfirmPositive);
        } else if (st == S::Declined) {
            showToast(m_sendPeer + " " + t.tr("cards.share_declined", "declined the files"));
        } else if (st == S::Busy) {
            showToast(m_sendPeer + " " + t.tr("cards.share_busy", "is busy with another transfer"));
        } else if (st != S::Cancelled) {
            std::string why;
            {
                std::lock_guard<std::mutex> lk(m_sendJob->mutex);
                why = m_sendJob->error;
            }
            showToast(t.tr("cards.share_failed", "Could not send") + (why.empty() ? "" : " (" + why + ")"));
        }
        m_sendJob.reset();
        m_status.receiveProgress = -1.f;
        if (m_shareOpen && m_shareStage == 2) {
            if (st == S::Done) {
                if (m_shareMusicMode) {
                    closeShare();
                } else {
                    m_shareSel.assign(m_shots.size(), 0);
                    m_shareStage = 0;
                }
            } else {
                m_shareStage = 1;
            }
        }
    } else if (m_sendJob) {
        const auto total = m_sendJob->total.load();
        m_status.receiveProgress = total > 0 ? static_cast<float>(m_sendJob->done.load()) / static_cast<float>(total) : 0.f;
    }
    if (!m_shareOpen)
        return;
    // Ask the network again now and then while choosing a device.
    if (m_shareStage == 1 && m_receiver && m_time - m_shareAnnounceAt > 3.f) {
        m_shareAnnounceAt = m_time;
        m_receiver->announceNow();
    }
    // Thumbnails: the rows on screen and one more, three decodes at a time.
    const int firstRow = std::max(0, static_cast<int>(m_shareScroll / (kTileH + kGap)) - 1);
    const int first = firstRow * kCols;
    const int last = std::min(static_cast<int>(m_shots.size()) - 1, first + kCols * 6 - 1);
    int running = 0;
    for (auto& [i, th] : m_shareThumbs)
        if (th.job.valid() && th.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) ++running;
    for (auto& [i, th] : m_shareThumbs) {
        if (th.job.valid() && th.job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                th.job.get();
                if (th.img && th.img->valid()) {
                    auto tex = std::make_unique<nxui::Texture>();
                    if (tex->loadFromDecoded(app().gpu(), app().renderer(), *th.img)) {
                        th.tex = std::move(tex);
                        th.at = m_time;
                    } else {
                        th.failed = true;
                    }
                } else {
                    th.failed = true;
                }
            } catch (const std::exception& e) {
                th.failed = true;
                DebugLog::log("[share] thumbnail decode failed: %s", e.what());
            }
            th.img.reset();
        }
    }
    if (m_sharePreviewJob.valid() &&
        m_sharePreviewJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            m_sharePreviewJob.get();
            if (m_sharePreviewJobIndex >= 0 && m_sharePreviewJobIndex == m_sharePreview &&
                m_sharePreviewImg && m_sharePreviewImg->valid()) {
                auto tex = std::make_unique<nxui::Texture>();
                if (tex->loadFromDecoded(app().gpu(), app().renderer(), *m_sharePreviewImg))
                    m_sharePreviewTex = std::move(tex);
                else
                    m_sharePreviewFailed = true;
            } else if (m_sharePreviewJobIndex >= 0 && m_sharePreviewJobIndex == m_sharePreview) {
                m_sharePreviewFailed = true;
            }
        } catch (const std::exception& e) {
            if (m_sharePreviewJobIndex >= 0 && m_sharePreviewJobIndex == m_sharePreview)
                m_sharePreviewFailed = true;
            DebugLog::log("[share] preview decode failed: %s", e.what());
        }
        m_sharePreviewJobIndex = -1;
        m_sharePreviewImg.reset();
    }
    for (int i = first; i <= last && running < 3; ++i) {
        if (m_shots[static_cast<std::size_t>(i)].video || m_shots[static_cast<std::size_t>(i)].audio ||
            m_shareThumbs.count(i)) continue;
        auto& th = m_shareThumbs[i];
        th.img = std::make_shared<nxui::DecodedImage>();
        auto img = th.img;
        const std::string path = m_shots[static_cast<std::size_t>(i)].path;
        try {
            th.job = m_core.threadPool().submit([img, path]() { *img = nxui::Texture::decodeFile(path, 320); });
            ++running;
        } catch (...) {
            th.failed = true;
        }
    }
    // Keep only the thumbnails near the view.
    if (static_cast<int>(m_shareThumbs.size()) > kMaxThumbs) {
        for (auto it = m_shareThumbs.begin(); it != m_shareThumbs.end();) {
            const bool busy = it->second.job.valid() &&
                              it->second.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
            if (!busy && (it->first < first - kCols * 2 || it->first > last + kCols * 2))
                it = m_shareThumbs.erase(it);
            else
                ++it;
        }
    }
}

void CardsHomeActivity::handleShareInput() {
    auto& in = app().input();
    using B = nxui::Button;
    const int n = static_cast<int>(m_shots.size());
    auto& t = nxui::I18n::instance();
    // Touch.
    if (m_sharePreview >= 0 && in.touchDown()) {
        m_shareTouchStartX = in.touchX();
        m_shareTouchStartY = in.touchY();
        m_shareTouching = true;
    }
    if (in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        if (m_sharePreview >= 0 || m_sharePreviewK > 0.02f) {
            if (m_sharePreview >= 0 && m_shareTouching) {
                const float dx = x - m_shareTouchStartX;
                if (dx < -70.f)
                    openSharePreview(std::min(n - 1, m_sharePreview + 1));
                else if (dx > 70.f)
                    openSharePreview(std::max(0, m_sharePreview - 1));
                else if (m_shots[static_cast<std::size_t>(m_sharePreview)].video && m_galleryVideoPlayer) {
                    if (y >= 602.f && y <= 628.f && m_galleryVideoPlayer->duration() > 0.0) {
                        const double ratio = std::clamp((x - 190.f) / 900.f, 0.f, 1.f);
                        m_galleryVideoPlayer->seek(ratio * m_galleryVideoPlayer->duration());
                    } else if (m_shareTouchStartY > 240.f && m_shareTouchStartY < 480.f &&
                               std::abs(y - m_shareTouchStartY) < 70.f) {
                        m_galleryVideoPlayer->setPaused(!m_galleryVideoPlayer->isPaused());
                    }
                }
            }
            m_shareTouching = false;
            return;
        }
        if (m_shareStage == 0) {
            if (m_shareAlbumMode) {
                for (int i = 0; i < 3; ++i) {
                    if (!albumFilterRect(i).contains(x, y))
                        continue;
                    const AlbumFilter filter = static_cast<AlbumFilter>(i);
                    if (filter != m_albumFilter) {
                        m_albumFilter = filter;
                        applyAlbumFilter();
                        m_audio.playSfx(Sfx::Navigate);
                    }
                    return;
                }
            }
            const nxui::Rect sendButton = m_shareAlbumMode ? kAlbumSendButton : kSendButton;
            if (sendButton.contains(x, y)) {
                if (shareSelectedCount() == 0 && m_shareFocus < n) m_shareSel[static_cast<std::size_t>(m_shareFocus)] = 1;
                if (shareSelectedCount() > 0) {
                    startShareDiscovery();
                    m_shareStage = 1;
                    m_sharePeerFocus = 0;
                    m_audio.playSfx(Sfx::Navigate);
                }
                return;
            }
            for (int i = 0; i < n; ++i) {
                const nxui::Rect r = tileRect(i, m_shareScroll);
                if (r.y > kGridBottom) break;
                if (r.bottom() >= kGridTop && r.contains(x, y)) {
                    m_shareFocus = i;
                    m_shareSel[static_cast<std::size_t>(i)] ^= 1;
                    m_audio.playSfx(Sfx::Navigate);
                    return;
                }
            }
        } else if (m_shareStage == 1 && m_receiver) {
            const auto peers = m_receiver->peers();
            for (int i = 0; i < static_cast<int>(peers.size()); ++i) {
                const nxui::Rect r{kDevicePanel.x + 30.f, kDevicePanel.y + 96.f + 74.f * i, kDevicePanel.width - 60.f, 64.f};
                if (r.contains(x, y)) { startShareSend(i); return; }
            }
            if (!kDevicePanel.contains(x, y)) { m_shareStage = 0; return; }
        }
        return;
    }
    if (m_sharePreview >= 0 || m_sharePreviewK > 0.02f) {
        if (m_sharePreview < 0)
            return;
        if (in.isDown(B::B)) {
            m_sharePreview = -1;
            m_sharePreviewJobIndex = -1;
            m_shareTouching = false;
            stopGalleryVideo();
        } else if (m_shots[static_cast<std::size_t>(m_sharePreview)].video &&
                   m_galleryVideoPlayer && in.isDown(B::A)) {
            m_galleryVideoPlayer->setPaused(!m_galleryVideoPlayer->isPaused());
        } else if (m_shots[static_cast<std::size_t>(m_sharePreview)].video &&
                   m_galleryVideoPlayer && (in.isDown(B::L) || in.isDown(B::R))) {
            const double step = in.isDown(B::L) ? -5.0 : 5.0;
            m_galleryVideoPlayer->seek(m_galleryVideoPlayer->position() + step);
        } else if (in.isDown(B::DLeft) || in.isDown(B::LStickL)) {
            const int previous = std::max(0, m_sharePreview - 1);
            if (previous != m_sharePreview)
                openSharePreview(previous);
        } else if (in.isDown(B::DRight) || in.isDown(B::LStickR)) {
            const int next = std::min(n - 1, m_sharePreview + 1);
            if (next != m_sharePreview)
                openSharePreview(next);
        }
        return;
    }
    if (m_shareStage == 2) {
        if (in.isDown(B::B) && m_sendJob) { // stop sending
            m_sendJob->cancel.store(true);
            m_audio.playSfx(Sfx::ModalHide);
        }
        return;
    }
    if (m_shareStage == 1) {
        const int peers = m_receiver ? static_cast<int>(m_receiver->peers().size()) : 0;
        if (in.isDown(B::B)) { m_shareStage = 0; m_audio.playSfx(Sfx::ModalHide); return; }
        if ((in.isDown(B::DUp) || in.isDown(B::LStickU)) && m_sharePeerFocus > 0) { --m_sharePeerFocus; m_audio.playSfx(Sfx::Navigate); }
        if ((in.isDown(B::DDown) || in.isDown(B::LStickD)) && m_sharePeerFocus + 1 < peers) { ++m_sharePeerFocus; m_audio.playSfx(Sfx::Navigate); }
        if (in.isDown(B::A) && peers > 0) startShareSend(std::min(m_sharePeerFocus, peers - 1));
        return;
    }
    // Choosing captures.
    if (in.isDown(B::B)) { closeShare(); return; }
    if (m_shareAlbumMode && (in.isDown(B::L) || in.isDown(B::R))) {
        int filter = static_cast<int>(m_albumFilter) + (in.isDown(B::L) ? 2 : 1);
        m_albumFilter = static_cast<AlbumFilter>(filter % 3);
        applyAlbumFilter();
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    if (n == 0) return;
    int f = m_shareFocus;
    if (in.isDown(B::DLeft) || in.isDown(B::LStickL)) f -= 1;
    if (in.isDown(B::DRight) || in.isDown(B::LStickR)) f += 1;
    if (in.isDown(B::DUp) || in.isDown(B::LStickU)) f -= kCols;
    if (in.isDown(B::DDown) || in.isDown(B::LStickD)) f += kCols;
    f = std::clamp(f, 0, n - 1);
    if (f != m_shareFocus) { m_shareFocus = f; m_audio.playSfx(Sfx::Navigate); }
    if (in.isDown(B::A)) {
        m_shareSel[static_cast<std::size_t>(m_shareFocus)] ^= 1;
        m_audio.playSfx(m_shareSel[static_cast<std::size_t>(m_shareFocus)] ? Sfx::ThemeToggle : Sfx::ToggleOff);
    }
    if (in.isDown(B::Y) && !m_shots[static_cast<std::size_t>(m_shareFocus)].audio)
        openSharePreview(m_shareFocus);
    if (in.isDown(B::X) || in.isDown(B::Plus)) {
        if (shareSelectedCount() == 0) m_shareSel[static_cast<std::size_t>(m_shareFocus)] = 1; // the focused one
        startShareDiscovery();
        m_shareStage = 1;
        m_sharePeerFocus = 0;
        m_audio.playSfx(Sfx::ModalShow);
        if (!m_receiver || !m_receiver->running())
            showToast(t.tr("cards.receive_no_wifi", "Connect to a Wi-Fi network to receive files."));
    }
}

void CardsHomeActivity::drawShare(nxui::Renderer& ren) {
    const float a = motion::step(m_shareK, m_shareOpen);
    if (a <= 0.f)
        return;
    const float previewWant = m_sharePreview >= 0 ? 1.f : 0.f;
    m_sharePreviewK += (previewWant - m_sharePreviewK) * 0.28f;
    if (std::abs(previewWant - m_sharePreviewK) < 0.002f)
        m_sharePreviewK = previewWant;
    if (m_sharePreviewK == 0.f && m_sharePreview < 0) {
        m_sharePreviewDrawIndex = -1;
        m_sharePreviewTex.reset();
    }
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{1.f, 1.f, 1.f, 0.62f * a};
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.02f, 0.03f, 0.05f, 0.97f * a});

    // Header: title, how many, and the Send button.
    const int n = static_cast<int>(m_shots.size());
    const int sel = shareSelectedCount();
    const std::string title = m_shareMusicMode ? t.tr("cards.music_share_title", "Share songs")
                            : m_shareAlbumMode ? t.tr("cards.tile_album", "Album")
                                               : t.tr("cards.share_title", "Send captures");
    m_chrome.textMid(ren, tf, title, 60.f, 64.f, white);
    {
        std::string sub = !m_shareMusicMode && m_shotList.valid() ? t.tr("cards.share_loading", "Looking in the Album...")
                        : n == 0 && m_shareAlbumMode && !m_albumShots.empty()
                              ? t.tr("cards.gallery_empty_filter", "No items in this filter")
                        : n == 0 ? t.tr("cards.share_empty", "No captures in the Album yet")
                        : sel > 0 ? std::to_string(sel) + " " + t.tr("cards.share_chosen", "chosen")
                                  : t.tr("cards.share_pick", "A: choose  ·  Y: view  ·  X: send");
        m_chrome.textMid(ren, sf, sub, 62.f + tf.measure(title).x + 22.f, 66.f, dim);
    }
    if (m_shareAlbumMode) {
        int photos = 0, videos = 0;
        for (const auto& shot : m_albumShots)
            shot.video ? ++videos : ++photos;
        const int counts[] = {photos + videos, photos, videos};
        const char* keys[] = {"cards.gallery_filter_all", "cards.gallery_filter_photos",
                              "cards.gallery_filter_videos"};
        const char* fallbacks[] = {"All", "Photos", "Videos"};
        for (int i = 0; i < 3; ++i) {
            const nxui::Rect chip = albumFilterRect(i);
            const bool active = static_cast<int>(m_albumFilter) == i;
            ren.drawRoundedRect(chip, active ? CardsChrome::accent(0.82f * a)
                                             : nxui::Color{1.f, 1.f, 1.f, 0.07f * a}, 17.f);
            if (active)
                ren.drawRoundedRectOutline(chip, CardsChrome::kWhite.withAlpha(0.32f * a), 17.f, 1.f);
            const std::string label = t.tr(keys[i], fallbacks[i]) + "  " + std::to_string(counts[i]);
            m_chrome.textMid(ren, sf, label, chip.x + chip.width * 0.5f, chip.y + chip.height * 0.5f,
                             white.withAlpha(active ? 1.f : 0.78f));
        }
        m_chrome.textMid(ren, sf, t.tr("cards.gallery_filter_hint", "L/R: filter"),
                         600.f, 113.f, dim);
    }
    {
        const nxui::Rect b = m_shareAlbumMode ? kAlbumSendButton : kSendButton;
        const bool can = sel > 0 || n > 0;
        const nxui::Color button = m_shareAlbumMode
            ? nxui::Color{1.f, 1.f, 1.f, (can ? 0.13f : 0.06f) * a}
            : (can ? CardsChrome::accent(0.9f * a) : nxui::Color{1.f, 1.f, 1.f, 0.10f * a});
        ren.drawRoundedRect(b, button, b.height * 0.5f);
        if (m_shareAlbumMode)
            ren.drawRoundedRectOutline(b, {1.f, 1.f, 1.f, 0.16f * a}, b.height * 0.5f, 1.f);
        const std::string label = t.tr("cards.share_send", "Send") + (sel > 0 ? " (" + std::to_string(sel) + ")" : "");
        m_chrome.textMid(ren, m_shareAlbumMode ? sf : lf, label,
                         b.x + (b.width - (m_shareAlbumMode ? sf : lf).measure(label).x) * 0.5f,
                         b.y + b.height * 0.5f, white);
    }

    // The grid, keeping the focused row in view.
    {
        const int row = m_shareFocus / kCols;
        const float rowY = static_cast<float>(row) * (kTileH + kGap);
        float want = m_shareScroll;
        if (rowY - want < 0.f) want = rowY;
        if (rowY + kTileH - want > kGridBottom - kGridTop) want = rowY + kTileH - (kGridBottom - kGridTop);
        m_shareScroll += (want - m_shareScroll) * 0.25f;
    }
    ren.pushClipRect({0.f, kGridTop - 8.f, 1280.f, kGridBottom - kGridTop + 20.f});
    const float ring = 0.75f + 0.25f * std::sin(m_time * 4.f);
    for (int i = 0; i < n; ++i) {
        const nxui::Rect r = tileRect(i, m_shareScroll);
        if (r.bottom() < kGridTop - 10.f) continue;
        if (r.y > kGridBottom + 10.f) break;
        const auto& s = m_shots[static_cast<std::size_t>(i)];
        ren.drawRoundedRect(r, {0.14f, 0.16f, 0.21f, a}, 12.f);
        auto it = m_shareThumbs.find(i);
        if (s.audio) {
            m_chrome.icon(ren, "music", r.x + r.width * 0.5f, r.y + r.height * 0.42f, 38.f,
                          CardsChrome::kWhite.withAlpha(a * 0.9f));
            const std::string name = m_chrome.fit(sf, s.name, r.width - 24.f);
            m_chrome.textMid(ren, sf, name, r.x + r.width * 0.5f, r.bottom() - 20.f, white);
        } else if (s.video) {
            const std::string name = m_chrome.fit(sf, s.name, r.width - 24.f);
            m_chrome.textMid(ren, sf, name, r.x + r.width * 0.5f, r.bottom() - 23.f, white);
            m_chrome.textMid(ren, sf, fileSizeLabel(s.size), r.x + r.width * 0.5f,
                             r.bottom() - 7.f, dim);
        } else if (it != m_shareThumbs.end() && it->second.tex) {
            const float in = std::clamp((m_time - it->second.at) / 0.2f, 0.f, 1.f);
            CardsChrome::drawCover(ren, it->second.tex.get(), r, 12.f, CardsChrome::kWhite.withAlpha(a * in));
        } else if (!s.video) {
            const std::string label = it != m_shareThumbs.end() && it->second.failed
                ? t.tr("cards.share_thumb_failed", "Preview unavailable")
                : t.tr("cards.share_thumb_loading", "Loading preview...");
            m_chrome.textMid(ren, sf, label, r.x + r.width * 0.5f, r.bottom() - 18.f, dim);
        }
        if (s.video) { // a play mark for videos
            const nxui::Vec2 c{r.x + r.width * 0.5f, r.y + r.height * 0.5f};
            ren.drawCircle(c, 24.f, {0.f, 0.f, 0.f, 0.5f * a}, 32);
            ren.drawTriangle({c.x - 8.f, c.y - 12.f}, {c.x - 8.f, c.y + 12.f}, {c.x + 13.f, c.y}, white);
        }
        const bool chosen = i < static_cast<int>(m_shareSel.size()) && m_shareSel[static_cast<std::size_t>(i)];
        if (chosen) {
            ren.drawRoundedRect(r, {0.f, 0.f, 0.f, 0.25f * a}, 12.f);
            ren.drawRoundedRectOutline(r, CardsChrome::accent(a), 12.f, 3.f);
            const nxui::Vec2 c{r.right() - 22.f, r.y + 22.f};
            ren.drawCircle(c, 13.f, CardsChrome::accent(a), 24);
            // A tick.
            ren.drawTriangle({c.x - 7.f, c.y}, {c.x - 4.f, c.y - 3.f}, {c.x - 1.f, c.y + 5.f}, white);
            ren.drawTriangle({c.x - 1.f, c.y + 5.f}, {c.x - 3.f, c.y + 1.f}, {c.x + 7.f, c.y - 6.f}, white);
        }
        if (i == m_shareFocus && m_shareStage == 0)
            ren.drawRoundedRectOutline(r.expanded(4.f), CardsChrome::kWhite.withAlpha(ring * a), 15.f, 2.5f);
    }
    ren.popClipRect();

    if (m_shareAlbumMode && n == 0 && !m_albumShots.empty())
        m_chrome.textMid(ren, lf, t.tr("cards.gallery_empty_filter", "No items in this filter"),
                         640.f, 390.f, dim);

    if (m_sharePreviewK > 0.002f && m_sharePreviewDrawIndex >= 0 && m_sharePreviewDrawIndex < n) {
        const auto& shot = m_shots[static_cast<std::size_t>(m_sharePreviewDrawIndex)];
        const float k = nxui::Easing::outCubic(m_sharePreviewK);
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.97f * k * a});
        if (m_sharePreviewTex) {
            const nxui::Rect screen{0.f, 0.f, 1280.f, 720.f};
            CardsChrome::drawCover(ren, m_sharePreviewTex.get(), screen, 0.f,
                                   {1.f, 1.f, 1.f, 0.20f * k * a});
            const float margin = 24.f;
            const float maxW = screen.width - margin * 2.f, maxH = screen.height - margin * 2.f;
            const float scale = std::min(maxW / m_sharePreviewTex->width(), maxH / m_sharePreviewTex->height());
            const float grow = 0.97f + 0.03f * k;
            const float w = m_sharePreviewTex->width() * scale * grow;
            const float h = m_sharePreviewTex->height() * scale * grow;
            ren.drawTexture(m_sharePreviewTex.get(),
                            {(screen.width - w) * 0.5f, (screen.height - h) * 0.5f, w, h},
                            CardsChrome::kWhite.withAlpha(k * a));
        } else if (shot.video) {
            const nxui::Texture* frame = m_galleryVideoPlayer ? m_galleryVideoPlayer->texture() : nullptr;
            if (frame && frame->valid()) {
                constexpr float maxW = 1232.f, maxH = 600.f;
                const float scale = std::min(maxW / frame->width(), maxH / frame->height());
                const float w = frame->width() * scale, h = frame->height() * scale;
                ren.drawTexture(frame, {(1280.f - w) * 0.5f, (612.f - h) * 0.5f, w, h},
                                CardsChrome::kWhite.withAlpha(k * a));
                if (m_galleryVideoPlayer->isPaused() || m_galleryVideoPlayer->hasEnded()) {
                    const nxui::Vec2 c{640.f, 306.f};
                    ren.drawCircle(c, 44.f, {0.f, 0.f, 0.f, 0.58f * k * a}, 32);
                    ren.drawTriangle({c.x - 12.f, c.y - 18.f}, {c.x - 12.f, c.y + 18.f},
                                     {c.x + 20.f, c.y}, white.withAlpha(k * a));
                }
            } else {
                const std::string status = m_sharePreviewFailed
                    ? t.tr("cards.gallery_video_failed", "This video could not be played.")
                    : t.tr("cards.share_thumb_loading", "Loading preview...");
                m_chrome.textMid(ren, sf, status, 640.f, 350.f, dim.withAlpha(k));
            }
        } else {
            const std::string status = m_sharePreviewFailed
                ? t.tr("cards.share_thumb_failed", "Preview unavailable")
                : t.tr("cards.share_thumb_loading", "Loading preview...");
            m_chrome.textMid(ren, sf, status, 640.f, 360.f, dim.withAlpha(k));
        }
        ren.drawRect({0.f, 624.f, 1280.f, 96.f}, {0.f, 0.f, 0.f, 0.72f * k * a});
        m_chrome.textMarquee(ren, lf, shot.name, 32.f, 646.f, 730.f, white.withAlpha(k));
        std::string metadata = shot.video ? t.tr("cards.gallery_video", "Video")
                                          : t.tr("cards.gallery_photo", "Photo");
        metadata += "  ·  " + fileSizeLabel(shot.size);
        if (shot.video && m_galleryVideoPlayer && m_galleryVideoPlayer->duration() > 0.0) {
            const double duration = m_galleryVideoPlayer->duration();
            const double pos = std::clamp(m_galleryVideoPlayer->position(), 0.0, duration);
            const nxui::Rect bar{190.f, 612.f, 900.f, 5.f};
            ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.28f * k * a}, 3.f);
            if (duration > 0.0 && pos > 0.0)
                ren.drawRoundedRect({bar.x, bar.y, bar.width * static_cast<float>(pos / duration), bar.height},
                                    CardsChrome::accent(k * a), 3.f);
            metadata += "  ·  " + timeLabel(pos) + " / " + timeLabel(duration);
        }
        m_chrome.textMarquee(ren, sf, metadata, 32.f, 682.f, 730.f, dim.withAlpha(k));
        const std::string controls = shot.video
            ? t.tr("cards.gallery_video_hint", "A: pause · L/R: seek · B: back")
            : t.tr("cards.share_preview_hint", "B: back · swipe or ←/→");
        m_chrome.textMid(ren, sf, std::to_string(m_sharePreviewDrawIndex + 1) + " / " +
                                     std::to_string(n) + "   ·   " + controls,
                         1010.f, 665.f, dim.withAlpha(k));
    }

    // Choosing the device / sending: a card over the grid.
    if (m_shareStage >= 1) {
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.55f * a});
        const nxui::Rect p = kDevicePanel;
        ren.drawRoundedRect(p, {0.08f, 0.09f, 0.12f, 0.98f * a}, 28.f);
        ren.drawRoundedRectOutline(p, {1.f, 1.f, 1.f, 0.10f * a}, 28.f, 1.f);
        if (m_shareStage == 1) {
            m_chrome.textMid(ren, lf, t.tr("cards.share_to", "Send to"), p.x + 30.f, p.y + 44.f, white);
            const auto peers = m_receiver ? m_receiver->peers() : std::vector<localsend::Peer>{};
            if (peers.empty()) {
                float y = p.y + 130.f;
                for (const auto& line : m_chrome.wrap(sf, t.tr("cards.share_none",
                                                                 "Looking for devices... Open LocalSend on your phone or "
                                                                 "computer, on the same Wi-Fi."), p.width - 60.f, 3)) {
                    m_chrome.textMid(ren, sf, line, p.x + 30.f, y, dim);
                    y += 26.f;
                }
                // Three dots that pulse while it looks.
                for (int k = 0; k < 3; ++k) {
                    const float ph = std::sin(m_time * 4.f - k * 0.8f) * 0.5f + 0.5f;
                    ren.drawCircle({p.x + p.width * 0.5f - 20.f + 20.f * k, p.y + 300.f}, 5.f + 2.f * ph,
                                   CardsChrome::kWhite.withAlpha((0.3f + 0.6f * ph) * a), 16);
                }
            }
            for (int i = 0; i < static_cast<int>(peers.size()) && i < 5; ++i) {
                const nxui::Rect r{p.x + 30.f, p.y + 96.f + 74.f * i, p.width - 60.f, 64.f};
                const bool focus = i == std::min(m_sharePeerFocus, static_cast<int>(peers.size()) - 1);
                ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (focus ? 0.14f : 0.06f) * a}, 16.f);
                if (focus) ren.drawRoundedRectOutline(r, CardsChrome::accent(ring * a), 16.f, 2.f);
                const auto& pr = peers[static_cast<std::size_t>(i)];
                m_chrome.icon(ren, pr.deviceType == "mobile" ? "pad" : "browser", r.x + 34.f, r.y + 32.f, 26.f, white);
                m_chrome.textMarquee(ren, lf, pr.alias, r.x + 66.f, r.y + 24.f, r.width - 90.f, white);
                m_chrome.textMarquee(ren, sf, pr.deviceModel.empty() ? pr.ip : pr.deviceModel + "  ·  " + pr.ip,
                                     r.x + 66.f, r.y + 46.f, r.width - 90.f, dim);
            }
        } else if (m_sendJob) {
            using S = localsend::SendJob::State;
            const S st = m_sendJob->state.load();
            m_chrome.textMarquee(ren, lf, t.tr("cards.share_sending_to", "Sending to") + " " + m_sendPeer, p.x + 30.f,
                                 p.y + 44.f, p.width - 60.f, white);
            const std::string what = st == S::Asking
                ? t.tr("cards.share_wait", "Waiting for it to be accepted on") + " " + m_sendPeer + "..."
                : std::to_string(std::min(m_sendJob->file.load() + 1, m_sendJob->files.load())) + " / " +
                      std::to_string(m_sendJob->files.load());
            m_chrome.textMarquee(ren, sf, what, p.x + 30.f, p.y + 200.f, p.width - 60.f, dim);
            const auto total = m_sendJob->total.load();
            const float f = total > 0 ? std::clamp(static_cast<float>(m_sendJob->done.load()) / static_cast<float>(total), 0.f, 1.f) : 0.f;
            const nxui::Rect bar{p.x + 30.f, p.y + 240.f, p.width - 60.f, 8.f};
            ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.16f * a}, 4.f);
            if (st == S::Asking) {
                const float seg = bar.width * 0.25f, ph = std::fmod(m_time * 0.7f, 1.f);
                const float x0 = std::max(bar.x, bar.x - seg + (bar.width + seg) * ph);
                const float x1 = std::min(bar.right(), bar.x + (bar.width + seg) * ph);
                if (x1 > x0) ren.drawRoundedRect({x0, bar.y, x1 - x0, bar.height}, CardsChrome::accent(a), 4.f);
            } else if (f > 0.f) {
                ren.drawRoundedRect({bar.x, bar.y, std::max(8.f, bar.width * f), bar.height}, CardsChrome::accent(a), 4.f);
            }
            m_chrome.textMid(ren, sf, t.tr("cards.share_stop", "B: stop"), p.x + 30.f, p.bottom() - 34.f, dim);
        }
    }
    (void)ui::glyph::button(nxui::Button::A);
}

} // namespace cards
