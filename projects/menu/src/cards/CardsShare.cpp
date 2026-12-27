// The Album and sending (OmniLaunch-Mod): the console's screenshots and
// videos (Nintendo/Album on the micro SD card) and what other devices sent,
// their albums and games, deleting them, and giving them to a phone or a
// computer with LocalSend on the same Wi-Fi.
//
// Three steps on one full-screen page: the pictures (their grid is in
// CardsGallery.cpp, one on the whole screen in CardsViewer.cpp), choose the
// device (the ones LocalSend announces on the network), then the transfer,
// with its progress, until the other side has them. Songs and the report
// start at the second. The listing and the thumbnails are made on the pool;
// the transfer runs on its own worker (localsend::sendFiles).

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "localsend/LocalSendSender.hpp"
#include "localsend/LocalSendServer.hpp"
#include "video/VideoPlayer.hpp"
#include "activity/ActivityLogManager.hpp"
#ifdef SWITCHU_MENU
#include <switchu/sd_commit.hpp>
#endif
#ifdef __SWITCH__
#include <switch.h>
#endif
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include "core/PrismaFolder.hpp"
#include <cstdio>
#include <ctime>
#include <cstring>
#include <exception>
#include <filesystem>
#include <map>
#include <set>

namespace cards {

namespace {
constexpr const char* kAlbum = "sdmc:/Nintendo/Album";
constexpr int kMaxThumbs = 72;
constexpr const char* kBackgroundsDir = "sdmc:/config/OmniLaunch/backgrounds";
const nxui::Rect kDevicePanel{290.f, 120.f, 700.f, 480.f};
const nxui::Rect kGamePanel{380.f, 84.f, 520.f, 552.f};
constexpr int kGameRows = 9;
constexpr float kGameRowH = 50.f, kGameRowsTop = 74.f;
float gamePanelMost(int rows) { return std::max(0.f, static_cast<float>(rows - kGameRows) * kGameRowH); }
const nxui::Rect kDeleteYes{390.f, 398.f, 240.f, 46.f};
const nxui::Rect kDeleteNo{650.f, 398.f, 240.f, 46.f};
constexpr std::uint64_t kHomeMenuId = 0x0100000000001000ULL; // and the applets after it
constexpr std::uint64_t kOtherGames = 1; // captures of a title without a known name

std::string captureDate(const std::filesystem::path& path, bool received) {
    if (!received) {
        const auto day = path.parent_path().filename().string();
        const auto month = path.parent_path().parent_path().filename().string();
        const auto year = path.parent_path().parent_path().parent_path().filename().string();
        if (year.size() == 4 && month.size() == 2 && day.size() == 2)
            return year + "-" + month + "-" + day;
    } else {
        std::error_code ec;
        const auto fileTime = std::filesystem::last_write_time(path, ec);
        if (!ec) {
            const auto systemTime = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                fileTime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
            const std::time_t time = std::chrono::system_clock::to_time_t(systemTime);
            std::tm local{};
            if (localtime_r(&time, &local)) {
                char date[16];
                std::snprintf(date, sizeof(date), "%04d-%02d-%02d",
                              local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
                return date;
            }
        }
    }
    return {}; // no date (drawShare names the group)
}

// "2026100222051600-<32 hex digits>.jpg": when it was taken (and a counter),
// then a code that is the same for every capture of one game.
bool captureNameParts(const std::string& name, std::string& when, std::string& code) {
    if (name.size() < 49 || name[16] != '-')
        return false;
    for (std::size_t i = 0; i < 49; ++i)
        if (i != 16 && !std::isxdigit(static_cast<unsigned char>(name[i])))
            return false;
    when = name.substr(0, 16);
    code = name.substr(17, 32);
    return true;
}

#ifdef __SWITCH__
// Which game each capture belongs to, as the console's Album service tells
// it: by the date in the file name, plus "v" for videos.
std::map<std::string, std::uint64_t> albumOwners(std::map<std::string, CapsAlbumFileId>& movies) {
    std::map<std::string, std::uint64_t> owners;
    Result rc = capsaInitialize();
    if (R_FAILED(rc)) {
        DebugLog::log("[gallery] caps:a unavailable: 0x%x", rc);
        return owners;
    }
    u64 total = 0;
    rc = capsaGetAlbumFileCount(CapsAlbumStorage_Sd, &total);
    if (R_SUCCEEDED(rc) && total > 0) {
        std::vector<CapsAlbumEntry> entries(static_cast<std::size_t>(std::min<u64>(total, 20000)) + 32);
        u64 got = 0;
        rc = capsaGetAlbumFileList(CapsAlbumStorage_Sd, &got, entries.data(), entries.size());
        if (R_SUCCEEDED(rc)) {
            for (std::size_t i = 0; i < std::min<std::size_t>(got, entries.size()); ++i) {
                const auto& id = entries[i].file_id;
                const auto& d = id.datetime;
                char when[40];
                std::snprintf(when, sizeof(when), "%04u%02u%02u%02u%02u%02u%02u%s", d.year, d.month, d.day,
                              d.hour, d.minute, d.second, d.id,
                              id.content == CapsAlbumFileContents_Movie ||
                                      id.content == CapsAlbumFileContents_ExtraMovie ? "v" : "");
                if (std::strchr(when, 'v')) movies.emplace(when, id);
                const auto [it, added] = owners.emplace(when, id.application_id);
                if (!added && it->second != id.application_id)
                    it->second = 0; // two games in the same instant: not reliable
            }
        }
    }
    if (R_FAILED(rc))
        DebugLog::log("[gallery] album list failed: 0x%x", rc);
    capsaExit();
    return owners;
}

// The first picture of a video, as the console's own Album shows it.
nxui::DecodedImage albumThumbnail(const std::array<std::uint8_t, 0x18>& raw) {
    nxui::DecodedImage out;
    CapsAlbumFileId id;
    static_assert(sizeof(id) == sizeof(raw));
    std::memcpy(&id, raw.data(), sizeof(id));
    if (R_FAILED(capsaInitialize()))
        return out;
    std::vector<std::uint8_t> jpeg(0x20000);
    u64 size = 0;
    const Result rc = capsaLoadAlbumFileThumbnail(&id, &size, jpeg.data(), jpeg.size());
    capsaExit();
    if (R_SUCCEEDED(rc) && size > 0 && size <= jpeg.size())
        out = nxui::Texture::decodeMemory(jpeg.data(), static_cast<std::size_t>(size), 320);
    else
        DebugLog::log("[gallery] no small picture of a video: 0x%x", rc);
    return out;
}
#endif

bool isReceivedImageExtension(const std::string& ext) {
    return ext == ".jpg" || ext == ".jpeg" || ext == ".png";
}

std::string imageMime(const std::string& path) {
    std::string ext = std::filesystem::path(path).extension().string();
    for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".png" ? "image/png" : "image/jpeg";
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


void CardsHomeActivity::openShare(bool albumMode, int pickBg) {
    if (m_shareOpen)
        return;
    m_shareOpen = true;
    m_shareAlbumMode = albumMode;
    m_sharePickBg = albumMode ? pickBg : 0;
    m_shareMusicMode = false;
    m_shareStage = 0;
    m_shareFocus = 0;
    m_sharePreview = -1;
    m_sharePreviewDrawIndex = -1;
    m_sharePreviewJobIndex = -1;
    m_sharePreviewK = 0.f;
    resetGalleryTouch();
    m_shareRing = !app().input().touchUp(); // opened with the finger: no focus to show
    m_shareScroll = 0.f;
    m_galleryDeleteConfirm = false;
    m_galleryDeleting = false;
    m_shareSel.clear();
    m_shots.clear();
    m_albumShots.clear();
    m_albumFilter = m_sharePickBg ? AlbumFilter::Received : AlbumFilter::Captures;
    m_albumGame = 0;
    m_albumGames.clear();
    m_albumGameNames.clear();
    m_gamePanel = false;
    m_shareOnly = -1;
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
        m_shotsFound = std::make_shared<AlbumScan>();
        auto found = m_shotsFound;
        std::map<std::uint64_t, std::string> known; // the games in the menu, by the name it shows
        if (albumMode)
            for (const auto& app : m_catalog.all())
                if (app.titleId != 0 && !app.title.empty())
                    known.emplace(app.titleId, app.title);
        const bool backgrounds = m_sharePickBg != 0;
        m_shotList = m_core.threadPool().submit([found, albumMode, backgrounds, known = std::move(known)]() {
            auto& out = found->shots;
            auto scan = [&out](const char* root, bool received) {
                std::error_code ec;
                for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
                     !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
                    if (!it->is_regular_file(ec) || ec) { ec.clear(); continue; }
                    std::string ext = it->path().extension().string();
                    for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (ext != ".mp4" && (received ? !isReceivedImageExtension(ext) : ext != ".jpg"))
                        continue;
                    const auto size = it->file_size(ec);
                    if (ec) { ec.clear(); continue; }
                    ShareShot s;
                    s.path = it->path().string();
                    s.name = it->path().filename().string();
                    s.video = ext == ".mp4";
                    s.received = received;
                    s.date = captureDate(it->path(), received);
                    s.size = static_cast<std::uint64_t>(size);
                    out.push_back(std::move(s));
                }
            };
            scan(kAlbum, false);
            scan(prisma::kImages, true);
            scan(prisma::kOldImages, true); // any that could not be moved
            scan(prisma::kDownloads, true); // received videos land here
            scan(prisma::kOldDownloads, true);
            if (backgrounds) { // where background pictures were kept before
                scan(kBackgroundsDir, true);
                scan(prisma::kOldWallpapers, true);
            }
            std::sort(out.begin(), out.end(), [](const ShareShot& a, const ShareShot& b) {
                if (a.date != b.date) return a.date > b.date;
                if (a.name != b.name) return a.name > b.name;
                return a.path > b.path;
            });
#ifdef __SWITCH__
            if (!albumMode)
                return;
            std::map<std::string, CapsAlbumFileId> movies;
            const auto owners = albumOwners(movies);
            std::map<std::string, std::uint64_t> byCode;
            std::string when, code;
            for (auto& s : out) {
                if (s.received || !captureNameParts(s.name, when, code)) continue;
                if (const auto movie = s.video ? movies.find(when + "v") : movies.end(); movie != movies.end()) {
                    static_assert(sizeof(CapsAlbumFileId) == sizeof(s.albumId));
                    std::memcpy(s.albumId.data(), &movie->second, sizeof(s.albumId));
                    s.inConsole = true;
                }
                const auto it = owners.find(s.video ? when + "v" : when);
                if (it != owners.end() && it->second != 0)
                    byCode.emplace(code, it->second);
            }
            // One name per title, looked up once (removed games too, while
            // the console still remembers them).
            std::map<std::uint64_t, std::uint64_t> shown;
            for (const auto& [unused, id] : byCode) {
                if (shown.count(id)) continue;
                if (id >= kHomeMenuId && id <= kHomeMenuId + 0xFFF) { shown[id] = kHomeMenuId; continue; }
                auto it = known.find(id);
                if (it == known.end()) it = known.find(id & ~0x1FFFULL); // another program of the same game
                if (it != known.end()) {
                    found->names[it->first] = it->second;
                    shown[id] = it->first;
                    continue;
                }
                const std::string name = switchu::activity::ActivityLogManager::resolveTitleName(id);
                if (!name.empty()) found->names[id] = name;
                shown[id] = name.empty() ? kOtherGames : id;
            }
            std::size_t identified = 0;
            for (auto& s : out) {
                if (s.received) continue;
                s.game = kOtherGames;
                if (!captureNameParts(s.name, when, code)) continue;
                const auto it = byCode.find(code);
                if (it == byCode.end()) continue;
                s.game = shown[it->second];
                ++identified;
            }
            DebugLog::log("[gallery] %zu listed by the console, %zu captures with their game, %zu titles",
                          owners.size(), identified, shown.size());
#endif
        });
    } catch (const std::exception& e) {
        DebugLog::log("[share] couldn't schedule Album scan: %s", e.what());
    }
    if (!albumMode)
        startShareDiscovery();
    m_audio.playSfx(Sfx::ModalShow);
    m_waitRelease = true;
}

// Choosing a background, only pictures count (Ronda 75).
bool CardsHomeActivity::pickable(const ShareShot& shot) const {
    return !m_sharePickBg || (!shot.video && !shot.audio);
}

std::string CardsHomeActivity::pickedBackground() const {
    const auto& c = m_core.config();
    return m_sharePickBg == 1 ? c.cards.wallpaper : m_sharePickBg == 2 ? c.defaultBgPicture : std::string();
}

void CardsHomeActivity::openBackgroundGallery(int which) {
    if (m_shareOpen)
        return;
    m_pickReturnSection = m_sheet.section();
    m_pickReturnRow = m_sheet.row();
    if (m_sheet.isOpen())
        m_sheet.close(); // it comes back on B or once one is chosen
    openShare(true, which);
}

void CardsHomeActivity::pickBackground(int index) {
    if (!m_sharePickBg || index >= static_cast<int>(m_shots.size()))
        return;
    const std::string path = index >= 0 ? m_shots[static_cast<std::size_t>(index)].path : std::string();
    if (m_sharePickBg == 1) {
        m_core.config().cards.wallpaper = path;
        saveConfig("cards wallpaper");
        startWallpaper(false);
    } else {
        m_core.config().defaultBgPicture = path;
        saveConfig("cards default bg");
        loadDefaultBackground();
    }
    DebugLog::log("[gallery] background %d: %s", m_sharePickBg, path.empty() ? "(none)" : path.c_str());
    m_audio.playSfx(Sfx::ConfirmPositive);
    leaveBackgroundGallery();
}

void CardsHomeActivity::leaveBackgroundGallery() {
    const int section = m_pickReturnSection, row = m_pickReturnRow;
    closeShare();
    openSettingsAt(section, row);
    m_sheet.enterPage();
}

bool CardsHomeActivity::inAlbum(const ShareShot& shot, AlbumFilter album) {
    switch (album) {
        case AlbumFilter::Captures: return !shot.received; // photos and videos of the console
        case AlbumFilter::Videos: return shot.video;
        case AlbumFilter::Received: return shot.received;
        case AlbumFilter::All: break;
    }
    return true;
}

std::string CardsHomeActivity::albumGameName(std::uint64_t id) const {
    auto& t = nxui::I18n::instance();
    if (id == 0) return t.tr("cards.gallery_game_all", "All games");
    if (id == kHomeMenuId) return t.tr("cards.gallery_game_home", "HOME menu");
    const auto it = m_albumGameNames.find(id);
    return it != m_albumGameNames.end() ? it->second : t.tr("cards.gallery_game_other", "Others");
}

// keepPlace: after deleting, the marks and the place in the grid stay.
void CardsHomeActivity::applyAlbumFilter(bool keepPlace) {
    if (!m_shareAlbumMode)
        return;
    std::set<std::string> marked;
    const int oldFocus = m_shareFocus;
    const float oldScroll = m_shareScroll;
    if (keepPlace)
        for (std::size_t i = 0; i < m_shots.size() && i < m_shareSel.size(); ++i)
            if (m_shareSel[i]) marked.insert(m_shots[i].path);
    // The games of this album; a game that has nothing in it stops filtering.
    std::map<std::uint64_t, int> perGame;
    for (const auto& shot : m_albumShots)
        if (shot.game != 0 && pickable(shot) && inAlbum(shot, m_albumFilter)) ++perGame[shot.game];
    if (!perGame.count(m_albumGame))
        m_albumGame = 0;
    m_albumGames.clear();
    for (const auto& [id, count] : perGame)
        m_albumGames.push_back({id, albumGameName(id), count});
    std::sort(m_albumGames.begin(), m_albumGames.end(), [](const AlbumGame& x, const AlbumGame& y) {
        const bool xLast = x.id == kOtherGames, yLast = y.id == kOtherGames;
        if (xLast != yLast) return yLast;
        return std::lexicographical_compare(x.name.begin(), x.name.end(), y.name.begin(), y.name.end(),
                                            [](unsigned char p, unsigned char q) { return std::tolower(p) < std::tolower(q); });
    });
    std::map<std::string, ShareThumb> had;
    for (auto& [i, thumb] : m_shareThumbs)
        if (i >= 0 && i < static_cast<int>(m_shots.size())) had.emplace(m_shots[static_cast<std::size_t>(i)].path, std::move(thumb));
    m_shareThumbs.clear();
    m_shots.clear();
    for (const auto& shot : m_albumShots)
        if (pickable(shot) && inAlbum(shot, m_albumFilter) && (m_albumGame == 0 || shot.game == m_albumGame))
            m_shots.push_back(shot);
    layoutGallery();
    // The small pictures that are still here go on with their new number.
    std::map<int, ShareThumb> thumbs;
    for (std::size_t i = 0; !had.empty() && i < m_shots.size(); ++i)
        if (const auto it = had.find(m_shots[i].path); it != had.end()) thumbs.emplace(static_cast<int>(i), std::move(it->second));
    m_shareThumbs = std::move(thumbs);
    m_shareSel.assign(m_shots.size(), 0);
    for (std::size_t i = 0; !marked.empty() && i < m_shots.size(); ++i)
        if (marked.count(m_shots[i].path)) m_shareSel[i] = 1;
    m_shareFocus = keepPlace ? std::clamp(oldFocus, 0, std::max(0, static_cast<int>(m_shots.size()) - 1)) : 0;
    m_shareScroll = keepPlace ? std::clamp(oldScroll, 0.f, galleryMost()) : 0.f;
    if (marked.empty()) m_shareMarking = false;
    m_shareFinger.stop();
    m_sharePress = m_shareSweep = -1;
    m_shareOnly = -1;
    m_sharePreview = -1;
    m_sharePreviewDrawIndex = -1;
    m_sharePreviewJobIndex = -1;
    m_sharePreviewImg.reset();
    m_sharePreviewTex.reset();
    m_sharePreviewFailed = false;
    resetViewerTouch();
    stopGalleryVideo();
}

void CardsHomeActivity::resetGalleryTouch() {
    resetViewerTouch();
    m_viewBarK = 0.f;
    m_viewNext.clear();
    m_shareFinger.stop();
    m_shareFree = m_shareMarking = m_shareScrub = m_sharePinch = false;
    m_shareRing = true;
    m_shareMarkK = m_scrubK = m_sharePressK = 0.f;
    m_sharePress = m_shareSweep = -1;
    m_shareMovedAt = m_gridAt = m_gridSwapAt = -10.f;
    m_gridSwapDir = 0;
    m_galleryTab = static_cast<float>(static_cast<int>(m_albumFilter));
    m_dateNames.clear(); // "today" may be another day
}

void CardsHomeActivity::requestGalleryDelete() {
    if (!m_shareAlbumMode || m_galleryDeleting || m_shots.empty())
        return;
    m_galleryDeletePaths.clear();
    if (m_sharePreview >= 0) { // the one being looked at
        m_galleryDeletePaths.push_back(m_shots[static_cast<std::size_t>(m_sharePreview)].path);
        m_galleryDeleteConfirm = true;
        if (m_galleryVideoPlayer)
            m_galleryVideoPlayer->setPaused(true);
        return;
    }
    const bool anySelected = shareSelectedCount() > 0;
    for (std::size_t i = 0; i < m_shots.size(); ++i) {
        if ((anySelected && i < m_shareSel.size() && m_shareSel[i]) ||
            (!anySelected && static_cast<int>(i) == m_shareFocus))
            m_galleryDeletePaths.push_back(m_shots[i].path);
    }
    m_galleryDeleteConfirm = !m_galleryDeletePaths.empty();
}

void CardsHomeActivity::startGalleryDelete() {
    if (!m_galleryDeleteConfirm || m_galleryDeletePaths.empty() || m_galleryDeleting)
        return;
    const auto paths = m_galleryDeletePaths;
    closeGalleryPlayer(); // an open file cannot be deleted
    m_galleryDeleteResult = std::make_shared<GalleryDeleteResult>();
    auto result = m_galleryDeleteResult;
    try {
        m_galleryDeleteJob = m_core.threadPool().submit([paths, result]() {
            for (const auto& path : paths) {
                std::error_code ec;
                if (std::filesystem::remove(path, ec) && !ec)
                    result->deleted.push_back(path);
                else
                    ++result->failed;
            }
#ifdef SWITCHU_MENU
            if (!result->deleted.empty() && !switchu::commitSdCard("gallery delete"))
                ++result->failed;
#endif
        });
        m_galleryDeleting = true;
        m_galleryDeleteConfirm = false;
    } catch (const std::exception& e) {
        DebugLog::log("[gallery] couldn't schedule deletion: %s", e.what());
        m_galleryDeleteConfirm = false;
        m_galleryDeletePaths.clear();
        showToast(nxui::I18n::instance().tr("cards.gallery_delete_failed",
                                            "The selected items could not be deleted."));
        if (m_sharePreview >= 0)
            openSharePreview(m_sharePreview);
    }
}

void CardsHomeActivity::closeGalleryPlayer() {
    m_audio.setExternalSource({}); // before the player goes: it reads from it
    if (m_galleryVideoPlayer) {
        m_galleryVideoPlayer->close();
        m_galleryVideoPlayer.reset();
    }
    m_viewPlayerIndex = -1;
}

void CardsHomeActivity::stopGalleryVideo() {
    closeGalleryPlayer();
    if (m_galleryPausedMusic) {
        m_galleryPausedMusic = false;
        m_audio.resume(); // the music that was playing before the video
    }
}

void CardsHomeActivity::openMusicShare(const std::vector<std::string>& paths, bool report) {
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
                                             "The songs are not available."));
        return;
    }
    m_shareOpen = true;
    m_shareAlbumMode = false;
    m_shareMusicMode = true;
    m_shareReport = report;
    m_shareOnly = -1;
    m_gamePanel = false;
    m_galleryDeleteConfirm = false;
    m_shareStage = 1;
    m_shareFocus = 0;
    m_sharePreview = -1;
    m_sharePreviewDrawIndex = -1;
    m_sharePreviewJobIndex = -1;
    m_shareScroll = 0.f;
    m_sharePreviewK = 0.f;
    resetGalleryTouch();
    m_shareSel.assign(songs.size(), 1);
    m_shots = std::move(songs);
    layoutGallery();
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

void CardsHomeActivity::closeShare() {
    if (!m_shareOpen)
        return;
    if (m_sendJob && !m_sendJob->finished.load())
        m_sendJob->cancel.store(true);
    m_shareOpen = false;
    m_galleryDeleteConfirm = false;
    m_gamePanel = false;
    m_shareOnly = -1;
    m_sharePreview = -1;
    stopGalleryVideo();
    if (m_shareStartedServer && m_receiver && !m_core.config().receiveInBackground)
        m_receiver->stop();
    m_shareStartedServer = false;
    m_shareMusicMode = false;
    m_shareReport = false;
    m_shareAlbumMode = false;
    m_sharePickBg = 0;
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
        if (m_shareOnly >= 0 ? static_cast<int>(i) != m_shareOnly : i >= m_shareSel.size() || !m_shareSel[i])
            continue;
        const auto& s = m_shots[i];
        files.push_back({s.path, s.name, m_shareReport ? "application/zip" : s.audio ? audioMime(s.path) : s.video ? "video/mp4" : imageMime(s.path), s.size});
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
            std::vector<ShareShot> scanned = m_shotsFound ? std::move(m_shotsFound->shots) : std::vector<ShareShot>{};
            if (m_shareAlbumMode) {
                if (m_shotsFound) m_albumGameNames = std::move(m_shotsFound->names);
                m_albumShots = std::move(scanned);
                if (m_sharePickBg) {
                    // Nothing of its own among the pictures: all of them. Then
                    // the one in use, if it is there.
                    if (std::none_of(m_albumShots.begin(), m_albumShots.end(), [this](const ShareShot& shot) {
                            return shot.received && pickable(shot);
                        }))
                        m_albumFilter = AlbumFilter::All;
                    applyAlbumFilter();
                    const std::string current = pickedBackground();
                    for (std::size_t i = 0; !current.empty() && i < m_shots.size(); ++i)
                        if (m_shots[i].path == current) { m_shareFocus = static_cast<int>(i); break; }
                } else {
                    applyAlbumFilter();
                }
            } else {
                m_shots = std::move(scanned);
                m_shareSel.assign(m_shots.size(), 0);
                layoutGallery();
            }
        }
        m_shotsFound.reset();
        if (m_shareOpen && !m_shareMusicMode) {
            DebugLog::log("[share] %zu captures", m_shareAlbumMode ? m_albumShots.size() : m_shots.size());
        }
    }
    if (m_galleryDeleteJob.valid() &&
        m_galleryDeleteJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        GalleryDeleteResult result = m_galleryDeleteResult ? *m_galleryDeleteResult : GalleryDeleteResult{};
        try {
            m_galleryDeleteJob.get();
        } catch (const std::exception& e) {
            DebugLog::log("[gallery] deletion failed: %s", e.what());
            result.failed = m_galleryDeletePaths.size();
        }
        m_galleryDeleteResult.reset();
        for (const auto& path : result.deleted) {
            m_albumShots.erase(std::remove_if(m_albumShots.begin(), m_albumShots.end(),
                                              [&path](const ShareShot& shot) { return shot.path == path; }),
                               m_albumShots.end());
        }
        m_galleryDeleting = false;
        m_galleryDeletePaths.clear();
        if (m_shareOpen && m_shareAlbumMode) {
            const int viewing = m_sharePreview; // deleted from inside: on to the next one
            applyAlbumFilter(true);
            if (viewing >= 0 && !m_shots.empty())
                openSharePreview(std::min(viewing, static_cast<int>(m_shots.size()) - 1));
        }
        auto& t = nxui::I18n::instance();
        if (result.deleted.empty()) {
            showToast(t.tr("cards.gallery_delete_failed", "The selected items could not be deleted."));
        } else if (result.failed > 0) {
            showToast(t.tr("cards.gallery_deleted_partial", "Some items could not be deleted."));
        } else {
            showToast(t.tr("cards.gallery_deleted", "Items deleted."));
        }
    }
    if (m_shareOpen && m_sharePreview >= 0 && m_galleryVideoPlayer && m_viewPlayerIndex == m_sharePreview &&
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
        } else if (st == S::Pin) {
            showToast(m_sendPeer + " " + t.tr("cards.share_pin", "asks for a PIN. Turn it off in LocalSend"));
        } else if (st == S::Untrusted) {
            showToast(m_sendPeer + " " + t.tr("cards.share_untrusted", "is not the device on the list. Nothing was sent"));
        } else if (st != S::Cancelled) {
            std::string why;
            {
                std::lock_guard<std::mutex> lk(m_sendJob->mutex);
                why = m_sendJob->error;
            }
            // What it says, in words; the rest (a number) as it is.
            if (why == "no answer" || why == "it stopped receiving" || why == "poll")
                why = t.tr("cards.share_why_silent", "it does not answer: open LocalSend there");
            else if (why.rfind("connection lost", 0) == 0 || why == "answer cut short")
                why = t.tr("cards.share_why_lost", "the connection was lost");
            showToast(t.tr("cards.share_failed", "Could not send") + (why.empty() ? "" : " (" + why + ")"));
        }
        m_sendJob.reset();
        m_status.receiveProgress = -1.f;
        if (m_shareOpen && m_shareStage == 2) {
            if (st == S::Done) {
                if (m_shareMusicMode) {
                    closeShare();
                } else {
                    if (m_shareOnly < 0) {
                        m_shareSel.assign(m_shots.size(), 0);
                        m_shareMarking = false;
                    }
                    m_shareOnly = -1;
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
    updateViewer(m_inputDt);
    updateGallery(std::min(m_inputDt, 0.05f));
    // Ask the network again now and then while choosing a device.
    if (m_shareStage == 1 && m_receiver && m_time - m_shareAnnounceAt > 3.f) {
        m_shareAnnounceAt = m_time;
        m_receiver->announceNow();
    }
    // Thumbnails: the rows on screen and one more, three decodes at a time.
    int first = 0, last = -1;
    galleryRange(first, last);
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
        const auto& shot = m_shots[static_cast<std::size_t>(i)];
        if ((shot.video && !shot.inConsole) || shot.audio || m_shareThumbs.count(i)) continue;
        if (std::abs(m_shareFinger.speed()) > 3200.f) break; // flying by: once it slows down
        auto& th = m_shareThumbs[i];
        th.img = std::make_shared<nxui::DecodedImage>();
        auto img = th.img;
        try {
#ifdef __SWITCH__
            if (shot.video)
                th.job = m_core.threadPool().submit([img, id = shot.albumId]() { *img = albumThumbnail(id); });
            else
#endif
                th.job = m_core.threadPool().submit([img, path = shot.path]() { *img = nxui::Texture::decodeFile(path, 320); });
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
            if (!busy && (it->first < first - 12 || it->first > last + 12))
                it = m_shareThumbs.erase(it);
            else
                ++it;
        }
    }
}

// Choose the device. `only`: that one alone; -1: the marked ones.
void CardsHomeActivity::beginShareSend(int only) {
    m_shareOnly = only;
    if (m_galleryVideoPlayer)
        m_galleryVideoPlayer->setPaused(true);
    startShareDiscovery();
    m_shareStage = 1;
    m_sharePeerFocus = 0;
    m_shareUsb = m_shareMusicMode ? UsbDrive{} : usbDrive();
    m_audio.playSfx(Sfx::ModalShow);
    if (!m_shareUsb.takesFiles() && (!m_receiver || !m_receiver->running()))
        showToast(nxui::I18n::instance().tr("cards.receive_no_wifi", "Connect to a Wi-Fi network"));
}

void CardsHomeActivity::openGamePanel() {
    if (m_albumGames.empty())
        return;
    m_gamePanel = true;
    m_gamePanelFocus = 0;
    for (std::size_t i = 0; i < m_albumGames.size(); ++i)
        if (m_albumGames[i].id == m_albumGame) m_gamePanelFocus = static_cast<int>(i) + 1;
    const int rows = static_cast<int>(m_albumGames.size()) + 1;
    m_gameFinger.stop();
    m_gamePanelFree = false;
    m_gamePanelScroll = std::clamp(static_cast<float>(m_gamePanelFocus - kGameRows / 2) * kGameRowH, 0.f, gamePanelMost(rows));
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::pickAlbumGame(int row) {
    const std::uint64_t id = row > 0 && row <= static_cast<int>(m_albumGames.size())
                                 ? m_albumGames[static_cast<std::size_t>(row - 1)].id : 0;
    m_gamePanel = false;
    m_audio.playSfx(Sfx::ConfirmPositive);
    if (id == m_albumGame)
        return;
    m_albumGame = id;
    m_gridSwapDir = 0;
    m_gridSwapAt = m_time;
    applyAlbumFilter();
}

void CardsHomeActivity::handleGamePanelInput() {
    auto& in = app().input();
    using B = nxui::Button;
    const int rows = static_cast<int>(m_albumGames.size()) + 1;
    const float most = gamePanelMost(rows);
    const float x = in.touchX(), y = in.touchY();
    if (in.touchDown()) {
        if (kGamePanel.contains(x, y)) m_gameFinger.down(y, m_time);
        else m_gameFinger.stop();
    }
    if (in.isTouching()) {
        if (m_gameFinger.drag(y, m_time, m_gamePanelScroll, most)) m_gamePanelFree = true;
        return;
    }
    if (in.touchUp()) {
        if (m_gameFinger.up(m_time))
            return; // it was moving the list
        if (!kGamePanel.contains(x, y)) {
            m_gamePanel = false;
            m_audio.playSfx(Sfx::ModalHide);
            return;
        }
        const float at = y - kGamePanel.y - kGameRowsTop;
        const int row = at < 0.f || at > kGameRowH * kGameRows ? -1 : static_cast<int>((at + m_gamePanelScroll) / kGameRowH);
        if (row >= 0 && row < rows)
            pickAlbumGame(row);
        return;
    }
    if (in.isDown(B::B) || in.isDown(B::ZL) || in.isDown(B::ZR)) {
        m_gamePanel = false;
        m_audio.playSfx(Sfx::ModalHide);
        return;
    }
    if (in.isDown(B::A)) {
        pickAlbumGame(m_gamePanelFocus);
        return;
    }
    int f = m_gamePanelFocus;
    if (in.isStep(B::DUp) || in.isStep(B::LStickU)) --f;
    if (in.isStep(B::DDown) || in.isStep(B::LStickD)) ++f;
    if (in.isDown(B::L)) f -= kGameRows;
    if (in.isDown(B::R)) f += kGameRows;
    f = std::clamp(f, 0, rows - 1);
    if (f == m_gamePanelFocus)
        return;
    m_gamePanelFocus = f;
    m_gamePanelFree = false;
    m_gameFinger.stop();
    m_audio.playSfx(Sfx::Navigate);
}

void CardsHomeActivity::handleShareInput() {
    auto& in = app().input();
    using B = nxui::Button;
    if (m_galleryDeleteConfirm) {
        const bool tap = in.touchUp();
        if (in.isDown(B::B) || (tap && kDeleteNo.contains(in.touchX(), in.touchY()))) {
            m_galleryDeleteConfirm = false;
            m_galleryDeletePaths.clear();
            m_audio.playSfx(Sfx::ModalHide);
        } else if (in.isDown(B::A) || (tap && kDeleteYes.contains(in.touchX(), in.touchY()))) {
            startGalleryDelete();
            m_audio.playSfx(Sfx::ConfirmPositive);
        }
        return;
    }
    if (m_galleryDeleting)
        return;
    if (m_gamePanel) {
        handleGamePanelInput();
        return;
    }
    // Looking at a photo or a video.
    if (m_shareStage == 0 && m_sharePreviewDrawIndex >= 0) {
        handleViewerInput();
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
        // The USB drive first, when there is one, then the devices.
        const int usb = m_shareUsb.count > 0 ? 1 : 0;
        const int peers = usb + (m_receiver ? static_cast<int>(m_receiver->peers().size()) : 0);
        const auto choose = [this, usb](int row) {
            if (row >= usb) {
                startShareSend(row - usb);
            } else if (!m_shareUsb.takesFiles()) {
                showToast(nxui::I18n::instance().tr("cards.usbmod_needed_where",
                                                    "Requires the new USB module (Settings › Console)"), "usb");
            } else if (m_cartInstall.id == kUsbFilesId && cartInstallActive()) {
                cancelCartInstall();
                m_shareStage = 0;
                m_shareOnly = -1;
            } else {
                copyShotsToUsb();
            }
        };
        const bool tap = in.touchUp();
        if (in.isDown(B::B) || (tap && !kDevicePanel.contains(in.touchX(), in.touchY()))) {
            if (m_shareReport) { // only that: nothing to go back to
                closeShare();
                return;
            }
            m_shareStage = 0;
            m_shareOnly = -1;
            m_audio.playSfx(Sfx::ModalHide);
            return;
        }
        if (tap) {
            for (int i = 0; i < peers && i < 5; ++i) {
                const nxui::Rect r{kDevicePanel.x + 30.f, kDevicePanel.y + 96.f + 74.f * i, kDevicePanel.width - 60.f, 64.f};
                if (r.contains(in.touchX(), in.touchY())) { choose(i); return; }
            }
            return;
        }
        if ((in.isStep(B::DUp) || in.isStep(B::LStickU)) && m_sharePeerFocus > 0) { --m_sharePeerFocus; m_audio.playSfx(Sfx::Navigate); }
        if ((in.isStep(B::DDown) || in.isStep(B::LStickD)) && m_sharePeerFocus + 1 < peers) { ++m_sharePeerFocus; m_audio.playSfx(Sfx::Navigate); }
        if (in.isDown(B::A) && peers > 0) choose(std::min(m_sharePeerFocus, peers - 1));
        return;
    }

    handleGalleryInput(in);
}

void CardsHomeActivity::drawShare(nxui::Renderer& ren) {
    const float a = motion::step(m_shareK, m_shareOpen);
    if (a <= 0.f)
        return;
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{1.f, 1.f, 1.f, 0.62f * a};
    const float ring = 0.75f + 0.25f * std::sin(m_time * 4.f);
    if (!viewerCovers())
        drawGallery(ren, a);
    drawViewer(ren, a);

    // Choosing the device / sending: a card over the grid.
    if (m_shareStage >= 1) {
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.55f * a});
        const nxui::Rect p = kDevicePanel;
        ren.drawRoundedRect(p, {0.08f, 0.09f, 0.12f, 0.98f * a}, 28.f);
        ren.drawRoundedRectOutline(p, {1.f, 1.f, 1.f, 0.10f * a}, 28.f, 1.f);
        if (m_shareStage == 1) {
            m_chrome.textMid(ren, lf, t.tr("cards.share_to", "Send to"), p.x + 30.f, p.y + 44.f, white);
            const auto peers = m_receiver ? m_receiver->peers() : std::vector<localsend::Peer>{};
            const int usb = m_shareUsb.count > 0 ? 1 : 0;
            const int rows = usb + static_cast<int>(peers.size());
            if (peers.empty()) {
                float y = p.y + 130.f + 74.f * usb;
                for (const auto& line : m_chrome.wrap(sf, t.tr("cards.share_none",
                                                                 "Looking for devices... Open LocalSend on the same Wi-Fi."), p.width - 60.f, 3)) {
                    m_chrome.textMid(ren, sf, line, p.x + 30.f, y, dim);
                    y += 26.f;
                }
                // Three dots that pulse while it looks.
                for (int k = 0; k < 3; ++k) {
                    const float ph = std::sin(m_time * 4.f - k * 0.8f) * 0.5f + 0.5f;
                    ren.drawCircle({p.x + p.width * 0.5f - 20.f + 20.f * k, p.y + 300.f + 37.f * usb}, 5.f + 2.f * ph,
                                   CardsChrome::kWhite.withAlpha((0.3f + 0.6f * ph) * a), 16);
                }
            }
            for (int i = 0; i < rows && i < 5; ++i) {
                const nxui::Rect r{p.x + 30.f, p.y + 96.f + 74.f * i, p.width - 60.f, 64.f};
                const bool focus = i == std::min(m_sharePeerFocus, rows - 1);
                ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (focus ? 0.14f : 0.06f) * a}, 16.f);
                if (focus) ren.drawRoundedRectOutline(r, CardsChrome::accent(ring * a), 16.f, 2.f);
                if (i < usb) {
                    const bool copying = m_cartInstall.id == kUsbFilesId && cartInstallActive();
                    char room[48];
                    std::snprintf(room, sizeof(room), "%.1f GB ", static_cast<double>(m_shareUsb.free) / (1024.0 * 1024.0 * 1024.0));
                    m_chrome.icon(ren, "usb", r.x + 34.f, r.y + 32.f, 26.f, white);
                    m_chrome.textMarquee(ren, lf, copying ? t.tr("cards.usb_move_cancel", "Stop copy")
                                                          : t.tr("cards.usb_files_to", "External storage"),
                                         r.x + 66.f, r.y + 24.f, r.width - 90.f, white);
                    m_chrome.textMarquee(ren, sf, copying ? installStatusText()
                                         : !m_shareUsb.takesFiles() ? t.tr("cards.usbmod_needed", "Requires the new USB module")
                                                                    : room + t.tr("cards.install_free", "free"),
                                         r.x + 66.f, r.y + 46.f, r.width - 90.f, dim);
                    continue;
                }
                const auto& pr = peers[static_cast<std::size_t>(i - usb)];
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
    if (m_gamePanel)
        drawGamePanel(ren, a);
    if (m_galleryDeleteConfirm || m_galleryDeleting)
        drawGalleryDelete(ren, a);
}

void CardsHomeActivity::drawGamePanel(nxui::Renderer& ren, float a) {
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{1.f, 1.f, 1.f, 0.62f * a};
    const nxui::Rect p = kGamePanel;
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.60f * a});
    ren.drawRoundedRect(p, {0.08f, 0.09f, 0.12f, 0.98f * a}, 26.f);
    ren.drawRoundedRectOutline(p, {1.f, 1.f, 1.f, 0.10f * a}, 26.f, 1.f);
    m_chrome.textMid(ren, lf, t.tr("cards.gallery_game_title", "Show the captures of"), p.x + 30.f, p.y + 38.f, white);
    const int rows = static_cast<int>(m_albumGames.size()) + 1;
    int all = 0; // everything in the album, also what belongs to no game
    for (const auto& shot : m_albumShots)
        if (inAlbum(shot, m_albumFilter)) ++all;
    const float ring = 0.75f + 0.25f * std::sin(m_time * 4.f);
    const float most = gamePanelMost(rows);
    if (m_gamePanelFree) {
        m_gameFinger.glide(std::min(m_inputDt, 0.05f), m_gamePanelScroll, most);
    } else { // the focus in view
        const float at = static_cast<float>(m_gamePanelFocus) * kGameRowH;
        const float to = std::clamp(m_gamePanelScroll, at - kGameRowH * (kGameRows - 1), at);
        m_gamePanelScroll += (std::clamp(to, 0.f, most) - m_gamePanelScroll) * 0.28f;
    }
    ren.pushClipRect({p.x + 10.f, p.y + kGameRowsTop - 3.f, p.width - 20.f, kGameRowH * kGameRows + 2.f});
    for (int i = 0; i < rows; ++i) {
        const nxui::Rect r{p.x + 18.f, p.y + kGameRowsTop + kGameRowH * static_cast<float>(i) - m_gamePanelScroll, p.width - 36.f, kGameRowH - 6.f};
        if (r.bottom() < p.y + kGameRowsTop - 6.f || r.y > p.y + kGameRowsTop + kGameRowH * kGameRows) continue;
        const auto* game = i > 0 ? &m_albumGames[static_cast<std::size_t>(i - 1)] : nullptr;
        const bool focus = i == m_gamePanelFocus && !m_gamePanelFree, current = (game ? game->id : 0) == m_albumGame;
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (focus ? 0.14f : 0.05f) * a}, 14.f);
        if (focus) ren.drawRoundedRectOutline(r, CardsChrome::accent(ring * a), 14.f, 2.f);
        if (current) ren.drawCircle({r.x + 18.f, r.y + r.height * 0.5f}, 5.f, CardsChrome::accent(a), 16);
        const std::string count = std::to_string(game ? game->count : all);
        const float countW = sf.measure(count).x;
        m_chrome.textMid(ren, sf, count, r.right() - 18.f - countW, r.y + r.height * 0.5f, dim);
        m_chrome.textMarquee(ren, sf, game ? game->name : albumGameName(0), r.x + 36.f, r.y + r.height * 0.5f,
                             r.width - 72.f - countW, white);
    }
    ren.popClipRect();
    if (rows > kGameRows) { // how far down the list
        const float h = kGameRowH * kGameRows - 6.f, top = p.y + kGameRowsTop;
        const float part = h * kGameRows / rows;
        ren.drawRoundedRect({p.right() - 11.f, top + (h - part) * std::clamp(m_gamePanelScroll / most, 0.f, 1.f), 4.f, part},
                            {1.f, 1.f, 1.f, 0.35f * a}, 2.f);
    }
}

void CardsHomeActivity::drawGalleryDelete(nxui::Renderer& ren, float a) {
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const auto centred = [&](nxui::Font& f, const std::string& s, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, s, cx - f.measure(s).x * 0.5f, cy, c);
    };
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.68f * a});
    const nxui::Rect dialog{340.f, 244.f, 600.f, 232.f};
    ren.drawRoundedRect(dialog, {0.08f, 0.09f, 0.12f, 0.99f * a}, 24.f);
    ren.drawRoundedRectOutline(dialog, {1.f, 1.f, 1.f, 0.12f * a}, 24.f, 1.f);
    if (!m_galleryDeleteConfirm) {
        centred(lf, t.tr("cards.gallery_deleting", "Deleting items..."), 640.f, 360.f, white);
        return;
    }
    const bool one = m_galleryDeletePaths.size() == 1;
    centred(lf, one ? t.tr("cards.gallery_delete_one", "Delete this item?")
                    : t.tr("cards.gallery_delete_confirm", "Delete the selected items?"), 640.f, 294.f, white);
    const std::string what = one
        ? std::filesystem::path(m_galleryDeletePaths.front()).filename().string()
        : std::to_string(m_galleryDeletePaths.size()) + " " +
              t.tr("cards.gallery_delete_count", "items will be permanently removed");
    centred(sf, m_chrome.fit(sf, what, dialog.width - 48.f), 640.f, 340.f, {1.f, 1.f, 1.f, 0.62f * a});
    ren.drawRoundedRect(kDeleteYes, {0.80f, 0.20f, 0.22f, 0.92f * a}, kDeleteYes.height * 0.5f);
    ren.drawRoundedRect(kDeleteNo, {1.f, 1.f, 1.f, 0.12f * a}, kDeleteNo.height * 0.5f);
    centred(sf, "A: " + t.tr("cards.gallery_delete", "Delete"), kDeleteYes.x + kDeleteYes.width * 0.5f,
            kDeleteYes.y + kDeleteYes.height * 0.5f, white);
    centred(sf, "B: " + t.tr("cards.gallery_cancel", "Cancel"), kDeleteNo.x + kDeleteNo.width * 0.5f,
            kDeleteNo.y + kDeleteNo.height * 0.5f, white);
}

} // namespace cards
