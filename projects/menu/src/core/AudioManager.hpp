#pragma once
#include <SDL2/SDL_mixer.h>
#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

enum class Sfx {
    Navigate,
    Activate,
    PageChange,
    ModalShow,
    ModalHide,
    LaunchGame,
    ThemeToggle,
    ToggleOff,
    SliderUp,
    SliderDown,
    ConfirmPositive,
    Volume,
    HomeReturn,   // back to HOME from a game (falls back to hide_modal)
    KeyboardMove, // focus move on the on-screen keyboard (falls back to navigation)
    SpaceChange,  // ZL/ZR page change on HOME (falls back to tab_transition)
    TransferAsk,  // another console wants to send something
    TransferSent, // what was sent is on the other console
    TransferHere, // what the other console sent is here
    GiftOpen,     // the ribbon of what arrived comes off
};

struct TrackInfo {
    std::string path;
    std::string title;
};

class AudioManager {
public:
    AudioManager() = default;
    ~AudioManager();

    bool initialize();
    void shutdown();

    void loadTrack(const std::string& path, const std::string& title = "");
    void clearTracks();
    void play();
    void playTrack(int index, double from = 0.0);
    /// The song goes down (0.4 s) and only then stops; `atOnce`: no fade.
    void pause(bool atOnce = false);
    void resume();
    /// Call it right after a song starts: it comes up from silence.
    void comeIn(float seconds);
    bool isPaused() const { return m_paused.load(); }
    void togglePlayPause();
    void stop();
    /// Silence music and active sound effects without unloading audio assets.
    void stopAll();
    /// Lock-screen silence that preserves the current queue, track and pause state.
    void suspendForLifecycle();
    /// Resume only playback suspended by suspendForLifecycle(); never starts a queue.
    bool resumeFromLifecycle();
    void nextTrack();
    void previousTrack();
    void setVolume(float vol);
    float volume() const { return m_volume; }
    bool  isPlaying() const { return m_playing; }

    void setMusicFade(float fade);
    float musicFade() const { return m_musicFade; }

    /// 3.0: from one song to another without a cut (HomeAudio, the music of
    /// each place). On top of the volume, the fade and the duck.
    void setPlaceFade(float fade);
    float placeFade() const { return m_placeFade; }
    /// Opens a song on a worker, for the next playTrack of that file. Call it
    /// until it says true: then it starts without holding the frame. `from`:
    /// the second it will start at (3.4; playTrack takes the same one).
    bool prepareTrack(const std::string& path, double from = 0.0);
    /// The song that play() would start with now; empty: none.
    std::string firstTrack() const;

    // OmniLaunch-Mod: the notice sound. Its own channel and volume; the music
    // sinks under it (setDuck 0..1, on top of the volume and the fade).
    void setDuck(float duck);
    float duck() const { return m_duck; }
    /// Decodes the file (call it off the UI thread). Empty path = no sound.
    void loadNotice(const std::string& path);
    /// Plays it from the start. False when there is none or it cannot play.
    bool playNotice(float volume);
    void fadeOutNotice(int ms);
    /// The owner's sounds for a game going in and out, decoded at start like
    /// the notice one. play is false when there is none.
    void loadCart(bool in, const std::string& path);
    bool playCart(bool in);
    /// The sound of the tab on screen when a game opens. `ticket` says which
    /// tab was asked for last: a slower, older one is dropped.
    unsigned startSoundTicket() { return ++m_startTicket; }
    void loadStart(unsigned ticket, const std::string& path);
    /// Seconds it lasts, 0 when there is none.
    float playStart(float volume);
    void fadeOutStart(int ms);
    /// The sound of the console turning on (5.7). Load off the UI thread, once the mixer is ready.
    void loadBoot(const std::string& path);
    bool bootLooked() const { return m_bootLooked; } ///< loaded, or there is none
    void forgetBoot() { m_bootLooked = false; }
    float playBoot(float volume); ///< seconds it lasts, 0 when there is none

    void setShuffle(bool shuffle);
    bool isShuffle() const;
    void setRepeat(bool repeat);
    bool isRepeat() const;
    // Player list: start over after the last song instead of ending the session.
    void setRepeatAll(bool all) { m_repeatAll = all; }
    bool isRepeatAll() const { return m_repeatAll; }

    double trackPositionSeconds() const;
    /// Jump inside the current track (seconds). False when the codec cannot seek.
    bool seekTo(double seconds);
    double trackDurationSeconds() const;

    int currentTrackIndex() const;
    size_t trackCount() const;
    std::string currentTrackTitle() const;
    std::string currentTrackPath() const;
    std::vector<TrackInfo> tracks() const;
    /// Removes tracks not in survivorPaths while preserving the currently playing track,
    /// its playback position, paused state, and shuffle history without restarting playback.
    bool pruneMissingTracks(const std::vector<std::string>& survivorPaths);

    // A manual queue can end naturally instead of wrapping indefinitely.
    void setStopAtQueueEnd(bool enabled);
    bool takeQueueEnded();
    void update();

    void loadSfx(Sfx id, const std::string& path);
    void clearSfx();
    void playSfx(Sfx id);
    void setSfxVolume(float vol);
    float sfxVolume() const { return m_sfxVolume; }

    static constexpr int kBands = 48; // HomeNX Music screen resolution
    void spectrum(float* out) const;
    /// The spectrum is only computed (on the audio thread) while something
    /// shows it: the wave or the player. Off, the mixer skips the FFTs.
    void setSpectrumWanted(bool wanted) { m_vizWanted.store(wanted, std::memory_order_relaxed); }

    /// Sound from outside the mixer (a video of the gallery): called on the
    /// audio thread to ADD its samples to the output. Empty = none. Once this
    /// returns, the previous one is no longer running.
    void setExternalSource(std::function<void(Sint16* out, int frames)> source);

private:
    static std::atomic<AudioManager*> s_instance;
    static void onTrackFinished();
    static void postMixCallback(void* udata, Uint8* stream, int len);

    std::mutex m_externalMutex;
    std::function<void(Sint16*, int)> m_external;

    void applyMusicVolume();
    void stepGate();
    void openGate(); // sounding, with no fade on the way
    void stopForPauseLocked();
    void rebuildShuffleOrderLocked();
    void playCurrentTrackLocked(double from = 0.0);
    // OmniLaunch-Mod: the song that most likely comes next is opened on a
    // worker while this one plays. Opening an MP3 reads the whole file, which
    // froze the HOME for a moment at every change of song.
    void preloadNextLocked();
    void dropPreload();
    // The whole song in memory (3.4): the mixer never waits for the card, and
    // an MP3 starts at any second by handing it the bytes from there on.
    using Bytes = std::shared_ptr<const std::vector<unsigned char>>;
    struct Preloaded {
        std::string path;
        Mix_Music* music = nullptr;
        Bytes bytes;           // what `music` reads: it goes after it
        double asked = 0.0;    // the second it was asked to start at
        double from = 0.0;     // and the one it does
        double seconds = 0.0;  // the whole song's length, 0 unknown
    };
    static Preloaded openSong(const std::string& path, double from);
    static Mix_Music* openBytes(const Bytes& bytes, double& from);
    static Mix_Music* openCard(const std::string& path, double& from);
    void freeActive();
    std::future<Preloaded> m_preload;
    Preloaded m_opened; // what the worker left, until a song starts
    void collectPreloadLocked();
    bool seekLocked(double seconds);
    void openAheadLocked(const std::string& path, double from = 0.0);

    mutable std::mutex m_vizMutex;
    std::array<std::array<float, kBands>, 4> m_viz{};
    int m_vizCount = 0;
    mutable bool m_vizLate = false; // m_vizMutex
    std::atomic<bool> m_vizWanted{false};
    std::chrono::steady_clock::time_point m_vizTime{};

    mutable std::mutex m_trackMutex;
    std::vector<TrackInfo> m_tracks;
    std::vector<int> m_shuffleOrder;
    int   m_current = -1;
    int   m_shufflePos = 0;
    bool  m_shuffle = false;
    bool  m_repeat = false;
    std::atomic<bool> m_repeatAll{false};
    bool m_stopAtQueueEnd = false;
    bool m_queueEnded = false;
    bool m_suspendedByLifecycle = false;
    std::chrono::steady_clock::time_point m_trackStart{};
    std::chrono::steady_clock::time_point m_pausedAt{};
    double m_pausedTotal = 0.0;
    double m_trackDuration = 0.0; // seconds, 0 = unknown (read from the MP3 header)
    int m_quickEnds = 0; // tracks in a row that ended right after starting; under m_trackMutex
    std::unordered_map<std::string, double> m_durationCache; // path -> seconds, under m_trackMutex
    float m_volume  = 0.5f;
    float m_musicFade = 1.f;
    float m_duck = 1.f;
    float m_placeFade = 1.f;
    // The fades of pausing, going on and coming in (3.4.2). Under m_trackMutex.
    float m_gate = 1.f;     // how open it is
    float m_gateRate = 0.f; // a second: up, down, or still
    bool m_pausing = false; // m_paused already, the mixer still going down
    std::chrono::steady_clock::time_point m_gateClock{};
    std::mutex m_noticeMutex;
    Mix_Chunk* m_notice = nullptr;
    Mix_Chunk* m_cart[2] = {}; // out, in; under m_noticeMutex too
    Mix_Chunk* m_start = nullptr;  // of the tab on screen; the same mutex
    unsigned m_startLoaded = 0;    // the ticket it was loaded for; the same mutex
    std::atomic<unsigned> m_startTicket{0};
    Mix_Chunk* m_boot = nullptr;   // the same mutex
    std::atomic<bool> m_bootLooked{false};
    std::atomic<bool> m_playing{false};
    std::atomic<bool> m_paused{false};
    std::atomic<bool> m_trackFinished{false};
    bool  m_initialized = false;
    Mix_Music* m_activeMusic = nullptr;
    std::string m_activeMusicPath; // file m_activeMusic was loaded from
    Bytes m_activeBytes;           // what it reads, when it is in memory
    double m_activeFrom = 0.0;     // the second of the song it starts at

    std::mutex m_sfxMutex;
    std::unordered_map<int, Mix_Chunk*> m_sfx;
    // Effects decode on first play instead of all at start-up (issue #2
    // item 8): these keep the registered path until that moment.
    std::unordered_map<int, std::string> m_sfxPaths;
    float m_sfxVolume = 0.7f;
};
