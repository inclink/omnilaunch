#include "cards/CardsMusicSheet.hpp"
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
// Layout of the CardsNX Music screen (HomeNX projects/cards/src/CardsActivity.cpp
// drawMusic/updateMusic @ 0448cd4, GPL-3.0, ad3333m), adapted to AudioManager.
const nxui::Rect kCard{110.f, 46.f, 1060.f, 628.f};
constexpr float kInfoX = 470.f, kInfoW = 340.f, kListX = 840.f, kListW = 302.f;
constexpr float kRowH = 46.f, kListTop = 150.f, kListBottom = 452.f;
constexpr float kTabY = 104.f, kTabH = 30.f;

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

nxui::Vec2 buttonPos(int col, float dy) { // shuffle, previous, play / pause, next, repeat
    return {kInfoX + 34.f + 68.f * static_cast<float>(col), 330.f + dy};
}
nxui::Rect volumeBar(float dy) {
    return {kInfoX + 44.f, 402.f + dy, kInfoW - 110.f, 8.f};
}
nxui::Rect tabRect(int i, float dy) {
    const float w = (kListW - 18.f) / 4.f;
    return {kListX + static_cast<float>(i) * (w + 6.f), kTabY + dy, w, kTabH};
}
float easeOut(float t) { t = std::clamp(t, 0.f, 1.f); return 1.f - (1.f - t) * (1.f - t) * (1.f - t); }

// A title wider than its space scrolls left in a loop (pause, scroll, pause)
// instead of being cut with "...", clipped to [x, x + w]. `t` is the time the
// text has been shown, so each title starts at its beginning.
void drawMarquee(nxui::Renderer& ren, nxui::Font& f, const std::string& s, float x, float cy, float w,
                 const nxui::Color& c, float t) {
    if (s.empty())
        return;
    const nxui::Vec2 m = f.measure(s);
    const float y = cy - m.y * 0.5f;
    if (m.x <= w) {
        ren.drawText(s, {x, y}, &f, c);
        return;
    }
    constexpr float kPause = 1.6f, kSpeed = 42.f, kGap = 56.f;
    const float span = m.x + kGap;
    const float period = kPause + span / kSpeed;
    const float phase = std::fmod(std::max(0.f, t), period);
    const float off = phase < kPause ? 0.f : (phase - kPause) * kSpeed;
    ren.pushClipRect({x, y - 4.f, w, m.y + 8.f});
    ren.drawText(s, {x - off, y}, &f, c);
    if (off > 0.f)
        ren.drawText(s, {x - off + span, y}, &f, c);
    ren.popClipRect();
}

} // namespace

void CardsMusicSheet::open(home::HomeAudio& service, AppConfig& config, nxui::ThreadPool* pool) {
    m_open = true;
    m_in = 0.f;
    m_backdropCacheValid = false;
    m_zone = 0;
    m_col = 2;
    m_pool = pool;
    m_confirmDelete = false;
    m_toast.clear();
    m_cfg = &config;
    m_dirty = false;
    m_list = List::All;
    m_lastPlayed = service.queue == home::HomeAudio::Queue::User ? service.audio.currentTrackPath() : std::string();
    m_row = std::max(0, playingRow(service));
    m_listScroll = -1.f; // snap to the playing song on the first frame
    (void)config;
}

void CardsMusicSheet::close() {
    m_open = false;
    m_confirmDelete = false;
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
    if (m_listCacheValid && m_listCacheGen == service.libraryGen && m_listCacheSize == service.homeTracks.size() &&
        m_listCacheThemes == service.themeMusicTracks.size() && m_listCacheFavs == favs &&
        m_listCacheList == static_cast<int>(m_list) && m_listCachePlays == m_playsVersion &&
        m_listCacheAlbum == m_album)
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
    }
    else if (m_list == List::Albums) {
        if (m_album.empty()) {
            // One row per album, A-Z, with how many songs it has.
            m_albumCounts.clear();
            for (const auto& t : out)
                ++m_albumCounts[albumOf(t.path)];
            std::vector<TrackInfo> albums;
            for (const auto& [name, n] : m_albumCounts)
                albums.push_back({"album:" + name, name});
            std::stable_sort(albums.begin(), albums.end(), [](const TrackInfo& x, const TrackInfo& y) {
                std::string a = x.title, b = y.title;
                for (auto& c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                for (auto& c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                return a < b;
            });
            out = std::move(albums);
        } else {
            out.erase(std::remove_if(out.begin(), out.end(),
                                     [this](const TrackInfo& t) { return albumOf(t.path) != m_album; }),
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
    return m_listCache;
}

// The album of a song: the folder it is in. Songs right in the music folder
// share one "Other songs" album.
std::string CardsMusicSheet::albumOf(const std::string& path) {
    const auto slash = path.find_last_of('/');
    if (slash == std::string::npos || slash == 0)
        return nxui::I18n::instance().tr("cards.music_album_loose", "Other songs");
    const auto prev = path.find_last_of('/', slash - 1);
    std::string name = path.substr(prev == std::string::npos ? 0 : prev + 1, slash - (prev == std::string::npos ? 0 : prev + 1));
    std::string low = name;
    for (auto& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (low.empty() || low == "music" || low == "musica" || low == "m\xc3\xbasica" || low == "mp3" || low.find(':') != std::string::npos)
        return nxui::I18n::instance().tr("cards.music_album_loose", "Other songs");
    return name;
}

namespace {
std::string fileKey(const std::string& path) {
    const auto slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
} // namespace

bool CardsMusicSheet::isFavorite(const std::string& path) const {
    if (!m_cfg) return false;
    const std::string k = fileKey(path);
    return std::find(m_cfg->musicFavorites.begin(), m_cfg->musicFavorites.end(), k) != m_cfg->musicFavorites.end();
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
    const std::string k = fileKey(tracks[static_cast<std::size_t>(row)].path);
    auto& fav = m_cfg->musicFavorites;
    const auto it = std::find(fav.begin(), fav.end(), k);
    auto& i18n = nxui::I18n::instance();
    if (it != fav.end()) {
        fav.erase(it);
        m_toast = i18n.tr("cards.music_unfav", "Removed from favourites");
        sfx(Sfx::ToggleOff);
    } else {
        fav.push_back(k);
        m_toast = i18n.tr("cards.music_fav", "Added to favourites");
        sfx(Sfx::ThemeToggle);
    }
    m_toastTime = 1.6f;
    m_dirty = true;
    const int songs = static_cast<int>(listTracks(service).size());
    m_row = std::clamp(m_row, 0, std::max(0, songs - 1));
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
        m_toast = v.empty() ? i18n.tr("cards.music_menu_default", "Menu music back to the default")
                            : i18n.tr("cards.music_menu_removed", "No longer plays as menu music");
        sfx(Sfx::ToggleOff);
    } else {
        v.push_back(path);
        m_toast = i18n.tr("cards.music_menu_added", "Now plays as the menu's background music");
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
    m_list = list;
    m_album.clear();
    m_row = 0;
    m_listScroll = -1.f;
    m_confirmDelete = false;
}

void CardsMusicSheet::playRow(int row, home::HomeAudio& service, AppConfig& config) {
    const auto tracks = listTracks(service);
    if (row < 0 || row >= static_cast<int>(tracks.size()))
        return;
    if (isAlbumRow(tracks[static_cast<std::size_t>(row)])) {
        m_album = tracks[static_cast<std::size_t>(row)].title; // open it
        m_row = 0;
        m_listScroll = -1.f;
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
        m_toast = i18n.tr("cards.music_delete_confirm", "Press - again to delete this song.");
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
            if (listTracks(service).empty()) {
                m_toast = nxui::I18n::instance().tr("cards.music_empty_hint",
                                                    "Copy MP3 files to the music folder of the SD card, or send them with Receive files.");
                m_toastTime = 3.f;
            } else {
                playRow(std::max(0, m_row), service, config);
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
    const int now = playingRow(service);
    if (now >= 0)
        m_row = now;
}

bool CardsMusicSheet::handleInput(const nxui::Input& in, home::HomeAudio& service, AppConfig& config) {
    using B = nxui::Button;
    if (!m_open || m_in < 0.8f)
        return true;

    if (in.isDown(B::B) && m_list == List::Albums && !m_album.empty()) {
        // Out of an album: back to the album list, on it.
        const std::string was = m_album;
        m_album.clear();
        const auto& albums = listTracks(service);
        m_row = 0;
        for (std::size_t i = 0; i < albums.size(); ++i)
            if (albums[i].title == was) m_row = static_cast<int>(i);
        m_listScroll = -1.f;
        sfx(Sfx::ModalHide);
        return true;
    }
    if (in.isDown(B::B) || in.isDown(B::Plus)) {
        close();
        return true;
    }
    if (handleTouch(in, service, config))
        return true;

    // L / R: the two lists, from anywhere in the sheet.
    if (in.isDown(B::L) || in.isDown(B::R)) {
        const int n = (static_cast<int>(m_list) + (in.isDown(B::L) ? 3 : 1)) % 4;
        setList(static_cast<List>(n));
        sfx(Sfx::PageChange);
        return true;
    }

    const auto tracks = listTracks(service);
    const int songs = static_cast<int>(tracks.size());
    const bool left = in.isDown(B::DLeft) || in.isDown(B::LStickL);
    const bool right = in.isDown(B::DRight) || in.isDown(B::LStickR);
    const bool up = in.isDown(B::DUp) || in.isDown(B::LStickU);
    const bool down = in.isDown(B::DDown) || in.isDown(B::LStickD);
    const bool heldLeft = in.isHeld(B::DLeft) || in.isHeld(B::LStickL);
    const bool heldRight = in.isHeld(B::DRight) || in.isHeld(B::LStickR);
    const bool heldUp = in.isHeld(B::DUp) || in.isHeld(B::LStickU);
    const bool heldDown = in.isHeld(B::DDown) || in.isHeld(B::LStickD);
    if (left || right || up || down)
        m_confirmDelete = false;

    // Held directions repeat (volume sweep, long playlists), as in CardsNX.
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

    if (m_zone == 0) {
        if (left && m_col > 0) --m_col;
        else if (right && m_col < 4) ++m_col;
        else if (right) m_zone = 2;
        else if (down) m_zone = 1;
        if (in.isDown(B::A)) controlAction(m_col, service, config);
        if (in.isDown(B::X)) controlAction(2, service, config);
    } else if (m_zone == 1) {
        if (up) m_zone = 0;
        const int step = (left || (repeatH && dir < 0)) ? -1 : (right || (repeatH && dir > 0)) ? 1 : 0;
        if (step != 0) {
            // The player's own volume (the menu music keeps its own).
            const float v = std::clamp(config.playerVolume + 0.05f * static_cast<float>(step), 0.f, 1.f);
            config.playerVolume = v;
            m_dirty = true;
            if (service.queue != home::HomeAudio::Queue::Home)
                service.audio.setVolume(v);
        }
        if (in.isDown(B::X)) controlAction(2, service, config);
    } else {
        const int step = (up || (repeatV && vdir < 0)) ? -1 : (down || (repeatV && vdir > 0)) ? 1 : 0;
        if (step < 0 && m_row > 0) --m_row;
        else if (step > 0 && m_row + 1 < songs) ++m_row;
        else if (left) m_zone = 0;
        if (in.isDown(B::A) && m_row >= 0 && m_row < songs)
            playRow(m_row, service, config);
        const bool albumRow = m_row >= 0 && m_row < songs && isAlbumRow(tracks[static_cast<std::size_t>(m_row)]);
        if (!albumRow) {
            if (in.isDown(B::X))
                toggleFavorite(m_row, service);
            if (in.isDown(B::Y))
                toggleMenuTrack(m_row, service);
            if (in.isDown(B::Minus))
                deleteRow(m_row, service, config);
        }
    }
    return true;
}

// Touch, as CardsNX: drag along the volume, tap a button, a tab or a song,
// tap outside the card to close.
bool CardsMusicSheet::handleTouch(const nxui::Input& in, home::HomeAudio& service, AppConfig& config) {
    const float x = in.touchX(), y = in.touchY();
    const nxui::Rect vol = volumeBar(0.f);
    if (in.isTouching() && (m_volDrag || (x >= vol.x - 10.f && x <= vol.x + vol.width + 10.f && std::abs(y - vol.y - 4.f) < 22.f))) {
        m_volDrag = true;
        m_zone = 1;
        const float v = std::clamp((x - vol.x) / vol.width, 0.f, 1.f);
        config.playerVolume = v;
        m_dirty = true;
        if (service.queue != home::HomeAudio::Queue::Home)
            service.audio.setVolume(v);
        return true;
    }
    if (!in.touchUp())
        return in.isTouching();
    if (m_volDrag) {
        m_volDrag = false;
        return true;
    }
    for (int i = 0; i < 5; ++i) {
        const nxui::Vec2 c = buttonPos(i, 0.f);
        if (std::hypot(x - c.x, y - c.y) < (i == 2 ? 36.f : 28.f)) {
            m_zone = 0;
            m_col = i;
            controlAction(i, service, config);
            return true;
        }
    }
    for (int i = 0; i < 4; ++i) {
        if (tabRect(i, 0.f).contains(x, y)) {
            setList(static_cast<List>(i));
            return true;
        }
    }
    const int songs = static_cast<int>(listTracks(service).size());
    if (x >= kListX && x <= kListX + kListW && y >= kListTop && y <= kListBottom) {
        const int row = static_cast<int>((y - kListTop + m_listScroll) / kRowH);
        if (row >= 0 && row < songs) {
            m_zone = 2;
            m_row = row;
            playRow(row, service, config);
        }
        return true;
    }
    if (!kCard.contains(x, y)) {
        close();
        return true;
    }
    return true;
}

void CardsMusicSheet::update(float dt, home::HomeAudio& service) {
    if (!m_open)
        return;
    // A new song of the owner's started: count it, and fetch its cover.
    if (service.queue == home::HomeAudio::Queue::User) {
        const std::string path = service.audio.currentTrackPath();
        if (!path.empty() && path != m_lastPlayed) {
            m_lastPlayed = path;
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
            if (m_zone == 2 && m_row >= 0 && m_row < static_cast<int>(t.size()))
                want = t[static_cast<std::size_t>(m_row)].path;
        }
        if (want != m_coverFor)
            requestCover(want);
    }
    if (m_in < 1.f)
        m_in = std::min(1.f, m_in + dt / 0.22f);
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
    if (playing) {
        m_spin += dt * 1.1f;
        if (m_spin > 6.2831853f) m_spin -= 6.2831853f;
    }
    m_time += dt;

    const int songs = static_cast<int>(listTracks(service).size());
    if (m_row >= songs) m_row = std::max(0, songs - 1);
    // A newly chosen row scrolls its title from the beginning.
    const int rowKey = m_zone == 2 ? static_cast<int>(m_list) * 100000 + m_row : -1;
    if (rowKey != m_rowKey) {
        m_rowKey = rowKey;
        m_rowSince = m_time;
    }
    const float span = kListBottom - kListTop;
    const float want = std::clamp(m_row * kRowH - span * 0.5f + kRowH * 0.5f, 0.f,
                                  std::max(0.f, songs * kRowH - span));
    if (m_listScroll < 0.f) m_listScroll = want;
    m_listScroll += (want - m_listScroll) * std::min(1.f, dt * 15.f);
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

    // The card grows in slightly, as in CardsNX.
    const float grow = 0.95f + 0.05f * a;
    const nxui::Rect card{kCard.x + kCard.width * (1.f - grow) * 0.5f, kCard.y + kCard.height * (1.f - grow) * 0.5f,
                          kCard.width * grow, kCard.height * grow};
    const float dy = card.y - kCard.y;

    bool drawnGlass = false;
#ifdef SWITCHU_MENU
    if (m_classicTheme && ren.gpu().offscreenReady()) {
        // Classic: the same clear frosted glass as its settings and shop
        // panels, with no dark scrim over the HOME scene and no dark slab.
        const nxui::Theme& theme = *m_classicTheme;
        const auto& tuning = settings::debug::settingsGlassTuning();
        if (!m_backdropCacheValid) {
            ren.captureToOffscreenSharp();
            ren.applyBlur(std::max(1.f, tuning.preBlurRadius), std::max(1, tuning.maxOpenPasses / 2));
            ren.copyOffscreen(nxui::GpuDevice::OFF_SHARP_A, nxui::GpuDevice::OFF_DIALOG);
            m_backdropCacheValid = true;
        }
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.12f * a});
        nxui::LiquidGlassSettings savedGlass = ren.liquidGlassSettings();
        auto& glass = ren.liquidGlassSettings();
        glass.refractionIntensity = std::clamp(tuning.refractionIntensity, 0.0f, 1.5f);
        glass.blurIntensity = std::max(0.0f, tuning.shaderBlurIntensity);
        glass.noiseIntensity = 0.0f;
        glass.glowIntensity = std::max(0.0f, tuning.glowIntensity);
        glass.saturation = std::max(0.0f, tuning.saturation);
        glass.opacityMultiplier = 1.0f;
        glass.roughness = std::max(0.0f, tuning.roughness);
        glass.powerFactor = std::max(1.001f, tuning.powerFactor);
        const bool dark = theme.mode == nxui::ThemeMode::Dark;
        const nxui::Color tint = theme.panelBase.withAlpha(
            std::clamp(dark ? tuning.tintAlphaDark : tuning.tintAlphaLight, 0.0f, 1.0f));
        ren.drawLiquidGlass(nxui::GpuDevice::OFF_DIALOG, card, 34.f, tint, a,
                            std::clamp(tuning.shade, 0.0f, 1.0f));
        ren.liquidGlassSettings() = savedGlass;
        // A light veil keeps the white text readable on bright wallpapers.
        ren.drawRoundedRect(card, {0.f, 0.f, 0.f, (dark ? 0.18f : 0.24f) * a}, 34.f);
        ren.drawRoundedRectOutline(card, theme.panelBorder.withAlpha(0.24f * a), 34.f, 1.2f);
        ren.drawRoundedRectOutline(card.shrunk(1.5f), theme.panelHighlight.withAlpha(0.08f * a), 32.5f, 1.0f);
        drawnGlass = true;
    } else if (ren.gpu().offscreenReady()) {
        if (!m_backdropCacheValid) {
            ren.captureToOffscreenSharp();
            ren.applyBlur(2.5f, 2);
            ren.copyOffscreen(nxui::GpuDevice::OFF_SHARP_A, nxui::GpuDevice::OFF_DIALOG);
            m_backdropCacheValid = true;
        }
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.5f * a});
        ren.drawLiquidGlass(nxui::GpuDevice::OFF_DIALOG, card, 34.f, CardsChrome::glassTint(1.f), a, 0.35f);
        drawnGlass = true;
    }
#endif
    if (!drawnGlass)
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.5f * a});
    if (!(drawnGlass && m_classicTheme)) {
        ren.drawRoundedRect(card, {0.08f, 0.09f, 0.13f, (drawnGlass ? 0.72f : 0.94f) * a}, 34.f);
        ren.drawRoundedRectOutline(card, {1.f, 1.f, 1.f, 0.16f * a}, 34.f, 1.5f);
    }
    ren.drawGradientRect({card.x + 2.f, card.y + 2.f, card.width - 4.f, 90.f}, {1.f, 1.f, 1.f, 0.05f * a},
                         {1.f, 1.f, 1.f, 0.f});

    auto& tf = chrome.titleFont();
    auto& pf = chrome.pillFont();
    auto& sf = chrome.smallFont();
    auto& i18n = nxui::I18n::instance();

    // Header.
    chrome.icon(ren, "music", kCard.x + 46.f, kCard.y + 46.f + dy, 28.f, white.withAlpha(a));
    chrome.textMid(ren, tf, i18n.tr("cards.music_title", "Music"), kCard.x + 72.f, kCard.y + 46.f + dy, white.withAlpha(a));
    {
        // Glyph capsules, as in the other Cards sheets (not plain "A ... B ..." text).
        std::vector<ui::glyph::ActionHint> hints = {
            {ui::glyph::button(nxui::Button::A), i18n.tr("hint.select", "Select")},
        };
        if (m_zone == 2 && m_list == List::Albums && m_album.empty()) {
            hints[0].label = i18n.tr("cards.music_hint_open", "Open");
        } else if (m_zone == 2) {
            hints.push_back({ui::glyph::button(nxui::Button::X), i18n.tr("cards.music_hint_fav", "Favourite")});
            hints.push_back({ui::glyph::button(nxui::Button::Y), i18n.tr("cards.music_hint_menu", "Menu music")});
        } else {
            hints.push_back({ui::glyph::button(nxui::Button::X), i18n.tr("media.hint_play_pause", "Play/Pause")});
        }

        hints.push_back({ui::glyph::button(nxui::Button::B), i18n.tr("hint.back", "Back")});
        // Along the bottom edge, small, out of the way of the list (OmniLaunch-Mod).
        ui::glyph::drawHintBar(ren, chrome.iconFont(), sf, hints, kCard.x + kCard.width - 36.f,
                               kCard.y + kCard.height - 24.f + dy, 0.75f * a);
    }

    // The song's cover (OmniLaunch-Mod) is uploaded here once decoded.
    if (m_coverPending && !m_coverUploaded && m_coverJob.valid() &&
        m_coverJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        m_coverUploaded = true;
        if (m_coverPending->valid()) {
            auto tex = std::make_unique<nxui::Texture>();
            if (tex->loadFromDecoded(ren.gpu(), ren, *m_coverPending)) {
                m_cover = std::move(tex);
                m_coverShownAt = m_time;
            }
        }
    }
    const nxui::Vec2 c{kCard.x + 190.f, 262.f + dy};
    const float outK = m_coverOld ? 1.f - std::clamp((m_time - m_coverOldAt) / 0.3f, 0.f, 1.f) : 0.f;
    const float inK = m_cover && m_cover->valid()
        ? easeOut(std::clamp((m_time - m_coverShownAt) / 0.35f, 0.f, 1.f)) : 0.f;
    // How much a cover hides the record: with a cover only the cover shows
    // (no ring, no disc behind it); the disc is for songs without one.
    // While the next cover is still decoding after one was shown, the disc
    // stays away (no disc flash between two covers).
    const bool coverComing = m_coverOld && m_coverPending && !m_coverUploaded;
    const float coverK = coverComing ? 1.f : std::max(inK, outK);
    const float discA = a * (1.f - coverK);

    // The record: it turns while music plays; its glow beats with the bass.
    if (discA > 0.003f) {
        const float R = 122.f;
        ren.drawCircle(c, R + 10.f + 26.f * m_bass, CardsChrome::accent(0.10f * discA + 0.22f * m_bass * discA), 64);
        ren.drawCircle(c, R + 4.f, {1.f, 1.f, 1.f, 0.10f * discA}, 64);
        ren.drawCircle(c, R, {0.03f, 0.03f, 0.05f, 0.96f * discA}, 64);
        for (float g = R - 8.f; g > 56.f; g -= 9.f)
            ren.drawRoundedRectOutline({c.x - g, c.y - g, g * 2.f, g * 2.f}, {1.f, 1.f, 1.f, 0.05f * discA}, g, 1.f);
        for (int k = 0; k < 2; ++k) { // light on it, turning
            const float th = m_spin + 3.14159265f * static_cast<float>(k);
            const nxui::Vec2 p1{c.x + std::cos(th - 0.28f) * (R - 6.f), c.y + std::sin(th - 0.28f) * (R - 6.f)};
            const nxui::Vec2 p2{c.x + std::cos(th + 0.28f) * (R - 6.f), c.y + std::sin(th + 0.28f) * (R - 6.f)};
            ren.drawTriangle(c, p1, p2, {1.f, 1.f, 1.f, 0.07f * discA});
        }
        ren.drawCircle(c, 50.f, CardsChrome::accent(discA), 48); // its label
        ren.drawCircle(c, 50.f, {1.f, 1.f, 1.f, 0.12f * discA}, 48);
        ren.drawCircle(c, 42.f, CardsChrome::accent(discA), 48);
        const nxui::Vec2 dot{c.x + std::cos(m_spin) * 30.f, c.y + std::sin(m_spin) * 30.f};
        ren.drawCircle(dot, 4.f, {1.f, 1.f, 1.f, 0.6f * discA}, 16);
        chrome.icon(ren, "music", c.x, c.y, 34.f, nxui::Color{0.f, 0.f, 0.f, 0.55f * discA});
    }
    {
        // Covers cross-fade: the old one fades out, the new one fades and
        // grows in. Just the picture, with rounded corners: no frame.
        const float side = 244.f + 8.f * m_bass;
        auto drawCv = [&](const nxui::Texture* tex, float k) {
            if (!tex || !tex->valid() || k <= 0.f) return;
            const float sd = side * (0.94f + 0.06f * k);
            const nxui::Rect cv{c.x - sd * 0.5f, c.y - sd * 0.5f, sd, sd};
            CardsChrome::drawCover(ren, tex, cv, 18.f, white.withAlpha(a * k));
        };
        if (m_coverOld && outK > 0.f)
            drawCv(m_coverOld.get(), outK);
        if (m_cover)
            drawCv(m_cover.get(), inK);
    }

    // The song: the title of what plays, whichever list it came from.
    const auto queueTracks = audio.tracks();
    const int now = audio.currentTrackIndex();
    const std::string song = (!local || audio.currentTrackTitle().empty())
        ? i18n.tr("cards.music_stopped", "No music playing") : audio.currentTrackTitle();
    if (song != m_titleShown) { // a new song scrolls from its beginning
        m_titleShown = song;
        m_titleSince = m_time;
    }
    drawMarquee(ren, tf, song, kInfoX, 150.f + dy, kInfoW, white.withAlpha(a), m_time - m_titleSince);

    std::string sub = !local ? i18n.tr("cards.music_local_hint", "Pick a song: the menu music pauses while yours plays.")
        : service.queue == home::HomeAudio::Queue::Themes
        ? i18n.tr("cards.music_theme_source", "Theme music")
        : i18n.tr("cards.music_local_source", "Your music");
    if (local && now >= 0 && !queueTracks.empty()) {
        std::string of = i18n.tr("cards.music_song_of", "Song {n} of {total}");
        of = replaceAll(replaceAll(of, "{n}", std::to_string(now + 1)), "{total}", std::to_string(queueTracks.size()));
        sub += "    " + of;
    }
    chrome.textMid(ren, sf, chrome.fit(sf, sub, kInfoW), kInfoX, 194.f + dy, white.withAlpha(0.85f * a));

    // Progress.
    const double at = local ? audio.trackPositionSeconds() : 0.0;
    const double length = local ? audio.trackDurationSeconds() : 0.0;
    const float done = length > 0.0 ? std::clamp(static_cast<float>(at / length), 0.f, 1.f) : 0.f;
    const nxui::Rect bar{kInfoX, 252.f + dy, kInfoW, 6.f};
    ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.16f * a}, 3.f);
    if (length > 0.0) {
        ren.drawRoundedRect({bar.x, bar.y, bar.width * done, bar.height}, CardsChrome::accent(a), 3.f);
        ren.drawCircle({bar.x + bar.width * done, bar.y + 3.f}, 7.f, white.withAlpha(a), 20);
    } else if (playing) { // length unknown (not an MP3): a sweep shows it runs
        const float sweep = std::fmod(m_time * 0.25f, 1.f);
        ren.drawRoundedRect({bar.x + (bar.width - 60.f) * sweep, bar.y, 60.f, bar.height}, CardsChrome::accent(0.7f * a), 3.f);
    }
    chrome.textMid(ren, sf, fmtTime(at), kInfoX, 278.f + dy, muted.withAlpha(a));
    const std::string total = length > 0.0 ? fmtTime(length) : std::string("-:--");
    chrome.textMid(ren, sf, total, kInfoX + kInfoW - sf.measure(total).x, 278.f + dy, muted.withAlpha(a));

    // Buttons.
    const char* glyphs[5] = {"shuffle", "prev", playing ? "pause" : "play", "next", "repeat"};
    for (int i = 0; i < 5; ++i) {
        const nxui::Vec2 b = buttonPos(i, dy);
        const bool on = (i == 0 && audio.isShuffle()) || (i == 4 && (audio.isRepeat() || audio.isRepeatAll()));
        const float d = i == 2 ? 66.f : 48.f;
        ren.drawCircle(b, d * 0.5f, i == 2 ? white.withAlpha(0.94f * a)
                                   : on ? CardsChrome::accent(0.4f * a) : nxui::Color{1.f, 1.f, 1.f, 0.08f * a}, 40);
        if (m_zone == 0 && m_col == i)
            ren.drawRoundedRectOutline({b.x - d * 0.5f - 5.f, b.y - d * 0.5f - 5.f, d + 10.f, d + 10.f},
                                       CardsChrome::accent(ring * a), d * 0.5f + 5.f, 2.5f);
        if (i == 2 && playing) // stop: a rounded square (the menu music comes back)
            ren.drawRoundedRect({b.x - 11.f, b.y - 11.f, 22.f, 22.f}, nxui::Color{0.f, 0.f, 0.f, a}, 4.f);
        else
            chrome.icon(ren, glyphs[i], b.x, b.y, i == 2 ? 30.f : 22.f,
                        i == 2 ? nxui::Color{0.f, 0.f, 0.f, a}
                               : ((i == 1 || i == 3) && !local ? white.withAlpha(0.35f * a) : white.withAlpha(a)));
        if (i == 4 && audio.isRepeat()) { // "this song": a small 1 badge
            const nxui::Vec2 c{b.x + 15.f, b.y - 15.f};
            ren.drawCircle(c, 9.f, CardsChrome::accent(a), 20);
            chrome.textMid(ren, chrome.smallFont(), "1", c.x - chrome.smallFont().measure("1").x * 0.5f, c.y, white.withAlpha(a));
        }
    }

    // Volume.
    const nxui::Rect vol = volumeBar(dy);
    chrome.icon(ren, "speaker", kInfoX + 14.f, vol.y + 4.f, 22.f, white.withAlpha(0.85f * a));
    ren.drawRoundedRect(vol, {1.f, 1.f, 1.f, 0.16f * a}, 4.f);
    const float v = std::clamp(m_cfg ? m_cfg->playerVolume : audio.volume(), 0.f, 1.f);
    ren.drawRoundedRect({vol.x, vol.y, vol.width * v, vol.height}, white.withAlpha(0.9f * a), 4.f);
    ren.drawCircle({vol.x + vol.width * v, vol.y + 4.f}, m_zone == 1 ? 11.f : 9.f, white.withAlpha(a), 24);
    if (m_zone == 1)
        ren.drawRoundedRectOutline({vol.x - 10.f, vol.y - 14.f, vol.width + 20.f, 36.f}, CardsChrome::accent(ring * a), 18.f, 2.f);
    chrome.textMid(ren, sf, std::to_string(static_cast<int>(std::lround(v * 100.f))) + "%", vol.x + vol.width + 18.f,
                   vol.y + 4.f, muted.withAlpha(a));

    // The two lists: tabs (L / R), then the songs (scrolling, clipped).
    ren.drawRect({kListX - 22.f, 100.f + dy, 1.f, kListBottom - 88.f}, {1.f, 1.f, 1.f, 0.10f * a});
    const std::string tabNames[4] = {
        i18n.tr("cards.music_all", "All"),
        i18n.tr("cards.music_favs", "Favourites"),
        i18n.tr("cards.music_top", "Most played"),
        m_list == List::Albums && !m_album.empty() ? m_album : i18n.tr("cards.music_albums", "Albums"),
    };
    for (int i = 0; i < 4; ++i) {
        const nxui::Rect t = tabRect(i, dy);
        const bool active = i == static_cast<int>(m_list);
        ren.drawRoundedRect(t, active ? CardsChrome::accent(0.32f * a) : nxui::Color{1.f, 1.f, 1.f, 0.06f * a}, 15.f);
        if (active)
            ren.drawRoundedRectOutline(t, CardsChrome::accent(0.8f * a), 15.f, 1.5f);
        const std::string label = chrome.fit(sf, tabNames[i], t.width - 12.f);
        const float lw = sf.measure(label).x;
        chrome.textMid(ren, sf, label, t.x + (t.width - lw) * 0.5f, t.y + t.height * 0.5f,
                       active ? white.withAlpha(a) : muted.withAlpha(a));
    }
    const auto& tracks = listTracks(service);
    const int songs = static_cast<int>(tracks.size());
    const int current = playingRow(service);
    if (songs == 0) {
        const std::string msg = m_list == List::Favorites
            ? i18n.tr("cards.music_favs_empty", "No favourites yet: X on a song adds it.")
            : m_list == List::Top
            ? i18n.tr("cards.music_top_empty", "Play some songs and the ones you play most show here.")
            : m_list == List::Albums
            ? i18n.tr("cards.music_albums_empty", "Put your songs in folders inside the music folder: each folder is an album.")
            : i18n.tr("cards.music_empty_hint",
                      "Copy MP3 files to the music folder of the SD card, or send them with Receive files.");
        const auto lines = chrome.wrap(sf, msg, kListW - 20.f, 3);
        float ly = kListTop + 30.f + dy;
        for (const auto& line : lines) {
            chrome.textMid(ren, sf, line, kListX + 10.f, ly, muted.withAlpha(a));
            ly += 24.f;
        }
    }
    ren.pushClipRect({kListX - 6.f, kListTop + dy, kListW + 12.f, kListBottom - kListTop});
    for (int i = 0; i < songs; ++i) {
        const nxui::Rect row{kListX, kListTop + dy + i * kRowH - m_listScroll, kListW, kRowH - 6.f};
        if (row.y + row.height < kListTop + dy || row.y > kListBottom + dy) continue;
        const bool isCurrent = i == current, chosen = m_zone == 2 && m_row == i;
        if (isCurrent || chosen) ren.drawRoundedRect(row, {1.f, 1.f, 1.f, (chosen ? 0.12f : 0.06f) * a}, 14.f);
        if (chosen) ren.drawRoundedRectOutline(row, (m_confirmDelete ? nxui::Color{1.f, 0.4f, 0.35f, ring * a}
                                                                      : CardsChrome::accent(ring * a)), 14.f, 2.f);
        const float cy = row.y + row.height * 0.5f;
        chrome.textMid(ren, sf, std::to_string(i + 1), row.x + 12.f, cy, muted.withAlpha(0.7f * a));
        // The chosen and the playing row show their whole title (scrolling);
        // the others are cut to fit.
        const std::string& title = tracks[static_cast<std::size_t>(i)].title;
        const nxui::Color titleColor = isCurrent ? CardsChrome::accent(a) : white.withAlpha(a);
        if (chosen || isCurrent)
            drawMarquee(ren, pf, title, row.x + 38.f, cy, row.width - 80.f, titleColor,
                        m_time - (chosen ? m_rowSince : m_titleSince));
        else
            chrome.textMid(ren, pf, chrome.fit(pf, title, row.width - 80.f), row.x + 38.f, cy, titleColor);
        if (isAlbumRow(tracks[static_cast<std::size_t>(i)])) {
            // An album: how many songs, and a chevron to open it.
            auto it = m_albumCounts.find(tracks[static_cast<std::size_t>(i)].title);
            const int n = it != m_albumCounts.end() ? it->second : 0;
            const std::string cnt = std::to_string(n);
            const float rx = row.x + row.width - 30.f;
            chrome.textMid(ren, sf, cnt, rx - sf.measure(cnt).x, cy, muted.withAlpha(a));
            ren.drawTriangle({rx + 8.f, cy - 6.f}, {rx + 8.f, cy + 6.f}, {rx + 15.f, cy}, muted.withAlpha(a));
        } else {
            // Favourite heart, menu-music note and (Most played) the count.
            const std::string& p = tracks[static_cast<std::size_t>(i)].path;
            float mx = row.x + row.width - (isCurrent ? 44.f : 14.f);
            if (m_list == List::Top) {
                const std::string n = std::to_string(playsOf(p)) + "x";
                mx -= sf.measure(n).x;
                chrome.textMid(ren, sf, n, mx, cy, muted.withAlpha(a));
                mx -= 10.f;
            }
            if (isMenuTrack(p)) {
                mx -= 16.f;
                chrome.icon(ren, "home", mx + 8.f, cy, 16.f, CardsChrome::accent(a));
                mx -= 6.f;
            }
            if (isFavorite(p)) {
                mx -= 16.f;
                const nxui::Color hc{1.f, 0.38f, 0.48f, a};
                ren.drawCircle({mx + 4.5f, cy - 2.f}, 4.5f, hc, 16);
                ren.drawCircle({mx + 11.5f, cy - 2.f}, 4.5f, hc, 16);
                ren.drawTriangle({mx, cy}, {mx + 16.f, cy}, {mx + 8.f, cy + 8.f}, hc);
            }
        }
        if (isCurrent) // little bars that move with the music
            for (int k = 0; k < 3; ++k) {
                const float h = 6.f + 14.f * (playing ? m_viz[4 + k * 9] : 0.15f);
                ren.drawRoundedRect({row.x + row.width - 34.f + k * 8.f, cy + 9.f - h, 5.f, h}, CardsChrome::accent(a), 2.f);
            }
    }
    ren.popClipRect();

    // A short message (delete confirmation, order changed).
    if (!m_toast.empty()) {
        const float ta = std::clamp(m_toastTime / 0.3f, 0.f, 1.f) * a;
        const float tw = std::min(kCard.width - 120.f, sf.measure(m_toast).x + 40.f);
        const nxui::Rect box{kCard.x + (kCard.width - tw) * 0.5f, kListBottom + 8.f + dy, tw, 32.f};
        ren.drawRoundedRect(box, {0.f, 0.f, 0.f, 0.6f * ta}, 16.f);
        const std::string text = chrome.fit(sf, m_toast, tw - 30.f);
        chrome.textMid(ren, sf, text, box.x + (tw - sf.measure(text).x) * 0.5f, box.y + 16.f, white.withAlpha(ta));
    }

    // The music's bars along the bottom, with their reflection.
    const float baseY = kCard.y + kCard.height - 62.f + dy, left = kCard.x + 40.f;
    const float step = (kCard.width - 80.f) / AudioManager::kBands, bw = step - 6.f;
    for (int i = 0; i < AudioManager::kBands; ++i) {
        const float lv = m_viz[i];
        const float h = 4.f + 100.f * lv;
        const nxui::Rect b{left + i * step + 3.f, baseY - h, bw, h};
        const nxui::Color col = nxui::Color::lerp(CardsChrome::accent(1.f), white, lv * 0.45f);
        ren.drawRoundedRect(b, col.withAlpha((0.55f + 0.45f * lv) * a), std::min(bw * 0.5f, 5.f));
        ren.drawRoundedRect({b.x, baseY + 5.f, bw, std::min(14.f, h * 0.18f)}, col.withAlpha(0.12f * a), std::min(bw * 0.5f, 4.f));
    }
}

namespace {
// The picture inside an MP3's ID3v2 tag (APIC), or a picture next to the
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
