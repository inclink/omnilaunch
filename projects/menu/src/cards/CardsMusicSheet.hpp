#pragma once
// The Music app (Ronda 78: in the style of Apple Music on iOS). Two screens:
// - Now playing: an animated scene behind (CardsScenes), or the song's
//   colours drifting; the cover on the left (a little smaller while paused);
//   name, artist, a progress bar that seeks, the controls and the volume.
// - Library: Songs, Albums (a grid of covers), Artists, Favourites and Most
//   played, each song with its small cover, artist and length; a bar at the
//   bottom with the song that plays.
// Names, artists and albums come from the files' tags (SongLibrary); a song
// without them uses its file name and folder, as before.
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

class SongLibrary;

/// The cover of a song file (tags, or a picture beside it). OmniLaunch-Mod.
bool readSongCoverFile(const std::string& path, std::vector<std::uint8_t>& out);

class CardsMusicSheet {
public:
    // `pool` scans the installed themes' music when the second list is opened.
    void open(home::HomeAudio& service, AppConfig& config, nxui::ThreadPool* pool);
    void close();      // at once (no animation)
    void beginClose(); // fades out, then closes
    bool isOpen() const { return m_open; }
    /// All of the screen is its own: nothing behind it has to be drawn (3.2).
    bool covers() const { return m_open && !m_closing && m_in >= 1.f; }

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
    // Tags, lengths and small covers of the songs (owned by the HOME).
    void setLibrary(SongLibrary* lib) { m_lib = lib; }
    // Favourites by file name, shared with the mini player (Ronda 79).
    static bool favoriteSong(const AppConfig& config, const std::string& path);
    static bool toggleFavoriteSong(AppConfig& config, const std::string& path); // true: now a favourite

private:
    // The owner's songs, five ways (Ronda 78): all, albums (a grid; A opens
    // one, B goes back), artists (the same), favourites and most played.
    enum class List { Songs, Albums, Artists, Favorites, Top };
    static constexpr int kLists = 5;
    std::string m_album;                  // the open album or artist ("" = the grid / list of them)
    mutable std::string m_listCacheAlbum;
    std::string albumOf(const std::string& path) const;  // tag, or the folder
    std::string artistOf(const std::string& path) const; // tag, or "Unknown artist"
    std::string titleOf(const TrackInfo& t) const;       // tag, or the file's name
    static bool isAlbumRow(const TrackInfo& t) { return t.path.rfind("album:", 0) == 0 || t.path.rfind("artist:", 0) == 0; }
    bool gridShown() const { return m_list == List::Albums && m_album.empty(); }
    mutable std::map<std::string, std::vector<std::string>> m_groupPaths; // the songs of each album / artist
    mutable unsigned m_listCacheTags = 0;
    SongLibrary* m_lib = nullptr;
    bool m_tagsAsked = false;
    void controlAction(int col, home::HomeAudio& service, AppConfig& config);
    bool handleTouch(const nxui::Input& in, home::HomeAudio& service, AppConfig& config);
    void setList(List list);
    void playRow(int row, home::HomeAudio& service, AppConfig& config);
    void deleteRow(int row, home::HomeAudio& service, AppConfig& config);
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
    float m_bass = 0.f;
    // The beat (3.2): how much the low notes jump over what they were, up at
    // once and gone in a third of a second. The scenes breathe with it.
    float m_beat = 0.f, m_bassSlow = 0.f, m_treble = 0.f;
    float m_viz[AudioManager::kBands]{}; // eased bars
    // Now playing: 6 the heart, 4 progress, 0 controls, 1 volume, 3 the
    // library button (0) and the background (1). Library: 2 the songs (or the grid), 5 the bar at the
    // bottom (0 the song, 1 previous, 2 play / pause, 3 next).
    int m_zone = 0;
    bool m_listOpen = false; // the songs panel over the player
    bool m_trackMenuOpen = false;
    float m_trackMenuK = 0.f;
    int m_trackAction = 0;
    bool m_multiShareOpen = false;
    float m_multiShareK = 0.f;
    std::vector<std::string> m_multiShareSelection;
    float m_listK = 0.f;     // its rise, 0..1
    float m_playK = 1.f;     // 1 playing, 0 paused (the cover shrinks)
    // The synthwave background (3.0): how much of it is in (linear and eased;
    // the player gets smaller with it), its clock and how far the road went.
    float m_neonT = 0.f, m_neonK = 0.f, m_neonTime = 0.f, m_neonTravel = 0.f;
    void nextScene();
public:
    /// What a background is called, on its button and in Settings.
    static std::string sceneName(int which);
private:
    int m_scene = 1;          // the one drawn (cards::scene::Which)
    float m_sceneDip = 0.f;   // dark between one and another
    double m_scrub = -1.0;   // seconds being chosen on the progress bar (-1 none)
    bool m_scrubDrag = false;
    float m_scrubIdle = 0.f; // time since the last step; the jump happens after a short rest
    void finishScrub(home::HomeAudio& service);
    // The colours behind the player: a tiny picture made from the cover,
    // stretched and drifting (Ronda 78).
    mutable std::unique_ptr<nxui::Texture> m_blob, m_blobOld;
    mutable float m_blobAt = 0.f, m_blobOldAt = 0.f;
    float m_progK = 0.f, m_volK = 0.f; // the bars grow while chosen
    bool m_closing = false;
    mutable nxui::Color m_bgTarget{0.16f, 0.18f, 0.24f, 1.f};
    mutable nxui::Color m_bgColor{0.16f, 0.18f, 0.24f, 1.f};
    float m_touchY0 = 0.f, m_touchScroll0 = 0.f;
    bool m_touchDragged = false, m_scrollHeld = false, m_touching = false;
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
    // The cover follows the finger sideways and lets the next song in (3.2).
    bool m_artHeld = false, m_artMoved = false;
    float m_artFromX = 0.f, m_artX = 0.f; // where the finger went down; how far the cover is from its place
    int m_artAsk = 0;                      // -1 the next song, 1 the one before: waiting for it to change
    float m_artAskAt = 0.f;
    float m_artOldX = 0.f;                 // the one that leaves, from where the finger left it
    int m_artOldDir = 0;
    bool m_confirmDelete = false; // X pressed once on a downloaded song
    float m_toastTime = 0.f;
    std::string m_toast;
    List m_list = List::Songs;
    AppConfig* m_cfg = nullptr;
    bool m_dirty = false;
    std::string m_lastPlayed;      // to count plays
    void toggleFavorite(int row, const home::HomeAudio& service);
    void toggleFavoritePath(const std::string& path);
    float m_heartPopAt = -10.f; // the heart grows a little when it fills
    // Ronda 79, smoother moves: the library slides in over a fixed time; the
    // lit tab, the chosen row and the content of a new tab glide into place;
    // a flick of the finger keeps the list going.
    float m_listT = 0.f;          // 0..1 linear; drawn with an ease
    float m_tabPos = 0.f;         // the lit tab, eased (index)
    float m_hlX = 0.f, m_hlY = 0.f; // the chosen row / tile highlight, eased (screen)
    bool m_hlValid = false;
    float m_swapAt = -10.f;       // a tab, album or artist just changed: the content fades in
    int m_swapDir = 0;            // -1 from the left, 1 from the right, 0 rises
    float m_flingV = 0.f;         // px/s left by a flick
    float m_lastTouchX = 0.f, m_lastTouchY = 0.f, m_lastTouchT = 0.f, m_touchV = 0.f;
    void startSwap(int dir) { m_swapAt = m_time; m_swapDir = dir; m_hlValid = false; m_flingV = 0.f; }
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
    nxui::ThreadPool* m_pool = nullptr;
    mutable bool m_backdropCacheValid = false;
    const nxui::Theme* m_classicTheme = nullptr;
    std::function<void()> m_onClosed;
    std::function<void()> m_onDeleted;
    std::function<void(Sfx)> m_onSfx;
    std::function<void(const std::vector<std::string>&)> m_onShare;
};

} // namespace cards
