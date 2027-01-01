#include "core/Config.hpp"
#include "core/PrismaFolder.hpp"
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <algorithm>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <mutex>
#include <system_error>

namespace {

template <typename T>
void readJsonOpt(const nlohmann::json& j, const char* key, T& out) {
    auto it = j.find(key);
    if (it != j.end() && !it->is_null()) {
        try {
            out = it->get<T>();
        } catch (...) {
        }
    }
}

} // namespace

namespace {
bool g_rehearsing = false;
}

bool AppConfig::rehearsing() { return g_rehearsing; }

void AppConfig::endRehearsal() {
    // The mark first: with it gone the owner's settings are back whatever follows.
    for (const char* p : {kRehearsalMark, kRehearsalConfig, kRehearsalBackup, kRehearsalLook}) std::remove(p);
}

bool AppConfig::load() {
    {
        std::error_code ec;
        g_rehearsing = std::filesystem::exists(kRehearsalMark, ec);
    }
    const char* const look = g_rehearsing ? kRehearsalLook : kLookPath;
    // The previous copy is tried when the current one is missing or unreadable.
    // A crash used to cost the player every setting they had ever chosen --
    // including tutorialCompleted, which is why the tutorial greeted them again
    // after the theme crash. Losing the last change is acceptable; losing the
    // whole file is not.
    nlohmann::json j;
    bool parsed = false;
    for (const char* path : {g_rehearsing ? kRehearsalConfig : kConfigPath, g_rehearsing ? kRehearsalBackup : kBackupPath, look}) {
        std::ifstream f(path);
        if (!f.is_open()) continue;
        try {
            f >> j;
            parsed = true;
            break;
        } catch (...) {
            // Truncated or half-written: fall through to the backup.
        }
    }
    if (!parsed) return false;

    if (!j.is_object()) return false;
    readJsonOpt(j, "musicEnabled", musicEnabled);
    readJsonOpt(j, "themeMusicEnabled", themeMusicEnabled);
    readJsonOpt(j, "customBgmEnabled", customBgmEnabled);
    readJsonOpt(j, "customBgmShuffle", customBgmShuffle);
    readJsonOpt(j, "bgmRepeat", bgmRepeat);
    // Absent in the file means the old default, which put downloads first.
    audioSourcePreference = "custom_first";
    readJsonOpt(j, "audioSourcePreference", audioSourcePreference);
    readJsonOpt(j, "legacyAudioSourcePreference", legacyAudioSourcePreference);
    // A file without the marker predates the source split (version 0).
    audioPolicyVersion = 0;
    readJsonOpt(j, "audioPolicyVersion", audioPolicyVersion);
    if (audioPolicyVersion < 2) {
        // custom_first, theme_first and custom_only used to put downloaded
        // songs in the automatic HOME queue. Rewrite them to the value that
        // cannot be misread as "autoplay downloads", keeping the user's choice
        // under its own key. Songs, volumes and every other preference are
        // untouched; the next save persists the marker.
        if (legacyAudioSourcePreference.empty())
            legacyAudioSourcePreference = audioSourcePreference;
        audioSourcePreference = "theme_only";
        audioPolicyVersion = 2;
    }
    readJsonOpt(j, "musicVolume", musicVolume);
    readJsonOpt(j, "playerVolume", playerVolume);
    readJsonOpt(j, "playerRepeatAll", playerRepeatAll);
    readJsonOpt(j, "clockPreset", clockPreset);
    clockPreset = std::clamp(clockPreset, 0, 3);
    readJsonOpt(j, "waveEnabled", waveEnabled);
    readJsonOpt(j, "waveOpacity", waveOpacity);
    readJsonOpt(j, "waveColor", waveColor);
    readJsonOpt(j, "waveStyle", waveStyle);
    waveStyle = std::clamp(waveStyle, 0, 3);
    readJsonOpt(j, "defaultBgPicture", defaultBgPicture);
    defaultBgPicture = prisma::movedPath(defaultBgPicture); // files moved to the Prisma HOME folder
    readJsonOpt(j, "romsBasePath", romsBasePath);
    waveOpacity = std::clamp(waveOpacity, 5, 100);
    waveColor = std::clamp(waveColor, 0, 5);
    playerVolume = std::clamp(playerVolume, 0.f, 1.f);
    musicFavorites.clear();
    if (j.contains("musicFavorites") && j["musicFavorites"].is_array())
        for (const auto& v : j["musicFavorites"]) if (v.is_string()) musicFavorites.push_back(v.get<std::string>());
    menuTracks.clear();
    if (j.contains("menuTracks") && j["menuTracks"].is_array())
        for (const auto& v : j["menuTracks"]) if (v.is_string()) menuTracks.push_back(prisma::movedPath(v.get<std::string>()));
    musicPlays.clear();
    if (j.contains("musicPlays") && j["musicPlays"].is_object())
        for (auto it = j["musicPlays"].begin(); it != j["musicPlays"].end(); ++it)
            if (it.value().is_number_integer()) musicPlays[it.key()] = it.value().get<int>();
    readJsonOpt(j, "sfxVolume", sfxVolume);
    readJsonOpt(j, "uiLanguageOverride", uiLanguageOverride);
    readJsonOpt(j, "mtpEnabled", mtpEnabled);
    readJsonOpt(j, "usbMode", usbMode);
    readJsonOpt(j, "closeHomebrewOnHome", closeHomebrewOnHome);
    readJsonOpt(j, "cartInstallTarget", cartInstallTarget);
    if (cartInstallTarget != 4 && cartInstallTarget != 5) cartInstallTarget = 0;
    readJsonOpt(j, "homebrewOpenRules", homebrewOpenRules);
    readJsonOpt(j, "receiveInBackground", receiveInBackground);
    readJsonOpt(j, "receiveBgMinutes", receiveBgMinutes);
    readJsonOpt(j, "receiveBgUntil", receiveBgUntil);
    readJsonOpt(j, "receiveAutoAccept", receiveAutoAccept);
    readJsonOpt(j, "receiveLed", receiveLed);
    readJsonOpt(j, "rumbleNotify", rumbleNotify);
    readJsonOpt(j, "batteryChargeColor", batteryChargeColor);
    readJsonOpt(j, "batteryNumber", batteryNumber);
    usbMode = std::clamp(usbMode, 0, 2);
    readJsonOpt(j, "soundPreset", soundPreset);
    readJsonOpt(j, "iconPack", iconPack);
    readJsonOpt(j, "defaultProfileEnabled", defaultProfileEnabled);
    readJsonOpt(j, "defaultProfileUid", defaultProfileUid);
    readJsonOpt(j, "tutorialCompleted", tutorialCompleted);
    {
        std::string style;
        readJsonOpt(j, "homeStyle", style);
        homeStyle = home::parseHomeStyle(style);
    }
    readJsonOpt(j, "cardsSort", cardsSort);
    readJsonOpt(j, "cardsLaunchStyle", cardsLaunchStyle);
    readJsonOpt(j, "cardsAskUser", cardsAskUser);
    cards = CardsPrefs{};
    if (auto it = j.find("cards"); it != j.end() && it->is_object()) {
        const auto& c = *it;
        readJsonOpt(c, "sort", cardsSort);
        readJsonOpt(c, "launchStyle", cardsLaunchStyle);
        readJsonOpt(c, "askUser", cardsAskUser);
        readJsonOpt(c, "pageOrder", cards.pageOrder);
        readJsonOpt(c, "hiddenPages", cards.hiddenPages);
        readJsonOpt(c, "settingsOrder", cards.settingsOrder);
        readJsonOpt(c, "tutorialDone", cards.tutorialDone);
        readJsonOpt(c, "whatsNewSeen", cards.whatsNewSeen);
        readJsonOpt(c, "tourStep", cards.tourStep);
        readJsonOpt(c, "tourBuild", cards.tourBuild);
        readJsonOpt(c, "tips", cards.tips);
        readJsonOpt(c, "vitaSaid", cards.vitaSaid);
        readJsonOpt(c, "tweaksSaid", cards.tweaksSaid);
        readJsonOpt(c, "modsSaid", cards.modsSaid);
        readJsonOpt(c, "hekateSaid", cards.hekateSaid);
        readJsonOpt(c, "topUser", cards.topUser);
        readJsonOpt(c, "autoUpdateCheck", cards.autoUpdateCheck);
        readJsonOpt(c, "noticeLed", cards.noticeLed);
        readJsonOpt(c, "noticesTop", cards.noticesTop);
        readJsonOpt(c, "noticeSound", cards.noticeSound);
        readJsonOpt(c, "friendCode", cards.friendCode);
        readJsonOpt(c, "friendNotices", cards.friendNotices);
        readJsonOpt(c, "musicScreen", cards.musicScreen);
        readJsonOpt(c, "galleryCols", cards.galleryCols);
        cards.galleryCols = std::clamp(cards.galleryCols, 3, 6);
        { // until 3.1 it was yes or no
            bool sunset = cards.musicScene != 0;
            readJsonOpt(c, "musicSynthwave", sunset);
            cards.musicScene = sunset ? 1 : 0;
            readJsonOpt(c, "musicScene", cards.musicScene);
            if (cards.musicScene != 2) cards.musicScene = 1; // 4.5: the sunset or the waves
        }
        cards.musicScreen = std::clamp(cards.musicScreen, 0, 3);
        readJsonOpt(c, "lockGround", cards.lockGround);
        cards.lockGround = std::clamp(cards.lockGround, 0, 2);
        readJsonOpt(c, "accent", cards.accent);
        readJsonOpt(c, "storageGrid", cards.storageGrid);
        readJsonOpt(c, "haze", cards.haze);
        readJsonOpt(c, "lockDim", cards.lockDim);
        // 4.5: "rowView", "motion", "glass", "runGlowWhite" and "dsRetroArch" are no
        // longer read: those options are gone and everybody has what is default.
        readJsonOpt(c, "bgMotion", cards.bgMotion);
        readJsonOpt(c, "boxArt", cards.boxArt);
        readJsonOpt(c, "titlePics", cards.titlePics);
        auto readIds = [&c](const char* key, std::vector<std::uint64_t>& out) {
            out.clear();
            auto f = c.find(key);
            if (f == c.end() || !f->is_array())
                return;
            for (const auto& v : *f) {
                if (!v.is_string())
                    continue;
                const std::string s = v.get<std::string>();
                if (s.size() != 16 || s.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
                    continue;
                const std::uint64_t id = std::strtoull(s.c_str(), nullptr, 16);
                if (id != 0 && std::find(out.begin(), out.end(), id) == out.end())
                    out.push_back(id);
            }
        };
        readIds("gamesOrder", cards.gamesOrder);
        readIds("mediaOrder", cards.mediaOrder);
        readIds("mediaTitles", cards.mediaTitles);
        readIds("gifts", cards.gifts);
        readIds("iconTitles", cards.iconTitles);
        readIds("coverBackgroundTitles", cards.coverBackgroundTitles);
        readIds("plainBackgroundTitles", cards.plainBackgroundTitles);
        cards.pageMoves.clear();
        if (c.contains("pageMoves") && c["pageMoves"].is_array())
            for (const auto& v : c["pageMoves"])
                if (v.is_string()) cards.pageMoves.push_back(v.get<std::string>());
        cards.friends.clear();
        if (c.contains("friends") && c["friends"].is_array())
            for (const auto& v : c["friends"])
                if (v.is_string()) cards.friends.push_back(v.get<std::string>());
        cards.artFraming.clear();
        if (c.contains("artFraming") && c["artFraming"].is_array())
            for (const auto& v : c["artFraming"])
                if (v.is_string()) cards.artFraming.push_back(v.get<std::string>());
        readIds("logoTitles", cards.logoTitles);
        // 4.9. Until then "panelTitle" and "panelPinIcons" kept shortcuts that had
        // not been drawn for long: they are not brought back.
        cards.dock.clear();
        if (c.contains("dock") && c["dock"].is_array())
            for (const auto& v : c["dock"]) {
                if (!v.is_object() || cards.dock.size() >= static_cast<std::size_t>(AppConfig::CardsPrefs::kDockMost))
                    continue;
                AppConfig::CardsPrefs::DockItem item;
                std::string id;
                readJsonOpt(v, "id", id);
                readJsonOpt(v, "name", item.name);
                readJsonOpt(v, "icon", item.icon);
                readJsonOpt(v, "page", item.page);
                if (id.size() != 16 || id.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
                    continue;
                item.id = std::strtoull(id.c_str(), nullptr, 16);
                if (item.id != 0 && std::none_of(cards.dock.begin(), cards.dock.end(), [&](const auto& o) { return o.id == item.id; }))
                    cards.dock.push_back(std::move(item));
            }
        readJsonOpt(c, "dockPair", cards.dockPair);
        cards.dockPair = std::clamp(cards.dockPair, 0, static_cast<int>(cards.dock.size()));
        readJsonOpt(c, "showNextendo", cards.showNextendo);
        readJsonOpt(c, "showFree", cards.showFree);
        readJsonOpt(c, "showTemp", cards.showTemp);
        readJsonOpt(c, "lockScreen", cards.lockScreen);
        readJsonOpt(c, "bootIntro", cards.bootIntro);
        readJsonOpt(c, "lockBoot", cards.lockBoot);
        readJsonOpt(c, "wakeToGame", cards.wakeToGame);
        readJsonOpt(c, "lockMusic", cards.lockMusic);
        readJsonOpt(c, "shuffle", cards.shuffle);
        readJsonOpt(c, "sounds", cards.sounds);
        readJsonOpt(c, "perfLog", cards.perfLog);
        readJsonOpt(c, "wallpaper", cards.wallpaper);
        cards.wallpaper = prisma::movedPath(cards.wallpaper);
        readJsonOpt(c, "wallPicture", cards.wallPicture);
        cards.wallPicture = prisma::movedPath(cards.wallPicture);
        if (cards.wallpaper == "blue") cards.wallpaper = "waves"; // 4.5: neither the blue one nor "at random" is there now
        if (bool random = false; readJsonOpt(c, "shuffleWall", random), random && !cards.wallPicture.empty()) cards.wallpaper = cards.wallPicture;
        readJsonOpt(c, "ps3Shape", cards.ps3Shape);
        readJsonOpt(c, "ps3Colour", cards.ps3Colour);
        readJsonOpt(c, "ps3Flakes", cards.ps3Flakes);
        cards.ps3Shape = std::clamp(cards.ps3Shape, 0, 6);
        cards.ps3Colour = std::clamp(cards.ps3Colour, 0, 12);
    }
    cards.normalize();
    readJsonOpt(j, "lastUpdateCheckDay", lastUpdateCheckDay);
    readJsonOpt(j, "clockUse12Hour", clockUse12Hour);
    readJsonOpt(j, "backgroundBlur", backgroundBlur);
    readJsonOpt(j, "cornerRoundness", cornerRoundness);
    cornerRoundness = std::clamp(cornerRoundness, 0.f, 1.f);
    readJsonOpt(j, "steamGridDbEnabled", steamGridDbEnabled);
    readJsonOpt(j, "steamGridDbApiKey", steamGridDbApiKey);
    readJsonOpt(j, "steamGridDbLanguage", steamGridDbLanguage);
    if (steamGridDbLanguage.empty()) steamGridDbLanguage = "auto";
    readJsonOpt(j, "themePreset", themePreset);
    readJsonOpt(j, "lastPageTitleId", lastPageTitleId);
    readJsonOpt(j, "lastOpenedSequence", lastOpenedSequence);
    readJsonOpt(j, "playtimeCheckedSequence", playtimeCheckedSequence);
    playtimeProfile.clear();
    readJsonOpt(j, "playtimeProfile", playtimeProfile);
    lastOpened.clear();
    if (auto it = j.find("lastOpened"); it != j.end() && it->is_object()) {
        for (auto& [k, v] : it->items()) {
            if (!v.is_number_unsigned()) continue;
            lastOpened.emplace_back(std::strtoull(k.c_str(), nullptr, 16),
                                    v.get<std::uint64_t>());
        }
    }
    playtime.clear();
    if (auto it = j.find("playtime"); it != j.end() && it->is_object()) {
        for (auto& [k, v] : it->items()) {
            if (!v.is_number_unsigned()) continue;
            // Zero is kept: it means "asked, never played", which is what stops
            // the title being asked about again at every boot.
            const std::uint64_t ns = v.get<std::uint64_t>();
            playtime.emplace_back(std::strtoull(k.c_str(), nullptr, 16), ns);
        }
    }
    playDays.clear();
    if (auto it = j.find("playDays"); it != j.end() && it->is_object())
        for (auto& [k, v] : it->items()) // in order: the keys are dates
            if (v.is_number_unsigned() && std::atoi(k.c_str()) > 0)
                playDays.emplace_back(std::atoi(k.c_str()), v.get<std::uint64_t>());
    std::sort(playDays.begin(), playDays.end());
    customTitles.clear();
    if (auto it = j.find("customTitles"); it != j.end() && it->is_object()) {
        for (auto& [k, v] : it->items()) {
            if (!v.is_string()) continue;
            const std::string title = v.get<std::string>();
            if (title.empty()) continue;
            customTitles.emplace_back(std::strtoull(k.c_str(), nullptr, 16), title);
        }
    }

    if (musicVolume < 0.f) musicVolume = 0.f;
    if (musicVolume > 1.f) musicVolume = 1.f;
    if (sfxVolume   < 0.f) sfxVolume   = 0.f;
    if (sfxVolume   > 1.f) sfxVolume   = 1.f;
    if (romsBasePath.empty())
        romsBasePath = "sdmc:/roms";
    while (romsBasePath.size() > 1 && romsBasePath.back() == '/')
        romsBasePath.pop_back();
    if (cardsSort < 0 || cardsSort >= kCardsSortCount) cardsSort = 0;
    cardsLaunchStyle = 0; // OmniLaunch-Mod: the PS5-style launch is fixed (no option)
    if (uiLanguageOverride.empty()) uiLanguageOverride = "auto";
    if (soundPreset.empty()) soundPreset = "wiiu";
    if (!defaultProfileEnabled) defaultProfileUid.clear();
    if (themePreset.empty()) themePreset = "Default Dark";

    return true;
}

bool AppConfig::save() const {
    prepareForSave();
    // Saves come from the UI thread and from pool workers (snapshots). They
    // share the staging and backup paths, so one runs at a time.
    static std::mutex s_saveMutex;
    std::lock_guard<std::mutex> saveLock(s_saveMutex);
    std::error_code ec;
    std::filesystem::create_directory("sdmc:/config", ec);
    ec.clear();
    std::filesystem::create_directory(kConfigDir, ec);

    nlohmann::json j;
    // In safe mode a value still equal to the in-memory override was not chosen
    // by the player, so the value they had before is what must stay on disk.
    if (m_safe) {
        if (musicEnabled) m_touchedMusic = true;
        if (customBgmEnabled) m_touchedBgm = true;
        if (soundPreset != "wiiu") m_touchedSound = true;
        if (themePreset != kSafeTheme) m_touchedTheme = true;
    }
    j["musicEnabled"] = (m_safe && !m_touchedMusic) ? m_savedMusic : musicEnabled;
    j["themeMusicEnabled"] = themeMusicEnabled;
    j["iconPack"] = iconPack;
    j["customBgmEnabled"] = (m_safe && !m_touchedBgm) ? m_savedCustomBgm : customBgmEnabled;
    j["customBgmShuffle"] = customBgmShuffle;
    j["bgmRepeat"] = bgmRepeat;
    j["audioSourcePreference"] = audioSourcePreference;
    j["audioPolicyVersion"] = audioPolicyVersion;
    if (!legacyAudioSourcePreference.empty())
        j["legacyAudioSourcePreference"] = legacyAudioSourcePreference;
    j["musicVolume"] = musicVolume;
    j["playerVolume"] = playerVolume;
    j["playerRepeatAll"] = playerRepeatAll;
    j["clockPreset"] = clockPreset;
    j["musicFavorites"] = musicFavorites;
    j["menuTracks"] = menuTracks;
    j["musicPlays"] = musicPlays;
    j["waveEnabled"] = waveEnabled;
    j["waveOpacity"] = waveOpacity;
    j["waveColor"] = waveColor;
    j["waveStyle"] = waveStyle;
    j["defaultBgPicture"] = defaultBgPicture;
    j["romsBasePath"] = romsBasePath;
    j["sfxVolume"] = sfxVolume;
    j["uiLanguageOverride"] = uiLanguageOverride;
    j["mtpEnabled"] = mtpEnabled;
    j["usbMode"] = usbMode;
    j["closeHomebrewOnHome"] = closeHomebrewOnHome;
    j["cartInstallTarget"] = cartInstallTarget;
    j["homebrewOpenRules"] = homebrewOpenRules;
    j["receiveInBackground"] = receiveInBackground;
    j["receiveBgMinutes"] = receiveBgMinutes;
    j["receiveBgUntil"] = receiveBgUntil;
    j["receiveAutoAccept"] = receiveAutoAccept;
    j["receiveLed"] = receiveLed;
    j["rumbleNotify"] = rumbleNotify;
    j["batteryChargeColor"] = batteryChargeColor;
    j["batteryNumber"] = batteryNumber;
    j["soundPreset"] = (m_safe && !m_touchedSound) ? m_savedSound : soundPreset;
    j["defaultProfileEnabled"] = defaultProfileEnabled;
    j["defaultProfileUid"] = defaultProfileEnabled ? defaultProfileUid : std::string();
    j["tutorialCompleted"] = tutorialCompleted;
    j["homeStyle"] = home::homeStyleName(homeStyle);
    {
        auto ids = [](const std::vector<std::uint64_t>& in) {
            nlohmann::json arr = nlohmann::json::array();
            char key[17];
            for (std::uint64_t tid : in) {
                std::snprintf(key, sizeof(key), "%016llX", (unsigned long long)tid);
                arr.push_back(std::string(key));
            }
            return arr;
        };
        nlohmann::json c = nlohmann::json::object();
        c["sort"] = cardsSort;
        c["launchStyle"] = cardsLaunchStyle;
        c["askUser"] = cardsAskUser;
        c["pageOrder"] = cards.pageOrder;
        c["hiddenPages"] = cards.hiddenPages;
        c["gamesOrder"] = ids(cards.gamesOrder);
        c["mediaOrder"] = ids(cards.mediaOrder);
        c["mediaTitles"] = ids(cards.mediaTitles);
        c["gifts"] = ids(cards.gifts);
        c["iconTitles"] = ids(cards.iconTitles);
        c["coverBackgroundTitles"] = ids(cards.coverBackgroundTitles);
        c["plainBackgroundTitles"] = ids(cards.plainBackgroundTitles);
        c["artFraming"] = cards.artFraming;
        c["pageMoves"] = cards.pageMoves;
        c["logoTitles"] = ids(cards.logoTitles);
        c["dock"] = nlohmann::json::array();
        for (const auto& item : cards.dock) {
            char id[24];
            std::snprintf(id, sizeof(id), "%016llX", static_cast<unsigned long long>(item.id));
            c["dock"].push_back({{"id", id}, {"name", item.name}, {"icon", item.icon}, {"page", item.page}});
        }
        c["dockPair"] = cards.dockPair;
        c["showNextendo"] = cards.showNextendo;
        c["showFree"] = cards.showFree;
        c["showTemp"] = cards.showTemp;
        c["lockScreen"] = cards.lockScreen;
        c["bootIntro"] = cards.bootIntro;
        c["lockBoot"] = cards.lockBoot;
        c["wakeToGame"] = cards.wakeToGame;
        c["lockMusic"] = cards.lockMusic;
        c["shuffle"] = cards.shuffle;
        c["sounds"] = cards.sounds;
        c["perfLog"] = cards.perfLog;
        c["wallpaper"] = cards.wallpaper;
        c["wallPicture"] = cards.wallPicture;
        c["ps3Shape"] = cards.ps3Shape;
        c["ps3Colour"] = cards.ps3Colour;
        c["ps3Flakes"] = cards.ps3Flakes;
        c["settingsOrder"] = cards.settingsOrder;
        c["tutorialDone"] = cards.tutorialDone;
        c["tourStep"] = cards.tourStep;
        c["tourBuild"] = cards.tourBuild;
        c["tips"] = cards.tips;
        c["vitaSaid"] = cards.vitaSaid;
        c["tweaksSaid"] = cards.tweaksSaid;
        c["modsSaid"] = cards.modsSaid;
        c["hekateSaid"] = cards.hekateSaid;
        c["whatsNewSeen"] = cards.whatsNewSeen;
        c["topUser"] = cards.topUser;
        c["autoUpdateCheck"] = cards.autoUpdateCheck;
        c["noticeLed"] = cards.noticeLed;
        c["noticesTop"] = cards.noticesTop;
        c["noticeSound"] = cards.noticeSound;
        c["friendCode"] = cards.friendCode;
        c["friendNotices"] = cards.friendNotices;
        c["friends"] = cards.friends;
        c["musicScreen"] = cards.musicScreen;
        c["musicScene"] = cards.musicScene;
        c["galleryCols"] = cards.galleryCols;
        c["lockGround"] = cards.lockGround;
        c["accent"] = cards.accent;
        c["storageGrid"] = cards.storageGrid;
        c["haze"] = cards.haze;
        c["lockDim"] = cards.lockDim;
        c["bgMotion"] = cards.bgMotion;
        c["boxArt"] = cards.boxArt;
        c["titlePics"] = cards.titlePics;
        j["cards"] = std::move(c);
    }
    j["lastUpdateCheckDay"] = lastUpdateCheckDay;
    j["clockUse12Hour"] = clockUse12Hour;
    j["backgroundBlur"] = backgroundBlur;
    j["cornerRoundness"] = cornerRoundness;
    j["steamGridDbEnabled"] = steamGridDbEnabled;
    j["steamGridDbApiKey"] = steamGridDbApiKey;
    j["steamGridDbLanguage"] = steamGridDbLanguage;
    j["themePreset"] = (m_safe && !m_touchedTheme) ? m_savedTheme : themePreset;
    j["lastPageTitleId"] = lastPageTitleId;
    j["lastOpenedSequence"] = lastOpenedSequence;
    j["playtimeCheckedSequence"] = playtimeCheckedSequence;
    j["playtimeProfile"] = playtimeProfile;
    {
        nlohmann::json opened = nlohmann::json::object();
        char key[17];
        for (const auto& e : lastOpened) {
            std::snprintf(key, sizeof(key), "%016llX", (unsigned long long)e.first);
            opened[key] = e.second;
        }
        j["lastOpened"] = std::move(opened);
    }
    {
        nlohmann::json played = nlohmann::json::object();
        char key[17];
        for (const auto& e : playtime) {
            std::snprintf(key, sizeof(key), "%016llX", (unsigned long long)e.first);
            played[key] = e.second;
        }
        j["playtime"] = std::move(played);
        nlohmann::json days = nlohmann::json::object();
        for (const auto& [day, ns] : playDays) days[std::to_string(day)] = ns;
        j["playDays"] = std::move(days);
    }
    {
        nlohmann::json titles = nlohmann::json::object();
        char key[17];
        for (const auto& entry : customTitles) {
            std::snprintf(key, sizeof(key), "%016llX", (unsigned long long)entry.first);
            titles[key] = entry.second;
        }
        j["customTitles"] = std::move(titles);
    }

    // Written beside the real file and swapped in, never over it. Truncating
    // the live config and then dying mid-write is how a crash used to reset
    // every setting to its default: load() found a half-written file, failed to
    // parse it, and started from scratch. The staging file absorbs that risk.
    const char* const place = g_rehearsing ? kRehearsalConfig : kConfigPath;
    const char* const before = g_rehearsing ? kRehearsalBackup : kBackupPath;
    const std::string staging = std::string(place) + ".part";

    {
        std::ofstream f(staging, std::ios::trunc);
        if (!f.is_open()) return false;
        f << j.dump(2);
        f.flush();
        if (!f.good()) {
            f.close();
            std::remove(staging.c_str());
            return false;
        }
    }

    // The outgoing copy becomes the backup rather than being deleted, so the
    // window in which neither file is complete costs nothing.
    std::remove(before);
    std::rename(place, before);   // absent on the very first save
    if (std::rename(staging.c_str(), place) != 0) {
        std::remove(staging.c_str());
        return false;
    }
    // No commit here: save() is submitted to the thread pool, so this ran on a
    // worker while the main thread was also writing. Committing an fs session
    // from two threads at once is its own hazard, and the author's build —
    // which does not corrupt — commits nowhere.
    return true;
}

void AppConfig::CardsPrefs::normalize() {
    // Optional console pages follow the built-in tabs; their cards are scanned
    // by CardsCatalog and the empty tabs stay hidden.
    static constexpr int kListed[] = {kGames, kHomebrew, kNintendo, kMedia,
                                      10, kNes, 11, kGameBoy, 12, 13, 14, 15, 16, 17, kWii, kWiiU, 18, 19,
                                      kPsVita, k3ds};
    auto listed = [](int p) {
        for (int k : kListed)
            if (k == p) return true;
        return false;
    };
    std::vector<int> order;
    for (int p : pageOrder)
        if (listed(p) && std::find(order.begin(), order.end(), p) == order.end())
            order.push_back(p);
    // One that is new goes after the one it follows here, wherever its owner has that.
    auto last = order.end();
    for (int k : kListed) {
        auto at = std::find(order.begin(), order.end(), k);
        if (at == order.end()) at = order.insert(last == order.end() ? order.end() : last + 1, k);
        last = at;
    }
    // Games is always the first page (OmniLaunch-Mod).
    order.erase(std::remove(order.begin(), order.end(), static_cast<int>(kGames)), order.end());
    order.insert(order.begin(), kGames);
    pageOrder = std::move(order);

    std::vector<int> hidden;
    for (int p : hiddenPages)
        if (listed(p) && std::find(hidden.begin(), hidden.end(), p) == hidden.end())
            hidden.push_back(p);
    if (hidden.size() >= pageOrder.size()) // one page always shows
        hidden.erase(std::remove(hidden.begin(), hidden.end(), pageOrder.front()), hidden.end());
    hiddenPages = std::move(hidden);

    accent = 1; // 4.7: always blue, the choice is off; still written, the panel reads it too
    haze = std::clamp(haze, 0, 90);
    lockDim = std::clamp(lockDim, 0, 90);
}
