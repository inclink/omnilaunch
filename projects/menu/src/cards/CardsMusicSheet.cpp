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
// OmniLaunch-Mod: a full-screen player. The cover and the controls lead,
// centred; under them a row of buttons opens the song lists (All,
// Favourites, Most played, Albums) in a panel that rises over the player.
const nxui::Rect kCard{0.f, 0.f, 1280.f, 720.f};
constexpr float kCoverS = 260.f, kCoverY = 58.f;
constexpr float kTitleY = 368.f, kSubY = 402.f;
const nxui::Rect kProgress{340.f, 438.f, 600.f, 6.f};
constexpr float kButtonsY = 516.f;
// The list panel and its rows.
const nxui::Rect kPanel{150.f, 84.f, 980.f, 636.f};
constexpr float kListX = 186.f, kListW = 908.f;
constexpr float kRowH = 52.f, kListTop = 156.f, kListBottom = 700.f;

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
    return {640.f + 100.f * static_cast<float>(col - 2), kButtonsY + dy};
}
nxui::Rect volumeBar(float dy) {
    return {640.f - 140.f, 590.f + dy, 280.f, 6.f};
}
// The list buttons along the bottom.
nxui::Rect tabRect(int i, float dy) {
    constexpr float w = 176.f, gap = 14.f;
    const float x0 = 640.f - (w * 4.f + gap * 3.f) * 0.5f;
    return {x0 + static_cast<float>(i) * (w + gap), 644.f + dy, w, 46.f};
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
    m_closing = false;
    m_listOpen = false;
    m_listK = 0.f;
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

void CardsMusicSheet::beginClose() {
    if (m_closing) return;
    m_closing = true;
    sfx(Sfx::ModalHide);
}

void CardsMusicSheet::close() {
    m_open = false;
    m_closing = false;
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
    if (!m_open || m_closing || m_in < 0.6f)
        return true;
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
    if (left || right || up || down)
        m_confirmDelete = false;

    // Held directions repeat (volume sweep, long lists).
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

    if (m_listOpen) {
        // The songs panel: B steps out of an album, then back to the player.
        if (in.isDown(B::B)) {
            if (m_list == List::Albums && !m_album.empty()) {
                const std::string was = m_album;
                m_album.clear();
                const auto& albums = listTracks(service);
                m_row = 0;
                for (std::size_t i = 0; i < albums.size(); ++i)
                    if (albums[i].title == was) m_row = static_cast<int>(i);
                m_listScroll = -1.f;
            } else {
                m_listOpen = false;
                m_zone = 3;
                m_col = static_cast<int>(m_list);
            }
            sfx(Sfx::ModalHide);
            return true;
        }
        if (in.isDown(B::L) || in.isDown(B::R)) {
            const int n = (static_cast<int>(m_list) + (in.isDown(B::L) ? 3 : 1)) % 4;
            setList(static_cast<List>(n));
            sfx(Sfx::PageChange);
            return true;
        }
        const auto tracks = listTracks(service);
        const int songs = static_cast<int>(tracks.size());
        const int step = (up || (repeatV && vdir < 0)) ? -1 : (down || (repeatV && vdir > 0)) ? 1 : 0;
        if (step < 0 && m_row > 0) --m_row;
        else if (step > 0 && m_row + 1 < songs) ++m_row;
        if (in.isDown(B::A) && m_row >= 0 && m_row < songs)
            playRow(m_row, service, config);
        const bool albumRow = m_row >= 0 && m_row < songs && isAlbumRow(tracks[static_cast<std::size_t>(m_row)]);
        if (!albumRow) {
            if (in.isDown(B::X)) toggleFavorite(m_row, service);
            if (in.isDown(B::Y)) toggleMenuTrack(m_row, service);
            if (in.isDown(B::Minus)) deleteRow(m_row, service, config);
        }
        return true;
    }

    if (in.isDown(B::B)) {
        beginClose();
        return true;
    }
    if (m_zone == 0) {
        if (left && m_col > 0) --m_col;
        else if (right && m_col < 4) ++m_col;
        else if (down) m_zone = 1;
        if (in.isDown(B::A)) controlAction(m_col, service, config);
        if (in.isDown(B::X)) controlAction(2, service, config);
    } else if (m_zone == 1) {
        if (up) m_zone = 0;
        else if (down) { m_zone = 3; m_col = std::clamp(static_cast<int>(m_list), 0, 3); }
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
        // The list buttons: A opens that list over the player.
        if (left && m_col > 0) --m_col;
        else if (right && m_col < 3) ++m_col;
        else if (up) { m_zone = 1; m_col = 2; }
        m_col = std::clamp(m_col, 0, 3);
        if (in.isDown(B::A)) {
            setList(static_cast<List>(m_col));
            m_listOpen = true;
            m_zone = 2;
            const int now = playingRow(service);
            if (now >= 0) m_row = now;
            m_listScroll = -1.f;
            sfx(Sfx::ModalShow);
        }
        if (in.isDown(B::X)) controlAction(2, service, config);
    }
    return true;
}

// Touch: drag the volume, tap a button, a list button or a song.
bool CardsMusicSheet::handleTouch(const nxui::Input& in, home::HomeAudio& service, AppConfig& config) {
    const float x = in.touchX(), y = in.touchY();
    const nxui::Rect vol = volumeBar(0.f);
    if (!m_listOpen && in.isTouching() &&
        (m_volDrag || (x >= vol.x - 10.f && x <= vol.x + vol.width + 10.f && std::abs(y - vol.y - 3.f) < 22.f))) {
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
    if (m_listOpen) {
        const int songs = static_cast<int>(listTracks(service).size());
        if (x >= kListX && x <= kListX + kListW && y >= kListTop && y <= kListBottom) {
            const int row = static_cast<int>((y - kListTop + m_listScroll) / kRowH);
            if (row >= 0 && row < songs) {
                m_row = row;
                playRow(row, service, config);
            }
        } else if (!kPanel.contains(x, y)) {
            m_listOpen = false; // a tap above the panel: back to the player
            m_zone = 3;
        }
        return true;
    }
    for (int i = 0; i < 5; ++i) {
        const nxui::Vec2 c = buttonPos(i, 0.f);
        if (std::hypot(x - c.x, y - c.y) < (i == 2 ? 44.f : 32.f)) {
            m_zone = 0;
            m_col = i;
            controlAction(i, service, config);
            return true;
        }
    }
    for (int i = 0; i < 4; ++i) {
        if (tabRect(i, 0.f).contains(x, y)) {
            setList(static_cast<List>(i));
            m_listOpen = true;
            m_zone = 2;
            m_listScroll = -1.f;
            return true;
        }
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
    if (m_closing) {
        m_in = std::max(0.f, m_in - dt / 0.2f);
        if (m_in <= 0.f) {
            close();
            return;
        }
    } else if (m_in < 1.f) {
        m_in = std::min(1.f, m_in + dt / 0.26f);
    }
    m_listK += ((m_listOpen ? 1.f : 0.f) - m_listK) * std::min(1.f, dt * 12.f);
    if (std::abs(m_listK - (m_listOpen ? 1.f : 0.f)) < 0.002f) m_listK = m_listOpen ? 1.f : 0.f;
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
    const float dy = 14.f * (1.f - a); // the player settles in from a little below
    auto& tf = chrome.titleFont();
    auto& lf = chrome.labelFont();
    auto& pf = chrome.pillFont();
    auto& sf = chrome.smallFont();
    auto& i18n = nxui::I18n::instance();

    // The song's cover is uploaded here once decoded.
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
    const float outK = m_coverOld ? 1.f - std::clamp((m_time - m_coverOldAt) / 0.3f, 0.f, 1.f) : 0.f;
    const float inK = m_cover && m_cover->valid()
        ? easeOut(std::clamp((m_time - m_coverShownAt) / 0.35f, 0.f, 1.f)) : 0.f;

    // Backdrop: the HOME blurred and darkened, with the cover's colours
    // washed over it.
    bool drawnGlass = false;
#ifdef SWITCHU_MENU
    if (ren.gpu().offscreenReady()) {
        if (!m_backdropCacheValid) {
            ren.captureToOffscreenSharp();
            ren.applyBlur(3.f, 3);
            ren.copyOffscreen(nxui::GpuDevice::OFF_SHARP_A, nxui::GpuDevice::OFF_DIALOG);
            m_backdropCacheValid = true;
        }
        ren.drawLiquidGlass(nxui::GpuDevice::OFF_DIALOG, kCard, 0.f, CardsChrome::glassTint(1.f), a, 0.35f);
        drawnGlass = true;
    }
#endif
    (void)drawnGlass;
    ren.drawRect(kCard, {0.03f, 0.035f, 0.05f, 0.78f * a});
    if (m_coverOld && outK > 0.f)
        CardsChrome::drawCover(ren, m_coverOld.get(), kCard, 0.f, white.withAlpha(0.22f * outK * a));
    if (m_cover && inK > 0.f)
        CardsChrome::drawCover(ren, m_cover.get(), kCard, 0.f, white.withAlpha(0.22f * inK * a));
    ren.drawGradientRect({0.f, 300.f, 1280.f, 420.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.55f * a});

    // The cover, still and centred (OmniLaunch-Mod: no pulse, no turning
    // record). Without one, a quiet tile with a note.
    const nxui::Rect cv{640.f - kCoverS * 0.5f, kCoverY + dy, kCoverS, kCoverS};
    ren.drawRoundedRect({cv.x - 4.f, cv.y + 10.f, cv.width + 8.f, cv.height + 8.f}, {0.f, 0.f, 0.f, 0.35f * a}, 24.f);
    const bool coverComing = m_coverOld && m_coverPending && !m_coverUploaded;
    const float tileK = 1.f - (coverComing ? 1.f : std::max(inK, outK));
    if (tileK > 0.f) {
        ren.drawRoundedRect(cv, {0.16f, 0.18f, 0.24f, tileK * a}, 20.f);
        chrome.icon(ren, "music", cv.x + cv.width * 0.5f, cv.y + cv.height * 0.5f, 72.f, white.withAlpha(0.5f * tileK * a));
    }
    if (m_coverOld && outK > 0.f)
        CardsChrome::drawCover(ren, m_coverOld.get(), cv, 20.f, white.withAlpha(a * outK));
    if (m_cover && inK > 0.f)
        CardsChrome::drawCover(ren, m_cover.get(), cv, 20.f, white.withAlpha(a * inK));

    // The song, centred under it.
    const auto queueTracks = audio.tracks();
    const int now = audio.currentTrackIndex();
    const std::string song = (!local || audio.currentTrackTitle().empty())
        ? i18n.tr("cards.music_stopped", "No music playing") : audio.currentTrackTitle();
    if (song != m_titleShown) {
        m_titleShown = song;
        m_titleSince = m_time;
    }
    {
        const float tw = std::min(760.f, tf.measure(song).x);
        drawMarquee(ren, tf, song, 640.f - tw * 0.5f, kTitleY + dy, 760.f, white.withAlpha(a), m_time - m_titleSince);
    }
    std::string sub = !local ? i18n.tr("cards.music_local_hint", "Pick a song: the menu music pauses while yours plays.")
        : service.queue == home::HomeAudio::Queue::Themes ? i18n.tr("cards.music_theme_source", "Theme music")
        : albumOf(audio.currentTrackPath());
    if (local && now >= 0 && !queueTracks.empty()) {
        std::string of = i18n.tr("cards.music_song_of", "Song {n} of {total}");
        of = replaceAll(replaceAll(of, "{n}", std::to_string(now + 1)), "{total}", std::to_string(queueTracks.size()));
        sub += "  ·  " + of;
    }
    {
        const std::string fitSub = chrome.fit(sf, sub, 760.f);
        chrome.textMid(ren, sf, fitSub, 640.f - sf.measure(fitSub).x * 0.5f, kSubY + dy, muted.withAlpha(a));
    }

    // Progress.
    const double at = local ? audio.trackPositionSeconds() : 0.0;
    const double length = local ? audio.trackDurationSeconds() : 0.0;
    const float done = length > 0.0 ? std::clamp(static_cast<float>(at / length), 0.f, 1.f) : 0.f;
    const nxui::Rect bar{kProgress.x, kProgress.y + dy, kProgress.width, kProgress.height};
    ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.18f * a}, 3.f);
    if (length > 0.0) {
        ren.drawRoundedRect({bar.x, bar.y, std::max(6.f, bar.width * done), bar.height}, white.withAlpha(0.92f * a), 3.f);
    } else if (playing) {
        const float sweep = std::fmod(m_time * 0.25f, 1.f);
        ren.drawRoundedRect({bar.x + (bar.width - 60.f) * sweep, bar.y, 60.f, bar.height}, white.withAlpha(0.6f * a), 3.f);
    }
    chrome.textMid(ren, sf, fmtTime(at), bar.x, bar.y + 24.f, muted.withAlpha(a));
    const std::string total = length > 0.0 ? fmtTime(length) : std::string("-:--");
    chrome.textMid(ren, sf, total, bar.right() - sf.measure(total).x, bar.y + 24.f, muted.withAlpha(a));

    // The controls: big, centred.
    const char* glyphs[5] = {"shuffle", "prev", playing ? "pause" : "play", "next", "repeat"};
    for (int i = 0; i < 5; ++i) {
        const nxui::Vec2 b = buttonPos(i, dy);
        const bool on = (i == 0 && audio.isShuffle()) || (i == 4 && (audio.isRepeat() || audio.isRepeatAll()));
        const float d = i == 2 ? 82.f : (i == 1 || i == 3) ? 60.f : 50.f;
        if (i == 2)
            ren.drawCircle(b, d * 0.5f, white.withAlpha(0.95f * a), 48);
        else if (on)
            ren.drawCircle(b, d * 0.5f, {1.f, 1.f, 1.f, 0.16f * a}, 40);
        if (!m_listOpen && m_zone == 0 && m_col == i)
            ren.drawRoundedRectOutline({b.x - d * 0.5f - 6.f, b.y - d * 0.5f - 6.f, d + 12.f, d + 12.f},
                                       CardsChrome::accent(ring * a), d * 0.5f + 6.f, 2.5f);
        if (i == 2 && playing)
            ren.drawRoundedRect({b.x - 13.f, b.y - 13.f, 26.f, 26.f}, nxui::Color{0.f, 0.f, 0.f, a}, 5.f);
        else
            chrome.icon(ren, glyphs[i], b.x, b.y, i == 2 ? 36.f : (i == 1 || i == 3) ? 30.f : 24.f,
                        i == 2 ? nxui::Color{0.f, 0.f, 0.f, a}
                               : ((i == 1 || i == 3) && !local ? white.withAlpha(0.35f * a)
                                  : white.withAlpha((on || i == 1 || i == 3 ? 1.f : 0.7f) * a)));
        if (i == 4 && audio.isRepeat()) {
            const nxui::Vec2 c{b.x + 16.f, b.y - 16.f};
            ren.drawCircle(c, 9.f, white.withAlpha(a), 20);
            chrome.textMid(ren, sf, "1", c.x - sf.measure("1").x * 0.5f, c.y, nxui::Color{0.f, 0.f, 0.f, a});
        }
    }

    // Volume: a slim bar with the speaker and its value.
    {
        const nxui::Rect vol = volumeBar(dy);
        const float v = std::clamp(m_cfg ? m_cfg->playerVolume : audio.volume(), 0.f, 1.f);
        if (!m_listOpen && m_zone == 1) {
            const nxui::Rect all{vol.x - 52.f, vol.y - 21.f, vol.width + 120.f, 48.f};
            ren.drawRoundedRect(all, {1.f, 1.f, 1.f, 0.08f * a}, 24.f);
            ren.drawRoundedRectOutline(all, CardsChrome::accent(ring * a), 24.f, 2.f);
        }
        chrome.icon(ren, "speaker", vol.x - 26.f, vol.y + 3.f, 22.f, white.withAlpha(0.85f * a));
        ren.drawRoundedRect(vol, {1.f, 1.f, 1.f, 0.18f * a}, 3.f);
        ren.drawRoundedRect({vol.x, vol.y, std::max(6.f, vol.width * v), vol.height}, white.withAlpha(0.9f * a), 3.f);
        ren.drawCircle({vol.x + vol.width * v, vol.y + 3.f}, m_zone == 1 ? 10.f : 8.f, white.withAlpha(a), 24);
        chrome.textMid(ren, sf, std::to_string(static_cast<int>(std::lround(v * 100.f))) + "%", vol.right() + 16.f,
                       vol.y + 3.f, muted.withAlpha(a));
    }

    // The list buttons.
    const std::string tabNames[4] = {
        i18n.tr("cards.music_all", "All"),
        i18n.tr("cards.music_favs", "Favourites"),
        i18n.tr("cards.music_top", "Most played"),
        i18n.tr("cards.music_albums", "Albums"),
    };
    for (int i = 0; i < 4; ++i) {
        const nxui::Rect t = tabRect(i, dy);
        const bool focus = !m_listOpen && m_zone == 3 && m_col == i;
        ren.drawRoundedRect(t, {1.f, 1.f, 1.f, (focus ? 0.20f : 0.08f) * a}, t.height * 0.5f);
        if (focus)
            ren.drawRoundedRectOutline(t, CardsChrome::accent(ring * a), t.height * 0.5f, 2.f);
        const std::string label = chrome.fit(sf, tabNames[i], t.width - 20.f);
        chrome.textMid(ren, sf, label, t.x + (t.width - sf.measure(label).x) * 0.5f, t.y + t.height * 0.5f,
                       white.withAlpha((focus ? 1.f : 0.8f) * a));
    }

    // Button hints, top right.
    {
        std::vector<ui::glyph::ActionHint> hints;
        if (m_listOpen) {
            hints.push_back({ui::glyph::button(nxui::Button::A),
                             m_list == List::Albums && m_album.empty() ? i18n.tr("cards.music_hint_open", "Open")
                                                                       : i18n.tr("hint.select", "Select")});
            hints.push_back({ui::glyph::button(nxui::Button::X), i18n.tr("cards.music_hint_fav", "Favourite")});
            hints.push_back({ui::glyph::button(nxui::Button::Y), i18n.tr("cards.music_hint_menu", "Menu music")});
        } else {
            hints.push_back({ui::glyph::button(nxui::Button::A), i18n.tr("hint.select", "Select")});
            hints.push_back({ui::glyph::button(nxui::Button::X), i18n.tr("media.hint_play_pause", "Play/Pause")});
        }
        hints.push_back({ui::glyph::button(nxui::Button::B), i18n.tr("hint.back", "Back")});
        ui::glyph::drawHintBar(ren, chrome.iconFont(), sf, hints, 1244.f, 36.f, 0.8f * a);
    }

    // The songs panel, rising over the player.
    if (m_listK > 0.002f) {
        const float k = m_listK;
        const float rise = (1.f - k) * (720.f - kPanel.y);
        const float pa = a * std::min(1.f, k * 1.6f);
        ren.drawRect(kCard, {0.f, 0.f, 0.f, 0.45f * k * a});
        const nxui::Rect panel{kPanel.x, kPanel.y + rise, kPanel.width, kPanel.height + 40.f};
        ren.drawRoundedRect(panel, {0.07f, 0.08f, 0.11f, 0.97f * a}, 28.f);
        ren.drawRoundedRectOutline(panel, {1.f, 1.f, 1.f, 0.10f * a}, 28.f, 1.f);
        ren.drawRoundedRect({640.f - 30.f, panel.y + 10.f, 60.f, 5.f}, {1.f, 1.f, 1.f, 0.25f * pa}, 2.5f);
        // Header: the list's name, L / R for the others.
        const std::string head = m_list == List::Albums && !m_album.empty() ? m_album : tabNames[static_cast<int>(m_list)];
        chrome.textMarquee(ren, tf, head, kListX, panel.y + 42.f, 600.f, white.withAlpha(pa));
        {
            const std::string lr = ui::glyph::button(nxui::Button::L) + " " + ui::glyph::button(nxui::Button::R);
            std::vector<ui::glyph::ActionHint> h = {{lr, i18n.tr("cards.music_lists", "Lists")}};
            ui::glyph::drawHintBar(ren, chrome.iconFont(), sf, h, kListX + kListW, panel.y + 42.f, 0.8f * pa);
        }
        const float top = kListTop + rise;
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
            float ly = top + 30.f;
            for (const auto& line : chrome.wrap(sf, msg, kListW - 20.f, 3)) {
                chrome.textMid(ren, sf, line, kListX + 10.f, ly, muted.withAlpha(pa));
                ly += 26.f;
            }
        }
        ren.pushClipRect({kListX - 8.f, top - 4.f, kListW + 16.f, kListBottom - kListTop + 4.f});
        // A fixed column on the right for the marks: they never move with
        // the title or the playing bars (OmniLaunch-Mod).
        constexpr float kMarksW = 112.f;
        for (int i = 0; i < songs; ++i) {
            const nxui::Rect row{kListX, top + i * kRowH - m_listScroll, kListW, kRowH - 6.f};
            if (row.y + row.height < top || row.y > kListBottom + rise) continue;
            const auto& t = tracks[static_cast<std::size_t>(i)];
            const bool isCurrent = i == current, chosen = m_row == i;
            if (isCurrent || chosen)
                ren.drawRoundedRect(row, {1.f, 1.f, 1.f, (chosen ? 0.12f : 0.06f) * pa}, 14.f);
            if (chosen)
                ren.drawRoundedRectOutline(row, m_confirmDelete ? nxui::Color{1.f, 0.4f, 0.35f, ring * pa}
                                                                : CardsChrome::accent(ring * pa), 14.f, 2.f);
            const float cy = row.y + row.height * 0.5f;
            chrome.textMid(ren, sf, std::to_string(i + 1), row.x + 16.f, cy, muted.withAlpha(0.7f * pa));
            const float titleX = row.x + 58.f, titleW = row.width - 58.f - kMarksW - 12.f;
            const nxui::Color titleColor = white.withAlpha(pa);
            if (chosen || isCurrent)
                drawMarquee(ren, pf, t.title, titleX, cy, titleW, titleColor,
                            m_time - (chosen ? m_rowSince : m_titleSince));
            else
                chrome.textMarquee(ren, pf, t.title, titleX, cy, titleW, titleColor);
            const float mx0 = row.right() - kMarksW;
            if (isAlbumRow(t)) {
                auto it = m_albumCounts.find(t.title);
                const std::string cnt = std::to_string(it != m_albumCounts.end() ? it->second : 0);
                const float rx = row.right() - 30.f;
                chrome.textMid(ren, sf, cnt, rx - sf.measure(cnt).x - 6.f, cy, muted.withAlpha(pa));
                ren.drawTriangle({rx + 4.f, cy - 6.f}, {rx + 4.f, cy + 6.f}, {rx + 11.f, cy}, muted.withAlpha(pa));
                continue;
            }
            // Marks, each in its own slot: playing bars, menu music, favourite, plays.
            if (isCurrent)
                for (int b = 0; b < 3; ++b) {
                    const float h = 6.f + 14.f * (playing ? m_viz[4 + b * 9] : 0.15f);
                    ren.drawRoundedRect({mx0 + 6.f + b * 8.f, cy + 9.f - h, 5.f, h}, white.withAlpha(pa), 2.f);
                }
            if (isMenuTrack(t.path))
                chrome.icon(ren, "home", mx0 + 50.f, cy, 18.f, white.withAlpha(0.85f * pa));
            if (isFavorite(t.path)) {
                const float hx = mx0 + 70.f;
                const nxui::Color hc{1.f, 0.38f, 0.48f, pa};
                ren.drawCircle({hx + 4.5f, cy - 2.f}, 4.5f, hc, 16);
                ren.drawCircle({hx + 11.5f, cy - 2.f}, 4.5f, hc, 16);
                ren.drawTriangle({hx, cy}, {hx + 16.f, cy}, {hx + 8.f, cy + 8.f}, hc);
            }
            if (m_list == List::Top) {
                const std::string n = std::to_string(playsOf(t.path)) + "x";
                chrome.textMid(ren, sf, n, row.right() - 14.f - sf.measure(n).x, cy, muted.withAlpha(pa));
            }
        }
        ren.popClipRect();
    }

    // A short message (favourite, delete confirmation, …).
    if (!m_toast.empty()) {
        const float ta = std::clamp(m_toastTime / 0.3f, 0.f, 1.f) * a;
        const float tw = std::min(900.f, sf.measure(m_toast).x + 40.f);
        const nxui::Rect box{640.f - tw * 0.5f, 24.f, tw, 34.f};
        ren.drawRoundedRect(box, {0.f, 0.f, 0.f, 0.7f * ta}, 17.f);
        const std::string text = chrome.fit(sf, m_toast, tw - 30.f);
        chrome.textMid(ren, sf, text, box.x + (tw - sf.measure(text).x) * 0.5f, box.y + 17.f, white.withAlpha(ta));
    }
    (void)lf;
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
