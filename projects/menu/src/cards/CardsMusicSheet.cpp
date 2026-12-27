#include "cards/CardsMusicSheet.hpp"
#include "cards/CardsMusicLayout.hpp"
#include "cards/SongLibrary.hpp"
#include "core/SongInfo.hpp"
#include "core/AudioManager.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/Config.hpp"
#include "home/HomeAudio.hpp"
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

using namespace music;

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
    m_neonT = m_neonK = config.cards.musicScene != 0 ? 1.f : 0.f;
    if (config.cards.musicScene != 0) m_scene = config.cards.musicScene;
    m_sceneDip = 0.f;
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
    m_artHeld = m_artMoved = false;
    m_artX = 0.f;
    m_artAsk = m_artOldDir = 0;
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
    {
        float low = 0.f, high = 0.f;
        for (int i = 0; i < 6; ++i) low += (playing ? target[i] : 0.f) / 6.f;
        for (int i = 24; i < AudioManager::kBands; ++i) high += m_viz[i] / static_cast<float>(AudioManager::kBands - 24);
        const float jump = std::clamp((low - m_bassSlow - 0.035f) * 5.f, 0.f, 1.f);
        m_beat = std::max(jump, m_beat * std::exp(-dt * 6.f));
        m_bassSlow += (low - m_bassSlow) * (1.f - std::exp(-dt * 4.5f));
        m_treble += (high - m_treble) * (1.f - std::exp(-dt * 12.f));
    }
    // The cover back to its place; the one that left goes on its way.
    if (m_artAsk != 0 && m_time - m_artAskAt > 0.35f) m_artAsk = 0; // the same song again
    if (!m_artHeld && m_artAsk == 0) {
        m_artX *= std::exp(-dt * 13.f);
        if (std::abs(m_artX) < 0.5f) m_artX = 0.f;
    }
    const int wanted = m_cfg ? m_cfg->cards.musicScene : 0;
    if (wanted != 0 && m_neonT <= 0.f) m_scene = wanted; // from the cover's colours: straight in
    if (wanted != 0 && wanted != m_scene) { // dark, the other one, and light again
        m_sceneDip = std::min(1.f, m_sceneDip + dt / 0.22f);
        if (m_sceneDip >= 1.f) m_scene = wanted;
    } else {
        m_sceneDip = std::max(0.f, m_sceneDip - dt / 0.35f);
    }
    m_neonT = std::clamp(m_neonT + (wanted != 0 ? dt : -dt) / 0.5f, 0.f, 1.f);
    m_neonK = smooth(m_neonT);
    if (!m_cfg || m_cfg->cards.bgMotion) {
        // The road slows down to a crawl while nothing plays.
        const float step = std::min(dt, 1.f / 30.f);
        m_neonTime += step;
        m_neonTravel = std::fmod(m_neonTravel + step * (0.12f + 0.78f * m_playK + 0.55f * m_beat * m_playK), 1000.f);
    }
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
    // Sent away with the finger: the old one goes on that way, the new one comes in behind it.
    m_artOldX = m_artX;
    m_artOldDir = m_artAsk;
    if (m_artAsk != 0) m_artX = -static_cast<float>(m_artAsk) * playerAt(m_neonK).art.width * 0.55f;
    m_artAsk = 0;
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

std::string CardsMusicSheet::sceneName(int which) {
    auto& t = nxui::I18n::instance();
    switch (which) {
    case 1: return t.tr("cards.music_bg_synthwave", "Sunset");
    case 2: return t.tr("cards.music_bg_waves", "Neon waves");
    case 3: return t.tr("cards.music_bg_record", "Record of light");
    default: return t.tr("cards.music_bg_cover", "Cover colours");
    }
}

} // namespace cards
