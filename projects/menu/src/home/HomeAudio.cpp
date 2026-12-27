#include "home/HomeAudio.hpp"
#include "core/PrismaFolder.hpp"
#include "core/DebugLog.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

namespace {
constexpr const char* kBuiltInSoundPreset = "wiiu";
bool isPackageSoundPreset(const std::string& preset) {
    return preset.rfind("package:", 0) == 0;
}

bool pathExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::exists(path, ec);
}

bool directoryExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::is_directory(path, ec);
}

std::string resolveAudioOverridePath(const std::string& preferredBase,
                                    const std::string& fallbackBase,
                                    const char* relativePath) {
    if (!preferredBase.empty()) {
        const std::string preferredPath = preferredBase + "/" + relativePath;
        if (pathExists(preferredPath))
            return preferredPath;
    }
    return fallbackBase + "/" + relativePath;
}

std::string installedThemePathFromPackagePreset(const std::string& preset) {
    if (!isPackageSoundPreset(preset))
        return {};

    const std::string slug = preset.substr(std::strlen("package:"));
    if (slug.empty())
        return {};

    const std::string installPath = std::string("sdmc:/config/OmniLaunch/themes/") + slug;
    return directoryExists(installPath) ? installPath : std::string();
}

std::string resolveThemeSoundBase(const std::string& installPath) {
    if (installPath.empty())
        return {};

    const std::string directSfx = installPath + "/sfx";
    const std::string directMusic = installPath + "/music";
    const std::string soundsRoot = installPath + "/sounds";

    const bool hasDirect = directoryExists(directSfx) || directoryExists(directMusic);
    if (hasDirect)
        return installPath;
    if (directoryExists(soundsRoot))
        return soundsRoot;
    return {};
}

} // namespace

namespace home {

HomeAudio::HomeAudio() {
#ifdef SWITCHU_HOMEBREW
    m_assets = "romfs:";
#else
    m_assets = "sdmc:/switch/OmniLaunch";
#endif
}

void HomeAudio::shutdown() {
    waitForLoad();
    if (m_noticeJob.valid()) m_noticeJob.wait();
    if (m_placesJob.valid()) m_placesJob.wait();
    audio.shutdown();
}

void HomeAudio::waitForLoad() {
    if (loadFuture.valid()) loadFuture.get();
}

void HomeAudio::startClassic(nxui::ThreadPool& pool, const AppConfig& config,
                             const std::vector<ThemePreset>& themes) {
    waitForLoad();
    if (started) return; // Keep the current track/paused state across frontends.
    // Tutorial audio is view-specific; replace its playlist, not its mixer.
    audio.stopAll();
    audio.clearTracks();
    audio.clearSfx();
    loadFuture = pool.submit([this, config, themes] {
        audio.initialize();
        availablePresets = scanAvailablePresets();
        loadSoundPreset(resolveSoundPresetId(config.soundPreset, themes), config, themes);
        if (!config.safeMode()) {
            loadNoticeFile(prisma::noticeSound());
            readPlaces();
            for (const bool in : {false, true}) {
                const std::string path = prisma::cartSound(in);
                if (!path.empty())
                    audio.loadCart(in, path);
            }
        }
    });
}

std::string HomeAudio::resolveSoundPresetId(const std::string& preset, const std::vector<ThemePreset>& themes) const {
    std::string effectivePreset = preset;
    if (!isPackageSoundPreset(effectivePreset) && effectivePreset != kBuiltInSoundPreset) {
        DebugLog::log("[audio] preset '%s' blocked, using '%s' instead",
                      effectivePreset.c_str(),
                      kBuiltInSoundPreset);
        return kBuiltInSoundPreset;
    }

    if (!isPackageSoundPreset(effectivePreset))
        return effectivePreset;

    if (!resolveThemeSoundBase(installedThemePathFromPackagePreset(effectivePreset)).empty()) {
        DebugLog::log("[audio] package preset '%s' resolved from install directory", effectivePreset.c_str());
        return effectivePreset;
    }

    for (const auto& themePreset : themes) {
        if (themePreset.source != ThemePresetSource::InstalledPackage || themePreset.installPath.empty())
            continue;
        if (themePreset.id != effectivePreset && themePreset.soundPreset != effectivePreset)
            continue;
        return effectivePreset;
    }

    DebugLog::log("[audio] package preset '%s' unavailable, using '%s' instead",
                  effectivePreset.c_str(),
                  kBuiltInSoundPreset);
    return kBuiltInSoundPreset;
}

void HomeAudio::loadSoundPreset(const std::string& preset, const AppConfig& config, const std::vector<ThemePreset>& themes) {
    std::string effectivePreset = preset;
    const bool useBuiltInBase = (effectivePreset == kBuiltInSoundPreset);
    const std::string builtInBase = std::string(m_assets) + "/sounds/" + kBuiltInSoundPreset;

    std::string base;
    if (!useBuiltInBase) {
        base = resolveThemeSoundBase(installedThemePathFromPackagePreset(effectivePreset));

        for (const auto& themePreset : themes) {
            if (!base.empty())
                break;
            if (themePreset.source != ThemePresetSource::InstalledPackage || themePreset.installPath.empty())
                continue;
            if (themePreset.id != effectivePreset && themePreset.soundPreset != effectivePreset)
                continue;

            base = resolveThemeSoundBase(themePreset.installPath);
            break;
        }
    }

    if (base.empty()) {
        if (isPackageSoundPreset(effectivePreset)) {
            base = installedThemePathFromPackagePreset(effectivePreset);
        } else {
            base = std::string(m_assets) + "/sounds/" + effectivePreset;
        }
    }
    DebugLog::log("[audio] Loading preset '%s' from %s", effectivePreset.c_str(), base.c_str());

    const bool hasCustomSfx = directoryExists(base + "/sfx");
    const bool hasCustomMusic = directoryExists(base + "/music");
    const std::string musicBase = hasCustomMusic ? base : builtInBase;
    const std::string preferredSfxBase = (!useBuiltInBase && hasCustomSfx) ? base : std::string();
    auto sfxPath = [&](const char* relativePath) {
        return resolveAudioOverridePath(preferredSfxBase, builtInBase, relativePath);
    };

    if (!useBuiltInBase && !hasCustomSfx) {
        DebugLog::log("[audio] preset '%s' has no custom SFX directory, using '%s' SFX fallback",
                      effectivePreset.c_str(),
                      kBuiltInSoundPreset);
    }
    if (!useBuiltInBase && !hasCustomMusic) {
        DebugLog::log("[audio] preset '%s' has no custom music, using '%s' music fallback",
                      effectivePreset.c_str(),
                      kBuiltInSoundPreset);
    }

    audio.loadSfx(Sfx::Navigate,        sfxPath("sfx/navigation.wav"));
    audio.loadSfx(Sfx::Activate,        sfxPath("sfx/activation.wav"));
    audio.loadSfx(Sfx::PageChange,      sfxPath("sfx/tab_transition.wav"));
    audio.loadSfx(Sfx::ModalShow,       sfxPath("sfx/show_modal.wav"));
    audio.loadSfx(Sfx::ModalHide,       sfxPath("sfx/hide_modal.wav"));
    audio.loadSfx(Sfx::LaunchGame,      sfxPath("sfx/launch_game.wav"));
    audio.loadSfx(Sfx::ThemeToggle,     sfxPath("sfx/toggle_on.wav"));
    audio.loadSfx(Sfx::ToggleOff,       sfxPath("sfx/toggle_off.wav"));
    audio.loadSfx(Sfx::SliderUp,        sfxPath("sfx/slider_up.wav"));
    audio.loadSfx(Sfx::SliderDown,      sfxPath("sfx/slider_down.wav"));
    audio.loadSfx(Sfx::ConfirmPositive, sfxPath("sfx/confirm.wav"));
    audio.loadSfx(Sfx::Volume,          sfxPath("sfx/volume.wav"));
    // Optional extra slots: use the dedicated file when present, else reuse a core one.
    auto optionalSfx = [&](const char* relativePath, const char* fallbackPath) {
        const std::string path = sfxPath(relativePath);
        return pathExists(path) ? path : sfxPath(fallbackPath);
    };
    audio.loadSfx(Sfx::HomeReturn,   optionalSfx("sfx/home_return.wav", "sfx/hide_modal.wav"));
    audio.loadSfx(Sfx::KeyboardMove, optionalSfx("sfx/keyboard_move.wav", "sfx/navigation.wav"));
    audio.loadSfx(Sfx::SpaceChange,  optionalSfx("sfx/page_change.wav", "sfx/tab_transition.wav"));
    // Prisma HOME's own (tools/make_transfer_sounds.py), unless the preset has them.
    auto ownSfx = [&](Sfx id, const char* name) {
        const std::string path = sfxPath((std::string("sfx/") + name).c_str());
        audio.loadSfx(id, pathExists(path) ? path : std::string(m_assets) + "/sounds/prisma/" + name);
    };
    ownSfx(Sfx::TransferAsk,  "transfer_ask.wav");
    ownSfx(Sfx::TransferSent, "transfer_sent.wav");
    ownSfx(Sfx::TransferHere, "transfer_here.wav");
    ownSfx(Sfx::GiftOpen,     "gift_open.wav");

    loadedSoundPreset = effectivePreset;
    reloadMusicTracks(config, themes);
}

// OmniLaunch-Mod: the owner's songs live in Prisma HOME/Musica (where "Receive
// files" puts them). The old folders are still read: a song whose name was
// already taken stays there.
constexpr const char* kMusicDirs[] = {prisma::kMusic, prisma::kOldMusic, prisma::kOldConfigMusic};

std::vector<TrackInfo> HomeAudio::scanCustomBgmTracks(const AppConfig& config) {
    if (config.safeMode())   // boot-guard safe mode: no third-party audio
        return {};
    std::vector<TrackInfo> tracks;
    std::error_code ec;
    for (const char* dir : kMusicDirs) {
    if (!std::filesystem::is_directory(dir, ec)) {
        ec.clear();
        continue;
    }

    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (ec) {
            ec.clear();
            continue;
        }
        if (!entry.is_regular_file(ec))
            continue;

        std::error_code szEc;
        auto sz = entry.file_size(szEc);
        if (!szEc && sz < 1024)
            continue;

        std::string ext = entry.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        if (ext == ".mp3" || ext == ".ogg" || ext == ".wav") {
            std::string filePath = entry.path().string();
            std::string title = entry.path().stem().string();

            const std::size_t dot = filePath.find_last_of('.');
            if (dot != std::string::npos) {
                const std::string sidecarPath = filePath.substr(0, dot) + ".json";
                std::error_code sidecarEc;
                if (std::filesystem::is_regular_file(sidecarPath, sidecarEc)) {
                    std::ifstream in(sidecarPath, std::ios::binary);
                    if (in) {
                        try {
                            const auto root = nlohmann::json::parse(in, nullptr, false);
                            if (root.is_object()) {
                                const std::string metaTitle = root.value("title", std::string());
                                if (!metaTitle.empty()) {
                                    title = metaTitle;
                                }
                            }
                        } catch (...) {}
                    }
                }
            }

            tracks.push_back({filePath, title});
        }
    }

    } // for dir
    std::sort(tracks.begin(), tracks.end(), [](const TrackInfo& a, const TrackInfo& b) {
        return a.title < b.title;
    });

    return tracks;
}

bool HomeAudio::reloadMusicTracks(const AppConfig& config, const std::vector<ThemePreset>& themes) {
    const bool wasPlaying = audio.isPlaying();
    bool wasPaused = audio.isPaused();
    std::vector<TrackInfo> desired;
    audio.setShuffle(config.customBgmShuffle);
    audio.setRepeat(config.bgmRepeat);

    customBgmTracks = scanCustomBgmTracks(config);
    bool loaded = false;
    // Theme songs show the theme's name, not the file name ("theme").
    auto themeTrack = [this](std::size_t t) -> TrackInfo {
        return {themeMusicTracks[t],
                themeTrackTitle(themeMusicName, themeMusicTracks[t], t, themeMusicTracks.size())};
    };

    const bool themeMusicAllowed = config.themeMusicEnabled;

    // Automatic background playback is independent of legacy source order.
    // The downloaded library is available only through explicit selection.
    // OmniLaunch-Mod: the songs the owner chose as background music (Settings
    // or the player) come first, then the theme's, then the preset's own.
    {
        std::error_code ec;
        for (const auto& path : config.menuTracks)
            if (std::filesystem::is_regular_file(path, ec))
                desired.push_back({path, std::filesystem::path(path).stem().string()});
        loaded = !desired.empty();
    }
    if (!loaded && themeMusicAllowed) {
        for (std::size_t t = 0; t < themeMusicTracks.size(); ++t)
            desired.push_back(themeTrack(t));
        loaded = !desired.empty();
    }
    // Fallback to Preset Music if nothing loaded and mode allows it
    if (!loaded) {
        const std::string effectivePreset = resolveSoundPresetId(loadedSoundPreset.empty() ? config.soundPreset : loadedSoundPreset, themes);
        std::string musicBase = std::string(m_assets) + "/sounds/" + effectivePreset;
        std::string musicDir = musicBase + "/music";
        std::error_code ec;
        if (std::filesystem::is_directory(musicDir, ec)) {
            std::vector<std::string> tracks;
            ec.clear();
            for (const auto& entry : std::filesystem::directory_iterator(musicDir, ec)) {
                if (ec)
                    break;

                std::string name = entry.path().filename().string();
                if (name.size() > 4 && name.substr(name.size() - 4) == ".mp3")
                    tracks.push_back(name);
            }
            std::sort(tracks.begin(), tracks.end(), [](const std::string& left, const std::string& right) {
                const bool leftIsHome = (left == "home.mp3");
                const bool rightIsHome = (right == "home.mp3");
                if (leftIsHome != rightIsHome)
                    return leftIsHome;
                return left < right;
            });
            for (const auto& t : tracks)
                desired.push_back({musicDir + "/" + t, std::filesystem::path(t).stem().string()});
            DebugLog::log("[audio] Loaded %zu preset music tracks", tracks.size());
        } else {
            DebugLog::log("[audio] No music directory for preset '%s'", effectivePreset.c_str());
        }
    }

    m_menuFirst = desired.empty() ? std::string() : desired.front().path;
    homeTracks = customBgmTracks;
    ++libraryGen;
    if (m_parked.any && std::none_of(homeTracks.begin(), homeTracks.end(),
                                     [this](const TrackInfo& t) { return t.path == m_parked.path; }))
        m_parked = {}; // the paused song is gone from the card
    // Rebuilding either library must not replace an explicitly selected queue.
    if (queue == Queue::User) {
        const std::string selected = audio.currentTrackPath();
        const bool stillExists = std::any_of(homeTracks.begin(), homeTracks.end(),
            [&](const TrackInfo& track) { return track.path == selected; });
        if (stillExists) {
            // A deleted non-current song must not remain queued and fail later.
            // Prune in place under the audio lock: keeps the current track, its
            // playback position, paused state and shuffle history intact.
            std::vector<std::string> survivors;
            survivors.reserve(homeTracks.size());
            for (const auto& t : homeTracks)
                survivors.push_back(t.path);
            return audio.pruneMissingTracks(survivors);
        }
        // An externally deleted active song must not fall through to another
        // downloaded track. Retire the manual session and rebuild theme BGM.
        audio.stop();
        audio.clearTracks();
        queue = Queue::Home;
        audio.setStopAtQueueEnd(false);
        wasPaused = false; // that pause was the lost song's, not the menu music's
    } else if (queue == Queue::Themes) {
        if (audio.trackCount() > 0)
            return false;
        queue = Queue::Home;
    }

    if (!m_placePath.empty()) {
        // A place has the mixer: the menu's list waits, already the new one.
        m_menuList = std::move(desired);
        return true;
    }

    const auto current = audio.tracks();
    const bool unchanged = current.size() == desired.size() &&
        std::equal(current.begin(), current.end(), desired.begin(),
                   [](const TrackInfo& a, const TrackInfo& b) {
                       return a.path == b.path && a.title == b.title;
                   });
    if (unchanged) return false;
    // A new download, a deleted song or the other frontend rebuilding the same
    // list must not restart the music from another song: keep the one that
    // was playing when it is still in the list.
    const std::string playingPath = audio.currentTrackPath();
    audio.stop();
    audio.clearTracks();
    int keep = -1;
    for (std::size_t i = 0; i < desired.size(); ++i) {
        if (keep < 0 && !playingPath.empty() && desired[i].path == playingPath)
            keep = static_cast<int>(i);
        audio.loadTrack(desired[i].path, desired[i].title);
    }
    if (wasPlaying && config.musicEnabled && (!wasPaused || keep >= 0)) {
        if (keep >= 0)
            audio.playTrack(keep);
        else if (!wasPaused)
            audio.play();
        if (wasPaused && keep >= 0)
            audio.pause(true);
    }
    return true;
}

void HomeAudio::update(const AppConfig& config, const std::vector<ThemePreset>& themes, bool mayPlay,
                       bool mayPark) {
    // Preset loading owns queue and library state until its worker completes.
    if (loadFuture.valid())
        return;
    audio.update();
    adoptLibrary(config, themes);
    startWanted(config);
    if (audio.takeQueueEnded() && queue == Queue::User)
        finishUserSession(config, themes);
    updatePlace(config, mayPlay);

    // The owner's song is paused: a moment later the menu music takes over.
    {
        const auto t = std::chrono::steady_clock::now();
        if (!mayPark || !m_wantSong.empty() || !config.musicEnabled || queue != Queue::User || !audio.isPlaying() || !audio.isPaused())
            m_pausedSince = {};
        else if (m_pausedSince == std::chrono::steady_clock::time_point{})
            m_pausedSince = t;
        else if (t - m_pausedSince > std::chrono::milliseconds(800) &&
                 // Opened ahead: starting it held the screen for a moment.
                 (audio.prepareTrack(m_menuFirst) || t - m_pausedSince > std::chrono::seconds(4))) {
            m_pausedSince = {};
            park(config, themes);
        }
    }

    // Nobody paused it and it is not playing: start it again, a few times at
    // most (a file that cannot be played must not be retried forever).
    using Clock = std::chrono::steady_clock;
    const auto now = Clock::now();
    if (!mayPlay || !config.musicEnabled || queue != Queue::Home || audio.isPaused() || audio.trackCount() == 0) {
        m_silentSince = m_soundSince = {};
        return;
    }
    if (audio.isPlaying()) {
        m_silentSince = {};
        if (m_soundSince == Clock::time_point{})
            m_soundSince = now;
        else if (now - m_soundSince > std::chrono::seconds(20))
            m_restarts = 0;
        return;
    }
    m_soundSince = {};
    if (m_silentSince == Clock::time_point{}) {
        m_silentSince = now;
    } else if (m_restarts < 3 && now - m_silentSince > std::chrono::seconds(2)) {
        ++m_restarts;
        m_silentSince = {};
        DebugLog::log("[audio] menu music was silent; starting it again (%d/3)", m_restarts);
        audio.play();
    }
}

void HomeAudio::resumeAfterLock(const AppConfig& config) {
    // Back from a game through the lock screen: the player's song (saved when
    // the game opened) comes back here, not at the menu's start.
    if (queue == Queue::Home && !audio.isPlaying() && restoreUserSession(config)) {
        audio.comeIn(1.5f);
        return;
    }
    if (!config.musicEnabled)
        return;
    if (audio.resumeFromLifecycle())
        return;
    if (queue == Queue::Home && !audio.isPlaying() && !audio.isPaused()) {
        audio.play();
        audio.comeIn(1.5f);
    }
}

void HomeAudio::setMusicEnabled(AppConfig& config, bool enabled,
                                const std::vector<ThemePreset>& themes) {
    waitForLoad();
    config.musicEnabled = enabled;
    if (!enabled) {
        // The switch means "background music", not "this song": drop a user
        // session now so switching back on can only start theme music.
        if (queue == Queue::User)
            finishUserSession(config, themes);   // music is off: prepares, never plays
        else
            audio.stop();
        return;
    }
    if (queue == Queue::Home && !audio.isPlaying() && !audio.isPaused())
        audio.play();
}

void HomeAudio::finishUserSession(const AppConfig& config, const std::vector<ThemePreset>& themes) {
    // A running preset load owns the queue and library until it publishes them.
    waitForLoad();
    if (queue != Queue::User) {
        // Not a user session: whatever file is about to be removed must not
        // stay loaded in the mixer.
        audio.stop();
        return;
    }
    // The song is over, paused or not: the menu music comes back (OmniLaunch-Mod:
    // a song paused and then deleted left the menu silent until the next game).
    audio.stop();
    audio.clearTracks();
    m_wantSong.clear();
    queue = Queue::Home;
    leavePlace();
    audio.setStopAtQueueEnd(false);
    reloadMusicTracks(config, themes);
    if (config.musicEnabled)
        audio.play();
}

std::string HomeAudio::themeTrackTitle(const std::string& themeName, const std::string& path,
                                       std::size_t index, std::size_t count) {
    std::string base = themeName;
    if (base.empty()) {
        // No theme name known: the folder of a package theme, then the file.
        const std::filesystem::path p(path);
        base = p.stem().string();
        const std::filesystem::path parent = p.parent_path();
        if ((base == "theme" || base == "music" || base == "bgm") && parent.has_parent_path()) {
            std::filesystem::path dir = parent;
            while (dir.has_parent_path() && (dir.filename() == "music" || dir.filename() == "media"))
                dir = dir.parent_path();
            if (!dir.filename().empty())
                base = dir.filename().string();
        }
    }
    if (count > 1)
        base += " (" + std::to_string(index + 1) + ")";
    return base;
}

bool HomeAudio::isCustomTrack(const std::string& path) {
    for (const char* dir : kMusicDirs) {
        const std::string prefix = std::string(dir) + "/";
        if (path.size() > prefix.size() && path.rfind(prefix, 0) == 0
            && path.find("..") == std::string::npos && path.find('\\') == std::string::npos
            && path.find('/', prefix.size()) == std::string::npos)
            return true;
    }
    return false;
}

bool HomeAudio::deleteCustomTrack(const std::string& path) {
    if (!isCustomTrack(path))
        return false;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec))
        return false;
    const bool removed = std::filesystem::remove(path, ec);
    const std::size_t dot = path.find_last_of('.');
    if (dot != std::string::npos) {
        std::filesystem::remove(path.substr(0, dot) + ".jpg", ec);
        // The Music tab's metadata file (video id, author) goes with the song.
        std::filesystem::remove(path.substr(0, dot) + ".json", ec);
    }
    DebugLog::log("[media] deleted track %s (%d)", path.c_str(), removed ? 1 : 0);
    return removed;
}

namespace {
constexpr const char* kPlayerSessionFile = "sdmc:/config/OmniLaunch/player_session.json";
}

void HomeAudio::saveUserSession() const {
    std::error_code ec;
    std::filesystem::remove(kPlayerSessionFile, ec);
    const Song s = queue == Queue::Themes ? Song{} : song();
    if (!s.any || s.path.empty())
        return;
    nlohmann::json j;
    j["track"] = s.path;
    j["pos"] = s.position;
    j["len"] = s.duration;
    j["paused"] = s.paused;
    j["at"] = static_cast<long long>(std::time(nullptr));
    std::ofstream out(kPlayerSessionFile, std::ios::trunc);
    if (out)
        out << j.dump();
    DebugLog::log("[audio] player session saved: %s @%.1f", s.path.c_str(), s.position);
}

// The song that was left playing, opened at its second on a worker (3.4): on
// the menu's own thread it held the screen for more than a second.
bool HomeAudio::userSessionReady(bool menuMusic) {
    if (!m_sessionLooked) {
        m_sessionLooked = true;
        m_sessionSince = std::chrono::steady_clock::now();
        std::ifstream in(kPlayerSessionFile);
        nlohmann::json j;
        if (in) try { in >> j; } catch (...) { j = nullptr; }
        if (j.is_object() && !j.value("paused", false)) {
            m_sessionPath = prisma::movedPath(j.value("track", std::string()));
            m_sessionPos = j.value("pos", 0.0);
        }
    }
    // Without one, the menu's own song the same way.
    const bool left = !m_sessionPath.empty();
    const std::string path = left ? m_sessionPath : menuMusic ? audio.firstTrack() : std::string();
    return path.empty() || audio.prepareTrack(path, left ? m_sessionPos : 0.0) ||
           std::chrono::steady_clock::now() - m_sessionSince > std::chrono::seconds(12);
}

bool HomeAudio::restoreUserSession(const AppConfig& config) {
    std::ifstream in(kPlayerSessionFile);
    if (!in)
        return false;
    nlohmann::json j;
    try { in >> j; } catch (...) { j = nullptr; }
    in.close();
    std::error_code ec;
    std::filesystem::remove(kPlayerSessionFile, ec);
    if (!j.is_object())
        return false;
    const std::string path = prisma::movedPath(j.value("track", std::string()));
    const double pos = j.value("pos", 0.0);
    const bool paused = j.value("paused", false);
    const long long at = j.value("at", 0LL);
    const long long now = static_cast<long long>(std::time(nullptr));
    // A song left behind by a power-off long ago is not "where it was".
    if (path.empty() || at <= 0 || now - at > 12LL * 3600LL || now < at)
        return false;
    int index = -1;
    for (std::size_t i = 0; i < homeTracks.size(); ++i)
        if (homeTracks[i].path == path) { index = static_cast<int>(i); break; }
    if (index < 0)
        return false;
    if (paused) {
        // It comes back set aside: ready to resume, with the menu music on.
        const auto& t = homeTracks[static_cast<std::size_t>(index)];
        m_parked = {true, true, t.path, t.title, pos, j.value("len", 0.0)};
        DebugLog::log("[audio] player session restored: %s @%.1f (paused)", path.c_str(), pos);
        return false;
    }
    if (!playHomeTrack(index, config, pos))
        return false;
    audio.setVolume(config.playerVolume);
    DebugLog::log("[audio] player session restored: %s @%.1f", path.c_str(), pos);
    return true;
}

HomeAudio::Song HomeAudio::song() const {
    if (m_parked.any)
        return m_parked;
    Song s;
    if (queue == Queue::Home || !audio.isPlaying())
        return s;
    s.any = true;
    s.paused = audio.isPaused();
    s.path = audio.currentTrackPath();
    s.title = audio.currentTrackTitle();
    s.position = audio.trackPositionSeconds();
    s.duration = audio.trackDurationSeconds();
    return s;
}

void HomeAudio::park(const AppConfig& config, const std::vector<ThemePreset>& themes) {
    const Song s = song();
    if (!s.any || s.path.empty())
        return;
    finishUserSession(config, themes); // the menu music starts
    audio.comeIn(1.0f);
    m_parked = s;
    DebugLog::log("[audio] paused song set aside: %s @%.1f", s.path.c_str(), s.position);
}

bool HomeAudio::unpark(const AppConfig& config, bool play) {
    waitForLoad();
    if (!m_parked.any)
        return false;
    const Song s = m_parked;
    m_parked = {};
    const auto it = std::find_if(homeTracks.begin(), homeTracks.end(),
                                 [&](const TrackInfo& t) { return t.path == s.path; });
    if (it == homeTracks.end() || !playHomeTrack(static_cast<int>(it - homeTracks.begin()), config, s.position)) {
        if (queue == Queue::User)
            finishUserSession(config, {}); // unreadable now: back to the menu music
        return false;
    }
    audio.setVolume(config.playerVolume);
    if (play)
        audio.comeIn(0.6f);
    else
        audio.pause(true);
    return true;
}

void HomeAudio::playHomeTrackSoon(int index) {
    if (index < 0 || index >= static_cast<int>(homeTracks.size()))
        return;
    m_wantSong = homeTracks[static_cast<std::size_t>(index)].path;
    m_wantSongAt = std::chrono::steady_clock::now();
}

void HomeAudio::startWanted(const AppConfig& config) {
    if (m_wantSong.empty())
        return;
    if (!audio.prepareTrack(m_wantSong) && std::chrono::steady_clock::now() - m_wantSongAt < std::chrono::seconds(3))
        return;
    const std::string path = std::move(m_wantSong);
    m_wantSong.clear();
    for (std::size_t i = 0; i < homeTracks.size(); ++i)
        if (homeTracks[i].path == path) {
            playHomeTrack(static_cast<int>(i), config);
            audio.setVolume(config.playerVolume);
            return;
        }
}

void HomeAudio::refreshLibrary(nxui::ThreadPool& pool, const AppConfig& config) {
    if (m_libraryJob.valid() || loadFuture.valid())
        return;
    try {
        auto task = std::make_shared<std::packaged_task<std::vector<TrackInfo>()>>([config]() { return scanCustomBgmTracks(config); });
        auto got = task->get_future();
        (void)pool.submit([task]() { (*task)(); });
        m_libraryJob = std::move(got);
    } catch (...) {
        // Pool shutting down: the list stays as it is.
    }
}

void HomeAudio::adoptLibrary(const AppConfig& config, const std::vector<ThemePreset>& themes) {
    if (!m_libraryJob.valid() || m_libraryJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    std::vector<TrackInfo> found;
    try { found = m_libraryJob.get(); } catch (...) { return; }
    const bool same = found.size() == homeTracks.size() &&
        std::equal(found.begin(), found.end(), homeTracks.begin(),
                   [](const TrackInfo& a, const TrackInfo& b) { return a.path == b.path && a.title == b.title; });
    if (!same)
        reloadMusicTracks(config, themes); // seldom: the whole way, once
}

std::vector<TrackInfo> HomeAudio::menuMusicChoices(const AppConfig& config) {
    std::vector<TrackInfo> out;
    for (const std::string& dir : {std::string(prisma::kMenuMusic), prisma::included(prisma::kMenuMusic)}) { // and the ones Prisma brings
    std::error_code ec;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        if (!it->is_regular_file(e) || e)
            continue;
        std::string ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const std::string title = it->path().stem().string();
        if (!title.empty() && title[0] != '.' && (ext == ".mp3" || ext == ".ogg" || ext == ".wav"))
            out.push_back({it->path().string(), title});
    }
    }
    for (const auto& path : config.menuTracks) {
        std::error_code e;
        if (std::none_of(out.begin(), out.end(), [&](const TrackInfo& t) { return t.path == path; }) &&
            std::filesystem::is_regular_file(path, e))
            out.push_back({path, std::filesystem::path(path).stem().string()});
    }
    std::sort(out.begin(), out.end(), [](const TrackInfo& a, const TrackInfo& b) {
        return a.title != b.title ? a.title < b.title : a.path < b.path;
    });
    return out;
}

void HomeAudio::loadNoticeFile(const std::string& path) {
    audio.loadNotice(path);
    std::lock_guard<std::mutex> lk(m_noticeMutex);
    m_noticePath = path;
}

std::string HomeAudio::noticePath() const {
    std::lock_guard<std::mutex> lk(m_noticeMutex);
    return m_noticePath;
}

void HomeAudio::refreshNotice(nxui::ThreadPool& pool) {
    if (!started || (m_noticeJob.valid() && m_noticeJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready))
        return;
    const std::string path = prisma::noticeSound();
    if (path == noticePath())
        return;
    try {
        m_noticeJob = pool.submit([this, path] { loadNoticeFile(path); });
    } catch (...) {
        // Pool shutting down: the next start loads it.
    }
}

bool HomeAudio::playHomeTrack(int index, const AppConfig& config, double from) {
    waitForLoad();
    if (index < 0 || index >= static_cast<int>(homeTracks.size()))
        return false;
    // Refresh the selected queue on explicit action so indices cannot refer to
    // an older library snapshot after downloads or deletions.
    m_parked = {};
    m_wantSong.clear();
    leavePlace();
    queue = Queue::User;
    audio.stop();
    audio.clearTracks();
    audio.setStopAtQueueEnd(true);
    for (const auto& t : homeTracks)
        audio.loadTrack(t.path, t.title);
    audio.setShuffle(config.customBgmShuffle);
    audio.setRepeat(config.bgmRepeat);
    audio.setRepeatAll(config.playerRepeatAll);
    audio.playTrack(index, from);
    const bool started = audio.isPlaying() && audio.currentTrackPath() == homeTracks[index].path;
    return started;
}

std::vector<std::string> HomeAudio::scanAvailablePresets() {
    std::vector<std::string> presets;
    std::string soundsDir = std::string(m_assets) + "/sounds";
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(soundsDir, ec)) {
        if (ec)
            break;

        std::string name = entry.path().filename().string();
        if (name != kBuiltInSoundPreset) continue;

        std::string sub = entry.path().string();
        if (!entry.is_directory(ec)) {
            ec.clear();
            continue;
        }

        std::string sfxSub = sub + "/sfx";
        std::string musicSub = sub + "/music";
        bool hasSfx = directoryExists(sfxSub);
        bool hasMusic = directoryExists(musicSub);
        if (hasSfx || hasMusic)
            presets.push_back(name);
    }
    std::sort(presets.begin(), presets.end());
    return presets;
}


} // namespace home
