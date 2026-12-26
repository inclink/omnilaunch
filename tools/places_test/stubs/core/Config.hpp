#pragma once
#include <string>
#include <vector>
struct AppConfig { bool accessibilityEnabled = false, accessibilitySpeakHints = false, accessibilitySpeakContextEveryFocus = false; int accessibilitySpeechRate = 0;
    bool bgmRepeat = false, customBgmShuffle = false, musicEnabled = true, playerRepeatAll = false, themeMusicEnabled = true; float playerVolume = 1.f;
    std::string soundPreset = "wiiu"; std::vector<std::string> menuTracks; bool safeMode() const { return false; }
    struct { bool placeMusic = true; } cards; };
