// CardsHomeActivity, Settings: console, about, Internet, controllers and updates.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "bluetooth/BluetoothManager.hpp"
#include "home/HomeCore.hpp"
#include "settings/SystemPrefs.hpp"
#include "usb/Mtp.hpp"
#ifdef SWITCHU_MENU
#include "smi_commands.hpp"
#endif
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

void CardsHomeActivity::addConsoleSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    auto reopen = [this]() { reopenSettings(); };
    using Row = CardsSheet::Row;
    // Console: the system pages that own network and controllers.
    CardsSheet::Section s{i18n.tr("cards.set_console", "Console"), {}, "power", nxui::Color(0.39f, 0.45f, 0.55f)};
    Row net;
    net.label = i18n.tr("cards.tile_internet", "Internet");
    net.opens = true; // Ronda 73: drawn with ›
    net.onA = [this]() { openWifi(true); }; // over Settings, which stays behind
    s.rows.push_back(std::move(net));
    Row pads;
    pads.label = i18n.tr("cards.tile_controllers", "Controllers");
    pads.opens = true; // Ronda 73: drawn with ›
    pads.onA = [this]() { openPads(true); };
    s.rows.push_back(std::move(pads));
    Row padTest;
    padTest.label = i18n.tr("settings.controllers.test", "Test Input Devices");
    padTest.detail = i18n.tr("settings.controllers.test_desc", "Test joysticks, buttons, and the touch screen.");
    padTest.opens = true; // Ronda 73: drawn with ›
    padTest.onA = [this]() { openPadTest(); };
    s.rows.push_back(std::move(padTest));
#ifdef SWITCHU_MENU
    Row vibration;
    vibration.label = i18n.tr("settings.controllers.vibration", "Vibration");
    vibration.value = []() {
        return std::to_string(static_cast<int>(std::lround(settings::system_prefs::vibrationVolume() * 100.f))) + "%";
    };
    vibration.progress = []() { return settings::system_prefs::vibrationVolume(); };
    vibration.onChange = [](int d) {
        const bool ok = settings::system_prefs::setVibrationVolume(settings::system_prefs::vibrationVolume() + 0.1f * static_cast<float>(d));
        DebugLog::log("[settings] vibration -> %.2f ok=%d", settings::system_prefs::vibrationVolume(), ok ? 1 : 0);
    };
    s.rows.push_back(std::move(vibration));
    Row tvRes;
    tvRes.label = i18n.tr("settings.audio.tv_resolution", "TV Resolution");
    tvRes.detail = i18n.tr("settings.audio.tv_resolution_desc", "Adjust HDMI resolution. Auto uses recommended value.");
    tvRes.value = []() {
        auto& t = nxui::I18n::instance();
        switch (settings::system_prefs::tvResolution()) {
        case 1: return t.tr("settings.audio.res_1080p", "1080p");
        case 2: return t.tr("settings.audio.res_720p", "720p");
        case 3: return t.tr("settings.audio.res_480p", "480p");
        default: return t.tr("common.auto", "Auto");
        }
    };
    tvRes.onChange = [](int d) {
        const int n = settings::system_prefs::kTvResolutionCount;
        const int next = (settings::system_prefs::tvResolution() + d + n) % n;
        settings::system_prefs::setTvResolution(next);
        DebugLog::log("[settings] tv resolution -> %d", settings::system_prefs::tvResolution());
    };
    s.rows.push_back(std::move(tvRes));
    Row native;
    native.label = i18n.tr("settings.omnilaunch.docked_1080p", "1080p on the TV");
    native.detail = i18n.tr("settings.omnilaunch.docked_1080p_desc",
        "Docked, HOME is drawn at 1920x1080. Sharper, uses more memory. Applies the next time HOME starts.");
    native.toggle = []() { return settings::system_prefs::dockedNativeRender(); };
    native.onChange = [](int) {
        settings::system_prefs::setDockedNativeRender(!settings::system_prefs::dockedNativeRender());
    };
    s.rows.push_back(std::move(native));
#endif
    // OmniLaunch-Mod: what a USB cable to a computer does. Ask (default)
    // shows a prompt on connection; Always shares the SD card at once;
    // Never only charges.
    Row mtp;
    mtp.label = i18n.tr("cards.set_usb_mode", "When connected to a computer");
    mtp.detail = i18n.tr("cards.set_usb_mode_desc", "Access to the micro SD card over USB (MTP)");
    mtp.value = [this]() {
        auto& t = nxui::I18n::instance();
        const int m = m_core.config().usbMode;
        std::string v = m == 1 ? t.tr("cards.usb_always", "Always share")
                      : m == 2 ? t.tr("cards.usb_never", "Only charge")
                               : t.tr("cards.usb_ask", "Ask");
        if (switchu::usb::mtpConnected())
            v += "  \u00B7  " + t.tr("cards.set_mtp_on", "Connected");
        return v;
    };
    mtp.onChange = [this](int d) {
        auto& c = m_core.config();
        c.usbMode = (c.usbMode + d + 3) % 3;
        c.mtpEnabled = c.usbMode != 2;
        if (c.usbMode == 1)
            switchu::usb::mtpStart();
        else if (c.usbMode == 2)
            switchu::usb::mtpStop();
        saveConfig("cards usb mode");
    };
    s.rows.push_back(std::move(mtp));
    const UsbDrive drive = usbDrive();
    {
        // Ronda 74: space, format and the rest in a screen of its own.
        Row storage;
        storage.label = i18n.tr("cards.usb_storage", "External storage");
        storage.opens = true;
        std::string v = i18n.tr("cards.usb_storage_none", "Not connected");
        if (drive.count > 0) {
            char free[48];
            std::snprintf(free, sizeof(free), "%.1f GB ", static_cast<double>(drive.free) / (1024.0 * 1024.0 * 1024.0));
            v = free + i18n.tr("cards.install_free", "free");
        } else if (drive.needsFormat) {
            v = drive.unreadable ? i18n.tr("cards.usb_storage_unreadable", "Cannot be read") : std::string("FAT32");
        }
        storage.value = [v]() { return v; };
        storage.onA = [this]() { openScreen(SubScreenKind::Storage, true); };
        s.rows.push_back(std::move(storage));
    }
    if (drive.count > 0) {
        Row eject;
        eject.label = i18n.tr("cards.usb_eject", "Eject external storage");
        eject.detail = i18n.tr("cards.usb_eject_desc", "Before unplugging it");
        char free[48];
        std::snprintf(free, sizeof(free), "%.1f GB ", static_cast<double>(drive.free) / (1024.0 * 1024.0 * 1024.0));
        eject.value = [text = free + i18n.tr("cards.install_free", "free")]() { return text; };
        eject.onA = [this]() {
            m_sheet.close();
            ejectUsb();
        };
        s.rows.push_back(std::move(eject));
    }
    if (drive.needsFormat) {
        Row format;
        format.label = i18n.tr("cards.usb_format", "Format external storage");
        format.detail = drive.unreadable ? i18n.tr("cards.usb_format_desc_unreadable", "Cannot be read. All contents will be deleted")
                                         : i18n.tr("cards.usb_format_desc_fat32", "FAT32. All contents will be deleted");
        format.value = [name = drive.formatName]() { return name; };
        format.onA = [this]() {
            m_sheet.close();
            askFormatUsb();
        };
        s.rows.push_back(std::move(format));
    }
    checkUsbModule();
    Row module;
    module.label = i18n.tr("cards.usbmod", "USB module");
    module.detail = i18n.tr("cards.usbmod_desc", "Games from external storage");
    module.value = [this]() { return usbModuleText(); };
    module.onA = [this]() {
        m_sheet.close();
        askUsbModule();
    };
    s.rows.push_back(std::move(module));
    if (drive.module < 2) {
        // Said, not hidden: what is missing and where it comes from.
        for (const bool format : {true, false}) {
            if (!format && usb3Enabled())
                continue;
            Row missing;
            missing.label = format ? i18n.tr("cards.usb_format", "Format external storage") : i18n.tr("cards.usb3", "USB 3.0");
            missing.detail = i18n.tr("cards.usbmod_needed", "Requires the new USB module");
            missing.onA = [this]() {
                m_sheet.close();
                askUsbModule();
            };
            s.rows.push_back(std::move(missing));
        }
    }
    if (const bool usb3 = usb3Enabled(); usb3 || drive.module >= 2) {
        Row fast;
        fast.label = i18n.tr("cards.usb3", "USB 3.0");
        fast.detail = i18n.tr("cards.usb3_desc", "Faster in the dock. Applies after a restart");
        fast.toggle = [usb3]() { return usb3; };
        fast.onChange = [this](int) {
            m_sheet.close();
            askUsb3();
        };
        s.rows.push_back(std::move(fast));
    }
    Row lang;
    lang.label = i18n.tr("cards.set_language", "Language");
    lang.detail = i18n.tr("cards.set_language_desc2", "OmniLaunch language");
    lang.value = [this]() {
        auto& t = nxui::I18n::instance();
        const std::string& tag = m_core.config().uiLanguageOverride;
        if (tag.empty() || tag == "auto")
            return t.tr("common.auto", "Auto") + " (" + t.activeLanguageTag() + ")";
        return t.tr("languages." + tag, tag);
    };
    lang.onChange = [this, reopen](int dir) {
        const std::vector<std::string> tags = nxui::I18n::supportedLanguageTags();
        if (tags.empty())
            return;
        auto& c = m_core.config();
        auto it = std::find(tags.begin(), tags.end(), c.uiLanguageOverride.empty() ? "auto" : c.uiLanguageOverride);
        int idx = it == tags.end() ? 0 : static_cast<int>(it - tags.begin());
        const int n = static_cast<int>(tags.size());
        idx = ((idx + (dir < 0 ? -1 : 1)) % n + n) % n;
        c.uiLanguageOverride = tags[static_cast<std::size_t>(idx)];
        auto& i18n = nxui::I18n::instance();
        if (c.uiLanguageOverride == "auto")
            i18n.setLanguageAuto();
        else
            i18n.setLanguage(c.uiLanguageOverride);
        m_core.audioServices().configureAccessibility(c, i18n.activeLanguageTag());
        saveConfig("cards language");
        reopen(); // every label of the sheet in the new language
    };
    s.rows.push_back(std::move(lang));
#ifdef SWITCHU_MENU
    // HomeNX: clock, sleep timers and auto-brightness live in Console too.
    Row autoTime;
    autoTime.label = i18n.tr("cards.set_auto_time", "Set the time automatically");
    autoTime.detail = i18n.tr("cards.set_auto_time_desc", "From the internet");
    autoTime.toggle = []() {
        bool on = false;
        return R_SUCCEEDED(setsysIsUserSystemClockAutomaticCorrectionEnabled(&on)) && on;
    };
    autoTime.onChange = [this](int) {
        bool on = false;
        setsysIsUserSystemClockAutomaticCorrectionEnabled(&on);
        const Result rc = switchu::menu::smi_cmd::setInternetTimeSync(!on);
        DebugLog::log("[settings] auto time -> %d rc=0x%X", on ? 0 : 1, rc);
        if (R_FAILED(rc))
            showToast(nxui::I18n::instance().tr("settings.system.time_change_failed",
                                                "The date and time setting could not be changed."));
    };
    s.rows.push_back(std::move(autoTime));
    Row dateTime;
    dateTime.label = i18n.tr("settings.system.manual_time", "Set Date and Time");
    dateTime.detail = i18n.tr("settings.system.manual_time_desc",
                              "Available when Internet clock synchronization is disabled.");
    dateTime.opens = true; // Ronda 73: drawn with ›
    dateTime.onA = [this]() { openDateTimeEditor(); };
    s.rows.push_back(std::move(dateTime));
    Row zone;
    zone.label = i18n.tr("settings.system.timezone", "Timezone");
    const std::string zoneName = settings::system_prefs::currentTimezone();
    zone.value = [zoneName]() {
        return zoneName;
    };
    zone.opens = true; // Ronda 73: drawn with ›
    zone.onA = [this]() { openTimezonePicker(std::string()); };
    s.rows.push_back(std::move(zone));
    for (const bool docked : {false, true}) {
        Row r;
        r.label = docked ? i18n.tr("cards.set_sleep_tv", "Sleep on TV")
                         : i18n.tr("cards.set_sleep_handheld", "Sleep in handheld mode");
        r.detail = i18n.tr("cards.set_sleep_desc", "Time without activity");
        r.value = [docked]() {
            auto& t = nxui::I18n::instance();
            static const char* kHand[][2] = {{"settings.sleep.1min", "1 min"}, {"settings.sleep.3min", "3 min"},
                                             {"settings.sleep.5min", "5 min"}, {"settings.sleep.10min", "10 min"},
                                             {"settings.sleep.30min", "30 min"}, {"settings.sleep.never", "Never"}};
            static const char* kDock[][2] = {{"settings.sleep.1h", "1 hour"}, {"settings.sleep.2h", "2 hours"},
                                             {"settings.sleep.3h", "3 hours"}, {"settings.sleep.6h", "6 hours"},
                                             {"settings.sleep.12h", "12 hours"}, {"settings.sleep.never", "Never"}};
            SetSysSleepSettings st{};
            if (R_FAILED(setsysGetSleepSettings(&st))) return std::string("-");
            const int v = std::clamp(static_cast<int>(docked ? st.console_sleep_plan : st.handheld_sleep_plan), 0, 5);
            const auto& e = docked ? kDock[v] : kHand[v];
            return t.tr(e[0], e[1]);
        };
        r.onChange = [docked](int d) {
            SetSysSleepSettings st{};
            if (R_FAILED(setsysGetSleepSettings(&st))) return;
            auto& plan = docked ? st.console_sleep_plan : st.handheld_sleep_plan;
            plan = static_cast<decltype(st.console_sleep_plan)>((static_cast<int>(plan) + d + 6) % 6);
            const Result rc = setsysSetSleepSettings(&st);
            DebugLog::log("[settings] sleep %s -> %d rc=0x%X", docked ? "tv" : "handheld", static_cast<int>(plan), rc);
        };
        s.rows.push_back(std::move(r));
    }
    Row bright;
    bright.label = i18n.tr("cards.set_auto_brightness", "Automatic brightness");
    bright.detail = i18n.tr("cards.set_auto_brightness_desc", "In handheld mode");
    bright.toggle = []() {
        bool on = false;
        return R_SUCCEEDED(lblIsAutoBrightnessControlEnabled(&on)) && on;
    };
    bright.onChange = [](int) {
        bool on = false;
        lblIsAutoBrightnessControlEnabled(&on);
        const Result rc = on ? lblDisableAutoBrightnessControl() : lblEnableAutoBrightnessControl();
        const Result saveRc = lblSaveCurrentSetting();
        bool now = false;
        lblIsAutoBrightnessControlEnabled(&now);
        DebugLog::log("[settings] auto brightness -> %d rc=0x%X save=0x%X", now ? 1 : 0, rc, saveRc);
    };
    s.rows.push_back(std::move(bright));
#endif
    all["console"] = std::move(s);
}

void CardsHomeActivity::addAboutSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    using Row = CardsSheet::Row;
    // About, with the section order (C-UI-14).
    CardsSheet::Section s{i18n.tr("cards.set_about", "About"), {}, "dots", nxui::Color(0.58f, 0.64f, 0.72f)};
    Row ver;
    // OmniLaunch-Mod: the mod has its own name; the project it comes from
    // (and its licence) stay credited under it.
    ver.label = "Prisma HOME";
    ver.value = []() { return std::string(SWITCHU_VERSION); };
    ver.detail = i18n.tr("cards.about_based", "Based on OmniLaunch (GPL-3.0)");
    ver.enabled = false;
    s.rows.push_back(std::move(ver));
    Row games;
    games.label = i18n.tr("cards.set_installed", "Installed software");
    games.value = [this]() { return std::to_string(m_catalog.installedCount()); };
    games.enabled = false;
    s.rows.push_back(std::move(games));
#ifdef SWITCHU_MENU
    std::string fwText = "-", amsText = "-";
    {
        SetSysFirmwareVersion fw{};
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw)))
            fwText = fw.display_version;
        u64 cfg = 0;
        if (R_SUCCEEDED(splGetConfig(static_cast<SplConfigItem>(65000), &cfg))) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%u.%u.%u", static_cast<unsigned>((cfg >> 56) & 0xFF),
                          static_cast<unsigned>((cfg >> 48) & 0xFF), static_cast<unsigned>((cfg >> 40) & 0xFF));
            amsText = buf;
        }
    }
    Row fwRow;
    fwRow.label = i18n.tr("cards.set_system_version", "System version");
    fwRow.value = [fwText]() { return fwText; };
    fwRow.enabled = false;
    s.rows.push_back(std::move(fwRow));
    Row amsRow;
    amsRow.label = "Atmosphere";
    amsRow.value = [amsText]() { return amsText; };
    amsRow.enabled = false;
    s.rows.push_back(std::move(amsRow));
#endif
    Row freeSd;
    freeSd.label = i18n.tr("cards.set_free_sd", "Free on the SD card");
    std::string freeText = "-";
    {
        // Read once per sheet build: the value lambda runs every frame.
        struct statvfs st{};
        if (statvfs("sdmc:/", &st) == 0) {
            char buf[24];
            std::snprintf(buf, sizeof(buf), "%.1f GB",
                          static_cast<double>(st.f_bavail) * static_cast<double>(st.f_frsize) / 1e9);
            freeText = buf;
        }
    }
    freeSd.value = [freeText]() { return freeText; };
    freeSd.valueIcon = []() { return std::string("microsd_small"); };
    freeSd.enabled = false;
    s.rows.push_back(std::move(freeSd));
    all["about"] = std::move(s);
}

void CardsHomeActivity::addInternetSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    using Row = CardsSheet::Row;
    CardsSheet::Section s{i18n.tr("cards.tile_internet", "Internet"), {}, "wifi", nxui::Color(0.08f, 0.72f, 0.65f)};
#ifdef SWITCHU_MENU
    std::string ssid, ipText;
    if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
        u32 ip = 0;
        if (R_SUCCEEDED(nifmGetCurrentIpAddress(&ip)) && ip != 0) {
            char buf[24];
            std::snprintf(buf, sizeof(buf), "%u.%u.%u.%u", ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF,
                          (ip >> 24) & 0xFF);
            ipText = buf;
        }
        NifmNetworkProfileData prof{};
        if (R_SUCCEEDED(nifmGetCurrentNetworkProfile(&prof))) {
            char s32[33]{};
            std::memcpy(s32, prof.wireless_setting_data.ssid, 32);
            ssid = s32;
        }
        nifmExit();
    }
    Row network;
    network.label = i18n.tr("cards.net_network", "Network");
    network.value = [ssid]() {
        return ssid.empty() ? nxui::I18n::instance().tr("cards.net_none", "None") : ssid;
    };
    network.detail = i18n.tr("cards.net_network_desc", "Find and choose a network");
    network.opens = true; // Ronda 73: drawn with ›
    network.onA = [this]() { openWifi(true); };
    s.rows.push_back(std::move(network));
    Row ipRow;
    ipRow.label = i18n.tr("cards.net_ip", "IP address");
    ipRow.value = [ipText]() {
        return ipText.empty() ? nxui::I18n::instance().tr("cards.net_none", "None") : ipText;
    };
    ipRow.enabled = false;
    s.rows.push_back(std::move(ipRow));
#endif
    Row r;
    r.label = i18n.tr("cards.internet_settings", "Open console network settings");
    r.opens = true; // Ronda 73: drawn with ›
    r.onA = [this]() { m_sheet.close(); openSystemTile(pages::systemId(pages::SystemTile::Internet), true); };
    s.rows.push_back(std::move(r));
    Row check;
    check.label = i18n.tr("cards.net_check", "Check connection");
    check.detail = i18n.tr("cards.net_check_desc", "Network status");
    check.onA = [this]() { startNetCheck(); };
    s.rows.push_back(std::move(check));
    Row speed;
    speed.label = i18n.tr("cards.speed_test", "Connection test");
    speed.detail = i18n.tr("cards.speed_test_desc", "Ping, download and upload speed");
    speed.opens = true; // Ronda 73: drawn with ›
    speed.onA = [this]() { openSpeedTest(); };
    s.rows.push_back(std::move(speed));
    Row other; // Ronda E
    other.label = i18n.tr("cards.other_title", "My other Switch");
    other.detail = i18n.tr("cards.other_desc", "Links your two consoles");
    other.value = [name = otherSwitchName()]() { return name; };
    other.opens = true; // Ronda 73: drawn with ›
    other.onA = [this]() { openOtherSwitchSheet(); };
    s.rows.push_back(std::move(other));
    all["internet"] = std::move(s);
}

void CardsHomeActivity::addBluetoothSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    using Row = CardsSheet::Row;
    CardsSheet::Section s{"Bluetooth", {}, "bluetooth", nxui::Color(0.05f, 0.65f, 0.91f)};
    Row r;
    r.label = "Bluetooth";
    r.value = []() { return bluetooth::IsAvailable() ? onOff(bluetooth::IsRadioEnabled()) : std::string("..."); };
    r.toggle = []() { return bluetooth::IsAvailable() && bluetooth::IsRadioEnabled(); };
    r.onChange = [this](int) {
        m_core.startBluetooth();
        const Result rc = bluetooth::SetRadioEnabled(!bluetooth::IsRadioEnabled());
        if (R_FAILED(rc)) showToast(nxui::I18n::instance().tr("cards.bluetooth_failed", "Bluetooth change failed"));
    };
    s.rows.push_back(std::move(r));
    Row controllers;
    controllers.label = i18n.tr("cards.bt_pads", "Connected controllers");
    controllers.detail = i18n.tr("cards.pads_desc", "Connection, order and battery");
    controllers.opens = true; // Ronda 73: drawn with ›
    controllers.onA = [this]() { openPads(true); };
    s.rows.push_back(std::move(controllers));
#ifdef SWITCHU_MENU
    Row grip;
    grip.label = i18n.tr("cards.bt_grip", "Change grip/order");
    grip.opens = true; // Ronda 73: drawn with ›
    grip.onA = [this]() { openPads(true, true); };
    s.rows.push_back(std::move(grip));
    Row remap;
    remap.label = i18n.tr("cards.bt_remap", "Button mapping");
    remap.opens = true; // Ronda 73: drawn with ›
    remap.onA = [this]() { m_sheet.close(); m_core.launcher().launchControllerRemapping(); };
    s.rows.push_back(std::move(remap));
    Row btAudio;
    btAudio.label = i18n.tr("cards.bt_audio", "Audio devices");
    btAudio.detail = i18n.tr("cards.bt_audio_desc", "Pair and connect Bluetooth headphones and speakers");
    btAudio.opens = true; // Ronda 73: drawn with ›
    btAudio.onA = [this]() { openBluetoothAudioSheet(); };
    s.rows.push_back(std::move(btAudio));
#endif
    all["bluetooth"] = std::move(s);
}

void CardsHomeActivity::addUpdatesSettings(SettingsMap& all) {
    auto& i18n = nxui::I18n::instance();
    using Row = CardsSheet::Row;
    CardsSheet::Section s{i18n.tr("cards.set_updates", "Updates"), {}, "arrows", nxui::Color(0.98f, 0.45f, 0.09f)};
    {
        // Prisma HOME itself (OmniLaunch-Mod): check, download, restart.
        Row sys;
        sys.label = i18n.tr("cards.sysupd_check", "Check for updates");
        sys.value = [this]() { return sysUpdateStatusText(); }; // live: checking, 45 %, ...
        {
            const int b = localBuild();
            sys.detail = b > 0 ? i18n.tr("cards.sysupd_installed", "Installed: build") + " " + std::to_string(b)
                               : i18n.tr("cards.sysupd_installed_unknown", "Installed build unknown");
        }
        sys.opens = true; // Ronda 74: its own screen, which checks
        sys.onA = [this]() { openScreen(SubScreenKind::Updates, true); };
        s.rows.push_back(std::move(sys));
        Row autoChk;
        autoChk.label = i18n.tr("cards.sysupd_auto", "Look for updates at start");
        autoChk.toggle = [this]() { return m_core.config().cards.autoUpdateCheck; };
        autoChk.onChange = [this](int) {
            auto& c = m_core.config().cards;
            c.autoUpdateCheck = !c.autoUpdateCheck;
            saveConfig("cards auto update");
        };
        s.rows.push_back(std::move(autoChk));
    }
    Row hb;
    hb.label = i18n.tr("cards.hb_title", "Homebrew updates");
    hb.value = [this]() {
        const int n = homebrewUpdateCount();
        return n > 0 ? std::to_string(n) : std::string();
    };
    hb.detail = i18n.tr("cards.hb_sources", "Homebrew App Store and GitHub releases");
    hb.opens = true; // Ronda 73: drawn with ›
    hb.onA = [this]() { openHomebrewUpdates(); };
    s.rows.push_back(std::move(hb));
    all["updates"] = std::move(s);
}

} // namespace cards
