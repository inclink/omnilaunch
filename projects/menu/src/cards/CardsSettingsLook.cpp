// CardsHomeActivity, Settings: appearance, sound and pictures.

#include "cards/Ps3Background.hpp"
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <algorithm>
#include <unordered_set>
#include <optional>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <ctime>
#include <sys/statvfs.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <switch.h>

namespace cards {

void CardsHomeActivity::addLookSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    using Row = CardsSheet::Row;
    // Appearance (HomeNX E8, C-SK-6/8: accent, glass, haze, motion).
    CardsSheet::Section s{i18n.tr("cards.set_look", "Appearance"), {}, "sun", nxui::Color(0.66f, 0.33f, 0.97f)};
    Row acc;
    acc.label = i18n.tr("cards.set_accent", "Highlight colour");
    acc.value = [this]() {
        auto& t = nxui::I18n::instance();
        const int idx = std::clamp(m_core.config().cards.accent, 0, CardsChrome::kAccentCount - 1);
        return t.tr(std::string("cards.accent_") + std::to_string(idx), CardsChrome::kAccents[idx].name);
    };
    acc.detail = i18n.tr("cards.set_accent_desc", "The ring around what is chosen");
    acc.onChange = [this](int d) {
        auto& c = m_core.config();
        c.cards.accent = (c.cards.accent + d + CardsChrome::kAccentCount) % CardsChrome::kAccentCount;
        CardsChrome::setStyle(c.cards.accent, c.cards.glass);
        saveConfig("cards accent");
    };
    s.rows.push_back(std::move(acc));

    Row gl;
    gl.label = i18n.tr("cards.set_menu_bg", "Menu background");
    gl.value = [this]() {
        auto& t = nxui::I18n::instance();
        const int idx = std::clamp(m_core.config().cards.glass, 0, 2);
        return t.tr(std::string("cards.glass_") + std::to_string(idx), CardsChrome::kGlassNames[idx]);
    };
    gl.detail = i18n.tr("cards.set_menu_bg_desc", "Visibility of the HOME behind the menus");
    gl.onChange = [this](int d) {
        auto& c = m_core.config();
        c.cards.glass = (c.cards.glass + d + 3) % 3;
        CardsChrome::setStyle(c.cards.accent, c.cards.glass);
        saveConfig("cards glass");
    };
    s.rows.push_back(std::move(gl));

    Row hz;
    hz.label = i18n.tr("cards.set_darken", "Darken background");
    hz.value = [this]() { return std::to_string(m_core.config().cards.haze) + "%"; };
    hz.slider = [this]() { return m_core.config().cards.haze / 90.f; };
    hz.detail = i18n.tr("cards.set_darken_desc", "Makes the icons stand out");
    hz.onChange = [this](int d) {
        auto& c = m_core.config();
        c.cards.haze = std::clamp(c.cards.haze + d * 5, 0, 90);
        saveConfig("cards haze");
    };
    hz.setSlider = [this](float v) { m_core.config().cards.haze = static_cast<int>(std::lround(v * 90.f)); };
    hz.sliderDone = [this]() { saveConfig("cards haze"); };
    s.rows.push_back(std::move(hz));

    Row lockDim;
    lockDim.label = i18n.tr("cards.set_lock_dim", "Darken the lock screen");
    lockDim.detail = i18n.tr("cards.set_lock_dim_desc", "Darkens the art behind the clock");
    lockDim.value = [this]() { return std::to_string(m_core.config().cards.lockDim) + "%"; };
    lockDim.slider = [this]() { return m_core.config().cards.lockDim / 90.f; };
    lockDim.onChange = [this](int d) {
        auto& c = m_core.config();
        c.cards.lockDim = std::clamp(c.cards.lockDim + d * 5, 0, 90);
        m_lock.setDim(c.cards.lockDim / 100.f);
        saveConfig("cards lock dim");
    };
    lockDim.setSlider = [this](float v) {
        auto& c = m_core.config();
        c.cards.lockDim = static_cast<int>(std::lround(v * 90.f));
        m_lock.setDim(c.cards.lockDim / 100.f);
    };
    lockDim.sliderDone = [this]() { saveConfig("cards lock dim"); };
    s.rows.push_back(std::move(lockDim));

    Row runColor;
    runColor.label = i18n.tr("cards.set_run_color", "Game in progress glow");
    runColor.detail = i18n.tr("cards.set_run_color_desc", "Light around the open game");
    runColor.value = [this]() {
        auto& t = nxui::I18n::instance();
        return m_core.config().cards.runGlowWhite ? t.tr("cards.color_white", "White")
                                                  : t.tr("cards.color_green", "Green");
    };
    runColor.onChange = [this](int) {
        auto& c = m_core.config();
        c.cards.runGlowWhite = !c.cards.runGlowWhite;
        saveConfig("cards run glow");
    };
    s.rows.push_back(std::move(runColor));

    Row wave;
    wave.label = i18n.tr("cards.set_wave", "Music wave");
    wave.detail = i18n.tr("cards.set_wave_desc", "Bars that move with the music");
    wave.value = [this]() { return onOff(m_core.config().waveEnabled); };
    wave.toggle = [this]() { return m_core.config().waveEnabled; };
    wave.onChange = [this](int) {
        m_core.config().waveEnabled = !m_core.config().waveEnabled;
        saveConfig("cards wave");
    };
    s.rows.push_back(std::move(wave));

    Row player; // 3.0
    player.label = i18n.tr("cards.set_music_bg", "Player background");
    player.detail = i18n.tr("cards.set_music_bg_desc", "An animated retro sunset, or the colours of each cover");
    player.value = [this]() {
        return CardsMusicSheet::sceneName(m_core.config().cards.musicScene);
    };
    player.onChange = [this](int dir) {
        int& scene = m_core.config().cards.musicScene; // cards::scene::Which
        scene = (scene + (dir < 0 ? 3 : 1)) % 4;
        saveConfig("cards player background");
    };
    s.rows.push_back(std::move(player));

    Row waveS;
    waveS.label = i18n.tr("cards.set_wave_style", "Wave style");
    waveS.detail = i18n.tr("cards.set_wave_style_desc", "Classic and Rainbow use their own colours");
    waveS.value = [this]() {
        auto& t = nxui::I18n::instance();
        static const char* kKeys[] = {"cards.wave_s0", "cards.wave_s1", "cards.wave_s2", "cards.wave_s3", "cards.wave_s4"};
        static const char* kNames[] = {"Bars", "Classic blocks", "Rainbow", "Rounded", "Dots"};
        const int i = std::clamp(m_core.config().waveStyle, 0, 4);
        return t.tr(kKeys[i], kNames[i]);
    };
    waveS.onChange = [this](int d) {
        auto& c = m_core.config();
        c.waveStyle = (c.waveStyle + d + 5) % 5;
        saveConfig("cards wave style");
    };
    waveS.active = [this]() { return m_core.config().waveEnabled; }; // Ronda 73: dim while the wave is off
    s.rows.push_back(std::move(waveS));

    Row waveOp;
    waveOp.label = i18n.tr("cards.set_wave_opacity", "Wave opacity");
    waveOp.value = [this]() { return std::to_string(m_core.config().waveOpacity) + "%"; };
    waveOp.slider = [this]() { return m_core.config().waveOpacity / 100.f; };
    waveOp.onChange = [this](int d) {
        auto& c = m_core.config();
        c.waveOpacity = std::clamp(c.waveOpacity + d * 5, 5, 100);
        saveConfig("cards wave opacity");
    };
    waveOp.setSlider = [this](float v) {
        m_core.config().waveOpacity = std::clamp(static_cast<int>(std::lround(v * 100.f)), 5, 100);
    };
    waveOp.sliderDone = [this]() { saveConfig("cards wave opacity"); };
    waveOp.active = [this]() { return m_core.config().waveEnabled; }; // Ronda 73: dim while the wave is off
    s.rows.push_back(std::move(waveOp));

    Row waveH;
    waveH.label = i18n.tr("cards.set_wave_height", "Wave height");
    waveH.value = [this]() { return std::to_string(m_core.config().waveHeight) + " px"; };
    waveH.slider = [this]() { return (m_core.config().waveHeight - 30) / 190.f; };
    waveH.onChange = [this](int d) {
        auto& c = m_core.config();
        c.waveHeight = std::clamp(c.waveHeight + d * 10, 30, 220);
        saveConfig("cards wave height");
    };
    waveH.setSlider = [this](float v) {
        m_core.config().waveHeight = 30 + static_cast<int>(std::lround(v * 190.f));
    };
    waveH.sliderDone = [this]() { saveConfig("cards wave height"); };
    waveH.active = [this]() { return m_core.config().waveEnabled; }; // Ronda 73: dim while the wave is off
    s.rows.push_back(std::move(waveH));

    Row waveC;
    waveC.label = i18n.tr("cards.set_wave_color", "Wave colour");
    waveC.value = [this]() {
        auto& t = nxui::I18n::instance();
        static const char* kKeys[] = {"cards.wave_c0", "cards.wave_c1", "cards.wave_c2", "cards.wave_c3", "cards.wave_c4", "cards.wave_c5"};
        static const char* kNames[] = {"Highlight colour", "White", "Green", "Blue", "Pink", "Gold"};
        const int i = std::clamp(m_core.config().waveColor, 0, 5);
        return t.tr(kKeys[i], kNames[i]);
    };
    waveC.onChange = [this](int d) {
        auto& c = m_core.config();
        c.waveColor = (c.waveColor + d + 6) % 6;
        saveConfig("cards wave colour");
    };
    waveC.active = [this]() { return m_core.config().waveEnabled; }; // Ronda 73: dim while the wave is off
    s.rows.push_back(std::move(waveC));

    Row bgm;
    bgm.label = i18n.tr("cards.set_bg_motion", "Background drift");
    bgm.value = [this]() { return onOff(m_core.config().cards.bgMotion); };
    bgm.toggle = [this]() { return m_core.config().cards.bgMotion; };
    bgm.detail = i18n.tr("cards.set_bg_motion_desc", "Gentle motion");
    bgm.onChange = [this](int) {
        auto& c = m_core.config();
        c.cards.bgMotion = !c.cards.bgMotion;
        saveConfig("cards bg motion");
    };
    s.rows.push_back(std::move(bgm));

    Row mot;
    mot.label = i18n.tr("cards.set_motion", "Motion");
    mot.value = [this]() { return onOff(m_core.config().cards.motion); };
    mot.toggle = [this]() { return m_core.config().cards.motion; };
    mot.detail = i18n.tr("cards.set_motion_desc", "Smooth sliding animations");
    mot.onChange = [this](int) {
        auto& c = m_core.config();
        c.cards.motion = !c.cards.motion;
        saveConfig("cards motion");
    };
    s.rows.push_back(std::move(mot));

    Row clock;
    clock.label = i18n.tr("cards.set_clock24", "24-hour clock");
    clock.value = [this]() { return onOff(!m_core.config().clockUse12Hour); };
    clock.toggle = [this]() { return !m_core.config().clockUse12Hour; };
    clock.onChange = [this](int) {
        auto& c = m_core.config();
        c.clockUse12Hour = !c.clockUse12Hour;
        m_lock.setUse12HourClock(c.clockUse12Hour);
        m_statusTimer = 0.f;
        saveConfig("cards clock");
    };
    s.rows.push_back(std::move(clock));
    // The background: one row, with everything there is (3.3; HomeNX "Background",
    // "Shuffle background" and our "Default background" were three).
    const auto preview = [this](nxui::Renderer& r, float a) { return previewBackground(r, a); };
    Row wallRow;
    wallRow.label = i18n.tr("cards.set_wallpaper", "Background");
    wallRow.detail = i18n.tr("cards.set_wallpaper_desc", "Left and right change it. A chooses one of your pictures");
    wallRow.value = [this]() {
        auto& t = nxui::I18n::instance();
        switch (background()) {
        case Bg::Waves: return t.tr("cards.bg_waves", "PS3 waves");
        case Bg::Blue: return t.tr("cards.default_bg_blue", "Deep blue");
        case Bg::Picture: return t.tr("cards.bg_picture", "My picture");
        case Bg::Shuffle: return t.tr("cards.set_shuffle_wall", "My pictures, at random");
        default: return t.tr("cards.wall_game_art", "Each game's art");
        }
    };
    wallRow.onChange = [this](int dir) {
        // "My picture" only once there is one to go back to: A chooses it.
        std::vector<Bg> all = {Bg::Covers, Bg::Waves, Bg::Blue};
        if (background() == Bg::Picture || !m_core.config().cards.wallPicture.empty()) all.push_back(Bg::Picture);
        all.push_back(Bg::Shuffle);
        const int n = static_cast<int>(all.size()), at = static_cast<int>(std::find(all.begin(), all.end(), background()) - all.begin());
        chooseBackground(all[static_cast<std::size_t>((at + dir + n) % n)]);
    };
    wallRow.onA = [this]() { openBackgroundGallery(1); }; // Ronda 75: in the Gallery
    wallRow.ground = preview;
    s.rows.push_back(std::move(wallRow));
    // The wave's form, and its colour (Ps3Background.hpp): the console's own.
    Row shape;
    shape.label = i18n.tr("cards.ps3_shape", "Waves: shape");
    shape.subline = [this]() {
        static constexpr const char* kSays[ps3bg::ShapeCount][2] = {
            {"cards.ps3_auto_desc", "Clear by day and dark by night. It changes little by little"}, {"cards.ps3_dawn_desc", "The brightest: the wave melts into the background"},
            {"cards.ps3_day_desc", "Clear, with a soft glow"}, {"cards.ps3_dusk_desc", "Clear, with a strong glow"},
            {"cards.ps3_night_desc", "Dark background at any hour"}, {"cards.ps3_music_desc", "Purple and black, with a higher wave. It brings its own colour"},
            {"cards.ps3_classic_desc", "The PS3's first one: it moves faster"}};
        const auto& k = kSays[std::clamp(m_core.config().cards.ps3Shape, 0, int(ps3bg::ShapeCount) - 1)];
        return nxui::I18n::instance().tr(k[0], k[1]);
    };
    shape.value = [this]() {
        static constexpr const char* kKeys[ps3bg::ShapeCount][2] = {{"cards.ps3_auto", "By the hour"}, {"cards.ps3_dawn", "Dawn"}, {"cards.ps3_day", "Day"},
            {"cards.ps3_dusk", "Dusk"}, {"cards.ps3_night", "Night"}, {"cards.ps3_music", "Nebula"}, {"cards.ps3_classic", "Classic"}};
        const auto& k = kKeys[std::clamp(m_core.config().cards.ps3Shape, 0, int(ps3bg::ShapeCount) - 1)];
        return nxui::I18n::instance().tr(k[0], k[1]);
    };
    shape.onChange = [this](int dir) {
        auto& c = m_core.config().cards;
        c.ps3Shape = (c.ps3Shape + dir + ps3bg::ShapeCount) % ps3bg::ShapeCount;
        ps3bg::setLook(c.ps3Shape, c.ps3Colour, c.ps3Flakes);
        saveConfig("ps3 shape");
    };
    shape.active = [this]() { return wavesSeen(); };
    shape.ground = preview;
    s.rows.push_back(std::move(shape));
    Row tone;
    tone.label = i18n.tr("cards.ps3_colour", "Waves: colour");
    tone.detail = i18n.tr("cards.ps3_colour_desc", "Automatic changes it every month, as the PS3 did");
    tone.value = [this]() {
        auto& t = nxui::I18n::instance();
        const int at = m_core.config().cards.ps3Colour;
        if (at <= 0) return t.tr("cards.ps3_month", "Automatic (by the month)");
        // By its colour, not by the PS3's month (3.4). In the months' order.
        static constexpr const char* kNames[ps3bg::kColours - 1][2] = {
            {"cards.ps3_c1", "Silver"}, {"cards.ps3_c2", "Yellow"}, {"cards.ps3_c3", "Lime green"}, {"cards.ps3_c4", "Pink"}, {"cards.ps3_c5", "Green"}, {"cards.ps3_c6", "Violet"},
            {"cards.ps3_c7", "Turquoise"}, {"cards.ps3_c8", "Blue"}, {"cards.ps3_c9", "Purple"}, {"cards.ps3_c10", "Gold"}, {"cards.ps3_c11", "Brown"}, {"cards.ps3_c12", "Red"}};
        const auto& k = kNames[std::min(at, ps3bg::kColours - 1) - 1];
        return t.tr(k[0], k[1]);
    };
    tone.onChange = [this](int dir) {
        auto& c = m_core.config().cards;
        c.ps3Colour = (c.ps3Colour + dir + ps3bg::kColours) % ps3bg::kColours;
        ps3bg::setLook(c.ps3Shape, c.ps3Colour, c.ps3Flakes);
        saveConfig("ps3 colour");
    };
    tone.active = [this]() { return wavesSeen() && m_core.config().cards.ps3Shape != ps3bg::ShapeMusic; };
    tone.ground = preview;
    s.rows.push_back(std::move(tone));
    Row lights;
    lights.label = i18n.tr("cards.ps3_flakes", "Waves: sparkles");
    lights.detail = i18n.tr("cards.ps3_flakes_desc", "Small lights that come off the wave, as on the PS3");
    lights.toggle = [this]() { return m_core.config().cards.ps3Flakes; };
    lights.onChange = [this](int) {
        auto& c = m_core.config().cards;
        c.ps3Flakes = !c.ps3Flakes;
        ps3bg::setLook(c.ps3Shape, c.ps3Colour, c.ps3Flakes);
        saveConfig("ps3 flakes");
    };
    lights.active = [this]() { return wavesSeen(); };
    lights.ground = preview;
    s.rows.push_back(std::move(lights));
    Row batt;
    batt.label = i18n.tr("cards.set_batt_color", "Battery colour while charging");
    batt.detail = i18n.tr("cards.set_batt_color_desc", "Red at 20% or less");
    batt.value = [this]() {
        auto& t = nxui::I18n::instance();
        return m_core.config().batteryChargeColor == 1 ? t.tr("cards.wave_c1", "White") : t.tr("cards.wave_c2", "Green");
    };
    batt.onChange = [this](int) {
        auto& c = m_core.config();
        c.batteryChargeColor = c.batteryChargeColor == 1 ? 0 : 1;
        saveConfig("battery colour");
    };
    s.rows.push_back(std::move(batt));
    Row battNum;
    battNum.label = i18n.tr("cards.set_batt_number", "Battery percentage");
    battNum.detail = i18n.tr("cards.set_batt_number_desc", "Shows the number inside the battery");
    battNum.value = [this]() { return onOff(m_core.config().batteryNumber); };
    battNum.toggle = [this]() { return m_core.config().batteryNumber; };
    battNum.onChange = [this](int) {
        auto& c = m_core.config();
        c.batteryNumber = !c.batteryNumber;
        saveConfig("battery number");
    };
    s.rows.push_back(std::move(battNum));
    all["look"] = std::move(s);
}

void CardsHomeActivity::addSoundSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    using Row = CardsSheet::Row;
    // Sound: shared with Classic, stored once at the top level.
    CardsSheet::Section s{i18n.tr("cards.set_sound", "Sound"), {}, "speaker", nxui::Color(0.94f, 0.27f, 0.27f)};
    Row music;
    music.label = i18n.tr("cards.set_music", "Music");
    music.value = [this]() { return onOff(m_core.config().musicEnabled); };
    music.toggle = [this]() { return m_core.config().musicEnabled; };
    music.onChange = [this](int) {
        auto& c = m_core.config();
        const bool enable = !c.musicEnabled;
        if (m_audioStarted || !enable)
            m_core.audioServices().setMusicEnabled(c, enable, {});
        else
            c.musicEnabled = enable;
        saveConfig("cards music");
    };
    s.rows.push_back(std::move(music));
    for (const bool sfx : {false, true}) {
        Row r;
        r.label = sfx ? i18n.tr("cards.set_sfx_volume", "Sound volume")
                      : i18n.tr("cards.set_music_volume", "Music volume");
        r.value = [this, sfx]() {
            const float v = sfx ? m_core.config().sfxVolume : m_core.config().musicVolume;
            return std::to_string(static_cast<int>(std::lround(v * 100.f))) + "%";
        };
        r.slider = [this, sfx]() { return sfx ? m_core.config().sfxVolume : m_core.config().musicVolume; };
        r.onChange = [this, sfx](int d) {
            auto& c = m_core.config();
            float& v = sfx ? c.sfxVolume : c.musicVolume;
            v = std::clamp(v + 0.05f * static_cast<float>(d), 0.f, 1.f);
            if (sfx)
                m_audio.setSfxVolume(c.cards.sounds ? v : 0.f);
            else
                m_audio.setVolume(v);
            saveConfig("cards volume");
        };
        r.setSlider = [this, sfx](float nv) {
            auto& c = m_core.config();
            float& v = sfx ? c.sfxVolume : c.musicVolume;
            v = std::clamp(std::round(nv * 100.f) / 100.f, 0.f, 1.f);
            if (sfx)
                m_audio.setSfxVolume(c.cards.sounds ? v : 0.f);
            else
                m_audio.setVolume(v);
        };
        r.sliderDone = [this]() { saveConfig("cards volume"); };
        s.rows.push_back(std::move(r));
    }
    Row shuffle;
    shuffle.label = i18n.tr("cards.set_shuffle", "Shuffle");
    // Shared with Classic's Media Center: one shuffle setting, so a
    // frontend switch no longer reshuffles the songs.
    shuffle.value = [this]() { return onOff(m_core.config().customBgmShuffle); };
    shuffle.toggle = [this]() { return m_core.config().customBgmShuffle; };
    shuffle.onChange = [this](int) {
        auto& c = m_core.config();
        c.customBgmShuffle = !c.customBgmShuffle;
        m_audio.setShuffle(c.customBgmShuffle);
        saveConfig("shuffle");
    };
    s.rows.push_back(std::move(shuffle));
    Row repeat; // HomeNX "Repeat song"
    repeat.label = i18n.tr("cards.set_repeat", "Repeat song");
    repeat.detail = i18n.tr("cards.set_repeat_desc", "Repeats the current song");
    repeat.toggle = [this]() { return m_audio.isRepeat(); };
    repeat.onChange = [this](int) {
        auto& c = m_core.config();
        c.bgmRepeat = !m_audio.isRepeat();
        m_audio.setRepeat(c.bgmRepeat);
        saveConfig("cards repeat");
    };
    s.rows.push_back(std::move(repeat));
    Row sounds;
    sounds.label = i18n.tr("cards.set_sounds", "Sounds");
    sounds.detail = i18n.tr("cards.set_sounds_desc", "Interface sound effects");
    sounds.value = [this]() { return onOff(m_core.config().cards.sounds); };
    sounds.toggle = [this]() { return m_core.config().cards.sounds; };
    sounds.onChange = [this](int) {
        auto& c = m_core.config();
        c.cards.sounds = !c.cards.sounds;
        m_audio.setSfxVolume(c.cards.sounds ? c.sfxVolume : 0.f);
        saveConfig("cards sounds");
    };
    s.rows.push_back(std::move(sounds));
    Row buzz;
    buzz.label = i18n.tr("cards.set_rumble", "Vibrate for notices");
    buzz.detail = i18n.tr("cards.set_rumble_desc", "The controller vibrates when a notice arrives");
    buzz.value = [this]() { return onOff(m_core.config().rumbleNotify); };
    buzz.toggle = [this]() { return m_core.config().rumbleNotify; };
    buzz.onChange = [this](int) {
        auto& c = m_core.config();
        c.rumbleNotify = !c.rumbleNotify;
        saveConfig("rumble notices");
        if (c.rumbleNotify)
            m_rumble.notify(m_time); // feel it once
    };
    s.rows.push_back(std::move(buzz));
    Row led; // OmniLaunch-Mod
    led.label = i18n.tr("cards.set_notice_led", "HOME button light for notices");
    led.detail = i18n.tr("cards.set_notice_led_desc", "Lights up when a notice arrives");
    led.toggle = [this]() { return m_core.config().cards.noticeLed; };
    led.onChange = [this](int) {
        auto& c = m_core.config().cards;
        c.noticeLed = !c.noticeLed;
        saveConfig("cards notice led");
    };
    s.rows.push_back(std::move(led));
    Row from; // 4.1: also the ones over the games (the panel reads it)
    from.label = i18n.tr("cards.set_notice_from", "How notices come in");
    from.detail = i18n.tr("cards.set_notice_from_desc", "In the menu and over the games");
    from.value = [this]() {
        auto& t = nxui::I18n::instance();
        return m_core.config().cards.noticesTop ? t.tr("cards.notice_from_top", "From the top island") : t.tr("cards.notice_from_button", "Beside the button");
    };
    from.onChange = [this](int) {
        auto& t = nxui::I18n::instance();
        auto& c = m_core.config().cards;
        c.noticesTop = !c.noticesTop;
        saveConfig("cards notices from");
        m_toastUntil = 0.f; // the example comes in anew, from its place
        showToast(t.tr("cards.notice_example", "This is how notices look"), "bell");
    };
    s.rows.push_back(std::move(from));
    // The owner's notice sound: one file in Prisma HOME/Sonidos.
    m_core.audioServices().refreshNotice(m_core.threadPool());
    m_core.audioServices().refreshPlaces(m_core.threadPool());
    Row tone;
    tone.label = i18n.tr("cards.set_notice_sound", "Notice sound");
    tone.detail = i18n.tr("cards.set_notice_sound_desc", "The music gets quieter during a notice");
    tone.toggle = [this]() { return m_core.config().cards.noticeSound; };
    tone.onChange = [this](int) {
        auto& c = m_core.config().cards;
        c.noticeSound = !c.noticeSound;
        saveConfig("cards notice sound");
    };
    s.rows.push_back(std::move(tone));
    Row file;
    file.label = i18n.tr("cards.set_notice_file", "Try the sound");
    file.detail = i18n.tr("cards.set_notice_file_desc", "Copy a WAV, OGG or MP3 (1 MB max.) to Prisma HOME/Sonidos");
    file.value = [this]() {
        const std::string p = m_core.audioServices().noticePath();
        return p.empty() ? nxui::I18n::instance().tr("cards.notice_no_file", "No file")
                         : std::filesystem::path(p).stem().string();
    };
    file.onA = [this]() {
        if (!m_audio.playNotice(m_core.config().sfxVolume)) {
            auto& svc = m_core.audioServices();
            if (!svc.noticePath().empty())
                showToast(nxui::I18n::instance().tr("cards.notice_bad_file", "Sound file not supported"));
            svc.refreshNotice(m_core.threadPool());
            return;
        }
        m_noticeSoundAt = m_time;
        m_noticeSounding = true;
        m_noticeDuckUntil = m_time + 3.f;
    };
    s.rows.push_back(std::move(file));
    Row bgm;
    bgm.label = i18n.tr("cards.set_menu_music", "Menu music");
    bgm.detail = i18n.tr("cards.set_menu_music_desc", "The songs that play in the menu");
    bgm.value = [this]() {
        auto& t = nxui::I18n::instance();
        const auto& v = m_core.config().menuTracks;
        return v.empty() ? t.tr("cards.menu_music_default", "Default")
             : v.size() == 1 ? std::filesystem::path(v.front()).stem().string()
                             : std::to_string(v.size()) + " " + t.tr("cards.menu_music_count", "songs");
    };
    bgm.opens = true; // Ronda 73: drawn with ›
    bgm.onA = [this]() { openMenuMusicSheet(); };
    s.rows.push_back(std::move(bgm));
    Row place; // 3.0: a song of its own for each place
    place.label = i18n.tr("cards.set_place_music", "Music for each place");
    place.detail = i18n.tr("cards.set_place_music_desc", "Settings, Gallery and each tab with a song of its own");
    place.toggle = [this]() { return m_core.config().cards.placeMusic; };
    place.onChange = [this](int) {
        auto& c = m_core.config().cards;
        c.placeMusic = !c.placeMusic;
        saveConfig("cards place music");
    };
    s.rows.push_back(std::move(place));
    Row songs;
    songs.label = i18n.tr("cards.place_music_files", "Songs found");
    songs.detail = i18n.tr("cards.place_music_files_desc",
                           "Copy them to Prisma HOME/Musica por apartado. The names are in LEEME.txt");
    songs.value = [this]() {
        const auto n = m_core.audioServices().placeSongCount();
        return n == 0 ? nxui::I18n::instance().tr("cards.place_music_none", "None") : std::to_string(n);
    };
    s.rows.push_back(std::move(songs));
    all["sound"] = std::move(s);
}

void CardsHomeActivity::addImagesSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    auto reopen = [this]() { reopenSettings(); };
    using Row = CardsSheet::Row;
    CardsSheet::Section s{i18n.tr("cards.art_choices", "Images"), {}, "tag", nxui::Color(0.13f, 0.77f, 0.37f)};
    Row r;
    r.label = i18n.tr("cards.art_selected", "Images for the selected card");
    r.opens = true; // Ronda 73: drawn with ›
    r.onA = [this]() {
        if (m_selected >= 0 && m_selected < m_catalog.count() && !m_catalog.at(m_selected).system)
        {
            const int section = m_sheet.section(), row = m_sheet.row();
            openArtSheet(m_catalog.at(m_selected).app.titleId);
            sheetBackTo([this, section, row]() {
                openSettingsAt(section, row);
                m_sheet.enterPage();
            });
        }
        else showToast(nxui::I18n::instance().tr("cards.ach_pick", "Choose a game first"));
    };
    s.rows.push_back(std::move(r));

    Row cardPics;
    cardPics.label = i18n.tr("cards.art_card_pictures", "Card pictures");
    cardPics.value = [this]() {
        auto& t = nxui::I18n::instance();
        return m_core.config().cards.boxArt
            ? t.tr("cards.art_box_covers", "Box covers")
            : t.tr("cards.art_eshop_banners", "eShop banners");
    };
    cardPics.onChange = [this](int) {
        auto& c = m_core.config().cards;
        c.boxArt = !c.boxArt;
        saveConfig("cards boxArt");
        m_art.invalidate();
    };
    s.rows.push_back(std::move(cardPics));

    Row titlePics;
    titlePics.label = i18n.tr("cards.art_title_pictures", "Title logos");
    titlePics.value = [this]() {
        return onOff(m_core.config().cards.titlePics);
    };
    titlePics.toggle = [this]() { return m_core.config().cards.titlePics; };
    titlePics.onChange = [this](int) {
        auto& c = m_core.config().cards;
        c.titlePics = !c.titlePics;
        saveConfig("cards titlePics");
        m_art.invalidate();
    };
    titlePics.detail = i18n.tr("cards.art_title_pictures_desc", "Show game logo on background instead of text");
    s.rows.push_back(std::move(titlePics));

    Row saveAll;
    saveAll.label = i18n.tr("cards.art_save_all", "Save all pictures now");
    saveAll.value = [this]() {
        if (saveAllRunning()) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%d / %d", m_saveAllDone.load(), m_saveAllTotal.load());
            return std::string(buf);
        }
        return m_saveAllTotal.load() > 0 ? nxui::I18n::instance().tr("cards.art_save_all_done", "All saved") : std::string();
    };
    saveAll.onA = [this]() {
        startSaveAll(false);
    };
    saveAll.detail = i18n.tr("cards.art_save_all_desc", "Download covers and backgrounds for all games");
    s.rows.push_back(std::move(saveAll));

    Row dlAgain;
    dlAgain.label = i18n.tr("cards.art_download_again", "Download all pictures again");
    dlAgain.onA = [this]() {
        startSaveAll(true);
    };
    dlAgain.detail = i18n.tr("cards.art_download_again_desc", "Refresh artwork from online sources");
    s.rows.push_back(std::move(dlAgain));

    Row sgdbKey;
    sgdbKey.label = i18n.tr("cards.art_sgdb_key", "SteamGridDB API key");
    sgdbKey.value = [this]() {
        auto& t = nxui::I18n::instance();
        return m_core.config().steamGridDbApiKey.empty()
            ? t.tr("cards.art_sgdb_none", "None")
            : t.tr("cards.art_sgdb_set", "Set");
    };
    sgdbKey.opens = true; // Ronda 74: its own screen
    sgdbKey.onA = [this]() { openScreen(SubScreenKind::SteamGridDb, true); };
    sgdbKey.detail = i18n.tr("cards.art_sgdb_key_desc", "Free at steamgriddb.com (Preferences > API)");
    s.rows.push_back(std::move(sgdbKey));

    Row sgdbLang;
    sgdbLang.label = i18n.tr("settings.steamgriddb.language", "Search language");
    sgdbLang.detail = i18n.tr("settings.steamgriddb.language_desc",
                             "Preferred language for SteamGridDB game title searches.");
    sgdbLang.value = [this]() { return sgdbLanguageName(m_core.config().steamGridDbLanguage); };
    sgdbLang.onChange = [this, reopen](int dir) {
        auto& c = m_core.config();
        c.steamGridDbLanguage = sgdbLanguageStep(c.steamGridDbLanguage, dir);
        saveConfig("cards steamgriddb language");
        reopen();
    };
    s.rows.push_back(std::move(sgdbLang));

    all["images"] = std::move(s);
}

} // namespace cards
