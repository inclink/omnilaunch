#pragma once
// The music player of both frontends (HomeNX E10, C-UI-7). Cards opens it from
// TopButton::Music; Classic hosts the same sheet in MusicPlayerOverlay, so the
// two never show different players or a different song:
// - Turning vinyl record with bass glow
// - Song title, list and position
// - Controls: Shuffle, Previous, Play/Pause, Next, Repeat
// - Volume slider
// - Two lists: the HOME playlist (downloaded songs and the theme's music) and
//   the music of every installed theme
// - Live 48-band spectrum visualizer (HomeNX onMixed FFT)
// Decode remains off the UI thread via AudioManager / SDL_mixer.

#include "cards/CardsChrome.hpp"
#include <nxui/core/Font.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Types.hpp>
#include <nxui/core/Texture.hpp>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/AudioManager.hpp"
struct AppConfig;
namespace home { class HomeAudio; }
namespace nxui { class ThreadPool; struct Theme; }

namespace cards {

/// The cover of a song file (tags, or a picture beside it). OmniLaunch-Mod.
bool readSongCoverFile(const std::string& path, std::vector<std::uint8_t>& out);

class CardsMusicSheet {
public:
    // `pool` scans the installed themes' music when the second list is opened.
    void open(home::HomeAudio& service, AppConfig& config, nxui::ThreadPool* pool);
    void close();      // at once (no animation)
    void beginClose(); // fades out, then closes
    bool isOpen() const { return m_open; }

    bool handleInput(const nxui::Input& in, home::HomeAudio& service, AppConfig& config);
    void update(float dt, home::HomeAudio& service);
    void render(nxui::Renderer& ren, CardsChrome& chrome, const home::HomeAudio& service) const;

    void onClosed(std::function<void()> cb) { m_onClosed = std::move(cb); }
    // A downloaded song was deleted: the owner rebuilds the HOME playlist.
    void onDeleted(std::function<void()> cb) { m_onDeleted = std::move(cb); }
    // Sound for moves and presses, when the owner wants one.
    void onSfx(std::function<void(Sfx)> cb) { m_onSfx = std::move(cb); }
    // Favourites, play counts or the menu music changed: the owner saves.
    void onSave(std::function<void()> cb) { m_onSave = std::move(cb); }
    // The menu's background songs changed: the owner rebuilds that queue.
    void onMenuTracks(std::function<void()> cb) { m_onMenuTracks = std::move(cb); }
    void onShare(std::function<void(const std::vector<std::string>&)> cb) { m_onShare = std::move(cb); }
    // Classic draws the card as its own clear glass panels (theme panel tint,
    // settings glass tuning) instead of the darker Cards sheet. Null = Cards.
    void setClassicTheme(const nxui::Theme* theme) { m_classicTheme = theme; }

private:
    // OmniLaunch-Mod: the owner's songs, four ways: all, favourites, most
    // played, and albums (one per folder; A opens one, B goes back).
    enum class List { All, Favorites, Top, Albums };
    std::string m_album;                  // the open album ("" = the album list)
    mutable std::string m_listCacheAlbum;
    static std::string albumOf(const std::string& path);
    static bool isAlbumRow(const TrackInfo& t) { return t.path.rfind("album:", 0) == 0; }
    mutable std::map<std::string, int> m_albumCounts;
    void controlAction(int col, home::HomeAudio& service, AppConfig& config);
    bool handleTouch(const nxui::Input& in, home::HomeAudio& service, AppConfig& config);
    void setList(List list);
    void playRow(int row, home::HomeAudio& service, AppConfig& config);
    void deleteRow(int row, home::HomeAudio& service, AppConfig& config);
    void pollThemeScan();
    // The rows of the current tab. Built once and kept until the library, the
    // tab, the favourites or the play counts change (it was rebuilt, with two
    // copies of the whole library, several times every frame).
    const std::vector<TrackInfo>& listTracks(const home::HomeAudio& service) const;
    mutable std::vector<TrackInfo> m_listCache;
    mutable bool m_listCacheValid = false;
    mutable unsigned m_listCacheGen = 0;
    mutable std::size_t m_listCacheSize = 0, m_listCacheThemes = 0, m_listCacheFavs = 0;
    mutable int m_listCacheList = -1;
    mutable unsigned m_listCachePlays = 0;
    unsigned m_playsVersion = 0;
    std::vector<int> homeQueueRows(const home::HomeAudio& service) const;
    static bool isThemeSong(const home::HomeAudio& service, const std::string& path);
    int playingRow(const home::HomeAudio& service) const;
    void sfx(Sfx s) const { if (m_onSfx) m_onSfx(s); }

    bool m_open = false;
    float m_in = 0.f;
    float m_spin = 0.f;
    float m_bass = 0.f;
    float m_viz[AudioManager::kBands]{}; // eased bars
    int m_zone = 0;   // 0 controls, 1 volume, 2 list (panel open), 3 list buttons
    bool m_listOpen = false; // the songs panel over the player
    bool m_trackMenuOpen = false;
    float m_trackMenuK = 0.f;
    int m_trackAction = 0;
    bool m_multiShareOpen = false;
    float m_multiShareK = 0.f;
    std::vector<std::string> m_multiShareSelection;
    float m_listK = 0.f;     // its rise, 0..1
    bool m_closing = false;
    mutable nxui::Color m_bgTarget{0.16f, 0.18f, 0.24f, 1.f};
    mutable nxui::Color m_bgColor{0.16f, 0.18f, 0.24f, 1.f};
    float m_touchY0 = 0.f, m_touchScroll0 = 0.f;
    bool m_touchDragged = false, m_scrollHeld = false;
    int m_col = 2;    // default Play/Pause
    int m_row = 0;    // list row
    float m_listScroll = 0.f; // pixels, eased toward the chosen row
    float m_time = 0.f;
    int m_rowKey = -1;        // chosen row (list + index), for its title scroll
    float m_rowSince = 0.f;   // m_time when that row was chosen
    mutable std::string m_titleShown; // title of the playing song, for its scroll
    mutable float m_titleSince = 0.f;
    int m_repeatDir = 0;      // -1/+1 horizontal, -2/+2 vertical, 0 none
    float m_repeatTimer = 0.f;
    bool m_volDrag = false;
    bool m_confirmDelete = false; // X pressed once on a downloaded song
    float m_toastTime = 0.f;
    std::string m_toast;
    List m_list = List::All;
    AppConfig* m_cfg = nullptr;
    bool m_dirty = false;
    std::string m_lastPlayed;      // to count plays
    void toggleFavorite(int row, const home::HomeAudio& service);
    void toggleMenuTrack(int row, const home::HomeAudio& service);
    bool isFavorite(const std::string& path) const;
    bool isMenuTrack(const std::string& path) const;
    int playsOf(const std::string& path) const;
    // Cover art of the song (ID3 picture or a picture next to the file).
    void requestCover(const std::string& path);
    mutable std::unique_ptr<nxui::Texture> m_cover;
    std::string m_coverFor;
    std::shared_ptr<nxui::DecodedImage> m_coverPending;
    std::future<void> m_coverJob;
    mutable bool m_coverUploaded = false;
    mutable float m_coverShownAt = 0.f;
    std::unique_ptr<nxui::Texture> m_coverOld; // fading out
    float m_coverOldAt = 0.f;
    std::function<void()> m_onSave;
    std::function<void()> m_onMenuTracks;
    std::vector<TrackInfo> m_themeTracks;
    std::shared_ptr<std::vector<TrackInfo>> m_themeScanResult;
    std::future<void> m_themeScan;
    nxui::ThreadPool* m_pool = nullptr;
    mutable bool m_backdropCacheValid = false;
    const nxui::Theme* m_classicTheme = nullptr;
    std::function<void()> m_onClosed;
    std::function<void()> m_onDeleted;
    std::function<void(Sfx)> m_onSfx;
    std::function<void(const std::vector<std::string>&)> m_onShare;
};

} // namespace cards
