// CardsHomeActivity: the Settings rows that open something of their own
// (HomeNX E7, C-ST): the background picture (shown, the choice is in the
// Gallery: CardsShare.cpp), the menu music, Bluetooth audio devices, the
// controller test, the time zone and the manual date/time. Console settings
// go through settings::system_prefs, the same calls Classic Settings uses.
// Same class and thread (main) rules as CardsHomeSheets.cpp.

#include "cards/CardsHomeActivity.hpp"
#include "bluetooth/BluetoothManager.hpp"
#include "core/DebugLog.hpp"
#include "core/PrismaFolder.hpp"
#include "core/SongInfo.hpp"
#include "home/HomeCore.hpp"
#include "settings/SystemPrefs.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <future>
#include <filesystem>
#include <switch.h>

#include <mutex>
#include <map>
#include <atomic>
#include <memory>
namespace cards {

namespace {

constexpr const char* kWallDir = "sdmc:/config/OmniLaunch/backgrounds";
constexpr int kWallMaxSide = 1280;     // drawn full screen at 720p

bool isPicture(const std::filesystem::path& p) {
    std::string ext = p.extension().string();
    for (char& c : ext)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".jpg" || ext == ".jpeg" || ext == ".png";
}

std::vector<std::string> listWallpapers() {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(kWallDir, ec)) {
        if (e.is_regular_file(ec) && isPicture(e.path()))
            out.push_back(e.path().string());
        if (out.size() >= 512)
            break;
    }
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace

// ── Sub-sheets opened from Settings ─────────────────────────────────────────
void CardsHomeActivity::openSettingsAt(int section, int row) {
    m_subSheetTitle.clear();
    m_btAudioSheet = false;
    m_sheet.open(nxui::I18n::instance().tr("sidebar.settings", "Settings"), settingsSections(), section, row);
    m_sheet.setProfile(settingsProfile());
    m_sheet.onReorderSection([this](int d) { reorderSettingsSection(d); });
}

void CardsHomeActivity::openSubSheet(std::string title, std::vector<CardsSheet::Section> sections) {
    // B on the sub-sheet comes back to the Settings row it was opened from.
    m_settingsReturnSection = m_sheet.section();
    m_settingsReturnRow = m_sheet.row();
    m_subSheetTitle = title;
    m_sheet.onReorderSection({});
    m_sheet.open(std::move(title), std::move(sections));
}

// ── Background music of the menu (OmniLaunch-Mod) ───────────────────────────
void CardsHomeActivity::openMenuMusicSheet() {
    using Row = CardsSheet::Row;
    auto& tr = nxui::I18n::instance();
    CardsSheet::Section s{tr.tr("cards.set_menu_music", "Menu music"), {}, "music",
                          nxui::Color(0.95f, 0.35f, 0.6f)};
    // Applies now when the menu music is what plays; with the owner's own
    // song on, the new list waits for it to end.
    auto changed = [this]() {
        saveConfig("cards menu music");
        auto& svc = m_core.audioServices();
        if (!m_audioStarted || svc.queue != home::HomeAudio::Queue::Home)
            return;
        svc.reloadMusicTracks(m_core.config(), {});
        if (m_core.config().musicEnabled && !m_audio.isPlaying())
            m_audio.play();
    };
    Row def;
    def.label = tr.tr("cards.menu_music_default", "Default");
    def.toggle = [this]() { return m_core.config().menuTracks.empty(); };
    def.onA = [this, changed]() {
        if (m_core.config().menuTracks.empty())
            return;
        m_core.config().menuTracks.clear();
        changed();
    };
    s.rows.push_back(std::move(def));
    const auto songs = home::HomeAudio::menuMusicChoices(m_core.config());
    for (const auto& song : songs) {
        Row r;
        r.label = song.title;
        const std::string path = song.path;
        // Ronda 75: its cover on the left and its length under the name.
        r.pictureIcon = "music";
        if (auto info = songRowInfo(path)) {
            r.picture = [info]() -> const nxui::Texture* { return info->tex.get(); };
            r.pictureK = [this, info]() { return std::clamp((m_time - info->at) / 0.25f, 0.f, 1.f); };
            r.subline = [info]() {
                return info->ready.load(std::memory_order_acquire) ? songinfo::label(info->seconds) : std::string();
            };
        } else {
            r.picture = []() -> const nxui::Texture* { return nullptr; };
        }
        r.toggle = [this, path]() {
            const auto& v = m_core.config().menuTracks;
            return std::find(v.begin(), v.end(), path) != v.end();
        };
        r.onA = [this, path, changed]() {
            auto& v = m_core.config().menuTracks;
            const auto it = std::find(v.begin(), v.end(), path);
            if (it != v.end())
                v.erase(it);
            else
                v.push_back(path);
            changed();
        };
        s.rows.push_back(std::move(r));
    }
    if (songs.empty()) {
        Row hint;
        hint.label = tr.tr("cards.menu_music_none", "No songs yet");
        hint.detail = tr.tr("cards.menu_music_none_desc", "Copy MP3, OGG or WAV files to Prisma HOME/Musica de fondo");
        hint.enabled = false;
        s.rows.push_back(std::move(hint));
    }
    std::vector<CardsSheet::Section> sections;
    sections.push_back(std::move(s));
    openSubSheet(tr.tr("cards.set_menu_music", "Menu music"), std::move(sections));
}

// ── Cover and length of the menu songs (Ronda 75) ──────────────────────────
namespace {
constexpr std::size_t kSongInfoMax = 300; // songs remembered
constexpr int kSongCoverSide = 96;        // drawn at 46 px
} // namespace

std::shared_ptr<CardsHomeActivity::SongRowInfo> CardsHomeActivity::songRowInfo(const std::string& path) {
    const auto it = m_songInfo.find(path);
    if (it != m_songInfo.end())
        return it->second;
    if (m_songInfo.size() >= kSongInfoMax)
        return nullptr;
    auto info = std::make_shared<SongRowInfo>();
    m_songInfo.emplace(path, info);
    m_songInfoQueue.emplace_back(path, info);
    return info;
}

void CardsHomeActivity::pumpSongInfo() {
    // Pictures that arrived: on the GPU, two a frame.
    int uploads = 0;
    for (auto& [path, info] : m_songInfo) {
        if (uploads >= 2)
            break;
        if (info->uploaded || !info->ready.load(std::memory_order_acquire))
            continue;
        info->uploaded = true;
        if (info->img && info->img->valid()) {
            auto tex = std::make_unique<nxui::Texture>();
            if (tex->loadFromDecoded(app().gpu(), app().renderer(), *info->img)) {
                info->tex = std::move(tex);
                info->at = m_time;
            }
            ++uploads;
        }
        info->img.reset();
    }
    if (m_songInfoJob.valid()) {
        if (m_songInfoJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try { m_songInfoJob.get(); } catch (...) {}
    }
    if (m_songInfoQueue.empty())
        return;
    auto work = std::move(m_songInfoQueue);
    m_songInfoQueue.clear();
    try {
        m_songInfoJob = m_core.threadPool().submit([work]() {
            for (const auto& [path, info] : work) {
                info->seconds = songinfo::seconds(path);
                std::vector<std::uint8_t> bytes;
                if (readSongCoverFile(path, bytes) && !bytes.empty()) {
                    auto img = std::make_shared<nxui::DecodedImage>(
                        nxui::Texture::decodeMemory(bytes.data(), bytes.size(), kSongCoverSide));
                    if (img->valid())
                        info->img = std::move(img);
                }
                info->ready.store(true, std::memory_order_release);
            }
        });
    } catch (...) {
        // Pool shutting down: nothing more to read.
    }
}

void CardsHomeActivity::waitWallpaper() {
    if (m_wallJob.valid())
        m_wallJob.wait();
}

void CardsHomeActivity::startWallpaper(bool shuffle) {
    // Recovery avoids optional GPU artwork even if a preference is changed;
    // the player's selected wallpaper remains saved for normal startup.
    if (m_core.config().safeMode())
        return;
    waitWallpaper();
    auto& c = m_core.config().cards;
    const std::string chosen = c.wallpaper;
    if (!shuffle && chosen.empty()) {
        m_wallImage.reset();
        m_wallTex.reset(); // retired by the renderer after the GPU is done
        m_wallPath.clear();
        return;
    }
    auto image = std::make_shared<nxui::DecodedImage>();
    auto path = std::make_shared<std::string>(chosen);
    const std::string previous = m_wallPath;
    m_wallImage = image;
    try {
        m_wallJob = m_core.threadPool().submit([image, path, shuffle, previous]() {
            if (shuffle) {
                // Another of the owner's pictures at every start (HomeNX
                // "Shuffle background"); the saved choice is left alone.
                std::vector<std::string> all = listWallpapers();
                if (all.size() > 1)
                    all.erase(std::remove(all.begin(), all.end(), previous), all.end());
                if (!all.empty())
                    *path = all[armGetSystemTick() % all.size()];
            }
            if (!path->empty())
                *image = nxui::Texture::decodeFile(*path, kWallMaxSide);
        });
    } catch (...) {
        m_wallImage.reset(); // pool shutting down
        return;
    }
    m_wallPending = path;
}

void CardsHomeActivity::pumpWallpaper() {
    if (!m_wallJob.valid() ||
        m_wallJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    try { m_wallJob.get(); } catch (...) {}
    auto image = std::move(m_wallImage);
    auto path = std::move(m_wallPending);
    if (!image || !path)
        return;
    if (path->empty()) {
        m_wallTex.reset();
        m_wallPath.clear();
        return;
    }
    auto tex = std::make_unique<nxui::Texture>();
    if (image->valid() && tex->loadFromDecoded(app().gpu(), app().renderer(), *image)) {
        m_wallTex = std::move(tex);
        m_wallPath = *path;
        DebugLog::log("[cards] wallpaper %s", m_wallPath.c_str());
    } else {
        DebugLog::log("[cards] wallpaper unreadable: %s", path->c_str());
        showToast(nxui::I18n::instance().tr("cards.wall_failed", "That picture could not be read"));
    }
}

// ── Bluetooth audio devices (Classic BluetoothTab) ──────────────────────────
std::vector<CardsSheet::Section> CardsHomeActivity::bluetoothAudioSections() {
    using Row = CardsSheet::Row;
    auto& tr = nxui::I18n::instance();
    CardsSheet::Section paired{tr.tr("settings.bluetooth.paired_devices", "Paired Devices"), {}, "bluetooth",
                               nxui::Color(0.05f, 0.65f, 0.91f)};
    CardsSheet::Section found{tr.tr("settings.bluetooth.discover_devices", "Discover Devices"), {}, "wifi",
                              nxui::Color(0.08f, 0.72f, 0.65f)};
    if (!bluetooth::IsAvailable()) {
        Row r;
        r.label = "Bluetooth";
        r.value = []() { return std::string("..."); };
        r.enabled = false;
        paired.rows.push_back(r);
        found.rows.push_back(std::move(r));
    } else {
        const auto connected = bluetooth::GetConnectedAudioDevice();
        const auto list = bluetooth::ListPairedAudioDevices();
        if (list.empty()) {
            Row r;
            r.label = tr.tr("settings.bluetooth.no_paired_devices", "No paired devices");
            r.enabled = false;
            paired.rows.push_back(std::move(r));
        }
        for (const auto& device : list) {
            const bool isConnected = bluetooth::IsDeviceValid(connected) &&
                                     bluetooth::AddressesEqual(connected.addr, device.addr);
            Row r;
            r.label = bluetooth::DeviceName(device);
            r.value = [isConnected]() {
                auto& t = nxui::I18n::instance();
                return isConnected ? t.tr("settings.bluetooth.connected", "Connected")
                                   : t.tr("settings.bluetooth.not_connected", "Not connected");
            };
            r.onA = [this, device, isConnected]() {
                auto& t = nxui::I18n::instance();
                std::vector<OverlayDialog::ButtonDef> buttons;
                if (isConnected)
                    buttons.push_back({t.tr("settings.bluetooth.disconnect", "Disconnect"),
                                       [device]() { bluetooth::DisconnectAudioDevice(device); }, true});
                else
                    buttons.push_back({t.tr("settings.bluetooth.connect", "Connect"),
                                       [device]() { bluetooth::ConnectAudioDevice(device); }, true});
                buttons.push_back({t.tr("settings.bluetooth.unpair", "Unpair"),
                                   [device]() { bluetooth::UnpairAudioDevice(device); }, true});
                buttons.push_back({t.tr("button.cancel", "Cancel"), []() {}, true});
                m_audio.playSfx(Sfx::ModalShow);
                m_userSelect->show(t.tr("settings.bluetooth.device_actions", "Device Actions"),
                                   bluetooth::DeviceName(device), std::move(buttons), 0, {});
                focusManager().setFocus(m_userSelect.get());
            };
            paired.rows.push_back(std::move(r));
        }
        Row search;
        search.label = tr.tr("settings.bluetooth.search_inactive", "Device search");
        search.toggle = []() { return bluetooth::IsDiscovering(); };
        search.onA = []() {
            if (bluetooth::IsDiscovering())
                bluetooth::StopDiscovery();
            else
                bluetooth::StartDiscovery();
        };
        found.rows.push_back(std::move(search));
        for (const auto& device : bluetooth::ListDiscoveredAudioDevices()) {
            Row r;
            r.label = bluetooth::DeviceName(device);
            r.onA = [this, device]() {
                auto& t = nxui::I18n::instance();
                m_audio.playSfx(Sfx::ModalShow);
                m_userSelect->show(t.tr("settings.bluetooth.device_actions", "Device Actions"),
                                   bluetooth::DeviceName(device),
                                   {{t.tr("settings.bluetooth.pair_connect", "Pair & Connect"),
                                     [device]() { bluetooth::ConnectAudioDevice(device); }, true},
                                    {t.tr("button.cancel", "Cancel"), []() {}, true}},
                                   0, {});
                focusManager().setFocus(m_userSelect.get());
            };
            found.rows.push_back(std::move(r));
        }
    }
    std::vector<CardsSheet::Section> out;
    out.push_back(std::move(paired));
    out.push_back(std::move(found));
    return out;
}

void CardsHomeActivity::openBluetoothAudioSheet() {
    m_core.startBluetooth();
    // Drop stale change flags: the sheet is built from the current lists.
    bluetooth::HasPairedChanges();
    bluetooth::HasConnectedChanges();
    bluetooth::HasDiscoveredChanges();
    openSubSheet(nxui::I18n::instance().tr("cards.bt_audio", "Audio devices"), bluetoothAudioSections());
    m_btAudioSheet = true;
}

void CardsHomeActivity::pumpBluetoothAudioSheet() {
    if (!m_btAudioSheet)
        return;
    if (!m_sheet.isOpen() || m_sheet.title() != m_subSheetTitle) {
        m_btAudioSheet = false;
        if (bluetooth::IsDiscovering())
            bluetooth::StopDiscovery();
        return;
    }
    bool changed = false;
    if (bluetooth::IsAvailable()) {
        changed |= bluetooth::HasPairedChanges();
        changed |= bluetooth::HasConnectedChanges();
        changed |= bluetooth::HasDiscoveredChanges();
    }
    if (changed)
        m_sheet.open(m_sheet.title(), bluetoothAudioSections(), m_sheet.section(), m_sheet.row());
}

// ── Controller test (Classic ControllerTestScreen) ──────────────────────────
void CardsHomeActivity::openPadTest() {
    if (!m_padTest) {
        m_padTest = std::make_shared<ControllerTestScreen>();
        m_padTest->setRect({0, 0, 1280, 720});
        m_padTest->setFont(&m_font);
        m_padTest->setSmallFont(&m_fontSmall);
        m_padTest->setTheme(&m_overlayTheme);
        m_padTest->setInput(&app().input());
        m_padTest->onCloseSfx([this]() { m_audio.playSfx(Sfx::ModalHide); });
        m_padTest->onClosed([this]() { m_overlayLatch = true; });
    }
    m_audio.playSfx(Sfx::ModalShow);
    m_padTest->show();
    m_overlayLatch = true;
    focusManager().setFocus(m_padTest.get());
}

// ── Time zone and date/time (Classic SystemTab) ─────────────────────────────
namespace {
// Ronda 76: each zone's difference from UTC, read once per run of the menu in
// the background (one rule per zone; some hundreds). Until it is ready the
// list shows only the names.
struct ZoneOffsets {
    std::mutex mutex;
    std::map<std::string, int> seconds;
    std::atomic<bool> started{false}, ready{false};
};
ZoneOffsets& zoneOffsets() {
    static ZoneOffsets z;
    return z;
}
} // namespace

void CardsHomeActivity::readZoneOffsets() {
    ZoneOffsets& z = zoneOffsets();
    if (z.started.exchange(true) || !m_core.threadPool().acceptingTasks())
        return;
    try {
        (void)m_core.threadPool().submit([]() {
            std::map<std::string, int> got;
            for (const auto& name : settings::system_prefs::timezoneNames()) {
                int sec = 0;
                if (settings::system_prefs::utcOffsetOf(name, sec))
                    got[name] = sec;
            }
            ZoneOffsets& zz = zoneOffsets();
            std::lock_guard<std::mutex> lock(zz.mutex);
            zz.seconds = std::move(got);
            zz.ready = true;
            DebugLog::log("[cards] utc offsets of %zu zones", zz.seconds.size());
        });
    } catch (...) {
        z.started = false;
    }
}

void CardsHomeActivity::openTimezonePicker(const std::string& filter) {
    auto& tr = nxui::I18n::instance();
    std::vector<std::string> zones;
    for (auto& z : settings::system_prefs::timezoneNames()) {
        std::string a = z, b = filter;
        for (char& c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (char& c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (b.empty() || a.find(b) != std::string::npos)
            zones.push_back(std::move(z));
    }
    if (zones.empty()) {
        showToast(tr.tr("settings.system.timezone_none", "No matching timezones."));
        return;
    }
    const std::string current = settings::system_prefs::currentTimezone();
    int selected = 0;
    for (int i = 0; i < static_cast<int>(zones.size()); ++i)
        if (zones[static_cast<std::size_t>(i)] == current) {
            selected = i;
            break;
        }
    // Each with its difference from UTC: "(UTC−07:00) America/Mazatlan".
    auto labels = std::make_shared<std::map<std::string, std::string>>(); // label -> zone
    std::vector<std::string> shown = zones;
    {
        ZoneOffsets& z = zoneOffsets();
        if (z.ready) {
            std::lock_guard<std::mutex> lock(z.mutex);
            for (auto& name : shown) {
                const auto it = z.seconds.find(name);
                if (it == z.seconds.end())
                    continue;
                std::string label = "(" + settings::system_prefs::utcOffsetText(it->second) + ")  " + name;
                (*labels)[label] = name;
                name = std::move(label);
            }
        } else {
            readZoneOffsets();
        }
    }
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->showTimezonePicker(
        shown, selected,
        [this, labels](const std::string& picked) {
            const auto it = labels->find(picked);
            const std::string zone = it != labels->end() ? it->second : picked;
            const Result rc = settings::system_prefs::setTimezone(zone);
            DebugLog::log("[cards] set timezone '%s' rc=0x%X", zone.c_str(), rc);
            auto& t = nxui::I18n::instance();
            showToast(R_SUCCEEDED(rc) ? t.tr("settings.system.timezone_saved", "Timezone updated.")
                                      : t.tr("settings.system.timezone_failed", "Could not change timezone."));
            m_statusTimer = 0.f;
            if (R_SUCCEEDED(rc) && m_sheet.isOpen())
                reopenSettings(); // its row says the new zone and difference
        },
        [this]() {
            auto& t = nxui::I18n::instance();
            requestText(t.tr("settings.system.timezone_filter_title", "Filter timezones"),
                        t.tr("settings.system.timezone_filter_guide",
                             "Type to filter (e.g. Sao_Paulo). Leave empty for all."),
                        std::string(), [this](const std::string& next) { openTimezonePicker(next); });
        });
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::openDateTimeEditor() {
    auto& tr = nxui::I18n::instance();
    if (settings::system_prefs::internetTimeSync()) {
        showToast(tr.tr("settings.system.disable_internet_time_first",
                        "Disable Internet clock synchronization first."));
        return;
    }
    settings::system_prefs::DateTime now;
    if (!settings::system_prefs::currentDateTime(now)) {
        showToast(tr.tr("settings.system.time_change_failed", "The date and time setting could not be changed."));
        return;
    }
    OverlayDialog::DateTimeValue value;
    value.year = now.year;
    value.month = now.month;
    value.day = now.day;
    value.hour = now.hour;
    value.minute = now.minute;
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->showDateTimeEditor(value, [this](const OverlayDialog::DateTimeValue& edited) {
        settings::system_prefs::DateTime v;
        v.year = edited.year;
        v.month = edited.month;
        v.day = edited.day;
        v.hour = edited.hour;
        v.minute = edited.minute;
        // Queued, not applied: the daemon sets the clocks and the status
        // pill reads the new time on its next refresh.
        const bool ok = R_SUCCEEDED(settings::system_prefs::setManualDateTime(v));
        if (!ok)
            showToast(nxui::I18n::instance().tr("settings.system.time_change_failed",
                                                "The date and time setting could not be changed."));
        m_statusTimer = 0.f;
        return ok;
    });
    focusManager().setFocus(m_userSelect.get());
}

} // namespace cards
