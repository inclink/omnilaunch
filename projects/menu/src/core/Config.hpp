#include <mutex>
#include <memory>
#pragma once
#include <cctype>
#include "home/HomeStyle.hpp"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <string>
#include <ctime>

#include <unordered_map>

struct AppConfig {
    bool  musicEnabled = true;
    bool  themeMusicEnabled = true;
    bool  customBgmEnabled = false;
    bool  customBgmShuffle = true;
    bool  bgmRepeat = false; // repeat the current song (Cards music sheet / settings)
    // Legacy library-ordering value kept only so older builds can still read a
    // config written by this one. It never selects the automatic HOME queue:
    // since audio policy version 2 that queue is theme/preset music only, and
    // downloaded songs play only after an explicit user selection.
    std::string audioSourcePreference = "theme_only";
    // A new install starts migrated (2). load() sets 0 when the file has no
    // marker, i.e. it was written before the source split.
    int audioPolicyVersion = 2;
    // The user's pre-migration choice, kept only so a downgrade can restore it.
    std::string legacyAudioSourcePreference;
    // Levels asked for after people used the menu on real hardware: the music
    // sits under the game audio rather than competing with it, and the effects
    // stay audible above it. Both were louder before and were turned down by
    // nearly everyone who was asked.
    float musicVolume  = 0.15f;
    float sfxVolume    = 0.5f;
    // OmniLaunch-Mod music player: its own volume (the menu music keeps
    // musicVolume), favourites and play counts (by file name), and the songs
    // chosen as the menu's background music (paths; empty = the default).
    float playerVolume = 0.6f;
    int   clockPreset = 0;         // sys-clk preset from the quick settings (0 automatic)
    bool  playerRepeatAll = false; // player: the list starts over after the last song
    std::vector<std::string> musicFavorites;
    std::map<std::string, int> musicPlays;
    std::vector<std::string> menuTracks;
    // Music wave along the bottom of the HOME.
    bool waveEnabled = false;
    int waveOpacity = 55;  // %
    int waveColor = 0;     // 0 accent, 1 white, 2 green, 3 blue, 4 pink, 5 gold
    static constexpr int waveHeight = 220; // px, tallest bar (4.5: the owner's choice, no longer an option)
    int waveStyle = 0;     // 0 bars, 1 classic blocks, 2 rainbow blocks, 3 rounded
    // Default background (titles without art): 0 deep blue, 1 picture.
    std::string defaultBgPicture;
    // Base folder for ROM and console NRO scans on the SD card.
    std::string romsBasePath = "sdmc:/roms";
    std::string uiLanguageOverride = "auto";
    // USB file transfer (MTP) while HOME is open; off releases the USB port.
    bool mtpEnabled = true;
    int usbMode = 0;                  // OmniLaunch-Mod: 0 ask, 1 always share, 2 only charge
    bool closeHomebrewOnHome = true;
    int cartInstallTarget = 0; // OmniLaunch-Mod: where game cards install: 0 ask, 5 micro SD, 4 system memory
    // OmniLaunch-Mod: per-homebrew exceptions to closeHomebrewOnHome, "+path"
    // keep open / "-path" close. TV players (TsVitch, IPTV Player) stay open
    // unless listed with "-".
    std::vector<std::string> homebrewOpenRules;
    bool keepHomebrewOpen(const std::string& path) const {
        auto low = [](std::string v) {
            for (auto& ch : v) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return v;
        };
        const std::string p = low(path);
        for (const auto& r : homebrewOpenRules)
            if (r.size() > 1 && low(r.substr(1)) == p)
                return r[0] == '+';
        // Homebrew closes on HOME (orderly) unless marked "keep open": left
        // suspended they made the menu slow. The TV players stay open, like a
        // game: going back to them is going back to the channel. (OmniLaunch-Mod)
        return p.find("prismatv") != std::string::npos || p.find("tsvitch") != std::string::npos ||
               p.find("iptvplayer") != std::string::npos;
    }
    bool receiveInBackground = false; // OmniLaunch-Mod: LocalSend listens while the HOME is open
    int receiveBgMinutes = 5;         // 0 = always
    std::int64_t receiveBgUntil = 0;  // epoch seconds when it turns itself off (0 = no limit)
    bool receiveAutoAccept = false;
    bool receiveLed = true;
    bool rumbleNotify = true;        // OmniLaunch-Mod: controller taps for notices
    bool batteryNumber = true;       // OmniLaunch-Mod: the percentage inside the battery
    int batteryChargeColor = 0;      // OmniLaunch-Mod: 0 soft green, 1 white          // OmniLaunch-Mod: the HOME button light shows Receive files  // OmniLaunch-Mod: close a homebrew left open on HOME
    std::string soundPreset = "wiiu";
    // Icon pack from the icon store (folder id under icon-packs); empty = built-in icons.
    std::string iconPack;
    bool  defaultProfileEnabled = false;
    std::string defaultProfileUid;
    bool  tutorialCompleted = false;
    // HOME frontend (HomeNX C7). Saved as "classic"/"cards"; Classic default.
    home::HomeStyle homeStyle = home::HomeStyle::Cards;
    // Cards HOME row order (HomeNX D1c):
    // 0 = last opened (default), 1 = title A-Z, 2 = most played,
    // 3 = my order (Move mode, HomeNX E2).
    int cardsSort = 0;
    static constexpr int kCardsSortCount = 4;
    // Cards launch animation style (HomeNX D4, C-UI-17 partial):
    // 0 = simple fade (default), 1 = card zoom ("Salto do cartão").
    int cardsLaunchStyle = 0;
    // Ask who's playing before launching a title in Cards (HomeNX D4).
    bool cardsAskUser = false;
    // Cards-only preferences (HomeNX E1-E11), saved as one "cards" object.
    // Settings shared with Classic (volumes, music, language) stay top level.
    struct CardsPrefs {
        // Page ids: 0 Games, 1 Homebrew, 2 Nintendo, 3 Media, 20 PS Vita, 21 3DS.
        static constexpr int kGames = 0;
        static constexpr int kHomebrew = 1;
        static constexpr int kNintendo = 2;
        static constexpr int kMedia = 3;
        static constexpr int kPsVita = 20;
        static constexpr int k3ds = 21;
        static constexpr int kNes = 22, kGameBoy = 23, kWii = 24, kWiiU = 25; // of the retro ones (RetroSystems), named to have their place
        std::vector<int> pageOrder = {kGames, kHomebrew, kNintendo, kMedia, kPsVita, k3ds};
        std::vector<int> hiddenPages;
        std::vector<std::uint64_t> gamesOrder;  // "My order" on Games
        std::vector<std::uint64_t> mediaOrder;  // order on Media
        std::vector<std::uint64_t> mediaTitles; // moved to Media by hand
        std::vector<std::uint64_t> gifts; // arrived from another console and not opened yet: with a ribbon
        std::vector<std::string> settingsOrder; // settings section keys
        bool tutorialDone = false;
        int tourStep = 0;           // 3.9: where the welcome was left
        bool tourBuild = false;     // 4.0: the HOME is still to come together (the welcome ended in a restart)
        int tips = -1;              // 4.1: the cards of the first time already seen, a bit each (CardsFirstTime.cpp); -1: none is shown
        int vitaSaid = 0;           // 5.0: PS Vita, already said (a bit each): 1 what it needs, 2 how it opens without Vista's icon
        bool hekateSaid = false;    // 5.5: starting straight in, already asked
        bool modsSaid = false;      // 5.2: mods, the same
        bool tweaksSaid = false;    // 5.1: graphics tweaks, already told what they are
        int whatsNewSeen = 0;       // 3.2: the last notes shown on starting ("id" of romfs/notes/novedades.json)
        int musicScreen = 1; // OmniLaunch-Mod: music idle screen: 0 off, 1 the games' icons, 2 black, 3 the waves (4.5)
        bool storageGrid = false; // 4.7: Settings > Storage as icons
        int galleryCols = 4;  // 3.1: pictures in a row of the Gallery, 3 to 6
        int musicScene = 1;  // 3.1: the player's background (cards::scene::Which): 1 sunset, 2 the waves of the menu (4.5)
        int lockGround = 0;          // 4.5: behind the lock screen: 0 as HOME, 1 the waves, 2 the games' art
        std::string friendCode;      // 2.5: this person's own code (core/Friends.hpp); made the first time
        std::vector<std::string> friends; // "K7Q2M8XD Name"
        bool friendNotices = true;   // say when a friend has a room open
        bool noticeSound = true;     // OmniLaunch-Mod: the owner's sound with each notice
        bool noticesTop = false;     // 4.1: every notice from the island at the top (the panel reads it too)
        bool noticeLed = true;       // OmniLaunch-Mod: the HOME button light swells with a notice
        bool autoUpdateCheck = true; // OmniLaunch-Mod: look for a Prisma HOME update at start
        int topUser = -1; // OmniLaunch-Mod: top bar icon: -1 last player, 0..7 an account, 100 your picture, 101 the one chosen in Settings (4.9)
        // 4.9: what the owner left in the row under the cards, next to Settings
        // and Power (CardsDock.cpp), from left to right.
        struct DockItem {
            std::uint64_t id = 0;
            std::string name;
            std::string icon; // "" the title's, "file:<png>", "tile:<png>" with air around, "hb:<nro>"
            int page = 0;     // the tab its card was on
        };
        static constexpr int kDockMost = 5;
        std::vector<DockItem> dock;
        int dockPair = 0; // how many of them are before Settings and Power, which go together
        std::vector<std::uint64_t> iconTitles; // use the installed icon, not a cover
        std::vector<std::uint64_t> coverBackgroundTitles; // cover instead of hero
        std::vector<std::uint64_t> plainBackgroundTitles; // no game background
        // OmniLaunch-Mod: how a title's background art sits on screen, set with
        // "Adjust background": "<id hex>,<panX>,<panY>,<zoom>" (pan -0.5..0.5,
        // zoom 1..2.5).
        std::vector<std::string> artFraming;
        bool artFrame(std::uint64_t id, float& px, float& py, float& z) const {
            char key[24];
            std::snprintf(key, sizeof(key), "%016llx,", static_cast<unsigned long long>(id));
            for (const auto& f : artFraming)
                if (f.rfind(key, 0) == 0 &&
                    std::sscanf(f.c_str() + 17, "%f,%f,%f", &px, &py, &z) == 3)
                    return true;
            px = py = 0.f;
            z = 1.f;
            return false;
        }
        void setArtFrame(std::uint64_t id, float px, float py, float z) {
            char key[24];
            std::snprintf(key, sizeof(key), "%016llx,", static_cast<unsigned long long>(id));
            artFraming.erase(std::remove_if(artFraming.begin(), artFraming.end(),
                                            [&](const std::string& f) { return f.rfind(key, 0) == 0; }),
                             artFraming.end());
            if (std::fabs(px) < 0.002f && std::fabs(py) < 0.002f && std::fabs(z - 1.f) < 0.002f)
                return; // centred: nothing to keep
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%s%.3f,%.3f,%.3f", key, px, py, z);
            artFraming.push_back(buf);
        }
        std::vector<std::uint64_t> logoTitles; // local title logo when available
        // Appearance (HomeNX E8, C-SK-6/8).
        int accent = 1;       // always 1 since 4.7: 0 White, 1 Blue, 2 Green, 3 Pink, 4 Orange, 5 Purple, 6 Gold
        int lockDim = 45;       // OmniLaunch-Mod: lock screen darkening 0..90 %
        static constexpr int rowView = 0; // 2.7: the row as icons, box arts or a list (layout::View); 4.5: not offered for now
        int haze = 45;        // 0..90 %, darkening over the background art (OmniLaunch-Mod)
        bool bgMotion = true; // background zoom/pan drift
        static constexpr bool motion = true; // UI animations, always (4.5)
        // Picture preferences (HomeNX G2, C-NET-4).
        bool boxArt = true;   // prefer box covers over eShop banners
        bool titlePics = true;// enable title logos (SteamGridDB)
        // Nextendo (HomeNX H3, C-NET-3).
        bool showNextendo = true; // show Nextendo online count in top status pill
        // HomeNX E7 rows (C-ST): status pill items, lock screen, sound, perf log.
        bool showFree = true;     // free SD space in the status pill
        bool showTemp = true;     // SoC temperature in the status pill
        bool lockScreen = true;   // lock on sleep/wake (a set password always locks)
        bool bootIntro = true;    // the wave comes in and the HOME comes together (5.7); never with a PIN
        bool lockBoot = true;     // without it: lock screen when the console is turned on
        bool wakeToGame = false;  // waking with a game open skips the lock (no PIN only)
        bool lockMusic = false;   // HOME music keeps playing on the lock screen
        bool shuffle = false;     // HOME music in random order
        bool sounds = true;       // interface sound effects
        bool perfLog = true;      // sdmc:/config/OmniLaunch/perf.log
        // Background (HomeNX "Background" / "Shuffle background"): one picture
        // from sdmc:/config/OmniLaunch/backgrounds behind everything (empty =
        // each game's art); "waves" = the waves.
        std::string wallpaper;
        std::string wallPicture; // 3.3: the last picture chosen, to come back to it with left and right
        int ps3Shape = 0;        // 3.3: the PlayStation 3's wave (Ps3Background.hpp): 0 by the hour, or one form for good
        int ps3Colour = 0;       // 0 by the month, or 1 to 12
        bool ps3Flakes = true;   // 3.4: the lights that the wave lets go

        bool pageHidden(int page) const {
            for (int h : hiddenPages)
                if (h == page) return true;
            return false;
        }
        // OmniLaunch-Mod: titles moved by hand to another tab (+ > Move to
        // tab): "<id hex>,<page>". A port installed as a Switch title can
        // live on its console's tab, for example.
        std::vector<std::string> pageMoves;
        /// The page of one of those lines; -1 if the line is damaged.
        static int pageOfMove(const std::string& m) {
            int page = 0;
            if (m.size() < 18 || m.size() > 21)
                return -1;
            for (std::size_t i = 17; i < m.size(); ++i) {
                if (m[i] < '0' || m[i] > '9')
                    return -1;
                page = page * 10 + (m[i] - '0');
            }
            return page;
        }
        int movedPage(std::uint64_t id) const {
            char key[24];
            std::snprintf(key, sizeof(key), "%016llx,", static_cast<unsigned long long>(id));
            for (const auto& m : pageMoves)
                if (m.rfind(key, 0) == 0)
                    return pageOfMove(m);
            return -1;
        }
        void setMovedPage(std::uint64_t id, int page) {
            char key[24];
            std::snprintf(key, sizeof(key), "%016llx,", static_cast<unsigned long long>(id));
            pageMoves.erase(std::remove_if(pageMoves.begin(), pageMoves.end(),
                                           [&](const std::string& m) { return m.rfind(key, 0) == 0; }),
                            pageMoves.end());
            if (page >= 0)
                pageMoves.push_back(std::string(key) + std::to_string(page));
        }
        bool isMedia(std::uint64_t titleId) const {
            for (auto id : mediaTitles)
                if (id == titleId) return true;
            return false;
        }
        /// Keeps pageOrder a permutation of the listed pages and at least one
        /// page shown. Called after load and after every edit.
        void normalize();
    } cards;
    // Day number of the last update check, so the console asks GitHub once a
    // day rather than on every return from a game.
    int   lastUpdateCheckDay = 0;
    bool  clockUse12Hour = false;
    bool  steamGridDbEnabled = true;
    std::string steamGridDbApiKey;
    std::string steamGridDbLanguage = "auto";

    // Softens the wallpaper and the shapes drifting over it.
    // This was zero on the argument that the blur costs half the wallpaper's
    // resolution and 0.05 bought an invisible smudge in return. That argument
    // was made before the blur curve was reworked: the threshold that swallowed
    // the first 15% is gone and the low end is now a gentle, visible softening.
    // Users looked at the result on hardware and asked for it on by default.
    float backgroundBlur = 0.05f;

    // 1 keeps every corner at its designed radius, 0 makes them square.
    float       cornerRoundness = 1.f;
    // A title from the page the menu was last on. Returning from a suspended
    // game already jumps to it, but closing a game outright, or opening an
    // applet, suspends nothing -- and the menu came back on page one every
    // time. Stored as a title rather than a page number because the grid can
    // be rebuilt with a different width between the two moments.
    std::uint64_t lastPageTitleId = 0;

    // Total play time per title id, in nanoseconds, as pdm last reported it.
    // A cache, not a record of our own: pdm is the authority and is re-read
    // off the UI thread whenever the menu comes up in sort mode 3 or enters
    // it. Kept on disk only so the grid can open in the right order before
    // that query answers -- the menu is recreated on every return from a game,
    // so an in-memory copy would start empty every time. Measured zeroes are
    // stored too, so never-played titles are not queried on every boot.
    std::vector<std::pair<std::uint64_t, std::uint64_t>> playtime;
    // One rebuildable cache, explicitly owned by a profile and algorithm version.
    // Older binaries can ignore this key; unowned legacy totals are re-queried.
    std::string playtimeProfile;
    bool selectPlaytimeProfile(const std::string& profile) {
        if (playtimeProfile == profile) return false;
        playtimeProfile = profile;
        playtime.clear();
        playDays.clear();
        playtimeCheckedSequence = 0;
        return true;
    }

    std::uint64_t playtimeOf(std::uint64_t titleId) const {
        for (const auto& e : playtime)
            if (e.first == titleId) return e.second;
        return 0;
    }
    // Whether pdm was ever asked about this title. A title nobody has played
    // answers zero, and zero is stored, so that it is not asked again on every
    // boot for the rest of the console's life -- which is the difference
    // between one query and a hundred at every menu start.
    bool hasPlaytime(std::uint64_t titleId) const {
        for (const auto& e : playtime)
            if (e.first == titleId) return true;
        return false;
    }
    // What was played each of the last days (year month day as one number), for
    // the activity screen: from the console's own log (2.7).
    std::vector<std::pair<int, std::uint64_t>> playDays;
    // Whether the stored value changed.
    bool setPlaytime(std::uint64_t titleId, std::uint64_t nanoseconds) {
        for (auto& e : playtime) {
            if (e.first != titleId) continue;
            if (e.second == nanoseconds) return false;
            e.second = nanoseconds;
            return true;
        }
        playtime.emplace_back(titleId, nanoseconds);
        return true;
    }

    // When each title was last opened, by title id. The record ns keeps is
    // last_updated -- when it was installed or patched -- which is not the
    // same question and puts a game patched this morning above one played
    // every day for a year.
    std::vector<std::pair<std::uint64_t, std::uint64_t>> lastOpened;
    // A name chosen by the owner, which wins over the one the console reports.
    // Some titles have no usable name to report at all -- a downgraded release
    // whose content carries no NACP name leaves the grid showing the title id
    // -- and others are simply named something nobody would choose.
    std::vector<std::pair<std::uint64_t, std::string>> customTitles;

    std::string customTitle(std::uint64_t titleId, const std::string& fallback) const {
        for (const auto& entry : customTitles)
            if (entry.first == titleId) return entry.second;
        return fallback;
    }
    bool hasCustomTitle(std::uint64_t titleId) const {
        for (const auto& entry : customTitles)
            if (entry.first == titleId) return true;
        return false;
    }
    void setCustomTitle(std::uint64_t titleId, const std::string& title) {
        for (auto it = customTitles.begin(); it != customTitles.end(); ++it) {
            if (it->first != titleId) continue;
            if (title.empty()) customTitles.erase(it);
            else it->second = title;
            return;
        }
        if (!title.empty())
            customTitles.emplace_back(titleId, title);
    }
    // A persisted sequence rather than a system/boot clock. The console can
    // start without a valid wall clock and armGetSystemTick resets on reboot;
    // neither can provide a reliable "most recently opened" order.
    std::uint64_t lastOpenedSequence = 0;
    // The lastOpenedSequence value up to which the play-time cache is known to
    // be current. A title opened after it has been played since its figure was
    // read, so it is asked again; everything else keeps its cached figure.
    std::uint64_t playtimeCheckedSequence = 0;

    std::uint64_t lastOpenedAt(std::uint64_t titleId) const {
        for (const auto& e : lastOpened)
            if (e.first == titleId) return e.second;
        return 0;
    }
    void noteOpened(std::uint64_t titleId, std::uint64_t when) {
        // OmniLaunch-Mod: on every page the one just used goes first, even
        // where cards were moved by hand (the others shift along). Switch
        // games keep the library's own "my order".
        auto lead = [titleId](std::vector<std::uint64_t>& order) {
            if (order.empty()) return;
            order.erase(std::remove(order.begin(), order.end(), titleId), order.end());
            order.insert(order.begin(), titleId);
        };
        if ((titleId >> 56) != 0x01)
            lead(cards.gamesOrder);
        lead(cards.mediaOrder);
        for (auto& e : lastOpened) {
            if (e.first == titleId) { e.second = when; return; }
        }
        lastOpened.emplace_back(titleId, when);
    }
    std::uint64_t nextLastOpenedAt() {
        for (const auto& e : lastOpened)
            if (e.second > lastOpenedSequence)
                lastOpenedSequence = e.second;
        if (lastOpenedSequence != std::numeric_limits<std::uint64_t>::max())
            ++lastOpenedSequence;
        return lastOpenedSequence;
    }

    std::string themePreset = "Default Dark";
    // Safe mode (the daemon's boot guard asked for it after repeated start-up
    // crashes). The overrides below live in memory for this run only: built-in
    // theme and sound preset, no music. enterSafeMode() remembers what the
    // player had chosen, and save() writes THAT back unless the player changed
    // the value during the run, so safe mode never rewrites config.json on its
    // own. Nothing is deleted.
    void enterSafeMode() {
        if (m_safe) return;
        m_safe = true;
        m_savedTheme = themePreset;
        m_savedSound = soundPreset;
        m_savedMusic = musicEnabled;
        m_savedCustomBgm = customBgmEnabled;
        themePreset = kSafeTheme;
        soundPreset = "wiiu";
        musicEnabled = false;
        customBgmEnabled = false;
    }
    bool safeMode() const { return m_safe; }

    bool load();

    void prepareForSave() const {
        if (m_safe) {
            if (musicEnabled) m_touchedMusic = true;
            if (customBgmEnabled) m_touchedBgm = true;
            if (soundPreset != "wiiu") m_touchedSound = true;
            if (themePreset != kSafeTheme) m_touchedTheme = true;
        }
    }

    AppConfig snapshotForSave() const {
        prepareForSave();
        return *this;
    }

    bool save() const;

    static constexpr const char* kSafeTheme = "Default Dark";
    static constexpr const char* kConfigDir  = "sdmc:/config/OmniLaunch";
    static constexpr const char* kConfigPath = "sdmc:/config/OmniLaunch/config.json";
    // The copy that was current before the last save. Read only when
    // config.json is missing or does not parse.
    static constexpr const char* kBackupPath = "sdmc:/config/OmniLaunch/config.json.bak";
    // How the console that made the package looks (core/SharePack): the first
    // settings of one that has none.
    static constexpr const char* kLookPath = "sdmc:/switch/OmniLaunch/look.json";
    // 3.9: with this mark the menu runs with settings of its own, to try the
    // welcome (cards/CardsTourSystem.cpp). The ones above are left alone.
    static constexpr const char* kRehearsalMark = "sdmc:/config/OmniLaunch/ensayo.txt";
    static constexpr const char* kRehearsalConfig = "sdmc:/config/OmniLaunch/ensayo.json";
    static constexpr const char* kRehearsalBackup = "sdmc:/config/OmniLaunch/ensayo.json.bak";
    static constexpr const char* kRehearsalLook = "sdmc:/config/OmniLaunch/ensayo_look.json";
    /// Whether this run is one (decided once, by the first load()).
    static bool rehearsing();
    /// The next start is with the owner's settings.
    static void endRehearsal();

private:
    bool m_safe = false;
    std::string m_savedTheme;
    std::string m_savedSound;
    bool m_savedMusic = true;
    bool m_savedCustomBgm = false;
    // A field the player changed away from its safe-mode override stays theirs for
    // the rest of the run, even if they later set it back to the override value.
    mutable bool m_touchedTheme = false;
    mutable bool m_touchedSound = false;
    mutable bool m_touchedMusic = false;
    mutable bool m_touchedBgm = false;
};
