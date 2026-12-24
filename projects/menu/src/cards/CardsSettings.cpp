// CardsHomeActivity, Settings. Each group of sections is built in its own
// CardsSettings*.cpp; here they are sorted and put in order.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "home/HomeCore.hpp"
#include "core/DebugLog.hpp"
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
#include <map>
#include <switch.h>

namespace cards {

// Settings sheet (E7, C-ST / C-UI-14): the open sheet again, with fresh values.
void CardsHomeActivity::reopenSettings() {
    const int s = m_sheet.section(), r = m_sheet.row();
    m_sheet.open(m_sheet.title(), settingsSections(), s, r);
    m_sheet.onReorderSection([this](int d) { reorderSettingsSection(d); });
}

// Settings, sorted (OmniLaunch-Mod, Ronda 72): thirteen sections, each
// in groups with a title. Every add*Settings builds its rows where it
// likes; here they are taken by their section and label and laid out from
// one table (kLayout). A row the table does not name is never lost: it
// goes to the end of the section its own section maps to.
void CardsHomeActivity::arrangeSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    using Row = CardsSheet::Row;
    // Lock screen: when it shows, the PIN and how it looks.
    {
        all["lock"] = CardsSheet::Section{};
        auto& rows = all["lock"].rows;
        Row boot;
        boot.label = i18n.tr("cards.set_lock_boot", "Show when turning on");
        boot.detail = i18n.tr("cards.set_lock_boot_desc", "With a PIN, always on");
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
        wake.detail = i18n.tr("cards.set_wake_game_desc", "With a PIN, the lock screen comes first");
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
        pin.detail = i18n.tr("cards.set_pin_desc", "If forgotten, delete config/OmniLaunch/lock_pin from the micro SD card");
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

    // A row of the table: the section it is built in and its label (a
    // translation key and its English text, or the text itself).
    struct Pick {
        const char* from;
        const char* key; // nullptr: `text` is the label as is; "*": all of `from`
        const char* text;
    };
    struct Group {
        const char* key; // nullptr: no title
        const char* text;
        std::vector<Pick> rows;
    };
    struct Place {
        const char* key;
        const char* titleKey;
        const char* title;
        const char* icon;
        std::vector<Group> groups;
    };
    static const std::vector<Place> kLayout = {
        {"home", "cards.set_home", "Home", "home", {
            {"cards.grp_players", "Players", {
                {"home", "cards.ask_user", "Ask who's playing"},
                {"home", "cards.set_user_icon", "User icon"}}},
            {"cards.grp_games", "Games", {
                {"look", "cards.set_run_color", "Game in progress glow"},
                {"home", "cards.set_hb_close", "Close homebrew when going back to HOME"},
                {"home", "cards.set_scan", "Look for new software"}}}}},
        {"library", "cards.set_library", "Library", "grid", {
            {"cards.set_tabs", "Tabs", {{"tabs", "*", ""}}},
            {"cards.grp_order", "Order", {
                {"home", "cards.sort_library", "Game library order"},
                {"home", "cards.set_reset_order", "Reset my order"}}}}},
        {"look", "cards.set_look", "Appearance", "sun", {
            {"cards.grp_colours", "Colours", {
                {"look", "cards.set_accent", "Highlight colour"},
                {"look", "cards.set_menu_bg", "Menu background"},
                {"look", "cards.set_darken", "Darken background"}}},
            {"cards.grp_backgrounds", "Backgrounds", {
                {"look", "cards.set_wallpaper", "Background picture"},
                {"look", "cards.set_default_bg", "Default background"},
                {"look", "cards.set_shuffle_wall", "Shuffle background"},
                {"look", "cards.set_bg_motion", "Background drift"}}},
            {"cards.grp_animations", "Animations", {
                {"look", "cards.set_motion", "Motion"}}}}},
        {"display", "cards.set_display", "Screen", "moon", {
            {"cards.grp_tv", "TV", {
                {"console", "settings.audio.tv_resolution", "TV Resolution"},
                {"console", "cards.tv_size", "Screen size"},
                {"console", "settings.omnilaunch.docked_1080p", "1080p on the TV"},
                {"console", "settings.audio.hdmi_rgb_range", "RGB range"},
                {"console", "cards.tv_sound", "TV sound"},
                {"console", "cards.tv_cec", "Match TV power state"},
                {"console", "cards.tv_burn_in", "Screen burn-in reduction"}}},
            {"cards.grp_handheld", "Handheld mode", {
                {"console", "cards.set_auto_brightness", "Automatic brightness"}}},
            {"cards.grp_battery", "Battery", {
                {"look", "cards.set_batt_number", "Battery percentage"},
                {"look", "cards.set_batt_color", "Battery colour while charging"}}}}},
        {"lock", "cards.set_lock", "Lock screen", "lock", {
            {"cards.grp_security", "Security", {
                {"lock", "cards.set_lock_boot", "Show when turning on"},
                {"lock", "cards.set_pin", "PIN"},
                {"lock", "cards.set_pin_change", "Change PIN"}}},
            {"cards.grp_behaviour", "Behaviour", {
                {"lock", "cards.set_wake_game", "Waking with a game open"},
                {"look", "cards.set_lock_dim", "Darken the lock screen"}}}}},
        {"music", "cards.set_music_section", "Music", "music", {
            {"cards.grp_playback", "Playback", {
                {"sound", "cards.set_menu_music", "Menu music"},
                {"sound", "cards.set_shuffle", "Shuffle"},
                {"sound", "cards.set_repeat", "Repeat song"}}},
            {"cards.grp_visualizer", "Visualizer", {
                {"home", "cards.set_music_screen", "Music screen"},
                {"look", "cards.set_wave", "Music wave"},
                {"look", "cards.set_wave_style", "Wave style"},
                {"look", "cards.set_wave_color", "Wave colour"},
                {"look", "cards.set_wave_opacity", "Wave opacity"},
                {"look", "cards.set_wave_height", "Wave height"},
                {"home", "cards.set_music_screen_30fps", "30 FPS on music screen"}}}}},
        {"sound", "cards.set_sound_notices", "Sound and notices", "speaker", {
            {"cards.set_sound", "Sound", {
                {"sound", "cards.set_music", "Music"},
                {"sound", "cards.set_music_volume", "Music volume"},
                {"sound", "cards.set_sounds", "Sounds"},
                {"sound", "cards.set_sfx_volume", "Sound volume"}}},
            {"cards.set_notices", "Notifications", {
                {"sound", "cards.set_notice_sound", "Notice sound"},
                {"sound", "cards.set_notice_file", "Try the sound"},
                {"sound", "cards.set_rumble", "Vibrate for notices"},
                {"sound", "cards.set_notice_led", "HOME button light for notices"}}}}},
        {"images", "cards.art_choices", "Images", "tag", {
            {"cards.grp_display", "On the cards", {
                {"images", "cards.art_card_pictures", "Card pictures"},
                {"images", "cards.art_title_pictures", "Title logos"},
                {"images", "cards.art_selected", "Images for the selected card"}}},
            {"cards.grp_downloads", "Downloads", {
                {"images", "cards.art_save_all", "Save all pictures now"},
                {"images", "cards.art_download_again", "Download all pictures again"}}},
            {nullptr, "SteamGridDB", {
                {"images", "cards.art_sgdb_key", "SteamGridDB API key"},
                {"images", "settings.steamgriddb.language", "Search language"}}}}},
        // Ronda 76: every connection in one place, each with its window.
        {"connections", "cards.set_connections", "Connections", "wifi", {
            {nullptr, "Wi-Fi", {
                {"internet", nullptr, "Wi-Fi"},
                {"internet", "cards.net_ip", "IP address"},
                {"internet", "cards.net_check", "Check connection"},
                {"internet", "cards.speed_test", "Speed test"},
                {"internet", "cards.internet_settings", "Open console network settings"}}},
            {nullptr, "Bluetooth", {
                {"bluetooth", nullptr, "Bluetooth"},
                {"bluetooth", "cards.bt_audio", "Audio devices"}}},
            {nullptr, "NFC", {
                {"internet", "cards.nfc_row", "amiibo"}}},
            {nullptr, "LocalSend", {
                {"internet", nullptr, "LocalSend"}}},
            {"cards.grp_devices", "Devices", {
                {"internet", "cards.other_title", "My other Switch"}}}}},
        {"console", "cards.set_system", "System", "gear", {
            {"cards.grp_storage", "Storage", {
                {"console", "cards.sto_title", "Manage storage"},
                {"console", "cards.usb_storage", "External storage"},
                {"home", "cards.set_install_target", "Install game cards on"},
                {"console", "cards.set_usb_mode", "When connected to a computer"},
                {"console", "cards.usb_eject", "Eject external storage"},
                {"console", "cards.usb_format", "Format external storage"},
                {"console", "cards.usbmod", "USB module"},
                {"console", "cards.usb3", "USB 3.0"}}},
            {"cards.grp_language_time", "Language and time", {
                {"console", "cards.set_language", "Language"},
                {"look", "cards.set_clock24", "24-hour clock"},
                {"console", "cards.set_auto_time", "Set the time automatically"},
                {"console", "settings.system.manual_time", "Set Date and Time"},
                {"console", "settings.system.timezone", "Timezone"}}},
            {"cards.grp_power", "Power", {
                {"console", "cards.set_sleep_handheld", "Sleep in handheld mode"},
                {"console", "cards.set_sleep_tv", "Sleep on TV"}}},
            {"cards.grp_overlay", "Over games", {
                {"console", "cards.ovl", "Prisma menus"}}},
            {"cards.grp_help", "Help", {
                {"console", "cards.report", "Save report"}}}}},
        {"about", "cards.set_about", "About", "dots", {
            {"", "", {{"about", "*", ""}}}}},
    };
    // Where a row the table does not name goes: its section's new home.
    static const std::map<std::string, std::string> kHome = {
        {"tabs", "library"}, {"home", "home"}, {"look", "look"}, {"lock", "lock"}, {"sound", "sound"},
        {"images", "images"}, {"internet", "connections"}, {"bluetooth", "connections"}, {"console", "console"},
        {"about", "about"}};

    // Shortcuts to Internet and Controllers in Console repeated whole sections.
    auto dropRow = [&](const char* from, const std::string& label) {
        auto it = all.find(from);
        if (it == all.end()) return;
        auto& rows = it->second.rows;
        rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row& r) { return r.label == label; }), rows.end());
    };
    dropRow("console", i18n.tr("cards.tile_internet", "Internet"));

    // Each row once: taken out of `all` as it is placed.
    std::map<std::string, std::vector<std::optional<Row>>> pool;
    for (auto& [key, sec] : all)
        for (auto& r : sec.rows)
            pool[key].push_back(std::move(r));
    all.clear();
    auto take = [&](const Pick& p, std::vector<Row>& out) {
        auto it = pool.find(p.from);
        if (it == pool.end()) return;
        const bool every = p.key && std::strcmp(p.key, "*") == 0;
        const std::string label = every ? std::string() : (p.key ? i18n.tr(p.key, p.text) : std::string(p.text));
        for (auto& r : it->second)
            if (r && (every || r->label == label)) {
                out.push_back(std::move(*r));
                r.reset();
                if (!every) return;
            }
    };
    for (const auto& place : kLayout) {
        CardsSheet::Section sec{i18n.tr(place.titleKey, place.title), {}, place.icon, nxui::Color(0.5f, 0.5f, 0.5f)};
        for (const auto& g : place.groups) {
            std::vector<Row> rows;
            for (const auto& p : g.rows) take(p, rows);
            if (rows.empty()) continue;
            if (g.key == nullptr || *g.key) {
                Row title;
                title.header = true;
                title.enabled = false;
                title.label = g.key ? i18n.tr(g.key, g.text) : std::string(g.text);
                sec.rows.push_back(std::move(title));
            }
            for (auto& r : rows) sec.rows.push_back(std::move(r));
        }
        all[place.key] = std::move(sec);
    }
    for (auto& [key, rows] : pool) {
        const auto home = kHome.find(key);
        const std::string to = home != kHome.end() ? home->second : std::string("console");
        for (auto& r : rows)
            if (r) {
                DebugLog::log("[settings] row not in the layout: %s / %s", key.c_str(), r->label.c_str());
                all[to].rows.push_back(std::move(*r));
            }
    }
    for (auto it = all.begin(); it != all.end();) {
        bool any = false;
        for (const auto& r : it->second.rows) any = any || !r.header;
        it = any ? std::next(it) : all.erase(it);
    }
    // Two sections with their own content (version 1.1).
    CardsSheet::Section pads{i18n.tr("cards.tile_controllers", "Controllers"), {}, "pad", nxui::Color(0.5f, 0.5f, 0.5f)};
    pads.panel.draw = [this](nxui::Renderer& r, const nxui::Rect& area, float a, bool focus) { drawPads(r, area, a, focus); };
    pads.panel.input = [this](nxui::Input& in) { return handlePadsInput(in); };
    pads.panel.busy = [this]() { return padsBusy(); };
    all["pads"] = std::move(pads);
    CardsSheet::Section updates{i18n.tr("cards.set_updates", "Updates"), {}, "arrows", nxui::Color(0.5f, 0.5f, 0.5f)};
    updates.panel.draw = [this](nxui::Renderer& r, const nxui::Rect& area, float a, bool focus) { drawUpdates(r, area, a, focus); };
    updates.panel.input = [this](nxui::Input& in) { return handleUpdatesInput(in); };
    all["updates"] = std::move(updates);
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
    arrangeSettings(all);
    // One fixed, tidy order (OmniLaunch-Mod), as a phone's settings.
    static const char* kKeys[] = {"home", "library", "look", "display", "lock", "music", "sound", "images", "connections",
                                  "pads", "console", "updates", "about"};
    auto& order = m_core.config().cards.settingsOrder;
    std::vector<std::string> fixed;
    for (const char* k : kKeys)
        if (all.count(k) && std::find(fixed.begin(), fixed.end(), std::string(k)) == fixed.end())
            fixed.push_back(k);
    order = fixed;
    std::vector<CardsSheet::Section> out;
    for (const auto& k : fixed)
        out.push_back(std::move(all[k])), out.back().key = k;
    return out;
}

// Above the sections (Ronda 73): the user of the icon at the top of HOME
// (the same pick as loadAvatar) and the console's name.
CardsSheet::Profile CardsHomeActivity::settingsProfile() {
    CardsSheet::Profile p;
    p.avatar = [this]() -> const nxui::Texture* { return m_avatar.get(); };
#ifdef SWITCHU_MENU
    // No strnlen: the Switch build is strict C++ and does not have it.
    auto fixed = [](const char* c, std::size_t n) {
        std::size_t l = 0;
        while (l < n && c[l]) ++l;
        return std::string(c, l);
    };
    AccountUid uids[8]{};
    s32 count = 0;
    if (R_FAILED(accountListAllUsers(uids, 8, &count)))
        count = 0;
    const int pick = m_core.config().cards.topUser;
    AccountUid uid{};
    if (pick >= 0 && pick < count)
        uid = uids[pick];
    if (!accountUidIsValid(&uid) && (R_FAILED(accountGetLastOpenedUser(&uid)) || !accountUidIsValid(&uid)) && count > 0)
        uid = uids[0];
    AccountProfile prof{};
    if (accountUidIsValid(&uid) && R_SUCCEEDED(accountGetProfile(&prof, uid))) {
        AccountProfileBase base{};
        if (R_SUCCEEDED(accountProfileGet(&prof, nullptr, &base)))
            p.name = fixed(base.nickname, sizeof(base.nickname));
        accountProfileClose(&prof);
    }
    SetSysDeviceNickName nick{};
    if (R_SUCCEEDED(setsysGetDeviceNickname(&nick)))
        p.console = fixed(nick.nickname, sizeof(nick.nickname));
#endif
    if (p.name.empty())
        p.name = "Prisma HOME";
    if (p.console.empty())
        p.console = "Nintendo Switch";
    return p;
}

void CardsHomeActivity::openSettingsSection(const char* key) {
    openSettingsAt(0, 0); // it also fills the order
    const auto& order = m_core.config().cards.settingsOrder;
    const auto it = std::find(order.begin(), order.end(), std::string(key));
    if (it != order.end())
        openSettingsAt(static_cast<int>(it - order.begin()), 0);
    m_sheet.enterContent();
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
