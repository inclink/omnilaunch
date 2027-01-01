// CardsHomeActivity, Settings. Each group of sections is built in its own
// CardsSettings*.cpp; here they are sorted and put in order.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "home/HomeCore.hpp"
#include "settings/SystemPrefs.hpp"
#include <nxui/Application.hpp>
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
    m_factsKnown = false; // something changed: read now
    m_factsJob.reset();
    const int s = m_sheet.section(), r = m_sheet.row();
    m_sheet.open(m_sheet.title(), settingsSections(), s, r);
}

std::string CardsHomeActivity::SettingsFacts::all() const {
    const auto n = [](auto v) { return std::to_string(v) + "|"; };
    return n(drive.count) + n(drive.free) + n(drive.module) + n(int(drive.needsFormat)) + n(int(drive.unreadable)) + drive.formatName + "|" +
           n(int(usb3)) + zone + "|" + utc;
}

CardsHomeActivity::SettingsFacts CardsHomeActivity::readSettingsFacts() {
    SettingsFacts f;
    f.drive = usbDrive();
    f.usb3 = usb3Enabled();
#ifdef SWITCHU_MENU
    f.zone = settings::system_prefs::currentTimezone();
    f.utc = settings::system_prefs::utcOffsetText(settings::system_prefs::currentUtcOffset());
#endif
    return f;
}

const CardsHomeActivity::SettingsFacts& CardsHomeActivity::settingsFacts() {
    if (!m_factsKnown) {
        m_facts = readSettingsFacts();
        m_factsKnown = true;
    }
    return m_facts;
}

void CardsHomeActivity::refreshSettingsFacts() {
    if (m_factsJob || !m_core.threadPool().acceptingTasks())
        return;
    auto job = std::make_shared<FactsJob>();
    try {
        (void)m_core.threadPool().submit([job]() {
            try { job->facts = readSettingsFacts(); } catch (...) {}
            job->done.store(true);
        });
        m_factsJob = std::move(job);
    } catch (...) {
        // Pool shutting down.
    }
}

void CardsHomeActivity::pollSettingsFacts() {
    if (!m_factsJob || !m_factsJob->done.load())
        return;
    const bool changed = m_factsKnown && m_factsJob->facts.all() != m_facts.all();
    m_facts = std::move(m_factsJob->facts);
    m_factsKnown = true;
    m_factsJob.reset();
    // Settings itself on screen, not a sheet opened from it.
    if (changed && m_sheet.isSettings() && !m_sheet.isClosing()) {
        const int s = m_sheet.section(), r = m_sheet.row();
        m_sheet.open(m_sheet.title(), settingsSections(), s, r);
    }
}

// Settings, sorted: twelve places (settingsPlaces), each with a few pages of a few
// rows, shown one after another (settingsSections). Every add*Settings builds its rows where it likes; here they are
// taken by their section and label and laid out from one table (kLayout). A
// row the table does not name is never lost: it goes to the end of the page
// its own section maps to.
void CardsHomeActivity::arrangeSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    using Row = CardsSheet::Row;
    // Lock screen: when it shows, the PIN and how it looks.
    {
        all["lock"] = CardsSheet::Section{};
        auto& rows = all["lock"].rows;
        Row boot;
        // 5.7: the start animation, the lock screen or the HOME. With a PIN, always the lock screen.
        boot.label = i18n.tr("cards.set_lock_boot", "When turning on");
        boot.detail = i18n.tr("cards.set_lock_boot_desc", "With a PIN, always the lock screen");
        boot.value = [this]() {
            auto& t = nxui::I18n::instance();
            const auto& c = m_core.config().cards;
            return !m_lock.pinActive() && c.bootIntro ? t.tr("cards.boot_intro", "Start animation")
                 : m_lock.pinActive() || c.lockBoot   ? t.tr("cards.wake_lock", "Lock screen")
                                                      : t.tr("cards.boot_home", "HOME menu");
        };
        boot.onChange = [this](int dir) {
            if (m_lock.pinActive())
                return;
            auto& c = m_core.config().cards;
            const int now = c.bootIntro ? 0 : c.lockBoot ? 1 : 2, next = (now + (dir < 0 ? 2 : 1)) % 3;
            c.bootIntro = next == 0;
            if (next != 0) c.lockBoot = next == 1;
            saveConfig("cards start-up");
        };
        rows.push_back(std::move(boot));
        Row see;
        see.label = i18n.tr("cards.boot_see", "See the start animation");
        see.detail = i18n.tr("cards.boot_see_desc", "Its sound goes in Prisma HOME/Sonidos/Encendido");
        see.onA = [this]() {
            leaveSheetHome();
            startIntro();
        };
        rows.push_back(std::move(see));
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
    // A page: the place it is in (kPlaces) and its rows, the most used first.
    // Eight fit without moving the list; more than that asks for another page.
    struct Page {
        const char* key;
        int place;
        const char* titleKey;
        const char* title;
        std::vector<Pick> rows;
    };
    static const std::vector<Page> kLayout = {
        {"profile", 0, "cards.profile", "Profile", {
            {"home", "cards.profile_picture", "Profile picture"}}},
        {"home", 0, "cards.grp_games", "Games", {
            {"home", "cards.ask_user", "Ask who's playing"},
            {"home", "cards.sort_library", "Game library order"},
            {"home", "cards.set_reset_order", "Reset my order"},
            {"home", "cards.set_hb_close", "Close homebrew when going back to HOME"},
            {"home", "cards.set_scan", "Look for new software"}}},
        {"tabs", 0, "cards.set_tabs", "Tabs", {
            {"tabs", "*", ""}}},
        {"backgrounds", 1, "cards.grp_backgrounds", "Backgrounds", {
            {"look", "cards.set_wallpaper", "Background"},
            {"look", "cards.ps3_shape", "Waves: shape"},
            {"look", "cards.ps3_colour", "Waves: colour"},
            {"look", "cards.ps3_flakes", "Waves: sparkles"},
            {"look", "cards.set_darken", "Darken the game backgrounds"},
            {"look", "cards.set_bg_motion", "Motion of the game backgrounds"}}},
        {"images", 1, "cards.pg_images", "Game pictures", {
            {"images", "cards.art_card_pictures", "Card pictures"},
            {"images", "cards.art_title_pictures", "Title logos"},
            {"images", "cards.art_save_all", "Save all pictures now"},
            {"images", "cards.art_download_again", "Download all pictures again"},
            {"images", "cards.art_sgdb_key", "SteamGridDB API key"},
            {"images", "settings.steamgriddb.language", "Search language"}}},
        {"display", 2, "cards.grp_tv", "TV", {
            {"console", "settings.audio.tv_resolution", "TV Resolution"},
            {"console", "cards.tv_size", "Screen size"},
            {"console", "cards.tv_sound", "TV sound"},
            {"console", "cards.tv_cec", "Match TV power state"},
            {"console", "settings.omnilaunch.docked_1080p", "1080p on the TV"},
            {"console", "settings.audio.hdmi_rgb_range", "RGB range"},
            {"console", "cards.tv_burn_in", "Screen burn-in reduction"}}},
        {"battery", 2, "cards.pg_handheld", "Handheld and battery", {
            {"console", "cards.set_auto_brightness", "Automatic brightness"},
            {"look", "cards.set_batt_number", "Battery percentage"},
            {"look", "cards.set_batt_color", "Battery colour while charging"}}},
        {"lock", 2, "cards.pg_lock", "Lock", {
            {"lock", "cards.set_pin", "PIN"},
            {"lock", "cards.set_pin_change", "Change PIN"},
            {"lock", "cards.set_lock_boot", "When turning on"},
            {"lock", "cards.boot_see", "See the start animation"},
            {"lock", "cards.set_wake_game", "Waking with a game open"},
            {"look", "cards.set_lock_bg", "Lock screen background"},
            {"look", "cards.set_lock_dim", "Darken the lock screen"}}},
        {"sound", 3, "cards.pg_volume", "Volume", {
            {"sound", "cards.set_music_volume", "Menu music volume"},
            {"sound", "cards.mute_menu_music", "Mute menu music"},
            {"sound", "cards.set_sounds", "Sounds"}}},
        {"music", 3, "cards.set_menu_music", "Menu music", {
            {"sound", "cards.set_menu_music", "Menu music"},
            {"sound", "cards.set_shuffle", "Shuffle"}}},
        {"visualizer", 3, "cards.grp_visualizer", "Visualizer", {
            {"look", "cards.set_music_bg", "Player background"},
            {"home", "cards.set_music_screen", "Music screen"},
            {"look", "cards.set_wave", "Music wave"},
            {"look", "cards.set_wave_style", "Wave style"},
            {"look", "cards.set_wave_color", "Wave colour"},
            {"look", "cards.set_wave_opacity", "Wave opacity"}}},
        {"notices", 4, "cards.set_notices", "Notifications", {
            {"sound", "cards.set_notice_from", "How notices come in"},
            {"sound", "cards.set_notice_sound", "Notice sound"},
            {"sound", "cards.set_notice_file", "Try the sound"},
            {"sound", "cards.set_rumble", "Vibrate for notices"},
            {"sound", "cards.set_notice_led", "HOME button light for notices"}}},
        {"connections", 5, nullptr, "Wi-Fi", {
            {"internet", nullptr, "Wi-Fi"},
            {"internet", "cards.net_ip", "IP address"},
            {"internet", "cards.net_check", "Check connection"},
            {"internet", "cards.speed_test", "Speed test"},
            {"internet", "cards.internet_settings", "Open console network settings"}}},
        {"bluetooth", 6, nullptr, "Bluetooth", {
            {"bluetooth", "*", ""}}},
        {"devices", 7, "cards.pg_devices", "Other devices", {
            {"internet", "cards.friends_title", "Friends"},
            {"internet", nullptr, "LocalSend"},
            {"console", "cards.set_usb_mode", "When connected to a computer"},
            {"internet", "cards.nfc_row", "amiibo"}}},
        {"console", 10, "cards.grp_language_time", "Language and time", {
            {"console", "cards.set_language", "Language"},
            {"look", "cards.set_clock24", "24-hour clock"},
            {"console", "cards.set_auto_time", "Set the time automatically"},
            {"console", "settings.system.manual_time", "Set Date and Time"},
            {"console", "settings.system.timezone", "Timezone"}}},
        {"charge", 10, "cards.batt_title", "Battery", {
            {"battery", "*", ""}}},
        {"power", 10, "cards.grp_power", "Power", {
            {"console", "cards.set_sleep_handheld", "Sleep in handheld mode"},
            {"console", "cards.set_sleep_tv", "Sleep on TV"}}},
        {"games", 10, "cards.pg_cart_usb", "Game cards and USB", {
            {"home", "cards.set_install_target", "Install game cards on"},
            {"console", "cards.usbmod", "USB module"},
            {"console", "cards.usb3", "USB 3.0"}}},
        {"help", 10, "cards.set_help", "Help", {
            {"console", "cards.guide", "Guide"},
            {"console", "cards.check", "Check the console"},
            {"console", "cards.page_ps_vita", "PS Vita"},
            {"console", "cards.hek_row", "Start straight in Prisma HOME"},
            {"console", "cards.report", "Save report"}}},
        {"about", 10, "cards.set_about", "About", {
            {"about", "*", ""}}}};
    // Where a row the table does not name goes: a page of its own kind.
    static const std::map<std::string, std::string> kHome = {
        {"tabs", "tabs"}, {"home", "home"}, {"look", "backgrounds"}, {"lock", "lock"}, {"sound", "sound"},
        {"images", "images"}, {"internet", "connections"}, {"bluetooth", "bluetooth"}, {"console", "console"},
        {"about", "about"}};

    // Shortcuts to Internet and Controllers in Console repeated whole sections.
    auto dropRow = [&](const char* from, const std::string& label) {
        auto it = all.find(from);
        if (it == all.end()) return;
        auto& rows = it->second.rows;
        rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row& r) { return r.label == label; }), rows.end());
    };
    dropRow("console", i18n.tr("cards.tile_internet", "Internet"));
    dropRow("images", i18n.tr("cards.art_selected", "Images for the selected card")); // in the game's + menu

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
    for (const auto& page : kLayout) {
        CardsSheet::Section sec{page.titleKey ? i18n.tr(page.titleKey, page.title) : std::string(page.title), {}, "dots", nxui::Color(0.5f, 0.5f, 0.5f)};
        sec.category = page.place;
        for (const auto& p : page.rows) take(p, sec.rows);
        all[page.key] = std::move(sec);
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
        it = !it->second.rows.empty() ? std::next(it) : all.erase(it);
    }
    // The pages with their own content.
    all["pads"] = padsSection();
    all["pads"].category = 8;
    all["buttons"] = remapSection();
    all["buttons"].category = 8;
    CardsSheet::Section updates{i18n.tr("cards.set_updates", "Updates"), {}, "update", nxui::Color(0.5f, 0.5f, 0.5f)};
    updates.panel.draw = [this](nxui::Renderer& r, const nxui::Rect& area, float a, bool focus) { drawUpdates(r, area, a, focus); };
    updates.panel.input = [this](nxui::Input& in) { return handleUpdatesInput(in); };
    updates.category = 11;
    all["updates"] = std::move(updates);
#ifdef SWITCHU_MENU
    CardsSheet::Section storage{i18n.tr("cards.grp_storage", "Storage"), {}, "drive", nxui::Color(0.5f, 0.5f, 0.5f)}; // 4.5: at once, not behind a row
    storage.panel.draw = [this](nxui::Renderer& r, const nxui::Rect& area, float a, bool focus) { drawStorage(r, area, a, focus); };
    storage.panel.input = [this](nxui::Input& in) { return handleStorageInput(in); };
    storage.category = 9;
    all["storage"] = std::move(storage);
#endif
}

std::vector<CardsSheet::Section> CardsHomeActivity::settingsSections() {
    SettingsMap all;
    // Opening Settings takes two frames, and the report did not say on what:
    // now it does, for the groups that take 3 ms or more (3.4.1).
    std::string slow;
    auto last = std::chrono::steady_clock::now();
    const auto took = [&](const char* group) {
        const auto now = std::chrono::steady_clock::now();
        const int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count());
        if (ms >= 3) slow += std::string(" ") + group + "=" + std::to_string(ms);
        last = now;
    };
    addTabsSettings(all);      took("tabs");
    addHomeSettings(all);      took("home");
    addLookSettings(all);      took("look");
    addSoundSettings(all);     took("sound");
    addConsoleSettings(all);   took("console");
    addAboutSettings(all);     took("about");
    addInternetSettings(all);  took("internet");
    addBluetoothSettings(all); took("bluetooth");
#ifdef SWITCHU_MENU
    addBatterySettings(all);   took("battery");
#endif
    addImagesSettings(all);    took("images");
    if (!slow.empty()) DebugLog::log("[settings] ms:%s", slow.c_str());
    arrangeSettings(all);
    // One fixed, tidy order (OmniLaunch-Mod), as a phone's settings.
    static const char* kKeys[] = {"profile", "home", "tabs", "backgrounds", "images", "display", "battery", "lock", "sound", "music",
                                  "visualizer", "notices", "connections", "bluetooth", "devices", "pads", "buttons", "storage",
                                  "console", "charge", "power", "games", "help", "about", "updates"};
    // One list for each place (2.3): its pages one after another, each under
    // its title. What has its own content stays apart.
    std::vector<CardsSheet::Section> out;
    for (const char* k : kKeys) {
        const auto it = all.find(k);
        if (it == all.end()) continue;
        CardsSheet::Section& page = it->second;
        const bool joins = !out.empty() && out.back().category == page.category && !page.panel.draw && !out.back().panel.draw;
        if (!joins) {
            out.push_back(std::move(page));
            out.back().key = k;
            continue;
        }
        auto& rows = out.back().rows;
        const auto title = [](const std::string& text) {
            CardsSheet::Row r;
            r.label = text;
            r.header = true;
            r.enabled = false;
            return r;
        };
        if (!rows.empty() && !rows.front().header)
            rows.insert(rows.begin(), title(out.back().title));
        rows.push_back(title(page.title));
        std::move(page.rows.begin(), page.rows.end(), std::back_inserter(rows));
    }
    return out;
}

// The places on the left, in the order of Page::place.
std::vector<CardsSheet::Category> CardsHomeActivity::settingsPlaces() {
    auto& t = nxui::I18n::instance();
    return {{t.tr("cards.set_home", "Home"), "home"},
            {t.tr("cards.set_look", "Appearance"), "palette"},
            {t.tr("cards.set_display", "Screen"), "monitor"},
            {t.tr("cards.set_sound", "Sound"), "speaker"},
            {t.tr("cards.set_notices", "Notifications"), "bell"},
            {"Wi-Fi", "wifi"},
            {"Bluetooth", "bluetooth"},
            {t.tr("cards.set_connections", "Connections"), "link"},
            {t.tr("cards.tile_controllers", "Controllers"), "pad"},
            {t.tr("cards.grp_storage", "Storage"), "drive"},
            {t.tr("cards.set_system", "System"), "gear"},
            {t.tr("cards.set_updates", "Updates"), "update"}};
}

// For the profile row and playing online: the user of the icon at the top of HOME
// (the same pick as loadAvatar) and the console's name.
CardsSheet::Profile CardsHomeActivity::settingsProfile() {
    if (!m_who.name.empty() && m_time - m_whoAt < 1.f)
        return m_who; // asked more than once in the same moment (4.9)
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
    m_who = p;
    m_whoAt = m_time;
    return p;
}

void CardsHomeActivity::openSettingsSection(const char* key) {
    openSettingsAt(0, 0);
    if (const int at = m_sheet.find(key); at >= 0)
        openSettingsAt(at, 0);
    m_sheet.enterPage();
}

// The first time after a game Settings had everything to do at once: its rows
// asked of the console and every word drawn for the first time. With HOME still
// and nobody touching it, that is done ahead, a little in each frame (2.9).
void CardsHomeActivity::warmSettings() {
    if (m_warmAt == -2 || m_sheet.isOpen())
        return;
    if (m_time < 1.2f || leaveSplashActive() || m_lock.isLocked() || m_launching || m_leaving || m_libraryOpen || overlayActive() ||
        m_catalog.loading() || m_time - m_touchedAt < 0.4f || m_pageIn < 1.f)
        return;
    auto& tr = nxui::I18n::instance();
    if (m_warmAt == -1) {
        if (!m_factsKnown) { // first what it asks of the card, then its rows
            refreshSettingsFacts();
            if (m_factsJob) return;
        }
        auto *title = &m_chrome.titleFont(), *label = &m_chrome.labelFont(), *small = &m_chrome.smallFont();
        m_warmTexts.emplace_back(title, tr.tr("sidebar.settings", "Settings"));
        for (const auto& place : settingsPlaces())
            m_warmTexts.emplace_back(label, place.title);
        const auto sections = settingsSections();
        if (!sections.empty())
            for (std::size_t i = 0; i < sections.front().rows.size() && i < 12; ++i) {
                const auto& row = sections.front().rows[i];
                m_warmTexts.emplace_back(row.header ? small : label, row.label);
                if (row.value && !row.toggle)
                    m_warmTexts.emplace_back(small, row.value());
            }
        // Its icons: reading each one from the card stops a whole frame.
        auto icons = std::make_shared<WarmIcons>();
        const auto add = [&](const std::string& name) {
            const bool known = std::any_of(icons->files.begin(), icons->files.end(), [&](const auto& f) { return f.first == name; });
            if (!name.empty() && !known) icons->files.emplace_back(name, m_chrome.iconFile(name));
        };
        for (const auto& place : settingsPlaces())
            add(place.icon);
        if (!sections.empty())
            for (std::size_t i = 0; i < sections.front().rows.size() && i < 12; ++i) {
                add(sections.front().rows[i].pictureIcon);
                if (sections.front().rows[i].valueIcon) add(sections.front().rows[i].valueIcon());
            }
        try {
            m_core.threadPool().submit([icons]() {
                try {
                    for (const auto& f : icons->files)
                        icons->images.push_back(nxui::Texture::decodeFile(f.second, 0));
                } catch (...) { // the rest load when they are drawn
                }
                icons->done.store(true);
            });
            m_warmIcons = icons;
        } catch (...) {
            // Pool shutting down.
        }
        m_warmAt = 0;
        return;
    }
    if (m_warmIcons && m_warmIcons->done.load()) { // two a frame: they only go to the GPU
        for (int i = 0; i < 2 && m_warmIconAt < m_warmIcons->images.size(); ++i, ++m_warmIconAt)
            m_chrome.adoptIcon(m_warmIcons->files[m_warmIconAt].first, m_warmIcons->images[m_warmIconAt]);
        if (m_warmIconAt >= m_warmIcons->images.size())
            m_warmIcons.reset();
        return;
    }
    if (m_warmAt >= static_cast<int>(m_warmTexts.size())) {
        if (m_warmIcons)
            return; // still reading them
        m_warmAt = -2;
        m_warmTexts.clear();
        return;
    }
    const auto& [font, text] = m_warmTexts[static_cast<std::size_t>(m_warmAt++)];
    if (!text.empty() && !font->cached(text))
        font->draw(app().renderer(), text, {-4000.f, 0.f}, nxui::Color(1.f, 1.f, 1.f, 0.f)); // off the screen: only kept
}

void CardsHomeActivity::openSettingsSheet() {
    m_audio.playSfx(Sfx::ModalShow);
    openSettingsAt(0, 0);
}

} // namespace cards
