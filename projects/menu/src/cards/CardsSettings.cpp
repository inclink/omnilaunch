// CardsHomeActivity, Settings. Each group of sections is built in its own
// CardsSettings*.cpp; here they are sorted and put in order.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "home/HomeCore.hpp"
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

// Settings sheet (E7, C-ST / C-UI-14): the open sheet again, with fresh values.
void CardsHomeActivity::reopenSettings() {
    const int s = m_sheet.section(), r = m_sheet.row();
    m_sheet.open(m_sheet.title(), settingsSections(), s, r);
    m_sheet.onReorderSection([this](int d) { reorderSettingsSection(d); });
}

// Settings, sorted (OmniLaunch-Mod): every row where one would look for
// it. Rows move by their label; duplicates of whole sections go.
void CardsHomeActivity::arrangeSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    using Row = CardsSheet::Row;
    auto take = [&](const char* from, const std::string& label) {
        auto it = all.find(from);
        if (it == all.end()) return std::optional<Row>{};
        auto& rows = it->second.rows;
        for (auto r = rows.begin(); r != rows.end(); ++r)
            if (r->label == label) {
                Row moved = std::move(*r);
                rows.erase(r);
                return std::optional<Row>{std::move(moved)};
            }
        return std::optional<Row>{};
    };
    auto move = [&](const char* from, const std::string& label, const char* to) {
        if (auto r = take(from, label)) all[to].rows.push_back(std::move(*r));
    };
    auto drop = [&](const char* from, const std::string& label) { (void)take(from, label); };
    auto section = [&](const char* key, const std::string& title, const char* icon) {
        all[key] = CardsSheet::Section{title, {}, icon, nxui::Color(0.5f, 0.5f, 0.5f)};
    };
    section("music", i18n.tr("cards.set_music_section", "Music"), "music");
    section("display", i18n.tr("cards.set_display", "Screen"), "moon");
    section("notices", i18n.tr("cards.set_notices", "Notifications"), "bell");
    // Notifications: sound, vibration and light, each on its own.
    move("sound", i18n.tr("cards.set_notice_sound", "Notice sound"), "notices");
    move("sound", i18n.tr("cards.set_notice_file", "Try the sound"), "notices");
    move("sound", i18n.tr("cards.set_rumble", "Vibrate for notices"), "notices");
    move("sound", i18n.tr("cards.set_notice_led", "HOME button light for notices"), "notices");
    move("sound", i18n.tr("cards.set_menu_music", "Background music"), "music");
    // Music: what plays, how, and the wave.
    move("sound", i18n.tr("cards.set_shuffle", "Shuffle"), "music");
    move("sound", i18n.tr("cards.set_repeat", "Repeat song"), "music");
    move("home", i18n.tr("cards.set_music_screen", "Music screen"), "music");
    move("home", i18n.tr("cards.set_music_screen_30fps", "30 FPS on music screen"), "music");
    move("look", i18n.tr("cards.set_wave", "Music wave"), "music");
    move("look", i18n.tr("cards.set_wave_style", "Wave style"), "music");
    move("look", i18n.tr("cards.set_wave_opacity", "Wave opacity"), "music");
    move("look", i18n.tr("cards.set_wave_height", "Wave height"), "music");
    move("look", i18n.tr("cards.set_wave_color", "Wave colour"), "music");
    // Screen: picture on the TV and the panel.
    move("console", i18n.tr("settings.audio.tv_resolution", "TV Resolution"), "display");
    move("console", i18n.tr("settings.omnilaunch.docked_1080p", "1080p on the TV"), "display");
    move("console", i18n.tr("cards.set_auto_brightness", "Automatic brightness"), "display");
    // Lock screen: when it shows, the PIN and how it looks.
    {
        section("lock", i18n.tr("cards.set_lock", "Lock screen"), "lock");
        auto& rows = all["lock"].rows;
        Row boot;
        boot.label = i18n.tr("cards.set_lock_boot", "Show when turning on");
        boot.detail = i18n.tr("cards.set_lock_boot_desc", "The console starts on the lock screen. With a PIN, always");
        boot.value = [this]() { return onOff(m_core.config().cards.lockBoot || m_lock.pinActive()); };
        boot.toggle = [this]() { return m_core.config().cards.lockBoot || m_lock.pinActive(); };
        boot.onChange = [this](int) {
            if (m_lock.pinActive())
                return;
            auto& c = m_core.config().cards;
            c.lockBoot = !c.lockBoot;
            saveConfig("cards start-up lock");
        };
        rows.push_back(std::move(boot));
        Row wake;
        wake.label = i18n.tr("cards.set_wake_game", "Waking with a game open");
        wake.detail = i18n.tr("cards.set_wake_game_desc", "With a PIN, the lock screen always comes first");
        wake.value = [this]() {
            auto& t = nxui::I18n::instance();
            return m_core.config().cards.wakeToGame && !m_lock.pinActive()
                ? t.tr("cards.wake_game", "Back to the game") : t.tr("cards.wake_lock", "Lock screen");
        };
        wake.onChange = [this](int) {
            if (m_lock.pinActive())
                return;
            auto& c = m_core.config().cards;
            c.wakeToGame = !c.wakeToGame;
            saveConfig("cards wake to game");
            applyPin();
        };
        rows.push_back(std::move(wake));
        // Choosing a PIN, and what to say once the keypad has closed.
        auto choose = [this]() {
            m_lock.askNewPin([this](const std::string& pin) {
                m_waitRelease = true;
                if (pin.empty())
                    return;
                auto& t = nxui::I18n::instance();
                const bool ok = lockpin::save(pin);
                applyPin();
                m_audio.playSfx(ok ? Sfx::ConfirmPositive : Sfx::ToggleOff);
                showToast(ok ? t.tr("cards.pin_saved", "PIN saved")
                             : t.tr("cards.pin_failed", "The PIN could not be saved"), "lock");
            });
        };
        Row pin;
        pin.label = i18n.tr("cards.set_pin", "PIN");
        pin.detail = i18n.tr("cards.set_pin_desc", "Asked when turning on and waking. If forgotten, delete config/OmniLaunch/lock_pin from the micro SD");
        pin.value = [this]() { return onOff(m_lock.pinActive()); };
        pin.toggle = [this]() { return m_lock.pinActive(); };
        pin.onChange = [this, choose](int) {
            ensureClockFont();
            if (!m_lock.pinActive()) {
                choose();
                return;
            }
            m_lock.askCurrentPin([this](const std::string& typed) {
                m_waitRelease = true;
                if (typed.empty())
                    return;
                lockpin::save("");
                applyPin();
                showToast(nxui::I18n::instance().tr("cards.pin_removed", "PIN removed"), "lock");
            });
        };
        rows.push_back(std::move(pin));
        Row change;
        change.label = i18n.tr("cards.set_pin_change", "Change PIN");
        change.onA = [this, choose]() {
            ensureClockFont();
            if (!m_lock.pinActive()) {
                choose();
                return;
            }
            m_lock.askCurrentPin([this, choose](const std::string& typed) {
                m_waitRelease = true;
                if (!typed.empty())
                    choose();
            });
        };
        rows.push_back(std::move(change));
    }
    move("look", i18n.tr("cards.set_lock_dim", "Darken the lock screen"), "lock");
    move("look", i18n.tr("cards.set_batt_color", "Battery colour while charging"), "display");
    move("look", i18n.tr("cards.set_batt_number", "Battery percentage"), "display");
    // Home: the HOME screen and the games on it (who plays, the
    // library, game cards, homebrew), all in one place.
    move("look", i18n.tr("cards.set_run_color", "Game in progress glow"), "home");
    // Controllers live with Bluetooth; the console's shortcuts to Internet
    // and Controllers repeated whole sections.
    move("console", i18n.tr("settings.controllers.test", "Test Input Devices"), "bluetooth");
    move("console", i18n.tr("settings.controllers.vibration", "Vibration"), "bluetooth");
    drop("console", i18n.tr("cards.tile_internet", "Internet"));
    drop("console", i18n.tr("cards.tile_controllers", "Controllers"));
    all["bluetooth"].title = i18n.tr("cards.set_controllers_bt", "Controllers and Bluetooth");
    all["bluetooth"].icon = "bluetooth";
    all["console"].icon = "gear";
    all["look"].icon = "sun";
    all["sound"].title = i18n.tr("cards.set_sound", "Sound"); // menu music on/off, volumes, interface sounds
    all["sound"].icon = "speaker";
    for (auto it = all.begin(); it != all.end();)
        it = it->second.rows.empty() ? all.erase(it) : std::next(it);
}

std::vector<CardsSheet::Section> CardsHomeActivity::settingsSections() {
    SettingsMap all;
    addTabsSettings(all);
    addHomeSettings(all);
    addLookSettings(all);
    addSoundSettings(all);
    addConsoleSettings(all);
    addAboutSettings(all);
    addInternetSettings(all);
    addBluetoothSettings(all);
    addImagesSettings(all);
    addUpdatesSettings(all);
    arrangeSettings(all);
    // One fixed, tidy order (OmniLaunch-Mod), as a phone's settings.
    static const char* kKeys[] = {"tabs", "home", "look", "display", "lock", "music", "sound", "notices", "images", "internet",
                                  "bluetooth", "console", "updates", "about"};
    auto& order = m_core.config().cards.settingsOrder;
    std::vector<std::string> fixed;
    for (const char* k : kKeys)
        if (all.count(k) && std::find(fixed.begin(), fixed.end(), std::string(k)) == fixed.end())
            fixed.push_back(k);
    order = fixed;
    std::vector<CardsSheet::Section> out;
    for (const auto& k : fixed)
        out.push_back(std::move(all[k]));
    return out;
}

void CardsHomeActivity::openSettingsSheet() {
    m_audio.playSfx(Sfx::ModalShow);
    openSettingsAt(0, 0);
}

void CardsHomeActivity::reorderSettingsSection(int delta) {
    const int at = m_sheet.section();
    auto& order = m_core.config().cards.settingsOrder;
    const int next = at + delta;
    if (next < 0 || next >= static_cast<int>(order.size())) return;
    std::swap(order[static_cast<std::size_t>(at)], order[static_cast<std::size_t>(next)]);
    saveConfig("cards settings order");
    m_sheet.open(m_sheet.title(), settingsSections(), next, m_sheet.row());
    m_sheet.onReorderSection([this](int d) { reorderSettingsSection(d); });
}

} // namespace cards
