#include "cards/CardsMusicSheet.hpp"
#include "cards/SongLibrary.hpp"
#include "core/SongInfo.hpp"
#include "core/AudioManager.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/Config.hpp"
#include "home/HomeAudio.hpp"
#include "home/ThemeMusicLibrary.hpp"
#include "settings/SettingsGlassTuning.hpp"
#include <nxui/Theme.hpp>
#include <nxui/core/GpuDevice.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace cards {

namespace {
// Ronda 78: the Music app in the style of Apple Music on iOS (once the
// CardsNX Music screen, HomeNX projects/cards/src/CardsActivity.cpp
// drawMusic/updateMusic @ 0448cd4, GPL-3.0, ad3333m; then an iPad player).
const nxui::Rect kCard{0.f, 0.f, 1280.f, 720.f};

// ── Now playing ──
const nxui::Rect kArt{96.f, 112.f, 456.f, 456.f}; // the cover while it plays
constexpr float kInfoX = 640.f, kInfoW = 544.f;    // the column on the right
constexpr float kTitleY = 214.f, kArtistY = 254.f, kCountY = 284.f;
const nxui::Rect kProgress{kInfoX, 334.f, kInfoW, 6.f};
constexpr float kControlsY = 432.f;
const nxui::Rect kVolume{kInfoX + 40.f, 528.f, kInfoW - 80.f, 6.f};
// Ronda 79: the heart at the end of the title, and one button at the bottom
// left that opens the library (the five tabs live only in the library, always
// at the top, so nothing moves under the owner's eyes).
const nxui::Vec2 kHeart{kInfoX + kInfoW - 24.f, kTitleY};
const nxui::Rect kLibButton{96.f, 628.f, 196.f, 50.f};
float controlX(int col) {
    constexpr float mid = kInfoX + kInfoW * 0.5f;
    switch (col) {
    case 0: return kInfoX + 22.f;          // shuffle
    case 1: return mid - 136.f;            // previous
    case 2: return mid;                    // play / pause
    case 3: return mid + 136.f;            // next
    default: return kInfoX + kInfoW - 22.f; // repeat
    }
}
float controlR(int col) { return col == 2 ? 44.f : (col == 1 || col == 3) ? 36.f : 26.f; }

// ── Library ──
constexpr float kLibX = 72.f, kLibW = 1136.f;
constexpr float kHeadY = 100.f;                       // the big title
constexpr float kListTop = 148.f, kListBottom = 612.f; // songs and grid
constexpr float kRowH = 64.f;
constexpr float kScrollSnap = -1.0e6f; // "go straight to the chosen row" (the list itself may sit a little below 0)
constexpr int kCols = 6;                               // albums grid
constexpr float kTile = 164.f, kTileH = 222.f;
constexpr float kTileGap = (kLibW - kCols * kTile) / (kCols - 1);
// The song that plays, in a compact bar at the bottom (Ronda 79: it was as
// wide as the screen, with only "next").
const nxui::Rect kBar{340.f, 626.f, 600.f, 72.f};
nxui::Vec2 barButton(int col) { // 1 previous, 2 play / pause, 3 next
    const float x = col == 1 ? 172.f : col == 2 ? 108.f : 44.f;
    return {kBar.right() - x, kBar.y + kBar.height * 0.5f};
}

// The five tabs, along the top of the library.
nxui::Rect tabRect(int i, float dy) {
    const float sw = kLibW / 5.f;
    return {kLibX + sw * static_cast<float>(i), 28.f + dy, sw, 40.f};
}
nxui::Rect rowRect(int i, float scroll) {
    return {kLibX, kListTop + static_cast<float>(i) * kRowH - scroll, kLibW, kRowH - 4.f};
}
nxui::Rect tileRect(int i, float scroll) {
    const int col = i % kCols, row = i / kCols;
    return {kLibX + static_cast<float>(col) * (kTile + kTileGap), kListTop + 6.f + static_cast<float>(row) * kTileH - scroll,
            kTile, kTile};
}
// Room to scroll: rows (or rows of tiles) past the visible height.
float maxScrollFor(int count, bool grid) {
    const float span = kListBottom - kListTop;
    const float total = grid ? static_cast<float>((count + kCols - 1) / kCols) * kTileH + 12.f
                             : static_cast<float>(count) * kRowH;
    return std::max(0.f, total - span);
}
// The row or tile under a point of the list, or -1.
int hitItem(float x, float y, float scroll, int count, bool grid) {
    if (x < kLibX || x > kLibX + kLibW || y < kListTop || y > kListBottom)
        return -1;
    if (grid) {
        for (int i = 0; i < count; ++i)
            if (tileRect(i, scroll).expanded(6.f).contains(x, y))
                return i;
        return -1;
    }
    const int row = static_cast<int>((y - kListTop + scroll) / kRowH);
    return row >= 0 && row < count ? row : -1;
}

#ifdef SWITCHU_HOMEBREW
constexpr const char* kAssets = "romfs:";
#else
constexpr const char* kAssets = "sdmc:/switch/OmniLaunch";
#endif

std::string fmtTime(double sec) {
    if (sec < 0.0) sec = 0.0;
    int s = static_cast<int>(sec);
    int m = s / 60;
    s %= 60;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d:%02d", m, s);
    return buf;
}

std::string replaceAll(std::string s, const std::string& key, const std::string& value) {
    for (std::size_t at = s.find(key); at != std::string::npos; at = s.find(key, at + value.size()))
        s.replace(at, key.size(), value);
    return s;
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

float easeOut(float t) { t = std::clamp(t, 0.f, 1.f); return 1.f - (1.f - t) * (1.f - t) * (1.f - t); }
float smooth(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }
float ease(float k, float target, float dt, float speed) {
    k += (target - k) * std::min(1.f, dt * speed);
    return std::abs(k - target) < 0.002f ? target : k;
}

// A title wider than its space scrolls left in a loop (pause, scroll, pause)
// instead of being cut with "...", clipped to [x, x + w]. `t` is the time the
// text has been shown, so each title starts at its beginning. `bold` draws it
// twice, a hair apart (the menu has one weight).
void drawMarquee(nxui::Renderer& ren, nxui::Font& f, const std::string& s, float x, float cy, float w,
                 const nxui::Color& c, float t, bool bold = false) {
    if (s.empty())
        return;
    const nxui::Vec2 m = f.measure(s);
    const float y = cy - m.y * 0.5f;
    auto text = [&](float tx) {
        ren.drawText(s, {tx, y}, &f, c);
        if (bold)
            ren.drawText(s, {tx + 0.8f, y}, &f, c);
    };
    if (m.x <= w) {
        text(x);
        return;
    }
    constexpr float kPause = 1.6f, kSpeed = 42.f, kGap = 56.f;
    const float span = m.x + kGap;
    const float period = kPause + span / kSpeed;
    const float phase = std::fmod(std::max(0.f, t), period);
    const float off = phase < kPause ? 0.f : (phase - kPause) * kSpeed;
    ren.pushClipRect({x, y - 4.f, w, m.y + 8.f});
    text(x - off);
    if (off > 0.f)
        text(x - off + span);
    ren.popClipRect();
}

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

void CardsMusicSheet::open(home::HomeAudio& service, AppConfig& config, nxui::ThreadPool* pool) {
    m_open = true;
    m_closing = false;
    m_listOpen = false;
    m_trackMenuOpen = false;
    m_trackMenuK = 0.f;
    m_multiShareOpen = false;
    m_multiShareK = 0.f;
    m_multiShareSelection.clear();
    m_listK = 0.f;
    m_listT = 0.f;
    m_tabPos = 0.f;
    m_hlValid = false;
    m_flingV = 0.f;
    m_swapAt = -10.f;
    m_scrollHeld = false;
    m_in = 0.f;
    m_backdropCacheValid = false;
    m_zone = 0;
    m_col = 2;
    m_pool = pool;
    m_confirmDelete = false;
    m_toast.clear();
    m_cfg = &config;
    m_dirty = false;
    m_list = List::Songs;
    m_album.clear();
    m_scrub = -1.0;
    m_scrubDrag = false;
    m_tagsAsked = false;
    m_playK = service.queue != home::HomeAudio::Queue::Home && service.audio.isPlaying() && !service.audio.isPaused() ? 1.f : 0.f;
    m_lastPlayed = service.queue == home::HomeAudio::Queue::User ? service.audio.currentTrackPath() : std::string();
    m_row = std::max(0, playingRow(service));
    m_listScroll = kScrollSnap; // snap to the playing song on the first frame
}

void CardsMusicSheet::beginClose() {
    if (m_closing) return;
    m_closing = true;
    sfx(Sfx::ModalHide);
}

void CardsMusicSheet::close() {
    m_open = false;
    m_closing = false;
    m_confirmDelete = false;
    m_trackMenuOpen = false;
    m_multiShareOpen = false;
    m_scrub = -1.0;
    m_scrubDrag = false;
    if (m_dirty && m_onSave) {
        m_dirty = false;
        m_onSave();
    }
    if (m_onClosed)
        m_onClosed();
}

// Active theme songs are presented in the Themes list, not the downloaded list.
bool CardsMusicSheet::isThemeSong(const home::HomeAudio& service, const std::string& path) {
    return std::find(service.themeMusicTracks.begin(), service.themeMusicTracks.end(), path)
        != service.themeMusicTracks.end();
}

// Queue positions of the rows the Playlist tab shows, in order.
std::vector<int> CardsMusicSheet::homeQueueRows(const home::HomeAudio& service) const {
    // The downloadable library is distinct from the active mixer queue.
    const std::vector<TrackInfo>& source = service.homeTracks;
    std::vector<int> rows;
    rows.reserve(source.size());
    for (std::size_t i = 0; i < source.size(); ++i)
        if (!isThemeSong(service, source[i].path))
            rows.push_back(static_cast<int>(i));
    return rows;
}

const std::vector<TrackInfo>& CardsMusicSheet::listTracks(const home::HomeAudio& service) const {
    const std::size_t favs = m_cfg ? m_cfg->musicFavorites.size() : 0;
    const bool grouped = m_list == List::Albums || m_list == List::Artists;
    const unsigned tags = grouped && m_lib ? m_lib->tagsGen() : 0;
    if (m_listCacheValid && m_listCacheGen == service.libraryGen && m_listCacheSize == service.homeTracks.size() &&
        m_listCacheThemes == service.themeMusicTracks.size() && m_listCacheFavs == favs &&
        m_listCacheList == static_cast<int>(m_list) && m_listCachePlays == m_playsVersion &&
        m_listCacheAlbum == m_album && m_listCacheTags == tags)
        return m_listCache;
    const std::vector<TrackInfo>& source = service.homeTracks;
    std::vector<TrackInfo> out;
    out.reserve(source.size());
    for (int q : homeQueueRows(service))
        if (q >= 0 && q < static_cast<int>(source.size()))
            out.push_back(source[static_cast<std::size_t>(q)]);
    if (m_list == List::Favorites) {
        out.erase(std::remove_if(out.begin(), out.end(), [this](const TrackInfo& t) { return !isFavorite(t.path); }),
                  out.end());
    } else if (m_list == List::Top) {
        out.erase(std::remove_if(out.begin(), out.end(), [this](const TrackInfo& t) { return playsOf(t.path) <= 0; }),
                  out.end());
        std::stable_sort(out.begin(), out.end(), [this](const TrackInfo& x, const TrackInfo& y) {
            return playsOf(x.path) > playsOf(y.path);
        });
    } else if (grouped) {
        const bool albums = m_list == List::Albums;
        auto groupOf = [&](const std::string& path) { return albums ? albumOf(path) : artistOf(path); };
        if (m_album.empty()) {
            // One row (or tile) per album or artist, A-Z; the songs of each
            // are kept for its cover and count.
            m_groupPaths.clear();
            for (const auto& t : out)
                m_groupPaths[groupOf(t.path)].push_back(t.path);
            const std::string unknown = nxui::I18n::instance().tr("cards.music_artist_unknown", "Unknown artist");
            const std::string loose = nxui::I18n::instance().tr("cards.music_album_loose", "Other songs");
            std::vector<TrackInfo> groups;
            for (const auto& [name, paths] : m_groupPaths)
                groups.push_back({(albums ? "album:" : "artist:") + name, name});
            std::stable_sort(groups.begin(), groups.end(), [&](const TrackInfo& x, const TrackInfo& y) {
                // "Unknown artist" and "Other songs" go last.
                const bool xl = x.title == unknown || x.title == loose, yl = y.title == unknown || y.title == loose;
                if (xl != yl) return yl;
                return lower(x.title) < lower(y.title);
            });
            out = std::move(groups);
        } else {
            out.erase(std::remove_if(out.begin(), out.end(),
                                     [&](const TrackInfo& t) { return groupOf(t.path) != m_album; }),
                      out.end());
        }
    }
    m_listCache = std::move(out);
    m_listCacheValid = true;
    m_listCacheGen = service.libraryGen;
    m_listCacheSize = service.homeTracks.size();
    m_listCacheThemes = service.themeMusicTracks.size();
    m_listCacheFavs = favs;
    m_listCacheList = static_cast<int>(m_list);
    m_listCachePlays = m_playsVersion;
    m_listCacheAlbum = m_album;
    m_listCacheTags = tags;
    return m_listCache;
}

// The album of a song: the album in its tags, or else the folder it is in.
// Songs right in the music folder share one "Other songs" album.
std::string CardsMusicSheet::albumOf(const std::string& path) const {
    if (m_lib) {
        const auto e = m_lib->get(path);
        if (e->ready.load(std::memory_order_acquire) && !e->album.empty())
            return e->album;
    }
    const auto slash = path.find_last_of('/');
    if (slash == std::string::npos || slash == 0)
        return nxui::I18n::instance().tr("cards.music_album_loose", "Other songs");
    const auto prev = path.find_last_of('/', slash - 1);
    std::string name = path.substr(prev == std::string::npos ? 0 : prev + 1, slash - (prev == std::string::npos ? 0 : prev + 1));
    const std::string low = lower(name);
    if (low.empty() || low == "music" || low == "musica" || low == "m\xc3\xbasica" || low == "mp3" || low.find(':') != std::string::npos)
        return nxui::I18n::instance().tr("cards.music_album_loose", "Other songs");
    return name;
}

std::string CardsMusicSheet::artistOf(const std::string& path) const {
    if (m_lib) {
        const auto e = m_lib->get(path);
        if (e->ready.load(std::memory_order_acquire) && !e->artist.empty())
            return e->artist;
    }
    return nxui::I18n::instance().tr("cards.music_artist_unknown", "Unknown artist");
}

std::string CardsMusicSheet::titleOf(const TrackInfo& t) const {
    if (m_lib && !isAlbumRow(t)) {
        const auto e = m_lib->get(t.path);
        if (e->ready.load(std::memory_order_acquire) && !e->title.empty())
            return e->title;
    }
    return t.title;
}

namespace {
std::string fileKey(const std::string& path) {
    const auto slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
} // namespace

bool CardsMusicSheet::favoriteSong(const AppConfig& config, const std::string& path) {
    if (path.empty()) return false;
    const std::string k = fileKey(path);
    return std::find(config.musicFavorites.begin(), config.musicFavorites.end(), k) != config.musicFavorites.end();
}

bool CardsMusicSheet::toggleFavoriteSong(AppConfig& config, const std::string& path) {
    if (path.empty()) return false;
    const std::string k = fileKey(path);
    auto& fav = config.musicFavorites;
    const auto it = std::find(fav.begin(), fav.end(), k);
    if (it != fav.end()) {
        fav.erase(it);
        return false;
    }
    fav.push_back(k);
    return true;
}

bool CardsMusicSheet::isFavorite(const std::string& path) const {
    return m_cfg && favoriteSong(*m_cfg, path);
}

bool CardsMusicSheet::isMenuTrack(const std::string& path) const {
    if (!m_cfg) return false;
    return std::find(m_cfg->menuTracks.begin(), m_cfg->menuTracks.end(), path) != m_cfg->menuTracks.end();
}

int CardsMusicSheet::playsOf(const std::string& path) const {
    if (!m_cfg) return 0;
    const auto it = m_cfg->musicPlays.find(fileKey(path));
    return it == m_cfg->musicPlays.end() ? 0 : it->second;
}

void CardsMusicSheet::toggleFavorite(int row, const home::HomeAudio& service) {
    const auto tracks = listTracks(service);
    if (!m_cfg || row < 0 || row >= static_cast<int>(tracks.size()))
        return;
    toggleFavoritePath(tracks[static_cast<std::size_t>(row)].path);
    const int songs = static_cast<int>(listTracks(service).size());
    m_row = std::clamp(m_row, 0, std::max(0, songs - 1));
}

void CardsMusicSheet::toggleFavoritePath(const std::string& path) {
    if (!m_cfg || path.empty())
        return;
    auto& i18n = nxui::I18n::instance();
    if (toggleFavoriteSong(*m_cfg, path)) {
        m_toast = i18n.tr("cards.music_fav", "Added to favourites");
        sfx(Sfx::ThemeToggle);
        m_heartPopAt = m_time;
    } else {
        m_toast = i18n.tr("cards.music_unfav", "Removed from favourites");
        sfx(Sfx::ToggleOff);
    }
    m_toastTime = 1.6f;
    m_dirty = true;
}

void CardsMusicSheet::toggleMenuTrack(int row, const home::HomeAudio& service) {
    const auto tracks = listTracks(service);
    if (!m_cfg || row < 0 || row >= static_cast<int>(tracks.size()))
        return;
    const std::string path = tracks[static_cast<std::size_t>(row)].path;
    auto& v = m_cfg->menuTracks;
    const auto it = std::find(v.begin(), v.end(), path);
    auto& i18n = nxui::I18n::instance();
    if (it != v.end()) {
        v.erase(it);
        m_toast = v.empty() ? i18n.tr("cards.music_menu_default", "Menu music reset")
                            : i18n.tr("cards.music_menu_removed", "Removed from the menu music");
        sfx(Sfx::ToggleOff);
    } else {
        v.push_back(path);
        m_toast = i18n.tr("cards.music_menu_added", "Added to the menu music");
        sfx(Sfx::ThemeToggle);
    }
    m_toastTime = 2.2f;
    m_dirty = true;
    if (m_onMenuTracks)
        m_onMenuTracks();
}

int CardsMusicSheet::playingRow(const home::HomeAudio& service) const {
    if (service.queue != home::HomeAudio::Queue::User)
        return -1;
    const std::string path = service.audio.currentTrackPath();
    const auto& tracks = listTracks(service);
    for (std::size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].path == path)
            return static_cast<int>(i);
    return -1;
}

void CardsMusicSheet::pollThemeScan() {
    if (!m_themeScan.valid() || m_themeScan.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    try {
        m_themeScan.get();
    } catch (...) {
    }
    if (m_themeScanResult)
        m_themeTracks = std::move(*m_themeScanResult);
    m_themeScanResult.reset();
}

void CardsMusicSheet::setList(List list) {
    if (m_list == list)
        return;
    startSwap(static_cast<int>(list) > static_cast<int>(m_list) ? 1 : -1);
    m_list = list;
    m_album.clear();
    m_row = 0;
    m_listScroll = kScrollSnap;
    m_scrollHeld = false;
    m_confirmDelete = false;
    m_trackMenuOpen = false;
}

void CardsMusicSheet::playRow(int row, home::HomeAudio& service, AppConfig& config) {
    const auto tracks = listTracks(service);
    if (row < 0 || row >= static_cast<int>(tracks.size()))
        return;
    if (isAlbumRow(tracks[static_cast<std::size_t>(row)])) {
        m_album = tracks[static_cast<std::size_t>(row)].title; // open it
        startSwap(1);
        m_row = 0;
        m_listScroll = kScrollSnap;
        m_scrollHeld = false;
        sfx(Sfx::ModalShow);
        return;
    }
    const std::string path = tracks[static_cast<std::size_t>(row)].path;
    for (std::size_t i = 0; i < service.homeTracks.size(); ++i)
        if (service.homeTracks[i].path == path) {
            config.musicEnabled = true;
            service.playHomeTrack(static_cast<int>(i), config);
            service.audio.setVolume(config.playerVolume);
            return;
        }
}

void CardsMusicSheet::deleteRow(int row, home::HomeAudio& service, AppConfig& config) {
    const auto tracks = listTracks(service);
    if (row < 0 || row >= static_cast<int>(tracks.size()))
        return;
    auto& i18n = nxui::I18n::instance();
    const std::string path = tracks[static_cast<std::size_t>(row)].path;
    if (!home::HomeAudio::isCustomTrack(path)) {
        m_toast = i18n.tr("media.delete_theme_song", "Theme songs are removed with their theme.");
        m_toastTime = 2.5f;
        return;
    }
    if (!m_confirmDelete) {
        m_confirmDelete = true;
        m_toast = i18n.tr("cards.music_delete_confirm", "A: delete  ·  B: cancel");
        m_toastTime = 3.f;
        return;
    }
    m_confirmDelete = false;
    if (service.audio.currentTrackPath() == path)
        service.finishUserSession(config, {}); // release the file before deletion
    if (home::HomeAudio::deleteCustomTrack(path)) {
        m_toast = i18n.tr("media.deleted", "Song deleted.");
        sfx(Sfx::ToggleOff);
    } else {
        m_toast = i18n.tr("media.delete_failed", "The song could not be deleted.");
    }
    m_toastTime = 2.f;
    if (m_onDeleted)
        m_onDeleted();
    const int songs = static_cast<int>(listTracks(service).size());
    m_row = std::clamp(m_row, 0, std::max(0, songs - 1));
}

void CardsMusicSheet::controlAction(int col, home::HomeAudio& service, AppConfig& config) {
    AudioManager& audio = service.audio;
    switch (col) {
    case 0:
        audio.setShuffle(!audio.isShuffle());
        config.customBgmShuffle = audio.isShuffle(); // shared with Classic, saved with the config
        m_toast = nxui::I18n::instance().tr(audio.isShuffle() ? "cards.shuffle_on" : "cards.shuffle_off",
                                            audio.isShuffle() ? "Shuffle on" : "In order");
        m_toastTime = 1.6f;
        break;
    case 1:
        if (service.queue != home::HomeAudio::Queue::Home)
            audio.previousTrack();
        break;
    case 2:
        // OmniLaunch-Mod: this is the player for the owner's own songs. Play
        // starts the selected song (the menu music stops); Stop ends it and
        // the menu music comes back.
        if (service.queue == home::HomeAudio::Queue::Home) {
            const auto& tracks = listTracks(service);
            const bool songRow = m_row >= 0 && m_row < static_cast<int>(tracks.size()) &&
                                 !isAlbumRow(tracks[static_cast<std::size_t>(m_row)]);
            if (tracks.empty()) {
                m_toast = nxui::I18n::instance().tr("cards.music_empty_hint",
                                                    "Copy MP3 files to Prisma HOME/Musica.");
                m_toastTime = 3.f;
            } else if (songRow) {
                playRow(m_row, service, config);
            } else {
                // On an album or artist: the first song of the library.
                const auto rows = homeQueueRows(service);
                if (!rows.empty()) {
                    config.musicEnabled = true;
                    service.playHomeTrack(rows.front(), config);
                    service.audio.setVolume(config.playerVolume);
                }
            }
        } else if (audio.isPaused()) {
            audio.resume();
        } else {
            service.queue = home::HomeAudio::Queue::User; // finishUserSession restores the menu music
            service.finishUserSession(config, {});
        }
        break;
    case 3:
        if (service.queue != home::HomeAudio::Queue::Home)
            audio.nextTrack();
        break;
    case 4:
        // Off (the list plays once, then the menu music) -> whole list ->
        // this song -> off. Saved with the config, like shuffle.
        if (audio.isRepeat()) {
            audio.setRepeat(false);
            audio.setRepeatAll(false);
        } else if (audio.isRepeatAll()) {
            audio.setRepeatAll(false);
            audio.setRepeat(true);
        } else {
            audio.setRepeatAll(true);
        }
        config.bgmRepeat = audio.isRepeat();
        config.playerRepeatAll = audio.isRepeatAll();
        m_toast = nxui::I18n::instance().tr(audio.isRepeat() ? "cards.repeat_one"
                                            : audio.isRepeatAll() ? "cards.repeat_all" : "cards.repeat_off",
                                            audio.isRepeat() ? "Repeat this song" : audio.isRepeatAll() ? "Repeat the list" : "Repeat off");
        m_toastTime = 1.6f;
        break;
    default:
        break;
    }
    m_scrub = -1.0;
    const int now = playingRow(service);
    if (now >= 0 && !m_listOpen)
        m_row = now;
}

// The progress bar: the song jumps to the chosen second (Ronda 78).
void CardsMusicSheet::finishScrub(home::HomeAudio& service) {
    if (m_scrub < 0.0)
        return;
    const double want = std::max(0.05, m_scrub);
    m_scrub = -1.0;
    if (service.queue == home::HomeAudio::Queue::Home)
        return;
    if (!service.audio.seekTo(want)) {
        // Near the end, or a file that cannot jump: the next song is the end.
        const double len = service.audio.trackDurationSeconds();
        if (len > 0.0 && want >= len - 1.0)
            service.audio.nextTrack();
    }
    sfx(Sfx::Navigate);
}

bool CardsMusicSheet::handleInput(const nxui::Input& in, home::HomeAudio& service, AppConfig& config) {
    using B = nxui::Button;
    if (!m_open || m_closing || m_in < 0.6f)
        return true;
    if (m_trackMenuOpen || m_trackMenuK > 0.02f) {
        if (!m_trackMenuOpen)
            return true;
        if (in.isDown(B::B)) {
            m_trackMenuOpen = false;
            sfx(Sfx::ModalHide);
        } else if (in.isStep(B::DUp) || in.isStep(B::LStickU)) {
            m_trackAction = std::max(0, m_trackAction - 1);
            sfx(Sfx::Navigate);
        } else if (in.isStep(B::DDown) || in.isStep(B::LStickD)) {
            m_trackAction = std::min(4, m_trackAction + 1);
            sfx(Sfx::Navigate);
        } else if (in.isDown(B::A)) {
            const auto& tracks = listTracks(service);
            const bool validRow = m_row >= 0 && m_row < static_cast<int>(tracks.size());
            const bool albumRow = validRow && isAlbumRow(tracks[static_cast<std::size_t>(m_row)]);
            if (validRow && !albumRow) {
                if (m_trackAction == 0) {
                    toggleFavorite(m_row, service);
                } else if (m_trackAction == 1) {
                    toggleMenuTrack(m_row, service);
                } else if (m_trackAction == 2) {
                    if (m_onShare)
                        m_onShare({tracks[static_cast<std::size_t>(m_row)].path});
                } else if (m_trackAction == 3) {
                    m_multiShareSelection.clear();
                    m_multiShareOpen = true;
                    m_multiShareK = 0.f;
                    sfx(Sfx::ModalShow);
                } else {
                    deleteRow(m_row, service, config);
                }
            }
            m_trackMenuOpen = false;
            return true;
        }
        return true;
    }
    if (m_multiShareOpen || m_multiShareK > 0.02f) {
        if (!m_multiShareOpen)
            return true;
        const auto& tracks = listTracks(service);
        const int songs = static_cast<int>(tracks.size());
        const float x = in.touchX(), y = in.touchY();
        if (in.isDown(B::B)) {
            m_multiShareOpen = false;
            sfx(Sfx::ModalHide);
        } else if (in.isStep(B::DUp) || in.isStep(B::LStickU)) {
            m_row = std::max(0, m_row - 1);
            m_zone = 2;
            m_scrollHeld = false;
        } else if (in.isStep(B::DDown) || in.isStep(B::LStickD)) {
            m_row = std::min(std::max(0, songs - 1), m_row + 1);
            m_zone = 2;
            m_scrollHeld = false;
        } else if (in.isDown(B::A) && m_row >= 0 && m_row < songs &&
                   !isAlbumRow(tracks[static_cast<std::size_t>(m_row)])) {
            const auto& path = tracks[static_cast<std::size_t>(m_row)].path;
            const auto selectedPath = std::find(m_multiShareSelection.begin(), m_multiShareSelection.end(), path);
            const bool selected = selectedPath == m_multiShareSelection.end();
            if (selected) {
                m_multiShareSelection.push_back(path);
            } else {
                m_multiShareSelection.erase(selectedPath);
            }
            sfx(selected ? Sfx::ThemeToggle : Sfx::ToggleOff);
        } else if (in.isDown(B::X)) {
            const auto& paths = m_multiShareSelection;
            if (!paths.empty() && m_onShare) {
                m_onShare(paths);
                m_multiShareOpen = false;
            } else {
                m_toast = nxui::I18n::instance().tr("cards.music_share_choose", "Select at least one song.");
                m_toastTime = 1.8f;
            }
        } else if (in.touchUp()) {
            const int row = hitItem(x, y, m_listScroll, songs, false);
            if (row >= 0 && !isAlbumRow(tracks[static_cast<std::size_t>(row)])) {
                m_row = row;
                const auto& path = tracks[static_cast<std::size_t>(row)].path;
                const auto selectedPath = std::find(m_multiShareSelection.begin(), m_multiShareSelection.end(), path);
                if (selectedPath == m_multiShareSelection.end())
                    m_multiShareSelection.push_back(path);
                else
                    m_multiShareSelection.erase(selectedPath);
            }
        }
        return true;
    }
    if (m_confirmDelete) {
        if (in.isDown(B::B)) {
            m_confirmDelete = false;
            m_toast = nxui::I18n::instance().tr("cards.music_delete_cancelled", "Deletion cancelled.");
            m_toastTime = 1.6f;
            sfx(Sfx::ModalHide);
        } else if (in.isDown(B::A)) {
            deleteRow(m_row, service, config);
        }
        return true;
    }
    if (handleTouch(in, service, config))
        return true;

    // ZL / ZR: previous / next song, from anywhere (OmniLaunch-Mod).
    if (in.isDown(B::ZL) || in.isDown(B::ZR)) {
        controlAction(in.isDown(B::ZL) ? 1 : 3, service, config);
        sfx(Sfx::Navigate);
        return true;
    }
    if (in.isDown(B::Plus)) {
        beginClose();
        return true;
    }

    const bool left = in.isDown(B::DLeft) || in.isDown(B::LStickL);
    const bool right = in.isDown(B::DRight) || in.isDown(B::LStickR);
    const bool up = in.isDown(B::DUp) || in.isDown(B::LStickU);
    const bool down = in.isDown(B::DDown) || in.isDown(B::LStickD);
    const bool heldLeft = in.isHeld(B::DLeft) || in.isHeld(B::LStickL);
    const bool heldRight = in.isHeld(B::DRight) || in.isHeld(B::LStickR);
    const bool heldUp = in.isHeld(B::DUp) || in.isHeld(B::LStickU);
    const bool heldDown = in.isHeld(B::DDown) || in.isHeld(B::LStickD);

    // Held directions repeat (volume sweep, progress, long lists).
    constexpr float kDelay = 0.38f, kRate = 0.07f;
    const int dir = heldLeft == heldRight ? 0 : (heldLeft ? -1 : 1);
    const int vdir = heldUp == heldDown ? 0 : (heldUp ? -1 : 1);
    bool repeatH = false, repeatV = false;
    if (dir != 0 && dir == m_repeatDir && !left && !right) {
        m_repeatTimer -= 1.f / 60.f;
        if (m_repeatTimer <= 0.f) { m_repeatTimer = kRate; repeatH = true; }
    } else if (vdir != 0 && vdir * 2 == m_repeatDir && !up && !down) {
        m_repeatTimer -= 1.f / 60.f;
        if (m_repeatTimer <= 0.f) { m_repeatTimer = kRate; repeatV = true; }
    }
    if (left || right) { m_repeatDir = left ? -1 : 1; m_repeatTimer = kDelay; }
    else if (up || down) { m_repeatDir = up ? -2 : 2; m_repeatTimer = kDelay; }
    else if (dir == 0 && vdir == 0) m_repeatDir = 0;

    const bool local = service.queue != home::HomeAudio::Queue::Home;
    auto openLibrary = [&]() {
        // The library opens on the tab it was left on (Songs the first time).
        m_listOpen = true;
        m_zone = 2;
        const int now = playingRow(service);
        if (now >= 0) m_row = now;
        m_listScroll = kScrollSnap;
        m_scrollHeld = false;
        m_hlValid = false;
        m_flingV = 0.f;
        sfx(Sfx::ModalShow);
    };
    auto backToPlayer = [&]() {
        m_listOpen = false;
        m_zone = 0;
        m_col = 2;
        m_flingV = 0.f;
        sfx(Sfx::ModalHide);
    };

    if (m_listOpen) {
        // The library: B steps out of an album or artist, then back to the player.
        if (in.isDown(B::B)) {
            if ((m_list == List::Albums || m_list == List::Artists) && !m_album.empty()) {
                const std::string was = m_album;
                m_album.clear();
                const auto& groups = listTracks(service);
                m_row = 0;
                for (std::size_t i = 0; i < groups.size(); ++i)
                    if (groups[i].title == was) m_row = static_cast<int>(i);
                m_listScroll = kScrollSnap;
                m_scrollHeld = false;
                m_zone = 2;
                startSwap(-1);
                sfx(Sfx::ModalHide);
            } else {
                // Back to the player, on the button that opened the library.
                m_listOpen = false;
                m_zone = 3;
                m_col = 0;
                m_flingV = 0.f;
                sfx(Sfx::ModalHide);
            }
            return true;
        }
        if (in.isDown(B::L) || in.isDown(B::R)) {
            const int n = (static_cast<int>(m_list) + (in.isDown(B::L) ? kLists - 1 : 1)) % kLists;
            setList(static_cast<List>(n));
            m_zone = 2;
            sfx(Sfx::PageChange);
            return true;
        }
        const auto& tracks = listTracks(service);
        const int songs = static_cast<int>(tracks.size());
        if (m_zone == 5) {
            // The bar at the bottom: the song (back to the player), previous,
            // play / pause, next.
            if (left && m_col > 0) { --m_col; sfx(Sfx::Navigate); }
            else if (right && m_col < 3) { ++m_col; sfx(Sfx::Navigate); }
            else if (up && songs > 0) { m_zone = 2; m_scrollHeld = false; sfx(Sfx::Navigate); }
            if (in.isDown(B::A)) {
                if (m_col == 0) backToPlayer();
                else controlAction(m_col, service, config); // 1 previous, 2 play / pause, 3 next
            }
            if (in.isDown(B::X)) controlAction(2, service, config);
            return true;
        }
        m_zone = 2;
        const bool grid = gridShown();
        const int stepV = (up || (repeatV && vdir < 0)) ? -1 : (down || (repeatV && vdir > 0)) ? 1 : 0;
        const int stepH = grid ? ((left || (repeatH && dir < 0)) ? -1 : (right || (repeatH && dir > 0)) ? 1 : 0) : 0;
        if (stepV != 0 || stepH != 0) { m_scrollHeld = false; m_flingV = 0.f; } // the list follows the chosen row again
        const int was = m_row;
        if (grid) {
            if (stepH < 0 && m_row % kCols > 0) --m_row;
            else if (stepH > 0 && m_row % kCols < kCols - 1 && m_row + 1 < songs) ++m_row;
            if (stepV < 0 && m_row >= kCols) m_row -= kCols;
            else if (stepV > 0) {
                if (m_row + kCols < songs) m_row += kCols;
                else if (m_row / kCols < (songs - 1) / kCols) m_row = songs - 1; // the last, shorter row
                else if (down) { m_zone = 5; m_col = 2; }
            }
        } else {
            if (stepV < 0 && m_row > 0) --m_row;
            else if (stepV > 0 && m_row + 1 < songs) ++m_row;
            else if (down && (m_row + 1 >= songs)) { m_zone = 5; m_col = 2; }
        }
        if (m_row != was || m_zone == 5) sfx(Sfx::Navigate);
        if (m_zone == 5) return true;
        if (in.isDown(B::A) && m_row >= 0 && m_row < songs)
            playRow(m_row, service, config);
        const bool albumRow = m_row >= 0 && m_row < songs && isAlbumRow(tracks[static_cast<std::size_t>(m_row)]);
        if (!albumRow && songs > 0) {
            if (in.isDown(B::X)) toggleFavorite(m_row, service);
            if (in.isDown(B::Y)) {
                m_trackAction = 0;
                m_trackMenuOpen = true;
                sfx(Sfx::ModalShow);
            }
            if (in.isDown(B::Minus)) deleteRow(m_row, service, config);
        }
        return true;
    }

    if (in.isDown(B::B)) {
        beginClose();
        return true;
    }
    const bool canHeart = local && !service.audio.currentTrackPath().empty();
    if (m_zone == 6) {
        // The heart, at the end of the title.
        if (!canHeart || down) m_zone = (local && service.audio.trackDurationSeconds() > 0.0) ? 4 : 0;
        if (in.isDown(B::A) && canHeart) toggleFavoritePath(service.audio.currentTrackPath());
        if (in.isDown(B::X)) controlAction(2, service, config);
    } else if (m_zone == 4) {
        // The progress bar: left / right choose the second; the song jumps
        // there once the stick rests (or at once with A).
        const double length = local ? service.audio.trackDurationSeconds() : 0.0;
        if (down || length <= 0.0) {
            finishScrub(service);
            m_zone = 0;
        } else if (up && canHeart) {
            finishScrub(service);
            m_zone = 6;
        }
        const int st = (left || (repeatH && dir < 0)) ? -1 : (right || (repeatH && dir > 0)) ? 1 : 0;
        if (st != 0 && length > 0.0 && m_zone == 4) {
            if (m_scrub < 0.0) m_scrub = service.audio.trackPositionSeconds();
            m_scrub = std::clamp(m_scrub + 5.0 * st, 0.0, length);
            m_scrubIdle = 0.f;
        }
        if (in.isDown(B::A)) finishScrub(service);
        if (in.isDown(B::X)) controlAction(2, service, config);
    } else if (m_zone == 0) {
        if (left && m_col > 0) --m_col;
        else if (right && m_col < 4) ++m_col;
        else if (down) m_zone = 1;
        else if (up && local && service.audio.trackDurationSeconds() > 0.0) m_zone = 4;
        else if (up && canHeart) m_zone = 6;
        if (in.isDown(B::A)) controlAction(m_col, service, config);
        if (in.isDown(B::X)) controlAction(2, service, config);
    } else if (m_zone == 1) {
        if (up) m_zone = 0;
        else if (down) { m_zone = 3; m_col = 0; }
        const int step = (left || (repeatH && dir < 0)) ? -1 : (right || (repeatH && dir > 0)) ? 1 : 0;
        if (step != 0 && m_zone == 1) {
            // The player's own volume (the menu music keeps its own).
            const float v = std::clamp(config.playerVolume + 0.05f * static_cast<float>(step), 0.f, 1.f);
            config.playerVolume = v;
            m_dirty = true;
            if (service.queue != home::HomeAudio::Queue::Home)
                service.audio.setVolume(v);
        }
        if (in.isDown(B::X)) controlAction(2, service, config);
    } else {
        // The library button, bottom left.
        m_zone = 3;
        m_col = 0;
        if (up) { m_zone = 1; m_col = 2; }
        else if (in.isDown(B::A)) openLibrary();
        if (in.isDown(B::X)) controlAction(2, service, config);
    }
    return true;
}

// Touch: drag the progress or the volume, tap a control, a tab, a song or a
// tile; drag the list to scroll it. Ronda 79: the list follows the finger
// past its ends with resistance and springs back, and a flick keeps it going.
bool CardsMusicSheet::handleTouch(const nxui::Input& in, home::HomeAudio& service, AppConfig& config) {
    const float x = in.touchX(), y = in.touchY();
    const bool list = m_listOpen;
    const bool local = service.queue != home::HomeAudio::Queue::Home;
    const double length = local ? service.audio.trackDurationSeconds() : 0.0;
    if (in.touchDown()) {
        m_touchY0 = y;
        m_touchScroll0 = m_listScroll <= kScrollSnap * 0.5f ? 0.f : m_listScroll;
        m_touchDragged = false;
        m_touching = true;
        m_flingV = 0.f; // a finger on a moving list stops it, as on a phone
        m_touchV = 0.f;
        m_lastTouchY = y;
        m_lastTouchT = m_time;
        m_volDrag = !list && x >= kVolume.x - 14.f && x <= kVolume.right() + 14.f && std::abs(y - kVolume.y - 3.f) < 24.f;
        m_scrubDrag = !list && length > 0.0 && x >= kProgress.x - 10.f && x <= kProgress.right() + 10.f &&
                      std::abs(y - kProgress.y - 3.f) < 24.f;
    }
    if (in.isTouching()) {
        if (m_volDrag) {
            m_zone = 1;
            const float v = std::clamp((x - kVolume.x) / kVolume.width, 0.f, 1.f);
            config.playerVolume = v;
            m_dirty = true;
            if (service.queue != home::HomeAudio::Queue::Home)
                service.audio.setVolume(v);
            return true;
        }
        if (m_scrubDrag) {
            m_zone = 4;
            m_scrub = std::clamp(static_cast<double>((x - kProgress.x) / kProgress.width), 0.0, 1.0) * length;
            m_scrubIdle = 0.f;
            return true;
        }
        if (list && m_touchY0 >= kListTop - 10.f && m_touchY0 <= kListBottom &&
            (m_touchDragged || std::abs(y - m_touchY0) > 10.f)) {
            if (!m_touchDragged) {
                m_touchDragged = true;
                m_touchY0 = y; // no jump when the drag starts
                m_touchScroll0 = m_listScroll <= kScrollSnap * 0.5f ? 0.f : m_listScroll;
            }
            const int count = static_cast<int>(listTracks(service).size());
            const float top = maxScrollFor(count, gridShown());
            float raw = m_touchScroll0 - (y - m_touchY0);
            // Past either end it moves at a third of the finger's speed.
            if (raw < 0.f) raw *= 0.35f;
            else if (raw > top) raw = top + (raw - top) * 0.35f;
            m_listScroll = raw;
            m_scrollHeld = true;
            const float dtT = m_time - m_lastTouchT;
            if (dtT > 0.f) {
                const float v = -(y - m_lastTouchY) / dtT;
                m_touchV = m_touchV * 0.4f + v * 0.6f;
                m_lastTouchY = y;
                m_lastTouchT = m_time;
            }
        }
        return true;
    }
    if (!in.touchUp())
        return false;
    m_touching = false;
    if (m_scrubDrag) {
        m_scrubDrag = false;
        finishScrub(service);
        return true;
    }
    if (m_volDrag) {
        m_volDrag = false;
        return true;
    }
    if (m_touchDragged) {
        m_touchDragged = false;
        // A finger still for a moment before letting go leaves the list where it is.
        m_flingV = m_time - m_lastTouchT < 0.1f ? std::clamp(m_touchV, -4200.f, 4200.f) : 0.f;
        if (std::abs(m_flingV) < 120.f) m_flingV = 0.f;
        return true;
    }
    if (list) {
        for (int i = 0; i < kLists; ++i) {
            if (tabRect(i, 0.f).expanded(4.f).contains(x, y)) {
                if (static_cast<List>(i) != m_list) {
                    sfx(Sfx::PageChange);
                    setList(static_cast<List>(i)); // starts at its first row
                }
                m_zone = 2;
                return true;
            }
        }
        if (kBar.expanded(6.f).contains(x, y)) {
            for (int c = 1; c <= 3; ++c)
                if (std::hypot(x - barButton(c).x, y - barButton(c).y) < 30.f) {
                    m_zone = 5;
                    m_col = c;
                    controlAction(c, service, config);
                    return true;
                }
            m_listOpen = false; // the song: back to the player
            m_zone = 0;
            m_col = 2;
            m_flingV = 0.f;
            sfx(Sfx::ModalHide);
            return true;
        }
        const int count = static_cast<int>(listTracks(service).size());
        const int row = hitItem(x, y, m_listScroll, count, gridShown());
        if (row >= 0) {
            m_zone = 2;
            m_row = row;
            m_scrollHeld = true; // a tap does not move the list
            playRow(row, service, config);
        }
        return true;
    }
    if (kLibButton.expanded(6.f).contains(x, y)) {
        m_zone = 3;
        m_col = 0;
        m_listOpen = true;
        m_zone = 2;
        const int now = playingRow(service);
        if (now >= 0) m_row = now;
        m_listScroll = kScrollSnap;
        m_scrollHeld = false;
        m_hlValid = false;
        sfx(Sfx::ModalShow);
        return true;
    }
    if (local && !service.audio.currentTrackPath().empty() && std::hypot(x - kHeart.x, y - kHeart.y) < 30.f) {
        m_zone = 6;
        toggleFavoritePath(service.audio.currentTrackPath());
        return true;
    }
    for (int i = 0; i < 5; ++i) {
        if (std::hypot(x - controlX(i), y - kControlsY) < controlR(i) + 6.f) {
            m_zone = 0;
            m_col = i;
            controlAction(i, service, config);
            return true;
        }
    }
    if (kArt.contains(x, y)) {
        controlAction(2, service, config); // tap the cover: play / pause
        return true;
    }
    return true;
}

void CardsMusicSheet::update(float dt, home::HomeAudio& service) {
    if (!m_open)
        return;
    // The tags of the whole library, read once in the background (the
    // albums and artists come from them).
    if (m_lib && !m_tagsAsked) {
        m_tagsAsked = true;
        for (const auto& t : service.homeTracks)
            m_lib->get(t.path);
    }
    // A new song of the owner's started: count it, and fetch its cover.
    if (service.queue == home::HomeAudio::Queue::User) {
        const std::string path = service.audio.currentTrackPath();
        if (!path.empty() && path != m_lastPlayed) {
            m_lastPlayed = path;
            m_scrub = -1.0;
            if (m_cfg) {
                ++m_cfg->musicPlays[fileKey(path)];
                ++m_playsVersion;
                m_dirty = true;
            }
        }
    }
    {
        const bool local = service.queue != home::HomeAudio::Queue::Home && service.audio.isPlaying();
        std::string want = local ? service.audio.currentTrackPath() : std::string();
        if (want.empty()) {
            const auto& t = listTracks(service);
            if (m_zone == 2 && m_row >= 0 && m_row < static_cast<int>(t.size()) && !isAlbumRow(t[static_cast<std::size_t>(m_row)]))
                want = t[static_cast<std::size_t>(m_row)].path;
        }
        if (want != m_coverFor)
            requestCover(want);
    }
    if (m_closing) {
        m_in = std::max(0.f, m_in - dt / 0.2f);
        if (m_in <= 0.f) {
            close();
            return;
        }
    } else if (m_in < 1.f) {
        m_in = std::min(1.f, m_in + dt / 0.26f);
    }
    // The library comes and goes over a fixed 0.34 s, eased at both ends
    // (an exponential ease started with a jolt).
    m_listT = std::clamp(m_listT + (m_listOpen ? dt : -dt) / 0.34f, 0.f, 1.f);
    m_listK = smooth(m_listT);
    m_tabPos = ease(m_tabPos, static_cast<float>(m_list), dt, 16.f);
    m_trackMenuK = ease(m_trackMenuK, m_trackMenuOpen ? 1.f : 0.f, dt, 14.f);
    m_multiShareK = ease(m_multiShareK, m_multiShareOpen ? 1.f : 0.f, dt, 12.f);
    if (m_toastTime > 0.f) {
        m_toastTime -= dt;
        if (m_toastTime <= 0.f) {
            m_toast.clear();
            m_confirmDelete = false;
        }
    }

    const AudioManager& audio = service.audio;
    // Only the owner's own music counts here (OmniLaunch-Mod): the automatic
    // HOME background music is not shown as "playing" in this player.
    const bool local = service.queue != home::HomeAudio::Queue::Home;
    const bool playing = local && audio.isPlaying() && !audio.isPaused();
    // The cover breathes out when the song plays and in when it pauses, with
    // a soft settle (as on iOS).
    m_playK = ease(m_playK, playing ? 1.f : 0.f, dt, 7.f);
    m_progK = ease(m_progK, (!m_listOpen && (m_zone == 4 || m_scrubDrag)) ? 1.f : 0.f, dt, 14.f);
    m_volK = ease(m_volK, (!m_listOpen && (m_zone == 1 || m_volDrag)) ? 1.f : 0.f, dt, 14.f);
    // The chosen second is applied once the stick rests a moment.
    if (m_scrub >= 0.0 && !m_scrubDrag) {
        m_scrubIdle += dt;
        if (m_scrubIdle > 0.45f && m_repeatDir == 0)
            finishScrub(service);
    }
    float target[AudioManager::kBands]{};
    audio.spectrum(target);
    // Up quickly, down slowly, as the CardsNX bars.
    for (int i = 0; i < AudioManager::kBands; ++i) {
        const float t = playing ? target[i] : 0.f;
        float& v = m_viz[i];
        v = t > v ? v + (t - v) * 0.6f : std::max(t, v - dt * 1.4f);
    }
    float bass = 0.f;
    for (int i = 0; i < 8; ++i) bass += m_viz[i] / 8.f;
    m_bass += (bass - m_bass) * 0.25f;
    m_time += dt;

    const int count = static_cast<int>(listTracks(service).size());
    if (m_row >= count) m_row = std::max(0, count - 1);
    if (m_listOpen && m_zone == 2 && count == 0) m_zone = 5;
    // A newly chosen row scrolls its title from the beginning.
    const int rowKey = m_zone == 2 ? static_cast<int>(m_list) * 100000 + m_row : -1;
    if (rowKey != m_rowKey) {
        m_rowKey = rowKey;
        m_rowSince = m_time;
    }
    const bool grid = gridShown();
    const float span = kListBottom - kListTop;
    const float unit = grid ? kTileH : kRowH;
    const float at = grid ? static_cast<float>(m_row / kCols) : static_cast<float>(m_row);
    const float want = std::clamp(at * unit - span * 0.5f + unit * 0.5f, 0.f, maxScrollFor(count, grid));
    if (m_listScroll <= kScrollSnap * 0.5f) m_listScroll = want; // a new list: straight to its place
    if (!m_scrollHeld && m_zone == 2) // the finger's scroll stays where it was left
        m_listScroll += (want - m_listScroll) * std::min(1.f, dt * 12.f);
    if (m_scrollHeld && !m_touching) {
        // A flick keeps the list going and slows down; past an end it springs back.
        const float top = maxScrollFor(count, grid);
        if (m_flingV != 0.f) {
            m_listScroll += m_flingV * dt;
            m_flingV *= std::exp(-dt * 3.4f);
            if (std::abs(m_flingV) < 25.f) m_flingV = 0.f;
            if (m_listScroll < -40.f || m_listScroll > top + 40.f) m_flingV = 0.f;
        }
        if (m_flingV == 0.f) {
            const float in = std::clamp(m_listScroll, 0.f, top);
            m_listScroll += (in - m_listScroll) * std::min(1.f, dt * 14.f);
            if (std::abs(in - m_listScroll) < 0.5f) m_listScroll = in;
        }
    }
    // The highlight glides from row to row (content coordinates, so it does
    // not lag behind the scroll).
    {
        const float tx = grid ? static_cast<float>(m_row % kCols) * (kTile + kTileGap) : 0.f;
        const float ty = grid ? static_cast<float>(m_row / kCols) * kTileH : static_cast<float>(m_row) * kRowH;
        if (!m_hlValid || m_zone != 2) {
            m_hlX = tx;
            m_hlY = ty;
            m_hlValid = m_zone == 2;
        } else {
            m_hlX = ease(m_hlX, tx, dt, 20.f);
            m_hlY = ease(m_hlY, ty, dt, 20.f);
        }
    }
}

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
    {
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
        const float al = a * playerA;
        const float lift = -24.f * k; // it steps back as the library comes
        // The cover: full size while it plays, smaller while paused.
        const float sc = 0.84f + 0.16f * m_playK;
        const float side = kArt.width * sc;
        const nxui::Rect cv{kArt.x + (kArt.width - side) * 0.5f, kArt.y + (kArt.height - side) * 0.5f + dy + lift, side, side};
        // Its shadow: deeper while it plays (the cover "lifts").
        for (int i = 0; i < 4; ++i) {
            const float grow = 6.f + i * 7.f;
            ren.drawRoundedRect({cv.x - grow * 0.5f, cv.y + 10.f + 8.f * m_playK + i * 2.f, cv.width + grow, cv.height + grow * 0.6f},
                                {0.f, 0.f, 0.f, (0.10f + 0.06f * m_playK - i * 0.022f) * al}, 22.f + i * 4.f);
        }
        const bool coverComing = m_coverOld && m_coverPending && !m_coverUploaded;
        const float tileK = 1.f - (coverComing ? 1.f : std::max(inK, outK));
        if (tileK > 0.f) {
            ren.drawRoundedRect(cv, {0.20f, 0.22f, 0.28f, tileK * al}, 18.f);
            chrome.icon(ren, "music", cv.x + cv.width * 0.5f, cv.y + cv.height * 0.5f, cv.width * 0.25f,
                        white.withAlpha(0.5f * tileK * al));
        }
        if (m_coverOld && outK > 0.f)
            CardsChrome::drawCover(ren, m_coverOld.get(), cv, 18.f, white.withAlpha(al * outK));
        if (m_cover && inK > 0.f)
            CardsChrome::drawCover(ren, m_cover.get(), cv, 18.f, white.withAlpha(al * inK));

        // Name (bold), artist and album, the place in the list.
        const float y0 = dy + lift;
        drawMarquee(ren, tf, song, kInfoX, kTitleY + y0, kInfoW - 64.f, white.withAlpha(al), m_time - m_titleSince, true);
        // The heart: filled and pink for a favourite; it grows a little when it fills.
        if (local && !nowPath.empty()) {
            const bool fav = isFavorite(nowPath);
            const nxui::Vec2 h{kHeart.x, kHeart.y + y0};
            if (m_zone == 6 && !m_listOpen) {
                ren.drawCircle(h, 24.f, {1.f, 1.f, 1.f, 0.12f * al}, 32);
                ren.drawRoundedRectOutline({h.x - 27.f, h.y - 27.f, 54.f, 54.f}, CardsChrome::accent(ring * al), 27.f, 2.f);
            }
            const float pop = std::clamp((m_time - m_heartPopAt) / 0.32f, 0.f, 1.f);
            const float grow = fav ? 1.f + 0.28f * std::sin(pop * 3.14159f) : 1.f;
            chrome.icon(ren, fav ? "heart_fill" : "heart", h.x, h.y, 30.f * grow,
                        fav ? nxui::Color{1.f, 0.36f, 0.47f, al} : white.withAlpha(0.8f * al));
        }
        chrome.textMarquee(ren, lf, sub, kInfoX, kArtistY + y0, kInfoW, muted.withAlpha(al));
        if (!count.empty())
            chrome.textMid(ren, sf, count, kInfoX, kCountY + y0, white.withAlpha(0.38f * al));

        // Progress: thin; thicker while chosen or dragged.
        {
            const float h = kProgress.height + 6.f * m_progK;
            const nxui::Rect bar{kProgress.x, kProgress.y + y0 + kProgress.height * 0.5f - h * 0.5f, kProgress.width, h};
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
            const float ty = kProgress.y + y0 + 26.f;
            chrome.textMid(ren, sf, left, bar.x, ty, muted.withAlpha(al));
            chrome.textMid(ren, sf, right, bar.right() - sf.measure(right).x, ty, muted.withAlpha(al));
        }

        // Controls: big glyphs without circles; shuffle and repeat small at
        // the ends, on a soft square while on. The chosen one gets a platter.
        const char* glyphs[5] = {"shuffle", "prev", playing ? "pause" : "play", "next", "repeat"};
        for (int i = 0; i < 5; ++i) {
            const nxui::Vec2 b{controlX(i), kControlsY + y0};
            const bool on = (i == 0 && audio.isShuffle()) || (i == 4 && (audio.isRepeat() || audio.isRepeatAll()));
            const float r = controlR(i);
            const bool focus = m_zone == 0 && m_col == i && !m_listOpen;
            if (on)
                ren.drawRoundedRect({b.x - 22.f, b.y - 22.f, 44.f, 44.f}, {1.f, 1.f, 1.f, 0.24f * al}, 12.f);
            if (focus) {
                const nxui::Rect p{b.x - r, b.y - r, r * 2.f, r * 2.f};
                ren.drawRoundedRect(p, {1.f, 1.f, 1.f, 0.12f * al}, r);
                ren.drawRoundedRectOutline(p.expanded(3.f), CardsChrome::accent(ring * al), r + 3.f, 2.5f);
            }
            const float size = i == 2 ? 58.f : (i == 1 || i == 3) ? 42.f : 26.f;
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
            const float h = kVolume.height + 6.f * m_volK;
            const nxui::Rect vol{kVolume.x, kVolume.y + y0 + kVolume.height * 0.5f - h * 0.5f, kVolume.width, h};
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
            const bool focus = m_zone == 3 && !m_listOpen;
            ren.drawRoundedRect(b, {1.f, 1.f, 1.f, (focus ? 0.20f : 0.12f) * al}, b.height * 0.5f);
            if (focus)
                ren.drawRoundedRectOutline(b.expanded(3.f), CardsChrome::accent(ring * al), b.height * 0.5f + 3.f, 2.f);
            chrome.icon(ren, "playlist", b.x + 30.f, b.y + b.height * 0.5f, 26.f, white.withAlpha(0.95f * al));
            const std::string label = chrome.fit(pf, i18n.tr("cards.music_library", "Library"), b.width - 64.f);
            chrome.textMid(ren, pf, label, b.x + 52.f, b.y + b.height * 0.5f, white.withAlpha(0.95f * al));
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
    (void)lf;
    (void)kAssets;
}

namespace {
// The picture inside an MP3's ID3v2 tag (APIC) or an OGG's comments, or a picture next to the
// file: <song>.jpg/.png, cover.jpg, folder.jpg. CPU only (worker thread).
bool readSongCover(const std::string& path, std::vector<std::uint8_t>& out) {
    out.clear();
    const auto slash = path.find_last_of('/');
    const auto dot = path.find_last_of('.');
    const std::string dir = slash == std::string::npos ? std::string() : path.substr(0, slash);
    const std::string stem = (dot != std::string::npos && dot > slash) ? path.substr(0, dot) : path;
    auto readFile = [&out](const std::string& p) {
        FILE* f = std::fopen(p.c_str(), "rb");
        if (!f) return false;
        std::fseek(f, 0, SEEK_END);
        const long n = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (n <= 0 || n > 8 * 1024 * 1024) { std::fclose(f); return false; }
        out.resize(static_cast<std::size_t>(n));
        const bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
        std::fclose(f);
        return ok;
    };
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f) {
        std::uint8_t h[10];
        if (std::fread(h, 1, 10, f) == 10 && h[0] == 'I' && h[1] == 'D' && h[2] == '3' && (h[3] == 3 || h[3] == 4)) {
            const std::uint32_t size = (h[6] & 0x7F) << 21 | (h[7] & 0x7F) << 14 | (h[8] & 0x7F) << 7 | (h[9] & 0x7F);
            if (size > 0 && size < 16 * 1024 * 1024) {
                std::vector<std::uint8_t> tag(size);
                if (std::fread(tag.data(), 1, size, f) == size) {
                    std::size_t pos = 0;
                    if (h[5] & 0x40 && size >= 4) { // extended header
                        const std::uint32_t ext = h[3] == 4
                            ? ((tag[0] & 0x7F) << 21 | (tag[1] & 0x7F) << 14 | (tag[2] & 0x7F) << 7 | (tag[3] & 0x7F))
                            : ((tag[0] << 24 | tag[1] << 16 | tag[2] << 8 | tag[3]) + 4u);
                        pos = ext;
                    }
                    while (pos + 10 <= size) {
                        const std::uint8_t* fr = tag.data() + pos;
                        if (fr[0] == 0) break;
                        const std::uint32_t fsz = h[3] == 4
                            ? ((fr[4] & 0x7F) << 21 | (fr[5] & 0x7F) << 14 | (fr[6] & 0x7F) << 7 | (fr[7] & 0x7F))
                            : (static_cast<std::uint32_t>(fr[4]) << 24 | fr[5] << 16 | fr[6] << 8 | fr[7]);
                        if (fsz == 0 || pos + 10 + fsz > size) break;
                        if (std::memcmp(fr, "APIC", 4) == 0) {
                            const std::uint8_t* d = fr + 10;
                            std::size_t i = 1; // text encoding
                            while (i < fsz && d[i] != 0) ++i; // MIME type
                            i += 2; // its 0 and the picture type
                            const std::uint8_t enc = d[0];
                            if (enc == 1 || enc == 2) { // UTF-16 description: ends in 00 00
                                while (i + 1 < fsz && !(d[i] == 0 && d[i + 1] == 0)) i += 2;
                                i += 2;
                            } else {
                                while (i < fsz && d[i] != 0) ++i;
                                i += 1;
                            }
                            if (i < fsz) {
                                out.assign(d + i, d + fsz);
                                std::fclose(f);
                                return true;
                            }
                        }
                        pos += 10 + fsz;
                    }
                }
            }
        }
        std::fclose(f);
    }
    // OGG Vorbis / Opus carry theirs in the comments (Ronda 75).
    if (songinfo::oggCover(path, out) && !out.empty())
        return true;
    for (const std::string& p : {stem + ".jpg", stem + ".png", dir + "/cover.jpg", dir + "/folder.jpg"})
        if (readFile(p))
            return true;
    return false;
}
} // namespace

bool readSongCoverFile(const std::string& path, std::vector<std::uint8_t>& out) { return readSongCover(path, out); }

void CardsMusicSheet::requestCover(const std::string& path) {
    if (m_coverJob.valid() && m_coverJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return; // one at a time; the next frame asks again
    m_coverFor = path;
    if (m_cover && m_cover->valid()) {
        m_coverOld = std::move(m_cover); // fades out while the next one loads
        m_coverOldAt = m_time;
    }
    m_cover.reset();
    if (m_blob) { // the colours behind fade out while the next cover loads
        m_blobOld = std::move(m_blob);
        m_blobOldAt = m_time;
    }
    m_coverUploaded = false;
    m_coverPending.reset();
    if (path.empty() || !m_pool)
        return;
    auto img = std::make_shared<nxui::DecodedImage>();
    m_coverPending = img;
    try {
        m_coverJob = m_pool->submit([img, path]() {
            std::vector<std::uint8_t> bytes;
            if (readSongCover(path, bytes) && !bytes.empty())
                *img = nxui::Texture::decodeMemory(bytes.data(), bytes.size(), 512);
        });
    } catch (...) {
        m_coverPending.reset();
    }
}

} // namespace cards
