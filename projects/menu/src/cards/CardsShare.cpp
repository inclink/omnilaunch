// Send captures (OmniLaunch-Mod): the console's screenshots and videos from
// the Album (Nintendo/Album on the micro SD card) to a phone or a computer
// with LocalSend on the same Wi-Fi.
//
// It is also the Gallery (the Album tile): albums (L/R), a filter by game
// (ZL/ZR) and deleting.
//
// Three steps on one full-screen page: the captures (A opens one, Y marks, X
// sends, - deletes; with songs there is nothing to open and A marks), choose
// the device (the ones LocalSend announces on the network), then the
// transfer, with its progress, until the other side has them.
// The listing and the thumbnails are made on the pool; the transfer runs on
// its own worker (localsend::sendFiles).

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
#include <exception>
#include <filesystem>
#include <map>
#include <set>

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
const nxui::Rect kAlbumDeleteButton{1280.f - 46.f - 142.f - 154.f, 42.f, 142.f, 38.f};
// Choosing a background (Ronda 75): no picture (each game's art / the blue).
const nxui::Rect kPickNoneButton{1280.f - 46.f - 330.f, 42.f, 330.f, 38.f};
constexpr const char* kBackgroundsDir = "sdmc:/config/OmniLaunch/backgrounds";
const nxui::Rect kDevicePanel{290.f, 120.f, 700.f, 480.f};
const nxui::Rect kGameButton{1234.f - 400.f, 96.f, 400.f, 34.f};
const nxui::Rect kGamePanel{380.f, 84.f, 520.f, 552.f};
constexpr int kGameRows = 9;
constexpr float kGameRowH = 50.f, kGameRowsTop = 74.f;
// Inside a photo or a video: back, send, delete.
const nxui::Rect kViewBack{916.f, 636.f, 104.f, 32.f};
const nxui::Rect kViewSend{1030.f, 636.f, 104.f, 32.f};
const nxui::Rect kViewDelete{1144.f, 636.f, 104.f, 32.f};
const nxui::Rect kDeleteYes{390.f, 398.f, 240.f, 46.f};
const nxui::Rect kDeleteNo{650.f, 398.f, 240.f, 46.f};
constexpr std::uint64_t kHomeMenuId = 0x0100000000001000ULL; // and the applets after it
constexpr std::uint64_t kOtherGames = 1; // captures of a title without a known name
constexpr float kDateRoom = 34.f; // the date shown above a row

nxui::Rect tileRect(int i, float scroll, int column = -1, float contentY = -1.f) {
    const int row = i / kCols, col = column >= 0 ? column : i % kCols;
    return {kGridX + static_cast<float>(col) * (kTileW + kGap),
            kGridTop + (contentY >= 0.f ? contentY : static_cast<float>(row) * (kTileH + kGap)) - scroll,
            kTileW, kTileH};
}

nxui::Rect albumFilterRect(int i) {
    return {48.f + 150.f * static_cast<float>(i), 96.f, 140.f, 34.f};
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
std::map<std::string, std::uint64_t> albumOwners() {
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
    m_shareTouching = false;
    m_shareScroll = 0.f;
    m_shareZoom = 1.f;
    m_sharePanX = 0.f;
    m_sharePanY = 0.f;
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
    m_shareDragging = false;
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
            const auto owners = albumOwners();
            std::map<std::string, std::uint64_t> byCode;
            std::string when, code;
            for (const auto& s : out) {
                if (s.received || !captureNameParts(s.name, when, code)) continue;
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
    m_shots.clear();
    for (const auto& shot : m_albumShots)
        if (pickable(shot) && inAlbum(shot, m_albumFilter) && (m_albumGame == 0 || shot.game == m_albumGame))
            m_shots.push_back(shot);
    m_albumTileY.clear();
    m_albumTileColumn.clear();
    m_albumDateHeaders.clear();
    float contentY = 0.f;
    for (std::size_t begin = 0; begin < m_shots.size();) {
        std::size_t end = begin + 1;
        while (end < m_shots.size() && m_shots[end].date == m_shots[begin].date)
            ++end;
        m_albumDateHeaders.push_back({m_shots[begin].date, contentY});
        contentY += kDateRoom;
        const std::size_t count = end - begin;
        for (std::size_t i = 0; i < count; ++i) {
            m_albumTileY.push_back(contentY + static_cast<float>(i / kCols) * (kTileH + kGap));
            m_albumTileColumn.push_back(static_cast<int>(i % kCols));
        }
        contentY += static_cast<float>((count + kCols - 1) / kCols) * (kTileH + kGap);
        begin = end;
    }
    m_shareSel.assign(m_shots.size(), 0);
    for (std::size_t i = 0; !marked.empty() && i < m_shots.size(); ++i)
        if (marked.count(m_shots[i].path)) m_shareSel[i] = 1;
    m_shareFocus = keepPlace ? std::clamp(oldFocus, 0, std::max(0, static_cast<int>(m_shots.size()) - 1)) : 0;
    m_shareScroll = keepPlace ? oldScroll : 0.f;
    m_shareOnly = -1;
    m_shareDragging = false;
    m_shareThumbs.clear();
    m_sharePreview = -1;
    m_sharePreviewDrawIndex = -1;
    m_sharePreviewJobIndex = -1;
    m_sharePreviewImg.reset();
    m_sharePreviewTex.reset();
    m_sharePreviewFailed = false;
    stopGalleryVideo();
}

nxui::Rect CardsHomeActivity::shareTileRect(int index, float scroll) const {
    if (m_shareAlbumMode && index >= 0 &&
        index < static_cast<int>(m_albumTileY.size()) &&
        index < static_cast<int>(m_albumTileColumn.size()))
        return tileRect(index, scroll, m_albumTileColumn[static_cast<std::size_t>(index)],
                        m_albumTileY[static_cast<std::size_t>(index)]);
    return tileRect(index, scroll);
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
    m_shareDragging = false;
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
    m_shareFocus = index; // closing it leaves the grid here
    m_shareZoom = 1.f;
    m_sharePanX = 0.f;
    m_sharePanY = 0.f;
    m_sharePreviewJobIndex = -1;
    m_sharePreviewImg.reset();
    m_sharePreviewTex.reset();
    m_sharePreviewFailed = false;
    const auto& shot = m_shots[static_cast<std::size_t>(index)];
    if (shot.video) {
        closeGalleryPlayer(); // from one video to the next the music stays paused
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
        } else if (st == S::Untrusted) {
            showToast(m_sendPeer + " " + t.tr("cards.share_untrusted", "is not the device on the list. Nothing was sent"));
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
                    if (m_shareOnly < 0)
                        m_shareSel.assign(m_shots.size(), 0);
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
    // Ask the network again now and then while choosing a device.
    if (m_shareStage == 1 && m_receiver && m_time - m_shareAnnounceAt > 3.f) {
        m_shareAnnounceAt = m_time;
        m_receiver->announceNow();
    }
    // Thumbnails: the rows on screen and one more, three decodes at a time.
    int first = 0;
    int last = std::min(static_cast<int>(m_shots.size()) - 1, kCols * 6 - 1);
    if (m_shareAlbumMode && !m_albumTileY.empty()) {
        const auto firstIt = std::lower_bound(m_albumTileY.begin(), m_albumTileY.end(),
                                              std::max(0.f, m_shareScroll - kTileH));
        first = static_cast<int>(std::distance(m_albumTileY.begin(), firstIt));
        const auto lastIt = std::lower_bound(m_albumTileY.begin(), m_albumTileY.end(),
                                             m_shareScroll + (kGridBottom - kGridTop) + kTileH * 2.f);
        last = std::min(static_cast<int>(m_shots.size()) - 1,
                        static_cast<int>(std::distance(m_albumTileY.begin(), lastIt)) + kCols * 2);
    } else {
        const int firstRow = std::max(0, static_cast<int>(m_shareScroll / (kTileH + kGap)) - 1);
        first = firstRow * kCols;
        last = std::min(static_cast<int>(m_shots.size()) - 1, first + kCols * 6 - 1);
    }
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

// The tile above (rows < 0) or below. With the dates between them the rows
// are not all full, so it goes by where the tiles really are.
int CardsHomeActivity::shareNeighbor(int index, int rows) const {
    const int n = static_cast<int>(m_shots.size());
    if (!m_shareAlbumMode || static_cast<int>(m_albumTileY.size()) != n || index < 0 || index >= n)
        return std::clamp(index + rows * kCols, 0, std::max(0, n - 1));
    const auto y = [this](int i) { return m_albumTileY[static_cast<std::size_t>(i)]; };
    const auto column = [this](int i) { return m_albumTileColumn[static_cast<std::size_t>(i)]; };
    int i = index;
    if (rows > 0) {
        while (i < n && y(i) == y(index)) ++i; // the first of the next row
        if (i >= n) return index;
        while (i + 1 < n && y(i + 1) == y(i) && column(i) < column(index)) ++i;
    } else {
        while (i >= 0 && y(i) == y(index)) --i; // the last of the row before
        if (i < 0) return index;
        while (column(i) > column(index)) --i;
    }
    return i;
}

void CardsHomeActivity::openGamePanel() {
    if (m_albumGames.empty())
        return;
    m_gamePanel = true;
    m_gamePanelFocus = 0;
    for (std::size_t i = 0; i < m_albumGames.size(); ++i)
        if (m_albumGames[i].id == m_albumGame) m_gamePanelFocus = static_cast<int>(i) + 1;
    const int rows = static_cast<int>(m_albumGames.size()) + 1;
    m_gamePanelTop = std::clamp(m_gamePanelFocus - kGameRows / 2, 0, std::max(0, rows - kGameRows));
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
    applyAlbumFilter();
}

void CardsHomeActivity::handleGamePanelInput() {
    auto& in = app().input();
    using B = nxui::Button;
    const int rows = static_cast<int>(m_albumGames.size()) + 1;
    const int maxTop = std::max(0, rows - kGameRows);
    if (in.touchDown())
        m_gamePanelDragTop = m_gamePanelTop;
    if (in.isTouching() && kGamePanel.contains(in.touchStartX(), in.touchStartY()) &&
        std::abs(in.touchDeltaY()) > 14.f) {
        m_gamePanelTop = std::clamp(m_gamePanelDragTop - static_cast<int>(std::lround(in.touchDeltaY() / kGameRowH)), 0, maxTop);
        m_gamePanelFocus = std::clamp(m_gamePanelFocus, m_gamePanelTop, std::min(rows, m_gamePanelTop + kGameRows) - 1);
        return;
    }
    if (in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        if (std::abs(in.touchDeltaY()) > 14.f)
            return; // it was moving the list
        if (!kGamePanel.contains(x, y)) {
            m_gamePanel = false;
            m_audio.playSfx(Sfx::ModalHide);
            return;
        }
        const float at = y - kGamePanel.y - kGameRowsTop;
        const int line = at < 0.f ? -1 : static_cast<int>(at / kGameRowH);
        if (line >= 0 && line < kGameRows && m_gamePanelTop + line < rows)
            pickAlbumGame(m_gamePanelTop + line);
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
    m_gamePanelTop = std::clamp(m_gamePanelTop, std::max(0, f - kGameRows + 1), f);
    m_audio.playSfx(Sfx::Navigate);
}

void CardsHomeActivity::handleShareInput() {
    auto& in = app().input();
    using B = nxui::Button;
    const int n = static_cast<int>(m_shots.size());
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
    const auto mark = [this](int i) {
        char& marked = m_shareSel[static_cast<std::size_t>(i)];
        marked ^= 1;
        m_audio.playSfx(marked ? Sfx::ThemeToggle : Sfx::ToggleOff);
    };
    const auto askDelete = [this]() {
        requestGalleryDelete();
        if (m_galleryDeleteConfirm)
            m_audio.playSfx(Sfx::ModalShow);
    };
    const auto closePreview = [this]() {
        m_sharePreview = -1;
        m_sharePreviewJobIndex = -1;
        m_shareTouching = false;
        stopGalleryVideo();
    };

    // Looking at a photo or a video.
    if (m_shareStage == 0 && (m_sharePreview >= 0 || m_sharePreviewK > 0.02f)) {
        if (m_sharePreview < 0 || m_sharePreview >= n)
            return;
        const bool video = m_shots[static_cast<std::size_t>(m_sharePreview)].video;
        const auto browse = [this, n](int step) {
            const int to = std::clamp(m_sharePreview + step, 0, n - 1);
            if (to != m_sharePreview)
                openSharePreview(to);
        };
        if (in.touchDown()) {
            m_shareTouchStartX = in.touchX();
            m_shareTouchStartY = in.touchY();
            m_shareTouching = true;
        }
        if (in.touchUp()) {
            const float x = in.touchX(), y = in.touchY();
            const bool began = m_shareTouching; // not the touch that opened it
            m_shareTouching = false;
            if (!began)
                return;
            const float dx = x - m_shareTouchStartX;
            if (kViewBack.contains(x, y)) closePreview();
            else if (m_sharePickBg && kViewSend.contains(x, y)) pickBackground(m_sharePreview);
            else if (m_sharePickBg && kViewDelete.contains(x, y)) return;
            else if (kViewSend.contains(x, y)) beginShareSend(m_sharePreview);
            else if (m_shareAlbumMode && kViewDelete.contains(x, y)) askDelete();
            else if (video && m_galleryVideoPlayer && m_shareTouchStartY >= 596.f && m_shareTouchStartY < 630.f) {
                if (m_galleryVideoPlayer->duration() > 0.0)
                    m_galleryVideoPlayer->seek(std::clamp((x - 190.f) / 900.f, 0.f, 1.f) *
                                               m_galleryVideoPlayer->duration());
            } else if (dx < -70.f) browse(1);
            else if (dx > 70.f) browse(-1);
            else if (video && m_shareTouchStartY > 100.f && m_shareTouchStartY < 596.f &&
                     std::abs(y - m_shareTouchStartY) < 70.f)
                toggleGalleryVideo();
            return;
        }
        if (in.isDown(B::B)) closePreview();
        else if (m_sharePickBg && in.isDown(B::A)) pickBackground(m_sharePreview);
        else if (m_sharePickBg && (in.isDown(B::X) || in.isDown(B::Minus))) return;
        else if (in.isDown(B::X)) beginShareSend(m_sharePreview);
        else if (m_shareAlbumMode && in.isDown(B::Minus)) askDelete();
        else if (in.isDown(B::DLeft) || in.isDown(B::LStickL)) browse(-1);
        else if (in.isDown(B::DRight) || in.isDown(B::LStickR)) browse(1);
        else if (video) {
            if (!m_galleryVideoPlayer) return;
            if (in.isDown(B::A)) toggleGalleryVideo();
            else if (in.isDown(B::L) || in.isDown(B::R))
                m_galleryVideoPlayer->seek(m_galleryVideoPlayer->position() + (in.isDown(B::L) ? -5.0 : 5.0));
        } else if (in.isDown(B::RStickU)) {
            m_shareZoom = std::min(4.f, m_shareZoom + 0.25f);
        } else if (in.isDown(B::RStickD)) {
            m_shareZoom = std::max(1.f, m_shareZoom - 0.25f);
            if (m_shareZoom <= 1.f) {
                m_sharePanX = 0.f;
                m_sharePanY = 0.f;
            }
        } else if (in.isDown(B::RStickL)) {
            m_sharePanX += 60.f;
        } else if (in.isDown(B::RStickR)) {
            m_sharePanX -= 60.f;
        } else if (m_shareZoom > 1.f && in.isDown(B::L)) {
            m_sharePanY += 60.f;
        } else if (m_shareZoom > 1.f && in.isDown(B::R)) {
            m_sharePanY -= 60.f;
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
            m_shareTouching = false;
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

    // The grid: a finger drags it...
    if (in.touchDown()) {
        m_shareDragFrom = m_shareScroll;
        m_shareDragging = false;
    }
    if (in.isTouching() && n > 0 && in.touchStartY() >= kGridTop && std::abs(in.touchDeltaY()) > 14.f)
        m_shareDragging = true;
    if (m_shareDragging) {
        if (in.isTouching()) {
            const float most = std::max(0.f, shareTileRect(n - 1, 0.f).bottom() - kGridBottom);
            m_shareScroll = std::clamp(m_shareDragFrom - in.touchDeltaY(), 0.f, most);
            // The focus stays on screen, so that nothing jumps on release.
            const auto visible = [this](int i) {
                const nxui::Rect r = shareTileRect(i, m_shareScroll);
                return r.y >= kGridTop + (m_shareAlbumMode ? kDateRoom : 0.f) - 1.f && r.bottom() <= kGridBottom + 1.f;
            };
            if (!visible(m_shareFocus))
                for (int i = 0; i < n; ++i)
                    if (visible(i)) { m_shareFocus = i; break; }
            return;
        }
        m_shareDragging = false;
        return;
    }
    // ...or taps.
    if (in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        if (m_shareAlbumMode) {
            for (int i = 0; i < 4; ++i) {
                if (!albumFilterRect(i).contains(x, y))
                    continue;
                if (m_sharePickBg && static_cast<AlbumFilter>(i) == AlbumFilter::Videos)
                    return; // no videos as a background
                const AlbumFilter filter = static_cast<AlbumFilter>(i);
                if (filter != m_albumFilter) {
                    m_albumFilter = filter;
                    applyAlbumFilter();
                    m_audio.playSfx(Sfx::Navigate);
                }
                return;
            }
            if (kGameButton.contains(x, y)) { openGamePanel(); return; }
            if (m_sharePickBg) {
                if (kPickNoneButton.contains(x, y)) { pickBackground(-1); return; }
                if (y < kGridTop) return;
                for (int i = 0; i < n; ++i) { // a tap chooses it
                    const nxui::Rect r = shareTileRect(i, m_shareScroll);
                    if (r.y > kGridBottom) break;
                    if (r.contains(x, y)) { m_shareFocus = i; pickBackground(i); return; }
                }
                return;
            }
            if (kAlbumDeleteButton.contains(x, y)) { askDelete(); return; }
        }
        if ((m_shareAlbumMode ? kAlbumSendButton : kSendButton).contains(x, y)) {
            if (n > 0) beginShareSend(shareSelectedCount() > 0 ? -1 : m_shareFocus);
            return;
        }
        if (y < kGridTop) return;
        for (int i = 0; i < n; ++i) {
            const nxui::Rect r = shareTileRect(i, m_shareScroll);
            if (r.y > kGridBottom) break;
            if (!r.contains(x, y)) continue;
            m_shareFocus = i;
            // Opens it; marks it by its corner, or anywhere once some are marked.
            const bool corner = x > r.right() - 56.f && y < r.y + 56.f;
            if (corner || shareSelectedCount() > 0 || m_shots[static_cast<std::size_t>(i)].audio)
                mark(i);
            else
                openSharePreview(i);
            return;
        }
        return;
    }

    if (in.isDown(B::B)) {
        if (m_sharePickBg) leaveBackgroundGallery();
        else closeShare();
        return;
    }
    if (m_shareAlbumMode && (in.isDown(B::L) || in.isDown(B::R))) {
        const int step = in.isDown(B::L) ? 3 : 1;
        int filter = (static_cast<int>(m_albumFilter) + step) % 4;
        if (m_sharePickBg && static_cast<AlbumFilter>(filter) == AlbumFilter::Videos)
            filter = (filter + step) % 4; // no videos as a background
        m_albumFilter = static_cast<AlbumFilter>(filter);
        applyAlbumFilter();
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    if (m_shareAlbumMode && (in.isDown(B::ZL) || in.isDown(B::ZR))) {
        openGamePanel();
        return;
    }
    if (m_sharePickBg && in.isDown(B::X)) { pickBackground(-1); return; }
    if (n == 0) return;
    int f = m_shareFocus;
    if (in.isStep(B::DLeft) || in.isStep(B::LStickL)) f -= 1;
    if (in.isStep(B::DRight) || in.isStep(B::LStickR)) f += 1;
    f = std::clamp(f, 0, n - 1);
    if (in.isStep(B::DUp) || in.isStep(B::LStickU)) f = shareNeighbor(f, -1);
    if (in.isStep(B::DDown) || in.isStep(B::LStickD)) f = shareNeighbor(f, 1);
    if (f != m_shareFocus) { m_shareFocus = f; m_audio.playSfx(Sfx::Navigate); }
    if (m_sharePickBg) { // A sets it, Y shows it big
        if (in.isDown(B::A)) pickBackground(m_shareFocus);
        else if (in.isDown(B::Y)) openSharePreview(m_shareFocus);
        return;
    }
    const bool song = m_shots[static_cast<std::size_t>(m_shareFocus)].audio;
    if (in.isDown(B::A) && !song) {
        openSharePreview(m_shareFocus);
        return;
    }
    if (in.isDown(B::Y) || in.isDown(B::A)) {
        mark(m_shareFocus);
        return;
    }
    if (m_shareAlbumMode && in.isDown(B::Minus)) {
        askDelete();
        return;
    }
    if (in.isDown(B::X) || in.isDown(B::Plus))
        beginShareSend(shareSelectedCount() > 0 ? -1 : m_shareFocus); // none marked: the focused one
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
    // textMid writes from x; this one centres on it.
    const auto centred = [&](nxui::Font& f, const std::string& s, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, s, cx - f.measure(s).x * 0.5f, cy, c);
    };
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.02f, 0.03f, 0.05f, 0.97f * a});

    // Header: title, how many, and the Send button.
    const int n = static_cast<int>(m_shots.size());
    const int sel = shareSelectedCount();
    const std::string title = m_sharePickBg == 1 ? t.tr("cards.set_wallpaper", "Background picture")
                            : m_sharePickBg == 2 ? t.tr("cards.set_default_bg", "Default background")
                            : m_shareReport ? t.tr("cards.report", "Save report")
                            : m_shareMusicMode ? t.tr("cards.music_share_title", "Share songs")
                            : m_shareAlbumMode ? t.tr("cards.tile_album", "Album")
                                               : t.tr("cards.share_title", "Send captures");
    m_chrome.textMid(ren, tf, title, 60.f, 64.f, white);
    {
        std::string sub = !m_shareMusicMode && m_shotList.valid() ? t.tr("cards.share_loading", "Looking in the Album...")
                        : m_sharePickBg ? (n == 0 ? std::string() : t.tr("cards.gallery_pickbg_hint", "A: set  ·  Y: view"))
                        : n == 0 && m_shareAlbumMode && !m_albumShots.empty()
                              ? t.tr("cards.gallery_empty_filter", "No items in this filter")
                        : n == 0 ? t.tr("cards.share_empty", "No captures in the Album yet")
                        : m_cartInstall.id == kUsbFilesId && cartInstallActive()
                              ? t.tr("cards.usb_files_header", "External storage") + ": " + installStatusText()
                        : sel > 0 ? std::to_string(sel) + " " + t.tr("cards.share_chosen", "chosen")
                        : m_shareMusicMode
                            ? t.tr("cards.music_share_many_hint", "A: mark · X: send · B: back")
                        : m_shareAlbumMode
                            ? t.tr("cards.gallery_pick_hint", "A: view or play · Y: choose · X: send · -: delete")
                            : t.tr("cards.share_pick", "A: view or play  ·  Y: choose  ·  X: send");
        m_chrome.textMid(ren, sf, sub, 62.f + tf.measure(title).x + 22.f, 66.f, dim);
    }
    if (m_shareAlbumMode) {
        const char* keys[] = {"cards.gallery_filter_captures", "cards.gallery_filter_videos",
                              "cards.gallery_filter_received", "cards.gallery_filter_all"};
        const char* fallbacks[] = {"Captures", "Videos", "Received", "All"};
        for (int i = 0; i < 4; ++i) {
            const nxui::Rect chip = albumFilterRect(i);
            const bool active = static_cast<int>(m_albumFilter) == i;
            const bool off = m_sharePickBg && static_cast<AlbumFilter>(i) == AlbumFilter::Videos;
            ren.drawRoundedRect(chip, active ? CardsChrome::accent(0.82f * a)
                                             : nxui::Color{1.f, 1.f, 1.f, 0.07f * a}, 17.f);
            if (active)
                ren.drawRoundedRectOutline(chip, CardsChrome::kWhite.withAlpha(0.32f * a), 17.f, 1.f);
            const auto count = std::count_if(m_albumShots.begin(), m_albumShots.end(), [this, i](const ShareShot& shot) {
                return pickable(shot) && inAlbum(shot, static_cast<AlbumFilter>(i));
            });
            // Choosing a background, "Received" holds every picture of Prisma HOME.
            const std::string name = m_sharePickBg && static_cast<AlbumFilter>(i) == AlbumFilter::Received
                ? t.tr("cards.gallery_filter_pictures", "Pictures") : t.tr(keys[i], fallbacks[i]);
            const std::string label = m_chrome.fit(sf, off ? name : name + "  " + std::to_string(count),
                                                   chip.width - 14.f);
            centred(sf, label, chip.x + chip.width * 0.5f, chip.y + chip.height * 0.5f,
                    CardsChrome::kWhite.withAlpha((off ? 0.3f : active ? 1.f : 0.78f) * a));
        }
        m_chrome.textMid(ren, sf, t.tr("cards.gallery_filter_hint", "L/R: album"), 656.f, 113.f, dim);
        if (!m_albumGames.empty()) { // which game
            const nxui::Rect g = kGameButton;
            ren.drawRoundedRect(g, m_albumGame != 0 ? CardsChrome::accent(0.82f * a)
                                                    : nxui::Color{1.f, 1.f, 1.f, 0.07f * a}, 17.f);
            const std::string hint = t.tr("cards.gallery_game_hint", "ZL/ZR: game");
            const float hintW = sf.measure(hint).x;
            m_chrome.textMid(ren, sf, hint, g.x + 16.f, g.y + g.height * 0.5f, dim);
            m_chrome.textMarquee(ren, sf, albumGameName(m_albumGame), g.x + 30.f + hintW, g.y + g.height * 0.5f,
                                 g.width - hintW - 46.f, white, true);
        }
    }
    if (m_sharePickBg) { // X: no picture
        const nxui::Rect b = kPickNoneButton;
        const bool inUse = pickedBackground().empty();
        ren.drawRoundedRect(b, inUse ? CardsChrome::accent(0.82f * a) : nxui::Color{1.f, 1.f, 1.f, 0.13f * a},
                            b.height * 0.5f);
        ren.drawRoundedRectOutline(b, {1.f, 1.f, 1.f, 0.16f * a}, b.height * 0.5f, 1.f);
        const std::string label = m_chrome.fit(sf, "X: " + (m_sharePickBg == 1
            ? t.tr("cards.wall_game_art", "Each game's art")
            : t.tr("cards.default_bg_blue", "Deep blue (drawn)")), b.width - 20.f);
        centred(sf, label, b.x + b.width * 0.5f, b.y + b.height * 0.5f, white);
    } else if (m_shareAlbumMode) {
        const nxui::Rect del = kAlbumDeleteButton;
        const bool canDelete = sel > 0 || n > 0;
        ren.drawRoundedRect(del, {1.f, 1.f, 1.f, (canDelete ? 0.08f : 0.04f) * a}, del.height * 0.5f);
        ren.drawRoundedRectOutline(del, {1.f, 1.f, 1.f, 0.13f * a}, del.height * 0.5f, 1.f);
        const std::string deleteLabel = t.tr("cards.gallery_delete", "Delete") +
            (sel > 0 ? " (" + std::to_string(sel) + ")" : "");
        m_chrome.textMid(ren, sf, deleteLabel,
                         del.x + (del.width - sf.measure(deleteLabel).x) * 0.5f,
                         del.y + del.height * 0.5f, white);
    }
    if (!m_sharePickBg) {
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

    // The grid, keeping the focused row in view (a finger moves it freely).
    if (!m_shareDragging) {
        const nxui::Rect focused = shareTileRect(m_shareFocus, m_shareScroll);
        const float rowY = focused.y - kGridTop + m_shareScroll;
        float want = m_shareScroll;
        const float above = m_shareAlbumMode ? kDateRoom : 0.f; // its date too
        if (rowY - above < want) want = std::max(0.f, rowY - above);
        if (rowY + kTileH - want > kGridBottom - kGridTop) want = rowY + kTileH - (kGridBottom - kGridTop);
        m_shareScroll += (want - m_shareScroll) * 0.25f;
    }
    ren.pushClipRect({0.f, kGridTop - 8.f, 1280.f, kGridBottom - kGridTop + 20.f});
    const float ring = 0.75f + 0.25f * std::sin(m_time * 4.f);
    if (m_shareAlbumMode) {
        for (const auto& header : m_albumDateHeaders) {
            const float y = kGridTop + header.y - m_shareScroll;
            if (y < kGridTop - 34.f || y > kGridBottom)
                continue;
            m_chrome.textMid(ren, sf, header.date.empty() ? t.tr("cards.gallery_no_date", "No date") : header.date,
                             kGridX, y + 14.f, dim);
            ren.drawRect({kGridX, y + 27.f, 1280.f - kGridX * 2.f, 1.f}, {1.f, 1.f, 1.f, 0.10f * a});
        }
    }
    for (int i = 0; i < n; ++i) {
        const nxui::Rect r = shareTileRect(i, m_shareScroll);
        if (r.bottom() < kGridTop - 10.f) continue;
        if (r.y > kGridBottom + 10.f) break;
        const auto& s = m_shots[static_cast<std::size_t>(i)];
        ren.drawRoundedRect(r, {0.14f, 0.16f, 0.21f, a}, 12.f);
        auto it = m_shareThumbs.find(i);
        if (s.audio) {
            m_chrome.icon(ren, m_shareReport ? "copy" : "music", r.x + r.width * 0.5f, r.y + r.height * 0.42f, 38.f,
                          CardsChrome::kWhite.withAlpha(a * 0.9f));
            const std::string name = m_chrome.fit(sf, s.name, r.width - 24.f);
            centred(sf, name, r.x + r.width * 0.5f, r.bottom() - 20.f, white);
        } else if (s.video) {
            const std::string name = m_chrome.fit(sf, s.name, r.width - 24.f);
            centred(sf, name, r.x + r.width * 0.5f, r.bottom() - 32.f, white);
            centred(sf, fileSizeLabel(s.size), r.x + r.width * 0.5f, r.bottom() - 13.f, dim);
        } else if (it != m_shareThumbs.end() && it->second.tex) {
            const float in = std::clamp((m_time - it->second.at) / 0.2f, 0.f, 1.f);
            CardsChrome::drawCover(ren, it->second.tex.get(), r, 12.f, CardsChrome::kWhite.withAlpha(a * in));
        } else if (!s.video) {
            const std::string label = it != m_shareThumbs.end() && it->second.failed
                ? t.tr("cards.share_thumb_failed", "Preview unavailable")
                : t.tr("cards.share_thumb_loading", "Loading preview...");
            centred(sf, label, r.x + r.width * 0.5f, r.bottom() - 18.f, dim);
        }
        if (s.video) { // a play mark for videos
            const nxui::Vec2 c{r.x + r.width * 0.5f, r.y + r.height * 0.4f};
            ren.drawCircle(c, 24.f, {0.f, 0.f, 0.f, 0.5f * a}, 32);
            ren.drawTriangle({c.x - 8.f, c.y - 12.f}, {c.x - 8.f, c.y + 12.f}, {c.x + 13.f, c.y}, white);
        }
        // Choosing a background, the tick is on the one in use.
        const bool chosen = m_sharePickBg ? s.path == pickedBackground()
                          : i < static_cast<int>(m_shareSel.size()) && m_shareSel[static_cast<std::size_t>(i)];
        if (chosen) {
            ren.drawRoundedRect(r, {0.f, 0.f, 0.f, 0.25f * a}, 12.f);
            ren.drawRoundedRectOutline(r, CardsChrome::accent(a), 12.f, 3.f);
            const nxui::Vec2 c{r.right() - 22.f, r.y + 22.f};
            ren.drawCircle(c, 13.f, CardsChrome::accent(a), 24);
            // A tick.
            ren.drawTriangle({c.x - 7.f, c.y}, {c.x - 4.f, c.y - 3.f}, {c.x - 1.f, c.y + 5.f}, white);
            ren.drawTriangle({c.x - 1.f, c.y + 5.f}, {c.x - 3.f, c.y + 1.f}, {c.x + 7.f, c.y - 6.f}, white);
        }
        if (!m_sharePickBg && !chosen && (sel > 0 || i == m_shareFocus)) // where a finger marks it
            ren.drawCircle({r.right() - 22.f, r.y + 22.f}, 11.f, {1.f, 1.f, 1.f, 0.28f * a}, 24);
        if (i == m_shareFocus && m_shareStage == 0)
            ren.drawRoundedRectOutline(r.expanded(4.f), CardsChrome::kWhite.withAlpha(ring * a), 15.f, 2.5f);
    }
    ren.popClipRect();

    if (m_sharePickBg && n == 0 && !m_shotList.valid() &&
        std::none_of(m_albumShots.begin(), m_albumShots.end(), [this](const ShareShot& shot) { return pickable(shot); })) {
        centred(lf, t.tr("cards.wall_none", "No pictures yet"), 640.f, 370.f, white);
        centred(sf, t.tr("cards.wall_none_desc", "Copy JPG or PNG files to Prisma HOME/Imagenes"), 640.f, 404.f, dim);
    } else if (m_shareAlbumMode && n == 0 && !m_albumShots.empty())
        centred(lf, t.tr("cards.gallery_empty_filter", "No items in this filter"), 640.f, 390.f, dim);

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
            const float fitScale = std::min(maxW / m_sharePreviewTex->width(),
                                            maxH / m_sharePreviewTex->height());
            const float scale = fitScale * m_shareZoom * (0.97f + 0.03f * k);
            const float w = m_sharePreviewTex->width() * scale;
            const float h = m_sharePreviewTex->height() * scale;
            const float panLimitX = std::max(0.f, (w - maxW) * 0.5f);
            const float panLimitY = std::max(0.f, (h - maxH) * 0.5f);
            const float panX = std::clamp(m_sharePanX, -panLimitX, panLimitX);
            const float panY = std::clamp(m_sharePanY, -panLimitY, panLimitY);
            ren.drawTexture(m_sharePreviewTex.get(),
                            {(screen.width - w) * 0.5f + panX, (screen.height - h) * 0.5f + panY, w, h},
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
                    ? t.tr("cards.gallery_video_failed", "The video could not be played.")
                    : t.tr("cards.share_thumb_loading", "Loading preview...");
                centred(sf, status, 640.f, 350.f, dim.withAlpha(k * a));
            }
        } else {
            const std::string status = m_sharePreviewFailed
                ? t.tr("cards.share_thumb_failed", "Preview unavailable")
                : t.tr("cards.share_thumb_loading", "Loading preview...");
            centred(sf, status, 640.f, 360.f, dim.withAlpha(k * a));
        }
        ren.drawRect({0.f, 624.f, 1280.f, 96.f}, {0.f, 0.f, 0.f, 0.72f * k * a});
        m_chrome.textMarquee(ren, lf, shot.name, 32.f, 646.f, 730.f, white.withAlpha(k));
        std::string metadata = shot.video ? t.tr("cards.gallery_video", "Video")
                                          : t.tr("cards.gallery_photo", "Photo");
        metadata += "  ·  " + fileSizeLabel(shot.size);
        if (!shot.date.empty())
            metadata += "  ·  " + shot.date;
        if (shot.received)
            metadata += "  ·  " + t.tr("cards.gallery_filter_received", "Received");
        if (shot.game > kOtherGames)
            metadata += "  ·  " + albumGameName(shot.game);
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
        std::string controls = std::to_string(m_sharePreviewDrawIndex + 1) + " / " + std::to_string(n) + "  ·  " +
            (shot.video ? t.tr("cards.gallery_video_hint", "A: pause  ·  L/R: seek 5 sec")
             : m_shareZoom > 1.f ? t.tr("cards.gallery_zoom_hint", "right stick and L/R: move")
                                 : t.tr("cards.gallery_photo_hint", "←/→: browse  ·  right stick: zoom"));
        if (!shot.video && m_shareZoom > 1.f)
            controls = std::to_string(static_cast<int>(m_shareZoom * 100.f)) + "%  ·  " + controls;
        m_chrome.textMarquee(ren, sf, controls, 780.f, 692.f, 468.f, dim.withAlpha(0.62f * k * a), true);
        const auto pill = [&](const nxui::Rect& b, const std::string& label) {
            ren.drawRoundedRect(b, {1.f, 1.f, 1.f, 0.13f * k * a}, b.height * 0.5f);
            ren.drawRoundedRectOutline(b, {1.f, 1.f, 1.f, 0.16f * k * a}, b.height * 0.5f, 1.f);
            centred(sf, m_chrome.fit(sf, label, b.width - 10.f), b.x + b.width * 0.5f, b.y + b.height * 0.5f,
                    CardsChrome::kWhite.withAlpha(k * a));
        };
        pill(kViewBack, "B: " + t.tr("cards.gallery_back", "Back"));
        if (m_sharePickBg) {
            pill(kViewSend, "A: " + t.tr("cards.gallery_set", "Set"));
        } else {
            pill(kViewSend, "X: " + t.tr("cards.share_send", "Send"));
            if (m_shareAlbumMode)
                pill(kViewDelete, "-: " + t.tr("cards.gallery_delete", "Delete"));
        }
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
    for (int line = 0; line < kGameRows && m_gamePanelTop + line < rows; ++line) {
        const int i = m_gamePanelTop + line;
        const nxui::Rect r{p.x + 18.f, p.y + kGameRowsTop + kGameRowH * line, p.width - 36.f, kGameRowH - 6.f};
        const auto* game = i > 0 ? &m_albumGames[static_cast<std::size_t>(i - 1)] : nullptr;
        const bool focus = i == m_gamePanelFocus, current = (game ? game->id : 0) == m_albumGame;
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (focus ? 0.14f : 0.05f) * a}, 14.f);
        if (focus) ren.drawRoundedRectOutline(r, CardsChrome::accent(ring * a), 14.f, 2.f);
        if (current) ren.drawCircle({r.x + 18.f, r.y + r.height * 0.5f}, 5.f, CardsChrome::accent(a), 16);
        const std::string count = std::to_string(game ? game->count : all);
        const float countW = sf.measure(count).x;
        m_chrome.textMid(ren, sf, count, r.right() - 18.f - countW, r.y + r.height * 0.5f, dim);
        m_chrome.textMarquee(ren, sf, game ? game->name : albumGameName(0), r.x + 36.f, r.y + r.height * 0.5f,
                             r.width - 72.f - countW, white);
    }
    if (rows > kGameRows) { // how far down the list
        const float h = kGameRowH * kGameRows - 6.f, top = p.y + kGameRowsTop;
        const float part = h * kGameRows / rows;
        ren.drawRoundedRect({p.right() - 11.f, top + (h - part) * m_gamePanelTop / (rows - kGameRows), 4.f, part},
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
