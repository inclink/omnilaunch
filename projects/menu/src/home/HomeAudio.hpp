#pragma once
#include "core/AudioManager.hpp"
#include "core/Config.hpp"
#include "core/ThemePreset.hpp"
#include <nxui/core/ThreadPool.hpp>
#include <array>
#include <chrono>
#include <future>
#include <map>
#include <mutex>

namespace home {

// Owned by HomeCore, not by a frontend. Workers capture this service plus value
// snapshots only; no Activity/config/theme references survive a view switch.
// UI consumers read the loaded state after joining loadFuture on the UI thread.
class HomeAudio {
public:
    HomeAudio();
    void shutdown();
    void waitForLoad();
    void startClassic(nxui::ThreadPool& pool, const AppConfig& config,
                      const std::vector<ThemePreset>& themes);
    std::string resolveSoundPresetId(const std::string& preset,
                                    const std::vector<ThemePreset>& themes) const;
    void loadSoundPreset(const std::string& preset, const AppConfig& config,
                         const std::vector<ThemePreset>& themes);
    static std::vector<TrackInfo> scanCustomBgmTracks(const AppConfig& config);
    bool reloadMusicTracks(const AppConfig& config, const std::vector<ThemePreset>& themes);
    std::vector<std::string> scanAvailablePresets();

    // Automatic HOME BGM, explicitly selected downloads and explicitly selected
    // installed-theme music are separate playback queues on the same mixer.
    enum class Queue { Home, User, Themes };
    bool playHomeTrack(int index, const AppConfig& config, double from = 0.0);
    /// The same, once a worker has it open (3.4.2): what sounds goes on until
    /// then and no frame waits for the card. update() starts it.
    void playHomeTrackSoon(int index);
    /// Looks for songs added or deleted, on a worker; update() takes them.
    void refreshLibrary(nxui::ThreadPool& pool, const AppConfig& config);
    void finishUserSession(const AppConfig& config, const std::vector<ThemePreset>& themes);
    // mayPlay: the HOME is in front and unlocked, so silence there is a fault.
    // mayPark: nothing on screen needs the paused song loaded (see Parked).
    void update(const AppConfig& config, const std::vector<ThemePreset>& themes, bool mayPlay = false,
                bool mayPark = false);

    // OmniLaunch-Mod: the owner's song as every view shows it, loaded or not.
    // There is one music stream, so a paused song used to keep the menu music
    // out for good. Now it is set aside (path and position) and the menu music
    // plays; resuming loads it again where it was.
    struct Song {
        bool any = false;
        bool paused = false;
        std::string path, title;
        double position = 0.0, duration = 0.0;
    };
    Song song() const;
    bool hasParked() const { return m_parked.any; }
    /// Puts the set-aside song back in the mixer, playing or still paused.
    bool unpark(const AppConfig& config, bool play);
    /// Songs of the menu-music folder plus any chosen from elsewhere, by title.
    static std::vector<TrackInfo> menuMusicChoices(const AppConfig& config);
    /// Loads the notice sound again when the file in the folder is another one.
    void refreshNotice(nxui::ThreadPool& pool);
    std::string noticePath() const;
    // 3.0: each place of the menu (Settings, the Gallery, a tab...) may have a
    // song of its own (Prisma HOME/Musica por apartado). `names`: where one is
    // now, the closest first; the first with a song sounds, and without any
    // the menu's own music, from where it was. One melts into the other.
    // Only in place of the menu music: never over the owner's song.
    using Places = std::array<const char*, 3>; // nullptr: nothing there
    void setPlace(const Places& names) { m_placeNames = names; }
    /// Reads the folder again, off this thread.
    void refreshPlaces(nxui::ThreadPool& pool);
    std::size_t placeSongCount() const;
    // Unlock/wake restoration: resume what lock suspended, or restart only the
    // automatic theme queue. A stopped user session is never restarted here.
    void resumeAfterLock(const AppConfig& config);
    // The "background music" switch. Off silences the mixer and ends any user
    // session (no theme restart while off); On starts only the automatic queue.
    // It never resumes or restarts a downloaded song.
    void setMusicEnabled(AppConfig& config, bool enabled,
                         const std::vector<ThemePreset>& themes);
    // Removes a downloaded song (and its cover) from the SD music folder;
    // refuses anything outside it. The caller reloads the playlist.
    // OmniLaunch-Mod: the player's song survives a game. The menu process is
    // rebuilt when HOME comes back, so the song, its position and pause state
    // are written before the hand-off and picked up by the next menu.
    void saveUserSession() const;
    bool restoreUserSession(const AppConfig& config);
    /// Whether restoreUserSession would not make the menu wait. Call it until it says so.
    /// `menuMusic`: the menu's own song will start if there is none.
    bool userSessionReady(bool menuMusic);
    static bool deleteCustomTrack(const std::string& path);
    static bool isCustomTrack(const std::string& path);
    // Display title of a theme song: the theme's name, numbered when it has
    // more than one ("theme" for every theme file read as nothing useful).
    static std::string themeTrackTitle(const std::string& themeName, const std::string& path,
                                       std::size_t index, std::size_t count);

    AudioManager audio;
    std::future<void> loadFuture;
    bool started = false;
    bool presetChangePending = false;
    std::string loadedSoundPreset;
    std::string pendingSoundPreset;
    std::vector<std::string> availablePresets;
    std::vector<std::string> themeMusicTracks;
    std::string themeMusicName;       // name of the theme themeMusicTracks belong to
    std::vector<TrackInfo> customBgmTracks;
    std::vector<TrackInfo> homeTracks; // downloaded library, independent of active queue
    unsigned libraryGen = 0;           // bumps whenever homeTracks is rebuilt
    Queue queue = Queue::Home;

private:
    void startWanted(const AppConfig& config);
    void adoptLibrary(const AppConfig& config, const std::vector<ThemePreset>& themes);
    std::string m_wantSong; // asked for, not open yet
    std::chrono::steady_clock::time_point m_wantSongAt{};
    std::future<std::vector<TrackInfo>> m_libraryJob;
    std::string m_menuFirst; // the first of the menu's own songs
    void park(const AppConfig& config, const std::vector<ThemePreset>& themes);
    void loadNoticeFile(const std::string& path);

    void updatePlace(const AppConfig& config, bool mayPlay);
    std::string placeSong() const;
    void switchPlace(const std::string& path);
    void leavePlace(); // the owner's song takes the mixer
    void readPlaces();

    std::string m_assets;
    Places m_placeNames{};
    mutable std::mutex m_placesMutex;
    std::map<std::string, std::string> m_places; // name -> file; under m_placesMutex
    std::future<void> m_placesJob;
    bool m_sessionLooked = false;
    std::string m_sessionPath;
    double m_sessionPos = 0.0;
    std::chrono::steady_clock::time_point m_sessionSince{};
    std::string m_placePath;        // the place's song in the mixer; empty: the menu's list
    std::string m_placeWant;        // where it is going
    std::vector<TrackInfo> m_menuList; // the menu's list while a place has the mixer
    std::string m_menuAt;           // and the song and second it was left at
    double m_menuPos = 0.0;
    bool m_placeStarted = false;    // the first one starts by itself, nothing to melt from
    std::chrono::steady_clock::time_point m_placeWantAt{}, m_placeClock{};
    Song m_parked;
    std::chrono::steady_clock::time_point m_pausedSince{};
    mutable std::mutex m_noticeMutex;
    std::string m_noticePath;
    std::future<void> m_noticeJob;
    // Menu music that stopped without anyone pausing it is started again.
    std::chrono::steady_clock::time_point m_silentSince{}, m_soundSince{};
    int m_restarts = 0;
};

} // namespace home
