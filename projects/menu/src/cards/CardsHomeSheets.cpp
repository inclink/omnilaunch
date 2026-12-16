// CardsHomeActivity: pages, move mode, sheets, quick settings, text entry,
// achievements and the welcome tour (HomeNX batch 1: E1, E2, E3, E4 safe part,
// E5 safe part, E6, E7, E9 safe part, E11). Split from CardsHomeActivity.cpp
// to keep that file navigable; same class, same thread (main) rules.

#include "cards/CardsAchievements.hpp"
#include "cards/CardsArtSources.hpp"
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "localsend/LocalSendServer.hpp"
#include "cards/CardsLayout.hpp"
#include "cards/CardsPages.hpp"
#include "cards/CardsDotsNavigation.hpp"
#include "core/DebugLog.hpp"
#include "core/ButtonGlyph.hpp"
#include <nxui/core/GpuDevice.hpp>
#include "bluetooth/BluetoothManager.hpp"
#include "core/PlayTime.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/ProgressDialog.hpp"
#include "launcher/HekateReboot.hpp"
#include "settings/SystemPrefs.hpp"
#include "net/NetService.hpp"
#include "usb/Mtp.hpp"
#include "themeshop/ThemeHttp.hpp"
#ifdef SWITCHU_MENU
#include "core/NsService.hpp"
#include "smi_commands.hpp"
#include <switchu/control_cache.hpp>
#include <switchu/sd_commit.hpp>
#include <switchu/title_footprint.hpp>
#endif
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/ThreadPool.hpp>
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
#include "core/SysClk.hpp"
#include "cards/RetroSystems.hpp"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <switch.h>

namespace cards {

namespace {
constexpr float kMoveRepeatDelay = 0.35f;
constexpr float kMoveRepeatRate = 0.14f; // C-IN-2: slower while carrying a card

const char* pageKey(int page) {
    switch (page) {
    case AppConfig::CardsPrefs::kHomebrew: return "cards.page_homebrew";
    case AppConfig::CardsPrefs::kNintendo: return "cards.page_nintendo";
    case AppConfig::CardsPrefs::kMedia: return "cards.page_media";
    case AppConfig::CardsPrefs::kPsVita: return "cards.page_ps_vita";
    case AppConfig::CardsPrefs::k3ds: return "cards.page_3ds";
    default: return "cards.page_games";
    }
}
const char* pageFallback(int page) {
    switch (page) {
    case AppConfig::CardsPrefs::kHomebrew: return "Homebrew";
    case AppConfig::CardsPrefs::kNintendo: return "Nintendo";
    case AppConfig::CardsPrefs::kMedia: return "Media";
    case AppConfig::CardsPrefs::kPsVita: return "PS Vita";
    case AppConfig::CardsPrefs::k3ds: return "3DS";
    default: return "Games";
    }
}
std::string onOff(bool v) {
    auto& t = nxui::I18n::instance();
    return v ? t.tr("common.active", "Active") : t.tr("common.disabled", "Disabled");
}
} // namespace

bool CardsHomeActivity::overlayActive(bool ignoreFetch) const {
    return (m_userSelect && m_userSelect->isActive()) || (m_text && m_text->isActive()) ||
           (m_profiles && m_profiles->isActive()) ||
           (m_quick && m_quick->isActive()) || (m_deleteProgress && m_deleteProgress->isActive()) ||
           (!ignoreFetch && m_fetchProgress && m_fetchProgress->isActive()) ||
           (m_picker && m_picker->isActive()) || (m_padTest && m_padTest->isActive()) || m_installDlgOpen;
}

namespace {
// Success is logged too: without it a settings test on hardware cannot tell
// which rows actually wrote the configuration.
bool writeConfig(const AppConfig& config, const char* why) {
    const bool ok = config.save();
    if (!ok)
        DebugLog::log("[cards] config save failed (%s)", why);
    else
        DebugLog::log("[cards] config saved (%s)", why);
#ifdef SWITCHU_MENU
    switchu::commitSdCard(why);
#endif
    return ok;
}
} // namespace

bool CardsHomeActivity::configSaveRunning() const {
    return m_configSaveFuture.valid() &&
           m_configSaveFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

// `why` must be a string literal: queued saves keep only the pointer.
// The JSON write, its backup and the card commit took whole frames on the
// render thread (a volume step, the daily update check), so they run on the
// pool. One save is queued at a time; a change made meanwhile is written,
// with the latest values, once it finishes (pollConfigSave).
void CardsHomeActivity::saveConfig(const char* why) {
    m_core.config().cards.normalize();
    m_configSaveWhy = why;
    if (configSaveRunning()) {
        m_configSaveDirty = true;
        return;
    }
    collectConfigSave();
    startConfigSave(why);
}

void CardsHomeActivity::startConfigSave(const char* why) {
    m_configSaveDirty = false;
    std::uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> lk(m_configWriter->mutex);
        generation = ++m_configWriter->generation;
    }
    if (m_core.threadPool().acceptingTasks()) {
        try {
            m_configSaveFuture = m_core.threadPool().submit(
                [writer = m_configWriter, generation, config = m_core.config().snapshotForSave(), why]() {
                    // A later synchronous save (launch, flush) already wrote
                    // newer values: this older snapshot must not land after it.
                    std::lock_guard<std::mutex> lk(writer->mutex);
                    if (writer->generation != generation)
                        return;
                    writeConfig(config, why);
                });
            return;
        } catch (...) {
            m_configSaveFuture = {};
        }
    }
    saveConfigNow(why);
}

void CardsHomeActivity::pollConfigSave() {
    if (!m_configSaveFuture.valid() || configSaveRunning())
        return;
    collectConfigSave();
    if (m_configSaveDirty)
        startConfigSave(m_configSaveWhy);
}

// Collects a finished save. A task the pool refused (shutting down) wrote
// nothing, so its values are still pending.
void CardsHomeActivity::collectConfigSave() {
    if (!m_configSaveFuture.valid())
        return;
    try {
        m_configSaveFuture.get();
    } catch (...) {
        DebugLog::log("[cards] config save task not run; kept pending");
        m_configSaveDirty = true;
    }
}

// Writes the current values now, on this thread. Waits at most for a write
// already in progress, never for queued pool work; a queued older snapshot
// then skips itself.
bool CardsHomeActivity::saveConfigNow(const char* why) {
    m_configSaveDirty = false;
    std::lock_guard<std::mutex> lk(m_configWriter->mutex);
    ++m_configWriter->generation;
    return writeConfig(m_core.config(), why);
}

// Launch, power actions, frontend switch and teardown: nothing may stay pending.
void CardsHomeActivity::flushConfigSave(const char* why) {
    if (m_configSaveFuture.valid() && !configSaveRunning())
        collectConfigSave();
    if (m_configSaveDirty || configSaveRunning())
        saveConfigNow(why);
}

void CardsHomeActivity::openPowerMenu() {
    m_powerOpen = true;
    m_powerIn = 0.f;
    m_popupBackdropValid = false;
    m_powerSel = 0;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::closePowerMenu() {
    m_powerOpen = false;
    m_waitRelease = true;
    m_audio.playSfx(Sfx::ModalHide);
}

namespace {
// Power menu (OmniLaunch-Mod): a compact glass card with four square tiles
// in a row (icon over a short name); the chosen one's line shows below.
const nxui::Rect kPowerCard{640.f - 320.f, 216.f, 640.f, 292.f};
constexpr float kPowerTile = 132.f, kPowerTileGap = 16.f;
nxui::Rect powerRow(int i) {
    const float total = kPowerTile * 4.f + kPowerTileGap * 3.f;
    const float x0 = 640.f - total * 0.5f;
    return {x0 + static_cast<float>(i) * (kPowerTile + kPowerTileGap), kPowerCard.y + 76.f, kPowerTile, kPowerTile};
}
} // namespace

void CardsHomeActivity::runPowerAction(int sel) {
    closePowerMenu();
    confirmPowerAction(sel);
}

// OmniLaunch-Mod: every power action asks first (Cancel / the action), from
// the power menu and from the quick settings alike.
void CardsHomeActivity::confirmPowerAction(int sel) {
    if (sel < 0 || sel > 3)
        return;
    if (!m_userSelect) {
        doPowerAction(sel);
        return;
    }
    auto& t = nxui::I18n::instance();
    static const char* kTitleKeys[] = {"cards.power_sleep", "cards.power_reboot", "cards.power_off", "cards.power_hekate"};
    static const char* kTitles[] = {"Sleep", "Restart", "Turn off", "Restart to Hekate"};
    static const char* kAskKeys[] = {"cards.power_ask_sleep", "cards.power_ask_reboot", "cards.power_ask_off",
                                     "cards.power_ask_hekate"};
    static const char* kAsks[] = {"The console goes to sleep. Everything stays where it is.",
                                  "The console turns off and on again. A game that is open will close.",
                                  "The console turns off completely. A game that is open will close.",
                                  "The console restarts into Hekate's boot menu. A game that is open will close."};
    const std::string title = t.tr(kTitleKeys[sel], kTitles[sel]);
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(title + "?", t.tr(kAskKeys[sel], kAsks[sel]),
                       {{t.tr("button.cancel", "Cancel"), []() {}, true},
                        {title, [this, sel]() { doPowerAction(sel); }, true}},
                       0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::doPowerAction(int sel) {
    m_audio.playSfx(Sfx::ConfirmPositive);
    if (sel == 0) {
#ifdef SWITCHU_MENU
        m_core.enterSleep();
#endif
    } else if (sel == 1) {
#ifdef SWITCHU_MENU
        m_core.launcher().reboot();
#endif
    } else if (sel == 2) {
#ifdef SWITCHU_MENU
        m_core.launcher().shutdown();
#endif
    } else if (sel == 3) {
        m_hekateQueued = true;
    }
}

bool CardsHomeActivity::handlePowerInput(nxui::Input& in) {
    using B = nxui::Button;
    if (in.touchDown() || in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        for (int i = 0; i < 4; ++i)
            if (powerRow(i).contains(x, y)) {
                m_powerSel = i;
                if (in.touchUp())
                    runPowerAction(i);
                return true;
            }
        if (in.touchUp())
            closePowerMenu();
        return true;
    }
    if (in.isDown(B::B) || in.isDown(B::Plus)) {
        closePowerMenu();
        return true;
    }
    const bool up = in.isDown(B::DUp) || in.isDown(B::LStickU) || in.isDown(B::DLeft) || in.isDown(B::LStickL);
    const bool down = in.isDown(B::DDown) || in.isDown(B::LStickD) || in.isDown(B::DRight) || in.isDown(B::LStickR);
    if (up && m_powerSel > 0) {
        --m_powerSel;
        m_audio.playSfx(Sfx::Navigate);
        return true;
    }
    if (down && m_powerSel < 3) {
        ++m_powerSel;
        m_audio.playSfx(Sfx::Navigate);
        return true;
    }
    if (in.isDown(B::A))
        runPowerAction(m_powerSel);
    return true;
}

void CardsHomeActivity::drawGlassCard(nxui::Renderer& ren, const nxui::Rect& card, float radius, float a) {
    bool glass = false;
#ifdef SWITCHU_MENU
    if (ren.gpu().offscreenReady()) {
        if (!m_popupBackdropValid) {
            ren.captureToOffscreenSharp();
            ren.applyBlur(2.5f, 2);
            ren.copyOffscreen(nxui::GpuDevice::OFF_SHARP_A, nxui::GpuDevice::OFF_DIALOG);
            m_popupBackdropValid = true;
        }
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.45f * a});
        ren.drawLiquidGlass(nxui::GpuDevice::OFF_DIALOG, card, radius, CardsChrome::glassTint(1.f), a, 0.35f);
        ren.drawRoundedRect(card, {0.04f, 0.05f, 0.08f, 0.45f * a}, radius);
        glass = true;
    }
#endif
    if (!glass) {
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.55f * a});
        ren.drawRoundedRect(card, {0.08f, 0.09f, 0.13f, 0.86f * a}, radius);
    }
    ren.drawRoundedRectOutline(card, {1.f, 1.f, 1.f, 0.16f * a}, radius, 1.5f);
    ren.drawGradientRect({card.x + 2.f, card.y + 2.f, card.width - 4.f, 90.f}, {1.f, 1.f, 1.f, 0.05f * a},
                         {1.f, 1.f, 1.f, 0.f});
}

void CardsHomeActivity::drawPower(nxui::Renderer& ren) {
    const float a = motion::step(m_powerIn, m_powerOpen);
    if (a <= 0.f)
        return;
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    auto& i18n = nxui::I18n::instance();

    (void)tf;
    const float rise = (1.f - a) * 20.f;
    nxui::Rect card = kPowerCard;
    card.y += rise;
    drawGlassCard(ren, card, 30.f, a);
    m_chrome.icon(ren, "power", card.x + 40.f, card.y + 40.f, 22.f, CardsChrome::kWhite.withAlpha(a));
    m_chrome.textMid(ren, lf, i18n.tr("cards.power_title", "Power options"), card.x + 62.f, card.y + 40.f,
                     CardsChrome::kWhite.withAlpha(a));

    struct Def { std::string name, about; const char* icon; nxui::Color color; };
    const Def defs[4] = {
        {i18n.tr("cards.power_sleep", "Sleep"), i18n.tr("cards.power_sleep_desc2", "Pick up right where you left off"),
         "moon", {0.38f, 0.56f, 1.f, 1.f}},
        {i18n.tr("cards.power_reboot", "Restart"), i18n.tr("cards.power_reboot_desc2", "Turn the console off and on again"),
         "restart", {0.25f, 0.82f, 0.68f, 1.f}},
        {i18n.tr("cards.power_off", "Turn off"), i18n.tr("cards.power_off_desc2", "Shut the console down completely"),
         "power", {1.f, 0.38f, 0.38f, 1.f}},
        {i18n.tr("cards.power_hekate_short", "Hekate"), i18n.tr("cards.power_hekate_desc2", "Open the Hekate boot menu"),
         "hekate", {0.70f, 0.50f, 1.f, 1.f}},
    };
    for (int i = 0; i < 4; ++i) {
        const bool sel = i == m_powerSel;
        nxui::Rect r = powerRow(i);
        r.y += rise;
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.18f : 0.06f) * a}, 24.f);
        if (sel) {
            const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
            ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent(pulse * a), 27.f, 2.5f);
        }
        const nxui::Vec2 ic{r.x + r.width * 0.5f, r.y + 54.f};
        if (sel)
            ren.drawCircle(ic, 33.f, defs[i].color.withAlpha(0.25f * a), 36);
        ren.drawCircle(ic, 27.f, defs[i].color.withAlpha(0.92f * a), 36);
        m_chrome.icon(ren, defs[i].icon, ic.x, ic.y, 26.f, CardsChrome::kWhite.withAlpha(a));
        const std::string name = m_chrome.fit(sf, defs[i].name, r.width - 16.f);
        const float nw = sf.measure(name).x;
        m_chrome.textMid(ren, sf, name, r.x + (r.width - nw) * 0.5f, r.bottom() - 26.f,
                         CardsChrome::kWhite.withAlpha((sel ? 1.f : 0.8f) * a));
    }
    // What the chosen one does, in one line under the tiles.
    if (m_powerSel >= 0 && m_powerSel < 4) {
        const std::string about = m_chrome.fit(sf, defs[m_powerSel].about, card.width - 60.f);
        const float aw = sf.measure(about).x;
        m_chrome.textMid(ren, sf, about, 640.f - aw * 0.5f, card.bottom() - 34.f,
                         nxui::Color(0.80f, 0.83f, 0.90f, 0.85f * a));
    }
    const std::vector<ui::glyph::ActionHint> hints = {
        {ui::glyph::button(nxui::Button::A), i18n.tr("hint.select", "Select")},
        {ui::glyph::button(nxui::Button::B), i18n.tr("hint.back", "Back")},
    };
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, 1240.f, 696.f, a);
}

// ── Top bar (E3/E5) ─────────────────────────────────────────────────────────
void CardsHomeActivity::activateTop() {
    auto& i18n = nxui::I18n::instance();
    switch (static_cast<TopButton>(m_topIndex)) {
    case TopButton::Menu: openDotsMenu(); return;
    case TopButton::Sort: openSortSheet(); return;
    case TopButton::User: return; // decorative now: who is using the console (OmniLaunch-Mod)
    case TopButton::Bell: openNotificationsSheet(); return;
    case TopButton::Settings: openSettingsSheet(); return;
    case TopButton::Power:
        openPowerMenu();
        return;
    case TopButton::Music:
        openMusicSheet();
        return;
    default:
        break;
    }
}


void CardsHomeActivity::openMusicSheet() {
    // The service worker publishes its library and queue before the sheet reads.
    m_core.audioServices().waitForLoad();
    // A song paused earlier is the one this player shows, ready to go on.
    if (m_audioStarted)
        m_core.audioServices().unpark(m_core.config(), false);
    m_audio.playSfx(Sfx::ModalShow);
    // Songs downloaded or deleted since the list was built (YouTube store,
    // MTP) appear here; the playing song keeps playing.
    if (m_audioStarted)
        m_core.audioServices().reloadMusicTracks(m_core.config(), {});
    // Shuffle and repeat flipped in the sheet only change the config in
    // memory; write it once on close when either one changed.
    const bool shuffleAtOpen = m_core.config().customBgmShuffle;
    const bool repeatAtOpen = m_core.config().bgmRepeat;
    m_musicSheet.onClosed([this, shuffleAtOpen, repeatAtOpen]() {
        const auto& c = m_core.config();
        if (c.customBgmShuffle != shuffleAtOpen || c.bgmRepeat != repeatAtOpen)
            saveConfig("cards music sheet");
    });
    m_musicSheet.onDeleted([this]() {
        m_core.audioServices().reloadMusicTracks(m_core.config(), {});
    });
    m_musicSheet.onSfx([this](Sfx s) { m_audio.playSfx(s); });
    m_musicSheet.onSave([this]() { saveConfig("cards music player"); });
    m_musicSheet.onMenuTracks([this]() {
        // The menu's background songs changed: rebuild that queue now (it
        // plays again only when the owner's own music is not on).
        auto& svc = m_core.audioServices();
        if (svc.queue == home::HomeAudio::Queue::Home) {
            svc.reloadMusicTracks(m_core.config(), {});
            if (m_core.config().musicEnabled && !m_audio.isPlaying())
                m_audio.play();
        }
    });
    m_musicSheet.onShare([this](const std::vector<std::string>& paths) { openMusicShare(paths); });
    m_musicSheet.open(m_core.audioServices(), m_core.config(), &m_core.threadPool());
}

void CardsHomeActivity::openNewsSheet() {
    m_audio.playSfx(Sfx::ModalShow);
    m_newsSheet.open(m_core, m_chrome, m_time);
}

// ── "..." menu (E3, C-UI-2) ─────────────────────────────────────────────────
void CardsHomeActivity::openDotsMenu() {
    // CardsNX build 185 layout: a popover under the "..." button with a
    // "Pages" chip row and coloured shortcut tiles, four per row.
    auto& i18n = nxui::I18n::instance();
    m_dotsTiles.clear();
    auto tile = [this](std::string label, const char* icon, nxui::Color color, std::function<void()> run) {
        m_dotsTiles.push_back({std::move(label), icon, color, std::move(run)});
    };
    tile(i18n.tr("cards.menu_news", "News"), "news", nxui::Color(0.95f, 0.25f, 0.25f, 1.f), [this]() { openNewsSheet(); });
    tile(i18n.tr("cards.menu_users", "Users"), "friends", nxui::Color(1.f, 0.6f, 0.2f, 1.f), [this]() { openUsersSheet(); });
    tile(i18n.tr("cards.menu_music", "Music"), "music", nxui::Color(0.95f, 0.35f, 0.6f, 1.f), [this]() { openMusicSheet(); });
    tile(i18n.tr("cards.menu_quick", "Quick settings"), "sun", nxui::Color(1.f, 0.78f, 0.25f, 1.f), [this]() { openQuickSettings(); });
    tile(homebrewUpdateCount() > 0
             ? i18n.tr("cards.menu_updates", "Updates") + " (" + std::to_string(homebrewUpdateCount()) + ")"
             : i18n.tr("cards.menu_updates", "Updates"),
         "arrows", nxui::Color(0.25f, 0.8f, 0.5f, 1.f), [this]() { openHomebrewUpdates(); });
    tile(i18n.tr("sidebar.settings", "Settings"), "gear", nxui::Color(0.55f, 0.6f, 0.68f, 1.f), [this]() { openSettingsSheet(); });
    tile(i18n.tr("power.title", "Power"), "power", nxui::Color(1.f, 0.36f, 0.36f, 1.f), [this]() {
        openPowerMenu();
    });
    tile(i18n.tr("cards.menu_achievements", "Achievements"), "tag", nxui::Color(0.85f, 0.65f, 0.15f, 1.f), [this]() {
        const bool game = m_selected >= 0 && m_selected < m_catalog.count() && !m_catalog.at(m_selected).system;
        openAchievementsSheet(game ? m_catalog.at(m_selected).app.titleId : 0);
    });
    tile(i18n.tr("cards.menu_notifications", "Notifications"), "bell", nxui::Color(0.45f, 0.55f, 0.95f, 1.f),
         [this]() { openNotificationsSheet(); });
#ifdef SWITCHU_MENU
    if (m_core.launcher().suspendedTitleId() != 0) {
        tile(i18n.tr("cards.close_software", "Close software"), "trash", nxui::Color(0.85f, 0.2f, 0.2f, 1.f), [this]() {
            // The suspended title may live on another page: go there first.
            const std::uint64_t id = runningCardId();
            const int home = pages::isHomebrewId(id) ? AppConfig::CardsPrefs::kHomebrew
                           : m_core.config().cards.isMedia(id) ? AppConfig::CardsPrefs::kMedia
                                                               : AppConfig::CardsPrefs::kGames;
            if (m_catalog.indexOf(id) < 0)
                goToPage(home, 0);
            const int idx = m_catalog.indexOf(id);
            if (idx >= 0) {
                m_selected = idx;
                m_scroll = static_cast<float>(idx);
                m_closeConfirmQueued = true;
            }
        });
    }
#endif
    m_audio.playSfx(Sfx::ModalShow);
    m_dotsOpen = true;
    m_dotsIn = 0.f;
    m_dotsRow = 1;
    m_dotsCol = 0;
}

namespace {
constexpr int kDotsCols = 4;
// Dropdown under the "..." top button (PS5 layout: the button sits right of centre).
constexpr float kDotsW = 468.f, kDotsX = layout::kMenuX - 37.f, kDotsY = 74.f;
constexpr float kDotsTile = 102.f, kDotsGap = 9.f;

nxui::Rect dotsPanelRect(std::size_t tiles) {
    const int rows = static_cast<int>((tiles + kDotsCols - 1) / kDotsCols);
    const float h = 112.f + rows * (kDotsTile + kDotsGap) + 50.f;
    return {kDotsX, kDotsY, kDotsW, h};
}
} // namespace

bool CardsHomeActivity::handleDotsInput(nxui::Input& in) {
    if (!m_dotsOpen)
        return false;
    using B = nxui::Button;
    const auto shown = pages::shown(m_core.config().cards);
    const int tiles = static_cast<int>(m_dotsTiles.size());
    const nxui::Rect p = dotsPanelRect(m_dotsTiles.size());
    if (in.touchDown() || in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        if (!p.contains(x, y)) {
            m_dotsOpen = false;
            m_waitRelease = true;
            m_audio.playSfx(Sfx::ModalHide);
            return true;
        }
        if (in.touchUp()) {
            const float chipW = (p.width - 24.f - 9.f * 3.f) / 4.f;
            for (std::size_t c = 0; c < shown.size() && c < 4; ++c) {
                const nxui::Rect chip{p.x + 17.f + static_cast<float>(c) * (chipW + 9.f), p.y + 47.f, chipW, 52.f};
                if (chip.contains(x, y)) {
                    m_dotsOpen = false;
                    m_waitRelease = true;
                    goToPage(shown[c], 0);
                    m_audio.playSfx(Sfx::Activate);
                    return true;
                }
            }
            for (std::size_t i = 0; i < m_dotsTiles.size(); ++i) {
                const int row = static_cast<int>(i) / kDotsCols, col = static_cast<int>(i) % kDotsCols;
                const nxui::Rect t{p.x + 17.f + col * (kDotsTile + kDotsGap), p.y + 113.f + row * (kDotsTile + kDotsGap),
                                   kDotsTile, kDotsTile};
                if (t.contains(x, y)) {
                    m_dotsOpen = false;
                    m_waitRelease = true;
                    m_audio.playSfx(Sfx::Activate);
                    if (m_dotsTiles[i].run) m_dotsTiles[i].run();
                    return true;
                }
            }
        }
        return true;
    }
    if (in.isDown(B::B) || in.isDown(B::Plus)) {
        m_dotsOpen = false;
        m_waitRelease = true;
        m_audio.playSfx(Sfx::ModalHide);
        return true;
    }
    if (navigateDots(in, static_cast<int>(shown.size()), tiles, m_dotsRow, m_dotsCol)) {
        m_audio.playSfx(Sfx::Navigate);
        return true;
    }
    if (!in.isDown(B::A))
        return true;
    m_dotsOpen = false;
    m_waitRelease = true;
    m_audio.playSfx(Sfx::Activate);
    if (m_dotsRow == 0) {
        if (m_dotsCol >= 0 && m_dotsCol < static_cast<int>(shown.size()))
            goToPage(shown[static_cast<std::size_t>(m_dotsCol)], 0);
        return true;
    }
    const int i = (m_dotsRow - 1) * kDotsCols + m_dotsCol;
    if (i >= 0 && i < tiles && m_dotsTiles[static_cast<std::size_t>(i)].run) {
        auto run = m_dotsTiles[static_cast<std::size_t>(i)].run;
        run();
    }
    return true;
}

void CardsHomeActivity::drawDots(nxui::Renderer& ren) {
    const float a = motion::step(m_dotsIn, m_dotsOpen);
    if (a <= 0.f)
        return;
    auto& i18n = nxui::I18n::instance();
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.30f * a});
    nxui::Rect p = dotsPanelRect(m_dotsTiles.size());
    p.y -= 10.f * (1.f - a);
    ren.drawRoundedRect({p.x - 4.f, p.y + 10.f, p.width + 8.f, p.height + 4.f}, {0.f, 0.f, 0.f, 0.28f * a}, 24.f);
    ren.drawRoundedRect(p, {0.10f, 0.11f, 0.15f, 0.90f * a}, 20.f);
    ren.drawRoundedRectOutline(p, {1.f, 1.f, 1.f, 0.14f * a}, 20.f, 1.5f);
    // Pointer notch under the "..." button.
    ren.drawTriangle({layout::kMenuX - 10.f, p.y + 1.f}, {layout::kMenuX + 10.f, p.y + 1.f}, {layout::kMenuX, p.y - 9.f},
                     {0.10f, 0.11f, 0.15f, 0.90f * a});

    auto& sf = m_chrome.smallFont();
    auto& lf = m_chrome.labelFont();
    m_chrome.textMid(ren, sf, i18n.tr("cards.pages", "Pages"), p.x + 21.f, p.y + 29.f, white);

    const auto shown = pages::shown(m_core.config().cards);
    const float chipW = (p.width - 24.f - 9.f * 3.f) / 4.f;
    for (std::size_t c = 0; c < shown.size() && c < 4; ++c) {
        const int page = shown[c];
        const nxui::Rect chip{p.x + 17.f + static_cast<float>(c) * (chipW + 9.f), p.y + 47.f, chipW, 52.f};
        const bool current = page == m_page;
        const bool focus = m_dotsRow == 0 && m_dotsCol == static_cast<int>(c);
        ren.drawRoundedRect(chip, current ? CardsChrome::kWhite.withAlpha(0.95f * a) : nxui::Color{1.f, 1.f, 1.f, 0.10f * a},
                            26.f);
        if (focus)
            ren.drawRoundedRectOutline({chip.x - 3.f, chip.y - 3.f, chip.width + 6.f, chip.height + 6.f},
                                       CardsChrome::accent(a), 29.f, 2.5f);
        const std::string name = m_chrome.fit(sf, retro::pageName(page), chip.width - 12.f);
        const nxui::Color ink = current ? nxui::Color{0.08f, 0.09f, 0.12f, a} : white;
        m_chrome.textMid(ren, sf, name, chip.x + (chip.width - sf.measure(name).x) * 0.5f, chip.y + 26.f, ink);
    }

    for (std::size_t i = 0; i < m_dotsTiles.size(); ++i) {
        const int row = static_cast<int>(i) / kDotsCols, col = static_cast<int>(i) % kDotsCols;
        const nxui::Rect t{p.x + 17.f + col * (kDotsTile + kDotsGap), p.y + 113.f + row * (kDotsTile + kDotsGap),
                           kDotsTile, kDotsTile};
        const bool focus = m_dotsRow == row + 1 && m_dotsCol == col;
        ren.drawRoundedRect(t, {1.f, 1.f, 1.f, (focus ? 0.16f : 0.07f) * a}, 14.f);
        if (focus)
            ren.drawRoundedRectOutline(t, CardsChrome::kWhite.withAlpha(0.9f * a), 14.f, 2.f);
        const auto& d = m_dotsTiles[i];
        ren.drawCircle({t.x + t.width * 0.5f, t.y + 38.f}, 25.f, d.color.withAlpha(a), 32);
        m_chrome.icon(ren, d.icon, t.x + t.width * 0.5f, t.y + 38.f, 26.f, white);
        const std::string lbl = m_chrome.fit(sf, d.label, t.width - 8.f);
        m_chrome.textMid(ren, sf, lbl, t.x + (t.width - sf.measure(lbl).x) * 0.5f, t.y + 82.f, white);
    }

    std::vector<ui::glyph::ActionHint> hints{
        {ui::glyph::button(nxui::Button::A), i18n.tr("hint.select", "Select")},
        {ui::glyph::button(nxui::Button::B), i18n.tr("hint.back", "Back")},
    };
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, p.right() - 16.f, p.bottom() - 12.f, a);
}

// ── Pages (E1, C-PG-1/3/4/5) ────────────────────────────────────────────────
void CardsHomeActivity::goToPage(int page, int dir) {
    if (page == m_page)
        return;
    if (m_moving)
        finishMove(true);
    if (m_selected >= 0 && m_selected < m_catalog.count())
        m_pageFocus[m_page] = m_catalog.at(m_selected).app.titleId;
    if (dir == 0) {
        const auto list = pages::shown(m_core.config().cards);
        const auto a = std::find(list.begin(), list.end(), m_page);
        const auto b = std::find(list.begin(), list.end(), page);
        dir = b > a ? 1 : -1;
    }
    m_returnToLibrary = false;
    m_deferredPageFocus = 0; // explicit navigation supersedes a pending HOME focus
    m_page = page;
    m_catalog.setPage(page, m_core.config());
    const auto it = m_pageFocus.find(page);
    const int idx = it != m_pageFocus.end() ? m_catalog.indexOf(it->second) : -1;
    m_selected = std::max(0, idx);
    m_scroll = static_cast<float>(m_selected);
    m_pageDir = dir > 0 ? 1 : -1;
    m_pageIn = 0.f;
    m_panelZone = false;
    // The art on screen fades out from where it is (OmniLaunch-Mod).
    if (m_lastBgAlpha >= 0.05f && m_lastBgAlpha >= m_lastPrevAlpha) {
        m_bgPrevId = m_bgId;
        m_bgPrevStart = m_lastBgAlpha;
    } else if (m_lastPrevAlpha >= 0.05f) {
        m_bgPrevStart = m_lastPrevAlpha;
    } else {
        m_bgPrevId = 0;
        m_bgPrevStart = 0.f;
    }
    m_bgId = 0;
    m_bgChangedAt = m_time;
    m_detailChangedAt = m_time;
    m_pageChangedAt = m_time; // the install island shows its percentage for a while
    if (!m_pageQuiet)
        m_audio.playSfx(Sfx::SpaceChange);
    DebugLog::log("[cards] page %d (%d cards)", page, m_catalog.count());
}

void CardsHomeActivity::drawPageDots(nxui::Renderer& ren, const nxui::Rect& p) {
    const auto list = pages::shown(m_core.config().cards);
    const float gap = 14.f;
    float x = p.right() - 40.f - gap * static_cast<float>(list.size() - 1);
    for (int page : list) {
        const bool cur = page == m_page;
        ren.drawCircle({x, p.bottom() - 16.f}, cur ? 4.5f : 3.5f, {1.f, 1.f, 1.f, cur ? 0.95f : 0.35f}, 12);
        x += gap;
    }
}

void CardsHomeActivity::openSystemTile(std::uint64_t id) {
    using T = pages::SystemTile;
    const T tile = pages::systemTileOf(id);
    if (tile == T::News) {
        openNewsSheet();
        return;
    }
    // OmniLaunch-Mod tiles that open sheets of this menu.
    if (tile == T::Library) { openLibrary(); return; }
    if (tile == T::Album) { openShare(true); return; }
    if (tile == T::Music) { openMusicSheet(); return; }
    if (tile == T::Updates) { openHomebrewUpdates(); return; }
    if (tile == T::QuickSettings) { openQuickSettings(); return; }
    if (tile == T::Receive) { toggleReceive(); return; } // OmniLaunch-Mod: no screen, just on / off
    if (tile == T::LiveTv) { openLiveTv(); return; }
    if (tile == T::Users) {
        openUsersSheet();
        return;
    }
    if (tile == T::HomeSettings) {
        openSettingsSheet();
        return;
    }
    if (tile == T::Eshop || tile == T::SwitchOnline || tile == T::Friends) {
        auto& i18n = nxui::I18n::instance();
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(
            i18n.tr("cards.safe_blocked_title", "Online service unavailable"),
            i18n.tr("cards.safe_blocked_desc",
                    "This online service is blocked by default to protect your console from bans."),
            {{i18n.tr("button.ok", "OK"), []() {}, true}}, 0, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
#ifdef SWITCHU_MENU
    if (m_core.launcher().suspendedTitleId() != 0) {
        // An applet over suspended software needs the daemon's applet queue
        // (todo F1); refuse, as the launch path does.
        showSuspendedCloseDialog();
        return;
    }
    if (m_launching || m_leaving)
        return;
    m_audio.playSfx(Sfx::Activate);
    DebugLog::log("[cards] system tile %d", static_cast<int>(tile));
    // Save the leave frame first so the applet returns to this page and tile
    // (console run 2026-11-09: it came back to the Games page).
    m_launching = true;
    m_launchElapsed = 0.f;
    scheduleLeaveCapture([this, tile]() {
        auto& launcher = m_core.launcher();
        switch (tile) {
        case T::Album: launcher.launchAlbum(); break;
        case T::Controllers: launcher.launchControllerPairing(); break;
        case T::MiiEditor: launcher.launchMiiEditor(); break;
        case T::Internet: launcher.launchNetConnect(); break;
        default: m_launching = false; break;
        }
    });
#endif
}

// Media app fetch (TikTok, BrowseNX): a progress dialog says what is happening
// (downloading with size and percentage, then installing) and offers Cancel.
// When the app arrives it opens at once, as CardsNX, if nothing else has taken
// the screen meanwhile.
void CardsHomeActivity::stopBrowserDownload() {
    m_fetch.stop();
}

void CardsHomeActivity::startAppFetch(const CardEntry& card) {
    auto& i18n = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    if (m_fetch.running()) {
        showToast(i18n.tr("cards.downloading_app", "Downloading app..."));
        return;
    }
    if (!m_core.net().online()) {
        showToast(i18n.tr("cards.net_offline", "No internet connection"));
        return;
    }
    if (!m_fetch.start(m_core.net(), m_core.threadPool(), card.downloadUrl, card.homebrewPath, card.app.title))
        return;
    m_fetchCardId = card.app.titleId;
    if (!m_fetchProgress) {
        m_fetchProgress = std::make_shared<ProgressDialog>();
        m_fetchProgress->setFont(&m_font);
        m_fetchProgress->setSmallFont(&m_fontSmall);
        m_fetchProgress->setTheme(&m_overlayTheme);
        m_fetchProgress->setRect({0, 0, 1280, 720});
    }
    std::string title = i18n.tr("cards.fetch_title", "Getting {app}");
    if (const auto at = title.find("{app}"); at != std::string::npos)
        title.replace(at, 5, card.app.title);
    m_fetchProgress->show(title, i18n.tr("cards.fetch_connecting", "Connecting to GitHub..."), -1.f);
    m_fetchProgress->setCancelAction(i18n.tr("button.cancel", "Cancel"), [this]() {
        m_fetch.cancel();
        if (m_fetchProgress)
            m_fetchProgress->markCancelling(nxui::I18n::instance().tr("cards.fetch_cancelling", "Cancelling..."));
    });
    focusManager().setFocus(m_fetchProgress.get());
    DebugLog::log("[cards] fetch %s -> %s", card.downloadUrl.c_str(), card.homebrewPath.c_str());
}

void CardsHomeActivity::pollBrowserDownload() {
    auto& i18n = nxui::I18n::instance();
    const auto state = m_fetch.poll();
    if (state == home::AppFetch::Running) {
        if (m_fetchProgress && m_fetchProgress->isActive() && !m_fetchProgress->cancelRequested()) {
            std::string message;
            if (m_fetch.installing()) {
                message = i18n.tr("cards.fetch_installing", "Installing...");
            } else if (m_fetch.received() > 0) {
                char size[48];
                const double mb = static_cast<double>(m_fetch.received()) / (1024.0 * 1024.0);
                if (m_fetch.total() > 0)
                    std::snprintf(size, sizeof(size), " %.1f / %.1f MB", mb,
                                  static_cast<double>(m_fetch.total()) / (1024.0 * 1024.0));
                else
                    std::snprintf(size, sizeof(size), " %.1f MB", mb);
                message = i18n.tr("cards.fetch_downloading", "Downloading...") + size;
            } else {
                message = i18n.tr("cards.fetch_connecting", "Connecting to GitHub...");
            }
            m_fetchProgress->updateState(message, m_fetch.progress());
        }
        return;
    }
    if (state == home::AppFetch::Idle)
        return;
    if (m_fetchProgress)
        m_fetchProgress->hide();
    const std::uint64_t id = m_fetchCardId;
    m_fetchCardId = 0;
    if (state == home::AppFetch::Cancelled) {
        showToast(i18n.tr("cards.fetch_cancelled", "Download cancelled."));
        return;
    }
    if (state != home::AppFetch::Done) {
        showToast(i18n.tr("cards.download_failed", "Download failed."));
        return;
    }
    // The completed worker proves installation; no SD probe is needed here.
    m_catalog.noteInstalled(id);
    m_catalog.refreshPageFiles(m_core.threadPool(), m_core.config());
    m_catalog.rebuild(m_core.config());
    const bool busy = overlayActive(true) || m_sheet.isOpen() || m_musicSheet.isOpen() || m_newsSheet.isOpen() ||
                      m_dotsOpen || m_powerOpen || m_cardOptOpen || m_moving || m_launching || m_leaving ||
                      m_lock.isLocked();
    const int index = m_catalog.indexOf(id);
    if (busy || index < 0 || index != m_selected) {
        showToast(i18n.tr("cards.download_done", "Download complete!"));
        return;
    }
    launchTitle(m_catalog.at(index));
}
// ── Sort and Move mode (E2, C-IN-5) ─────────────────────────────────────────
void CardsHomeActivity::openSortSheet() {
    auto& i18n = nxui::I18n::instance();
    if (m_page == AppConfig::CardsPrefs::kNintendo)
        return;
    if (m_page == AppConfig::CardsPrefs::kMedia) {
        showToast(i18n.tr("cards.media_order", "Media keeps your order: + > Move"));
        return;
    }
    if (!m_userSelect)
        return;
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(
        i18n.tr("cards.sort", "Sort"),
        i18n.tr("cards.sort_desc", "Choose the order of your software."),
        {
            {i18n.tr("cards.sort_recent", "Last played"), [this]() { applySort(0); }, true},
            {i18n.tr("cards.sort_title", "Title"), [this]() { applySort(1); }, true},
            {i18n.tr("cards.sort_played", "Most played"), [this]() { applySort(2); }, true},
            {i18n.tr("cards.sort_mine", "My order"), [this]() { applySort(3); }, true},
        },
        m_core.config().cardsSort, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::applySort(int mode) {
    auto& config = m_core.config();
    if (config.cardsSort == mode)
        return;
    // "My order" chosen for the first time starts from what is shown now.
    if (mode == 3 && config.cards.gamesOrder.empty() && m_page == AppConfig::CardsPrefs::kGames)
        config.cards.gamesOrder = m_catalog.pageIds();
    config.cardsSort = mode;
    saveConfig("cards sort");
    if (m_catalog.count() == 0)
        return;
    const std::uint64_t keep = m_catalog.at(m_selected).app.titleId;
    m_catalog.sort(config);
    const int index = m_catalog.indexOf(keep);
    m_selected = index >= 0 ? index : 0;
    m_scroll = static_cast<float>(m_selected);
    DebugLog::log("[cards] sort %d", mode);
}

void CardsHomeActivity::startMove() {
    if (m_catalog.count() < 2)
        return;
    m_moveBackup = m_catalog.pageIds();
    m_moving = true;
    m_moveFrom = m_selected;
    m_panelZone = false;
    m_topZone = false;
    m_repeatDir = 0;
    m_audio.playSfx(Sfx::Activate);
}

void CardsHomeActivity::finishMove(bool keep) {
    if (!m_moving)
        return;
    m_moving = false;
    m_repeatDir = 0;
    auto& config = m_core.config();
    if (!keep) {
        const std::uint64_t id = m_catalog.count() > 0 ? m_catalog.at(m_selected).app.titleId : 0;
        // Put every card back where it was (selection sort by backup order).
        for (int i = 0; i < m_catalog.count() && i < static_cast<int>(m_moveBackup.size()); ++i) {
            const int at = m_catalog.indexOf(m_moveBackup[static_cast<std::size_t>(i)]);
            if (at >= 0 && at != i)
                m_catalog.swapEntries(i, at);
        }
        if (m_playtimeSortDeferred && config.cardsSort == 2)
            m_catalog.sort(config);
        m_playtimeSortDeferred = false;
        m_selected = std::max(0, m_catalog.indexOf(id));
        m_scroll = static_cast<float>(m_selected);
        m_audio.playSfx(Sfx::ModalHide);
        return;
    }
    const auto ids = m_catalog.pageIds();
    if (ids == m_moveBackup) {
        if (m_playtimeSortDeferred && config.cardsSort == 2) {
            const auto id = m_catalog.at(m_selected).app.titleId;
            m_catalog.sort(config);
            m_selected = std::max(0, m_catalog.indexOf(id));
        }
        m_playtimeSortDeferred = false;
        return;
    }
    m_playtimeSortDeferred = false;
    // Media has its own hand order; the other pages share one: only this
    // page's ids are replaced, the rest stay after them.
    auto& order = m_page == AppConfig::CardsPrefs::kMedia ? config.cards.mediaOrder : config.cards.gamesOrder;
    const std::unordered_set<std::uint64_t> here(ids.begin(), ids.end());
    std::vector<std::uint64_t> merged = ids;
    for (std::uint64_t id : order)
        if (!here.count(id))
            merged.push_back(id);
    std::erase(merged, pages::libraryId());
    order = std::move(merged);
    if (m_page == AppConfig::CardsPrefs::kGames || m_libraryOpen)
        config.cardsSort = 3; // C-PG-1: moving a card makes "my order" the sort
    saveConfig("cards move");
    m_audio.playSfx(Sfx::ConfirmPositive);
    DebugLog::log("[cards] move saved (page %d)", m_page);
}

void CardsHomeActivity::handleMoveInput() {
    auto& in = app().input();
    using B = nxui::Button;
    if (in.isDown(B::B)) {
        finishMove(false);
        return;
    }
    if (in.isDown(B::A) || in.isDown(B::Plus)) {
        finishMove(true);
        return;
    }
    const bool left = in.isHeld(B::DLeft) || in.isHeld(B::LStickL);
    const bool right = in.isHeld(B::DRight) || in.isHeld(B::LStickR);
    // In the Game library (a grid) up / down carry the game a whole row.
    const bool up = m_libraryOpen && (in.isHeld(B::DUp) || in.isHeld(B::LStickU));
    const bool down = m_libraryOpen && (in.isHeld(B::DDown) || in.isHeld(B::LStickD));
    const int cols = m_libraryOpen ? layout::kLibCols : 1;
    const int dir = left != right ? (left ? -1 : 1) : up != down ? (up ? -cols : cols) : 0;
    auto carry = [this](int d) {
        const int step = d > 0 ? 1 : -1;
        int at = m_selected;
        for (int k = 0; k != d; k += step) { // one swap at a time keeps the others in order
            const int next = at + step;
            if (next < 0 || next >= m_catalog.count() ||
                m_catalog.at(next).app.titleId == pages::libraryId())
                break;
            m_catalog.swapEntries(at, next);
            at = next;
        }
        if (at == m_selected)
            return;
        m_selected = at;
        if (m_libraryOpen) {
            const int row = m_selected / layout::kLibCols;
            const float top = m_libraryScroll;
            if (row < top) m_libraryScroll = static_cast<float>(row);
            else if (row > top + (layout::kLibRowsVisible - 2))
                m_libraryScroll = static_cast<float>(row - (layout::kLibRowsVisible - 2));
        }
        m_audio.playSfx(Sfx::Navigate);
    };
    if (const int step = heldStep(dir, kMoveRepeatDelay, kMoveRepeatRate))
        carry(step);
}

void CardsHomeActivity::startFraming(std::uint64_t titleId) {
    auto& t = nxui::I18n::instance();
    if (titleId == 0 || titleId != m_bgId || !m_art.background(titleId)) {
        showToast(t.tr("cards.bg_adjust_none", "This title has no background picture yet"));
        return;
    }
    m_core.config().cards.artFrame(titleId, m_frame[0], m_frame[1], m_frame[2]);
    m_frameId = titleId;
    m_framing = true;
    m_waitRelease = true;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::handleFramingInput(float dt) {
    auto& in = app().input();
    using B = nxui::Button;
    if (in.isDown(B::B)) {
        m_framing = false;
        m_audio.playSfx(Sfx::ToggleOff);
        m_waitRelease = true;
        return;
    }
    if (in.isDown(B::A)) {
        m_core.config().cards.setArtFrame(m_frameId, m_frame[0], m_frame[1], m_frame[2]);
        saveConfig("cards art framing");
        m_framing = false;
        m_audio.playSfx(Sfx::ThemeToggle);
        m_waitRelease = true;
        showToast(nxui::I18n::instance().tr("cards.bg_adjust_saved", "Background adjusted"));
        return;
    }
    if (in.isDown(B::Y)) {
        m_frame[0] = m_frame[1] = 0.f;
        m_frame[2] = 1.f;
        m_audio.playSfx(Sfx::Navigate);
    }
    float dx = in.leftStickX(), dy = -in.leftStickY();
    if (std::fabs(dx) < 0.15f) dx = 0.f;
    if (std::fabs(dy) < 0.15f) dy = 0.f;
    if (in.isHeld(B::DLeft)) dx = -1.f;
    if (in.isHeld(B::DRight)) dx = 1.f;
    if (in.isHeld(B::DUp)) dy = -1.f;
    if (in.isHeld(B::DDown)) dy = 1.f;
    // Slower the more it is zoomed, so the picture moves at a steady pace.
    const float speed = 0.45f / m_frame[2];
    m_frame[0] = std::clamp(m_frame[0] + dx * speed * dt, -0.5f, 0.5f);
    m_frame[1] = std::clamp(m_frame[1] + dy * speed * dt, -0.5f, 0.5f);
    float dz = 0.f;
    if (in.isHeld(B::R) || in.isHeld(B::ZR)) dz += 1.f;
    if (in.isHeld(B::L) || in.isHeld(B::ZL)) dz -= 1.f;
    const float ry = in.rightStickY();
    if (std::fabs(ry) > 0.2f) dz += ry;
    m_frame[2] = std::clamp(m_frame[2] + dz * 0.8f * dt, 1.f, 2.5f);
}

void CardsHomeActivity::drawFramingHint(nxui::Renderer& ren) {
    auto& i18n = nxui::I18n::instance();
    const std::string hint = i18n.tr("cards.bg_adjust_hint",
                                     "D-Pad  Move     L/R  Zoom     Y  Reset     A  Save     B  Cancel");
    auto& f = m_chrome.labelFont();
    const float w = f.measure(hint).x + 48.f;
    const nxui::Rect box{640.f - w * 0.5f, 650.f, w, 44.f};
    ren.drawRoundedRect(box, {0.05f, 0.06f, 0.09f, 0.78f}, 22.f);
    m_chrome.textMid(ren, f, hint, box.x + 24.f, box.y + 22.f, CardsChrome::kWhite);
    char zoom[32];
    std::snprintf(zoom, sizeof(zoom), "%d %%", static_cast<int>(std::lround(m_frame[2] * 100.f)));
    const float zw = f.measure(zoom).x + 32.f;
    const nxui::Rect zb{1280.f - 40.f - zw, 40.f, zw, 40.f};
    ren.drawRoundedRect(zb, {0.05f, 0.06f, 0.09f, 0.70f}, 20.f);
    m_chrome.textMid(ren, f, zoom, zb.x + 16.f, zb.y + 20.f, CardsChrome::kWhite);
}

void CardsHomeActivity::drawMoveHint(nxui::Renderer& ren) {
    if (!m_moving)
        return;
    auto& i18n = nxui::I18n::instance();
    const std::string hint = m_libraryOpen
        ? i18n.tr("cards.move_hint_grid", "D-Pad  Move     A  Drop     B  Cancel")
        : i18n.tr("cards.move_hint", "Left/Right  Move     A  Drop     B  Cancel");
    auto& f = m_chrome.labelFont();
    const float w = f.measure(hint).x + 48.f;
    const nxui::Rect box{640.f - w * 0.5f, 272.f, w, 44.f};
    ren.drawRoundedRect(box, CardsChrome::accent(0.85f), 22.f);
    m_chrome.textMid(ren, f, hint, box.x + 24.f, box.y + 22.f, CardsChrome::kWhite);
}

// ── Card options (HomeNX build 185 parity modal, C-UI-3) ───────────────────
namespace {
const nxui::Rect kOptCard{200.f, 84.f, 880.f, 552.f}; // a little narrower (OmniLaunch-Mod)

} // namespace

void CardsHomeActivity::reopenCardOptions() {
    const CardOptReturn r = m_cardOptReturn;
    m_cardOptReturn.valid = false;
    if (!r.valid || m_selected < 0 || m_selected >= m_catalog.count() || m_catalog.at(m_selected).app.titleId != r.id)
        return;
    openCardOptions(r.full);
    m_cardOptFromQuick = r.fromQuick;
    m_cardOptSel = std::clamp(r.sel, 0, std::max(0, static_cast<int>(m_cardOptItems.size()) - 1));
}

void CardsHomeActivity::closeCardOptions() {
    m_cardOptOpen = false;
    m_waitRelease = true;
    if (!m_cardOptSwitching)
        m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::openHomebrewOptions() {
    openCardOptions();
}

void CardsHomeActivity::openCardOptions(bool full) {
    if (m_selected < 0 || m_selected >= m_catalog.count())
        return;
    m_cardOptFull = full;
    m_cardOptFromQuick = false;
    auto& i18n = nxui::I18n::instance();
    const CardEntry& card = m_catalog.at(m_selected);
    const std::uint64_t titleId = card.app.titleId;
    const std::string title = card.app.steamGridDbTitle(m_core.config().steamGridDbLanguage);
    const std::string path = card.homebrewPath;
    m_cardOptIndex = m_selected;
    m_cardOptTitleId = titleId;
    m_cardOptTitle = title;
    m_cardOptVersion = card.version;
    m_cardOptAuthor = card.author;
    m_cardOptIsHomebrew = card.isHomebrew;
    m_cardOptSystem = card.system;
    m_cardOptItems.clear();

    m_optGroup = 0;
    auto add = [this](std::string label, const char* icon, std::function<void()> fn, bool danger = false, bool primary = false) {
        CardOptionItem item;
        item.label = std::move(label);
        item.icon = icon;
        item.run = std::move(fn);
        item.danger = danger;
        item.primary = primary;
        item.group = m_optGroup;
        m_cardOptItems.push_back(std::move(item));
    };

#ifdef SWITCHU_MENU
    const bool suspended = isRunningCard(titleId);
#else
    const bool suspended = false;
#endif

    // Primary: Play / Resume / Open
    const std::string playLabel = suspended ? i18n.tr("cards.resume", "Resume")
                                : ((card.isHomebrew || card.system) ? i18n.tr("cards.open", "Open")
                                                                     : i18n.tr("cards.play", "Play"));
    add(playLabel, "play", [this]() {
        closeCardOptions();
        activateSelected();
    }, false, true);

    // HomeNX: each kind of card has its own menu. An applet (Nintendo page
    // tile) only moves, renames and goes on the panel button.
    auto panelPin = [&]() {
        const auto& pins = m_core.config().cards.panelPins;
        const bool isPinned = std::find(pins.begin(), pins.end(), titleId) != pins.end();
        const int idx = m_selected;
        add(isPinned ? i18n.tr("cards.panel_unpin2", "Remove from the shortcuts")
                     : i18n.tr("cards.panel_pin2", "Add next to Play"), "copy", [this, idx]() {
            closeCardOptions();
            if (idx >= 0 && idx < m_catalog.count())
                togglePin(m_catalog.at(idx));
        });
    };
    if (card.system) {
        m_optGroup = 1;
        add(i18n.tr("cards.opt_move", "Move"), "arrows", [this]() {
            closeCardOptions();
            startMove();
        });
        add(i18n.tr("dialog.details_rename", "Rename"), "tag", [this]() {
            closeCardOptions();
            renameSelected();
        });
        (void)panelPin; // shortcuts next to Play are gone (OmniLaunch-Mod)
        m_optGroup = 3;
        if (titleId == pages::systemId(pages::SystemTile::Receive))
            addReceiveOptions(m_cardOptItems);
        m_optGroup = 2;
        // Your own picture as this tile's icon (OmniLaunch-Mod), like a game.
        if (titleId != pages::libraryId())
            add(i18n.tr("cards.icon_from_sd", "Icon from the SD card"), "copy", [this, titleId]() {
                closeCardOptions();
                openLocalImagePicker(titleId, SteamGridDbManager::ArtworkKind::Icon);
            });
        // A picture of your own as this tile's background (OmniLaunch-Mod).
        add(i18n.tr("cards.bg_from_sd", "Background from the SD card"), "sun", [this, titleId]() {
            closeCardOptions();
            openLocalImagePicker(titleId, SteamGridDbManager::ArtworkKind::Hero);
        });
        finishCardOptions(full, playLabel);
        return;
    }

    // Update (homebrew with known update)
    if (card.isHomebrew && homebrewHasUpdate(path, card.version)) {
        add(i18n.tr("cards.hb_update_one", "Update"), "restart", [this, path]() {
            closeCardOptions();
            installHomebrewUpdates({path});
        });
    }

#ifdef SWITCHU_MENU
    if (suspended) {
        add(i18n.tr("cards.close_software", "Close software"), "power", [this]() {
            closeCardOptions();
            m_closeConfirmQueued = true;
        }, true);
    }
#endif

#ifdef SWITCHU_MENU
    // Game card: install it on the console (OmniLaunch-Mod), or stop that.
    if (card.app.isGameCardInserted() && !card.isRom) {
        if (cartInstallActive() && m_cartInstall.id == titleId) {
            add(i18n.tr("cards.install_cancel", "Stop installing"), "power", [this]() {
                closeCardOptions();
                cancelCartInstall();
            }, true);
        } else {
            add(i18n.tr("cards.install_opt", "Install on the console"), "download", [this, titleId]() {
                m_cardOptReturn.valid = false;
                closeCardOptions();
                const int at = m_catalog.indexOf(titleId);
                askCartInstall(titleId, at >= 0 ? m_catalog.at(at).app.title : std::string());
            });
        }
        m_cardOptItems.back().essential = true;
    }
#endif

    // HomeNX order. Homebrew: Move, Rename, Panel button, Move to Games,
    // Move to Media, New pictures, Card image, Background image, Show as
    // card image, Delete. Games: Move, Rename, Move to Games/Homebrew (or
    // Media), New pictures, Card image, Title image, Background, Achievements.
    // HomeNX order, grouped (OmniLaunch-Mod): organise, then pictures, then
    // the rest, Delete last.
    m_optGroup = 1;
    add(i18n.tr("cards.opt_move", "Move"), "arrows", [this]() {
        closeCardOptions();
        startMove();
    });
    if (!card.isRom && !card.needsDownload)
        add(i18n.tr("cards.opt_move_tab", "Move to tab"), "dots", [this, titleId]() {
            closeCardOptions();
            openMoveToTabSheet(titleId);
        });
    add(i18n.tr("dialog.details_rename", "Rename"), "tag", [this]() {
        closeCardOptions();
        renameSelected();
    });
    if (card.isHomebrew)
        (void)panelPin; // shortcuts next to Play are gone (OmniLaunch-Mod)

    // Pictures: the same list for every game, whatever its tab
    // (OmniLaunch-Mod). Only where they come from changes (artOnline).
    m_optGroup = 2;
    if (artOnline(card))
        add(i18n.tr("cards.opt_new_pictures", "Download new pictures"), "restart", [this, titleId, title]() {
            closeCardOptions();
            downloadSingleTitleArt(titleId, title);
        });
    using Art = SteamGridDbManager::ArtworkKind;
    auto picture = [&](const char* key, const char* fallback, const char* icon, Art kind) {
        add(i18n.tr(key, fallback), icon, [this, titleId, kind]() {
            closeCardOptions();
            openArtKindSheet(titleId, kind);
        });
    };
    picture("cards.art_kind_icon", "Icon", "copy", Art::Icon);
    picture("cards.art_kind_cover", "Cover", "copy", Art::Cover);
    picture("cards.art_kind_hero", "Background", "sun", Art::Hero);
    picture("cards.art_kind_logo", "Title logo", "tag", Art::Logo);
    add(i18n.tr("cards.bg_adjust", "Adjust background"), "arrows", [this, titleId]() {
        m_cardOptReturn.valid = false;
        closeCardOptions();
        startFraming(titleId);
    });
    add(i18n.tr("cards.art_choices", "Images"), "copy", [this, titleId]() {
        closeCardOptions();
        openArtSheet(titleId);
    });

    m_optGroup = 3;
    if (card.isHomebrew && m_core.config().closeHomebrewOnHome && !path.empty()) {
        // OmniLaunch-Mod: this homebrew stays open behind HOME (a player, a
        // download...) or closes like the rest.
        const bool keep = m_core.config().keepHomebrewOpen(path);
        add(i18n.tr("cards.hb_keep_open", "On HOME") + ": " +
                (keep ? i18n.tr("cards.hb_keep", "keep open") : i18n.tr("cards.hb_close", "close")),
            "home", [this, path, keep]() {
                auto& rules = m_core.config().homebrewOpenRules;
                rules.erase(std::remove_if(rules.begin(), rules.end(),
                                           [&path](const std::string& r) { return r.size() > 1 && r.substr(1) == path; }),
                            rules.end());
                rules.push_back((keep ? "-" : "+") + path);
                m_audio.playSfx(keep ? Sfx::ToggleOff : Sfx::ThemeToggle);
                saveConfig("homebrew open rule");
                closeCardOptions();
                showToast(nxui::I18n::instance().tr(keep ? "cards.hb_will_close" : "cards.hb_will_stay",
                                                    keep ? "It will close when you go back to HOME"
                                                         : "It will stay open when you go back to HOME"));
            });
    }

    // Delete
    m_optGroup = 9;
#ifdef SWITCHU_MENU
    if (card.isHomebrew) {
        if (!suspended) {
            add(i18n.tr("cards.hb_delete", "Delete"), "trash", [this, path, title, titleId]() {
                closeCardOptions();
                if (!m_userSelect) return;
                auto& t = nxui::I18n::instance();
                m_audio.playSfx(Sfx::ModalShow);
                m_userSelect->show(
                    t.tr("cards.hb_delete_title", "Delete homebrew?"),
                    title,
                    {{t.tr("button.cancel", "Cancel"), []() {}, true},
                     {t.tr("cards.hb_delete_confirm", "Delete"), [this, path, title, titleId]() {
                          if (m_hbFuture.valid() &&
                              m_hbFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                              showToast(nxui::I18n::instance().tr("cards.hb_delete_busy",
                                                                  "Wait for the homebrew update to finish"));
                              return;
                          }
                          std::error_code ec;
                          std::filesystem::path p(path);
                          std::string parent = p.parent_path().string();
                          std::string grandparent = p.parent_path().parent_path().string();
                          bool ok = false;
                          if (grandparent == "sdmc:/switch" && !switchu::titles::isProtectedSwitchDir(p.parent_path().filename().string())) {
                              ok = switchu::removeRecursive(parent);
                          } else {
                              ok = std::filesystem::remove(path, ec) && !ec;
                          }
                          switchu::commitSdCard("cards homebrew delete");
                          DebugLog::log("[cards] homebrew delete %s: %s", path.c_str(), ok ? "ok" : "failed");
                          auto& tt = nxui::I18n::instance();
                          if (!ok) {
                              showToast(tt.tr("cards.hb_delete_failed", "The homebrew could not be deleted"));
                              return;
                          }
                          if (m_core.config().cards.panelTitleId == titleId)
                              m_core.config().cards.panelTitleId = 0;
                          {
                              auto& c = m_core.config().cards;
                              c.panelPinIcons.resize(c.panelPins.size());
                              for (std::size_t k = 0; k < c.panelPins.size(); ++k)
                                  if (c.panelPins[k] == titleId) {
                                      c.panelPins.erase(c.panelPins.begin() + static_cast<std::ptrdiff_t>(k));
                                      c.panelPinIcons.erase(c.panelPinIcons.begin() + static_cast<std::ptrdiff_t>(k));
                                      break;
                                  }
                          }
                          m_catalog.setPage(m_page, m_core.config());
                          m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
                          m_scroll = static_cast<float>(m_selected);
                          showToast(tt.tr("cards.hb_deleted", "Deleted") + ": " + title);
                     }, true}},
                    0, {});
                focusManager().setFocus(m_userSelect.get());
            }, true);
        }
    } else {
        // Game cards too (OmniLaunch-Mod): removes its icon, updates and DLC
        // from the console; the cartridge itself is not touched.
        if (!suspended) {
            add(i18n.tr("game.delete_software", "Delete"), "trash", [this, titleId]() {
                closeCardOptions();
                m_deleteConfirmId = titleId;
            }, true);
        }
    }
#endif

    finishCardOptions(full, playLabel);
}

// Receive on / off (OmniLaunch-Mod): the tile and its menu. On, the
// console listens for LocalSend in the background; the island and the HOME
// button light show it, and a request asks wherever you are.
void CardsHomeActivity::toggleReceive() {
    auto& cfg = m_core.config();
    auto& t = nxui::I18n::instance();
    cfg.receiveInBackground = !cfg.receiveInBackground;
    cfg.receiveBgUntil = cfg.receiveInBackground && cfg.receiveBgMinutes > 0
        ? static_cast<std::int64_t>(std::time(nullptr)) + cfg.receiveBgMinutes * 60 : 0;
    saveConfig("cards receive");
    if (cfg.receiveInBackground) {
        startBackgroundReceive();
        m_audio.playSfx(Sfx::ThemeToggle);
        showToast(t.tr("cards.receive_on", "Receive on: send from LocalSend to \"") +
                      t.tr("cards.receive_alias", "Nintendo Switch") + "\"", "download");
    } else {
        if (m_receiver) {
            m_receiver->reject();
            m_receiver->stop();
        }
        m_status.receiveProgress = -1.f;
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(t.tr("cards.receive_off", "Receive off"), "download");
    }
}

// Receive files options (OmniLaunch-Mod), added to its tile's menu.
void CardsHomeActivity::addReceiveOptions(std::vector<CardOptionItem>& items) {
    auto& i18n = nxui::I18n::instance();
    auto& c = m_core.config();
    auto add = [&items](std::string label, const char* icon, std::function<void()> fn) {
        CardOptionItem item;
        item.label = std::move(label);
        item.icon = icon;
        item.run = std::move(fn);
        item.essential = true;
        item.group = 3;
        items.push_back(std::move(item));
    };
    // Receive (OmniLaunch-Mod): on or off; while on, the console shows up
    // in LocalSend and files arrive whatever is on screen.
    add(i18n.tr("cards.receive_title", "Receive") + ": " +
            (c.receiveInBackground ? i18n.tr("cards.on", "On") : i18n.tr("cards.off", "Off")),
        "download", [this]() { toggleReceive(); });
    // And how long it stays on: always, or 5 / 15 / 30 minutes.
    add(i18n.tr("cards.receive_for", "Stays on") + ": " +
            (c.receiveBgMinutes <= 0 ? i18n.tr("cards.receive_always", "Always")
                                     : std::to_string(c.receiveBgMinutes) + " min"),
        "moon", [this]() {
            auto& cfg = m_core.config();
            static const int kSteps[] = {0, 5, 15, 30}; // 0 always
            int cur = 0;
            for (int i = 0; i < 4; ++i) if (cfg.receiveBgMinutes == kSteps[i]) cur = i;
            cfg.receiveBgMinutes = kSteps[(cur + 1) % 4];
            if (cfg.receiveInBackground)
                cfg.receiveBgUntil = cfg.receiveBgMinutes > 0
                    ? static_cast<std::int64_t>(std::time(nullptr)) + cfg.receiveBgMinutes * 60 : 0;
            m_audio.playSfx(Sfx::Navigate);
            saveConfig("cards receive time");
        });
    // Send captures to a phone or a computer (OmniLaunch-Mod).
    add(i18n.tr("cards.share_title", "Send captures"), "copy", [this]() { openShare(); });
    add(i18n.tr("cards.receive_led", "HOME button light") + ": " +
            (c.receiveLed ? i18n.tr("cards.on", "On") : i18n.tr("cards.off", "Off")),
        "sun", [this]() {
            auto& cfg = m_core.config();
            cfg.receiveLed = !cfg.receiveLed;
            m_audio.playSfx(cfg.receiveLed ? Sfx::ThemeToggle : Sfx::ToggleOff);
            saveConfig("cards receive led");
        });
    add(i18n.tr("cards.receive_auto", "Accept automatically") + ": " +
            (c.receiveAutoAccept ? i18n.tr("cards.on", "On") : i18n.tr("cards.off", "Off")),
        "copy", [this]() {
            auto& cfg = m_core.config();
            cfg.receiveAutoAccept = !cfg.receiveAutoAccept;
            m_audio.playSfx(cfg.receiveAutoAccept ? Sfx::ThemeToggle : Sfx::ToggleOff);
            saveConfig("cards receive auto");
        });
}

// Last step of the card menu: the quick view keeps only the main actions
// (and anything marked essential), then "More options". (OmniLaunch-Mod)
void CardsHomeActivity::finishCardOptions(bool full, const std::string& playLabel) {
    auto& i18n = nxui::I18n::instance();
    // In order of use: the main actions, organise, pictures, the rest, and
    // Delete always last (OmniLaunch-Mod).
    std::stable_sort(m_cardOptItems.begin(), m_cardOptItems.end(),
                     [](const CardOptionItem& a, const CardOptionItem& b) { return a.group < b.group; });
    if (!full) {
        const std::string keep[] = {
            playLabel,
            i18n.tr("cards.opt_move", "Move"),
            i18n.tr("cards.close_software", "Close software"),
            i18n.tr("cards.hb_update_one", "Update"),
        };
        std::vector<CardOptionItem> quick, del;
        for (auto& item : m_cardOptItems) {
            if (item.group == 9)
                del.push_back(std::move(item));
            else if (item.essential || std::find(std::begin(keep), std::end(keep), item.label) != std::end(keep))
                quick.push_back(std::move(item));
        }
        CardOptionItem more;
        more.label = i18n.tr("cards.opt_more", "More options");
        more.icon = "dots";
        more.group = 3;
        more.run = [this]() {
            m_cardOptReturn.valid = false;
            m_cardOptSwitching = true; // same window: only the list changes
            openCardOptions(true);
            m_cardOptFromQuick = true; // B comes back to the short menu
        };
        quick.push_back(std::move(more));
        for (auto& d : del)
            quick.push_back(std::move(d));
        m_cardOptItems = std::move(quick);
    }
    m_cardOptSel = 0;
    m_cardOptScroll = 0.f;
    m_cardOptListIn = 0.f;
    if (m_cardOptSwitching) {
        // Short menu <-> all options (OmniLaunch-Mod): the window stays put
        // (no new backdrop, no fade); only the list slides in softly.
        m_cardOptSwitching = false;
        m_cardOptOpen = true;
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    m_cardOptIn = 0.f;
    m_popupBackdropValid = false;
    m_cardOptOpen = true;
    m_audio.playSfx(Sfx::ModalShow);
}

bool CardsHomeActivity::handleCardOptionsInput(nxui::Input& in) {
    if (!m_cardOptOpen) return false;
    using B = nxui::Button;
    const int n = static_cast<int>(m_cardOptItems.size());
    if (in.touchDown() || in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        if (!kOptCard.contains(x, y)) {
            closeCardOptions();
            return true;
        }
        if (in.touchUp()) {
            for (std::size_t i = 0; i < m_cardOptItems.size(); ++i) {
                const nxui::Rect r = i < m_cardOptQuickRects.size() ? m_cardOptQuickRects[i] : nxui::Rect();
                if (r.contains(x, y)) {
                    m_cardOptSel = static_cast<int>(i);
                    auto run = m_cardOptItems[i].run;
                    m_cardOptReturn = {true, m_cardOptFull, static_cast<int>(i),
                                       m_selected >= 0 && m_selected < m_catalog.count()
                                           ? m_catalog.at(m_selected).app.titleId : 0, m_cardOptFromQuick};
                    closeCardOptions();
                    if (run) run();
                    return true;
                }
            }
        }
        return true;
    }
    const bool up = in.isDown(B::DUp) || in.isDown(B::LStickU);
    const bool down = in.isDown(B::DDown) || in.isDown(B::LStickD);
    const bool left = in.isDown(B::DLeft) || in.isDown(B::LStickL);
    const bool right = in.isDown(B::DRight) || in.isDown(B::LStickR);
    int s = m_cardOptSel;
    // One list, top to bottom (OmniLaunch-Mod); it wraps around.
    if ((up || left) && n > 0) s = s > 0 ? s - 1 : n - 1;
    else if ((down || right) && n > 0) s = s + 1 < n ? s + 1 : 0;
    if (s != m_cardOptSel) {
        m_cardOptSel = s;
        m_audio.playSfx(Sfx::Navigate);
    }
    if (in.isDown(B::B) && m_cardOptFull && m_cardOptFromQuick) {
        // All options came from the short menu: one step back to it, on
        // "More options".
        m_cardOptFromQuick = false;
        m_cardOptSwitching = true;
        openCardOptions(false);
        for (std::size_t i = 0; i < m_cardOptItems.size(); i++)
            if (m_cardOptItems[i].group == 3 && std::string(m_cardOptItems[i].icon ? m_cardOptItems[i].icon : "") == "dots")
                m_cardOptSel = static_cast<int>(i);
        return true;
    }
    if (in.isDown(B::B) || in.isDown(B::Plus)) {
        m_cardOptReturn.valid = false; // closed on purpose: nothing to come back to
        m_cardOptFromQuick = false;
        closeCardOptions();
        return true;
    }
    if (in.isDown(B::A) && m_cardOptSel >= 0 && m_cardOptSel < n) {
        auto run = m_cardOptItems[static_cast<std::size_t>(m_cardOptSel)].run;
        m_cardOptReturn = {true, m_cardOptFull, m_cardOptSel,
                           m_selected >= 0 && m_selected < m_catalog.count() ? m_catalog.at(m_selected).app.titleId : 0, m_cardOptFromQuick};
        closeCardOptions();
        if (run) run();
        return true;
    }
    return true;
}

void CardsHomeActivity::drawCardOptions(nxui::Renderer& ren) {
    const float a = motion::step(m_cardOptIn, m_cardOptOpen);
    if (a <= 0.f) return;

    const nxui::Rect card = kOptCard;
    drawGlassCard(ren, card, 32.f, a);
    const std::uint64_t id = m_cardOptTitleId;

    // Left: the cover with the facts under it. Right: the title and one list
    // of actions, grouped, Delete last (OmniLaunch-Mod).
    // Left column: the cover, then the facts under it, one per line.
    constexpr float kLeftW = 270.f;
    // Games show their box art; apps, homebrew, system tiles and everything
    // off the Games page show their square tile, as in the row (OmniLaunch-Mod).
    const bool squareTile = m_cardOptSystem || m_page != AppConfig::CardsPrefs::kGames || !m_art.cover(id);
    const nxui::Rect art = squareTile
        ? nxui::Rect{card.x + 40.f + (kLeftW - 200.f) * 0.5f, card.y + 40.f, 200.f, 200.f}
        : nxui::Rect{card.x + 40.f + (kLeftW - 180.f) * 0.5f, card.y + 40.f, 180.f, 252.f};
    ren.drawRoundedRect({art.x - 3.f, art.y + 8.f, art.width + 6.f, art.height + 6.f},
                        {0.f, 0.f, 0.f, 0.32f * a}, 27.f);
    if (!squareTile) {
        CardsChrome::drawCover(ren, m_art.cover(id), art, 24.f, CardsChrome::kWhite.withAlpha(a));
    } else if (m_cardOptIndex >= 0 && m_cardOptIndex < m_catalog.count()) {
        // The tile of the row, drawn with the window's own fade from the
        // first frame to the last, as the cover on the Games page (it used
        // to switch to the row's tile, with its dimming, once the window
        // was in, and back as it left: a blink).
        const auto& e = m_catalog.at(m_cardOptIndex);
        const nxui::Color w = CardsChrome::kWhite.withAlpha(a);
        const bool hasIcon = e.icon && e.icon->valid();
        if (hasIcon && (!e.system || e.customIcon) && !e.needsDownload) {
            ren.drawTextureRounded(e.icon.get(), art, 24.f, w);
        } else {
            ren.drawRoundedRect(art, {0.20f, 0.23f, 0.31f, 0.88f * a}, 24.f);
            ren.drawRoundedRectOutline(art, {1.f, 1.f, 1.f, 0.12f * a}, 24.f, 1.f);
            if (hasIcon) {
                const float side = art.width * (e.needsDownload ? 0.46f : 0.58f);
                const float top = e.needsDownload ? art.y + art.height * 0.14f : art.y + (art.height - side) * 0.5f;
                ren.drawTextureRounded(e.icon.get(), {art.x + (art.width - side) * 0.5f, top, side, side}, 14.f, w);
            }
            if (!hasIcon || e.needsDownload) {
                auto& f = m_chrome.smallFont();
                const std::string name = m_chrome.fit(f, e.app.title, art.width - 16.f);
                m_chrome.textMid(ren, f, name, art.x + (art.width - f.measure(name).x) * 0.5f,
                                 hasIcon ? art.bottom() - 20.f : art.y + art.height * 0.5f, w);
            }
        }
    } else {
        ren.drawRoundedRect(art, {0.28f, 0.31f, 0.40f, 0.88f * a}, 24.f);
    }

    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    auto& i18n = nxui::I18n::instance();

    // Facts under the cover.
    {
        const float colX = card.x + 40.f, colW = kLeftW;
        float y = art.bottom() + 30.f;
        int line = 0;
        auto fact = [&](const std::string& label, const std::string& value) {
            if (value.empty() || y > card.bottom() - 46.f) return;
            // Every other line on a faint band: easy to follow across.
            if (line++ % 2 == 0)
                ren.drawRoundedRect({colX - 8.f, y - 13.f, colW + 16.f, 26.f}, {1.f, 1.f, 1.f, 0.05f * a}, 8.f);
            // Still when it fits (it scrolled whenever the name passed 45 %
            // of the line); only what really does not fit scrolls. Name
            // bright, value softer (OmniLaunch-Mod).
            const float labelW = sf.measure(label).x, valueW = sf.measure(value).x;
            const nxui::Color nameInk = CardsChrome::kWhite.withAlpha(a);
            const nxui::Color valueInk = CardsChrome::kWhite.withAlpha(0.62f * a);
            if (labelW + valueW + 14.f <= colW) {
                m_chrome.textMid(ren, sf, label, colX, y, nameInk);
                m_chrome.textMid(ren, sf, value, colX + colW - valueW, y, valueInk);
            } else {
                const float lw = std::min(labelW, std::max(colW * 0.45f, colW - valueW - 14.f));
                m_chrome.textMarquee(ren, sf, label, colX, y, lw, nameInk);
                m_chrome.textMarquee(ren, sf, value, colX + lw + 14.f, y, colW - lw - 14.f, valueInk, true);
            }
            y += 28.f;
        };
        if (m_cardOptSystem) {
            fact(i18n.tr("cards.info_kind", "Kind"), i18n.tr("cards.system_app", "System Application"));
        } else if (m_cardOptIsHomebrew) {
            fact(i18n.tr("cards.info_kind", "Kind"), i18n.tr("cards.homebrew", "Homebrew"));
            fact(i18n.tr("cards.info_author", "Author"), m_cardOptAuthor);
            fact(i18n.tr("cards.info_version", "Version"), m_cardOptVersion);
        } else {
            const std::uint64_t played = m_core.config().playtimeOf(id);
            fact(i18n.tr("cards.info_played", "Time played"),
                 played > 0 ? switchu::menu::playtime::format(played) : i18n.tr("cards.not_played", "Not played yet"));
            if (m_details.titleId == id && m_details.lastPlayed && *m_details.lastPlayed > 0)
                fact(i18n.tr("cards.info_last", "Last played"), lastPlayedText(*m_details.lastPlayed));
            fact(i18n.tr("cards.info_version", "Version"),
                 !m_cardOptVersion.empty() ? m_cardOptVersion : (m_details.titleId == id ? m_details.version : ""));
            if (m_details.titleId == id && m_details.sizeBytes > 0) {
                // Everything it takes: game, update and DLC together.
                char sz[32];
                const double b = static_cast<double>(m_details.sizeBytes);
                if (b >= 1024.0 * 1024.0 * 1024.0)
                    std::snprintf(sz, sizeof(sz), "%.1f GB", b / (1024.0 * 1024.0 * 1024.0));
                else
                    std::snprintf(sz, sizeof(sz), "%.0f MB", b / (1024.0 * 1024.0));
                fact(i18n.tr("cards.info_size", "Size"), sz);
            }
            if (m_details.titleId == id) {
                std::string extra;
                if (m_details.hasUpdate) extra = i18n.tr("cards.info_update", "Update");
                if (m_details.hasDlc) extra += (extra.empty() ? "" : " + ") + i18n.tr("cards.info_dlc", "DLC");
                fact(i18n.tr("cards.info_extras", "Extras"), extra.empty() ? i18n.tr("cards.info_none", "None") : extra);
            }
            if (m_cardOptIndex >= 0 && m_cardOptIndex < m_catalog.count())
                fact(i18n.tr("cards.info_kind", "Kind"),
                     m_catalog.at(m_cardOptIndex).app.isGameCard() ? i18n.tr("cards.info_cart", "Game card")
                     : m_catalog.at(m_cardOptIndex).app.isUsbGame() ? i18n.tr("cards.info_usb", "USB drive")
                                                                   : i18n.tr("cards.info_installed", "Installed"));
        }
    }

    const float tx = card.x + 40.f + kLeftW + 40.f;
    const float colW = card.right() - 36.f - tx;
    m_chrome.textMarquee(ren, tf, m_cardOptTitle, tx, card.y + 58.f, colW, CardsChrome::kWhite.withAlpha(a));
    if (m_cardOptFull)
        m_chrome.textMid(ren, sf, i18n.tr("cards.opt_all", "All options"), tx, card.y + 92.f,
                         CardsChrome::kWhite.withAlpha(0.6f * a));

    // The list: rows, a small heading where a group starts (all options),
    // a thin line before Delete.
    const float listTop = card.y + (m_cardOptFull ? 116.f : 100.f);
    const float listBottom = card.bottom() - 52.f;
    const float rowH = m_cardOptFull ? 46.f : 50.f, gap = 8.f, headH = 32.f;
    auto heading = [&](int g) -> std::string {
        switch (g) {
        case 1: return i18n.tr("cards.opt_group_organise", "Organise");
        case 2: return i18n.tr("cards.opt_group_pictures", "Pictures");
        case 3: return i18n.tr("cards.opt_group_more", "More");
        default: return std::string();
        }
    };
    struct Placed { float y; bool head; bool line; };
    std::vector<Placed> placed;
    placed.reserve(m_cardOptItems.size());
    float y = 0.f;
    int lastGroup = -1;
    for (std::size_t i = 0; i < m_cardOptItems.size(); ++i) {
        const int g = m_cardOptItems[i].group;
        bool head = false, line = false;
        if (g != lastGroup && i > 0) {
            if (g == 9) {
                line = true;
                y += 12.f;
            } else if (m_cardOptFull && !heading(g).empty()) {
                head = true;
                y += headH;
            } else {
                y += 4.f;
            }
        }
        lastGroup = g;
        placed.push_back({y, head, line});
        y += rowH + gap;
    }
    const float contentH = std::max(0.f, y - gap);
    const float viewH = listBottom - listTop;
    // Keep the chosen row in view, with a little of what comes next.
    float target = m_cardOptScroll;
    if (m_cardOptSel >= 0 && m_cardOptSel < static_cast<int>(placed.size())) {
        const float top = placed[static_cast<std::size_t>(m_cardOptSel)].y - (placed[static_cast<std::size_t>(m_cardOptSel)].head ? headH : 0.f);
        const float bottom = placed[static_cast<std::size_t>(m_cardOptSel)].y + rowH;
        if (top - target < 0.f) target = top - 8.f;
        if (bottom - target > viewH) target = bottom - viewH + 24.f;
    }
    target = std::clamp(target, 0.f, std::max(0.f, contentH - viewH));
    m_cardOptScroll += (target - m_cardOptScroll) * 0.3f;
    if (std::fabs(target - m_cardOptScroll) < 0.5f) m_cardOptScroll = target;

    // Every button the same width: as wide as the longest label needs, no
    // wider (OmniLaunch-Mod).
    float longest = 0.f;
    for (const auto& item : m_cardOptItems) {
        const auto colon = item.label.find(": ");
        const float w = colon == std::string::npos
            ? lf.measure(item.label).x
            : lf.measure(item.label.substr(0, colon)).x + 14.f + sf.measure(item.label.substr(colon + 2)).x;
        longest = std::max(longest, w);
    }
    const float btnW = std::clamp(longest + (rowH - 14.f) + 22.f + 30.f, 240.f, std::min(colW, 380.f));
    m_cardOptQuickRects.assign(m_cardOptItems.size(), nxui::Rect());
    m_cardOptListIn = std::min(1.f, m_cardOptListIn + 1.f / 12.f);
    const float listK = 1.f - (1.f - m_cardOptListIn) * (1.f - m_cardOptListIn);
    const float listDy = (1.f - listK) * 18.f;
    ren.pushClipRect({tx - 8.f, listTop - 6.f, colW + 16.f, viewH + 12.f});
    const float aBase = a;
    for (std::size_t i = 0; i < m_cardOptItems.size(); ++i) {
        const float a = aBase * listK; // the list fades in with its slide
        const auto& item = m_cardOptItems[i];
        const float ry = listTop + placed[i].y - m_cardOptScroll + listDy;
        if (placed[i].head)
            m_chrome.textMid(ren, sf, heading(item.group), tx + 6.f, ry - headH * 0.5f + 2.f,
                             CardsChrome::kWhite.withAlpha(0.55f * a));
        if (placed[i].line)
            ren.drawRect({tx + 6.f, ry - 10.f, btnW - 12.f, 1.f}, {1.f, 1.f, 1.f, 0.16f * a});
        if (ry + rowH < listTop - 6.f || ry > listBottom + 6.f)
            continue;
        const nxui::Rect r{tx, ry, btnW, rowH};
        m_cardOptQuickRects[i] = r;
        const bool chosen = static_cast<int>(i) == m_cardOptSel;
        if (item.primary)
            ren.drawRoundedRect(r, CardsChrome::kWhite.withAlpha((chosen ? 1.f : 0.9f) * a), rowH * 0.5f);
        else if (item.danger)
            ren.drawRoundedRect(r, {0.95f, 0.28f, 0.25f, (chosen ? 0.30f : 0.14f) * a}, rowH * 0.5f);
        else
            ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (chosen ? 0.20f : 0.08f) * a}, rowH * 0.5f);
        if (chosen)
            ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent(a), rowH * 0.5f + 3.f, 2.5f);
        const float d = rowH - 14.f;
        const nxui::Color disc = item.primary ? nxui::Color(0.f, 0.f, 0.f, 0.85f * a)
                               : item.danger ? nxui::Color(0.95f, 0.28f, 0.25f, 0.9f * a)
                               : nxui::Color(0.25f, 0.28f, 0.35f, 0.75f * a);
        const float cy = r.y + rowH * 0.5f;
        ren.drawCircle({r.x + 8.f + d * 0.5f, cy}, d * 0.5f, disc, 32);
        if (item.icon)
            m_chrome.icon(ren, item.icon, r.x + 8.f + d * 0.5f, cy, d * 0.55f, CardsChrome::kWhite.withAlpha(a));
        const nxui::Color ink = item.primary ? nxui::Color(0.f, 0.f, 0.f, a)
                              : item.danger ? nxui::Color(1.f, 0.62f, 0.58f, a) : CardsChrome::kWhite.withAlpha(a);
        // "Name: value" settings show the value on the right, dimmer.
        std::string label = item.label, value;
        if (const auto colon = label.find(": "); colon != std::string::npos) {
            value = label.substr(colon + 2);
            label = label.substr(0, colon);
        }
        float room = btnW - d - 40.f;
        if (!value.empty()) {
            const float vw = std::min(sf.measure(value).x, room * 0.4f);
            m_chrome.textMarquee(ren, sf, value, r.right() - 20.f - vw, cy, vw,
                                 (item.primary ? nxui::Color(0.f, 0.f, 0.f, 0.6f * a) : CardsChrome::kWhite.withAlpha(0.6f * a)));
            room -= vw + 14.f;
        }
        const float full = lf.measure(label).x;
        if (chosen && full > room) {
            // Too long: the chosen one glides so it can be read whole.
            const float over = full - room + 12.f;
            const float cycle = 2.f + over / 40.f;
            const float ph = std::fmod(m_time, cycle * 2.f);
            const float k = std::clamp((ph < cycle ? ph : cycle * 2.f - ph) / cycle * 1.4f - 0.2f, 0.f, 1.f);
            ren.pushClipRect({r.x + d + 22.f, r.y, room, rowH});
            m_chrome.textMid(ren, lf, item.label, r.x + d + 22.f - over * k, cy, ink);
            ren.popClipRect();
        } else {
            m_chrome.textMarquee(ren, lf, item.label, r.x + d + 22.f, cy, room, ink);
        }
    }
    ren.popClipRect();
    // More below / above: a soft fade at the edge.
    if (m_cardOptScroll < contentH - viewH - 1.f)
        ren.drawGradientRect({tx - 8.f, listBottom - 26.f, colW + 16.f, 32.f}, {0.08f, 0.09f, 0.12f, 0.f},
                             {0.08f, 0.09f, 0.12f, 0.55f * a});

    std::vector<ui::glyph::ActionHint> hints = {
        {ui::glyph::button(nxui::Button::A), i18n.tr("hint.select", "Select")},
        {ui::glyph::button(nxui::Button::B), i18n.tr("hint.back", "Back")},
    };
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, card.right() - 24.f, card.bottom() - 12.f, a);
}

#ifdef SWITCHU_MENU
// ── Delete software (E4, C-UI-3) ────────────────────────────────────────────
// Same contract as Classic's confirmDeleteSoftware/startSoftwareDeletion: ns
// removes what it installed, then the SD footprint (ports, LayeredFS) is swept;
// both run on the Core pool behind a progress dialog so the frame never blocks.
bool CardsHomeActivity::deleteRunning() const {
    return m_deleteFuture.valid() &&
           m_deleteFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

void CardsHomeActivity::confirmDeleteSoftware() {
    const std::uint64_t titleId = m_deleteConfirmId;
    m_deleteConfirmId = 0;
    const int index = m_catalog.indexOf(titleId);
    if (!m_userSelect || index < 0 || deleteRunning())
        return;
    const CardEntry& entry = m_catalog.at(index);
    const AppEntry& app = entry.app;
    auto& i18n = nxui::I18n::instance();
    const std::string title = app.title;
    // One plain line (OmniLaunch-Mod): the saves stay.
    const std::string body =
        title + "\n\n" + i18n.tr("dialog.delete_keeps_saves", "Your saved games stay on the console.");
    if (entry.isRom) {
        // A ROM: its file (and the box art next to it) leave the SD card;
        // RetroArch keeps its saves in its own folder.
        const std::string rom = entry.romPath;
        m_audio.playSfx(Sfx::ModalShow);
        std::vector<OverlayDialog::ButtonDef> romOptions;
        romOptions.push_back({i18n.tr("button.cancel", "Cancel"), []() {}, true});
        romOptions.push_back({i18n.tr("button.delete", "Delete"), [this, rom, title]() {
             std::error_code ec;
             const bool ok = std::filesystem::remove(rom, ec) && !ec;
             const std::filesystem::path p(rom);
             for (const char* ext : {".png", ".jpg"})
                 std::filesystem::remove(p.parent_path() / "covers" / (p.stem().string() + ext), ec);
             switchu::commitSdCard("cards rom delete");
             DebugLog::log("[cards] homebrew delete %s: %s", p.c_str(), ok ? "ok" : "failed");
             auto& t = nxui::I18n::instance();
             if (!ok) {
                 showToast(t.tr("cards.rom_delete_failed", "The ROM could not be deleted"));
                 return;
             }
             m_catalog.forgetRom(rom);
             m_catalog.setPage(m_page, m_core.config());
             m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
             m_scroll = static_cast<float>(m_selected);
             showToast(t.tr("cards.hb_deleted", "Deleted") + ": " + title);
         }, true});
        m_userSelect->show(i18n.tr("dialog.delete_game", "Delete game?"), body, std::move(romOptions), 0, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
    if (m_core.launcher().isAppSuspended(titleId) || switchu::titles::isProtectedTitleId(titleId))
        return;
    m_audio.playSfx(Sfx::ModalShow);
    // Cancel is the default button: an accidental A does not delete.
    std::vector<OverlayDialog::ButtonDef> deleteOptions;
    deleteOptions.push_back({i18n.tr("button.cancel", "Cancel"), []() {}, true});
    deleteOptions.push_back({i18n.tr("button.delete", "Delete"), [this, titleId, title]() {
         startDeleteSoftware(titleId, title, true);
     }, true});
    m_userSelect->show(
        i18n.tr("dialog.delete_game", "Delete game?"), body,
        std::move(deleteOptions),
        0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::startDeleteSoftware(std::uint64_t titleId, const std::string& title, bool removeSdFiles) {
    if (deleteRunning())
        return;
    auto& i18n = nxui::I18n::instance();
    if (!m_deleteProgress) {
        m_deleteProgress = std::make_shared<ProgressDialog>();
        m_deleteProgress->setFont(&m_font);
        m_deleteProgress->setSmallFont(&m_fontSmall);
        m_deleteProgress->setTheme(&m_overlayTheme);
        m_deleteProgress->setRect({0, 0, 1280, 720});
    }
    m_deleteTitleId = titleId;
    m_deleteTitle = title;
    m_deleteRemoveSd = removeSdFiles;
    m_deleteResult = MAKERESULT(Module_Libnx, LibnxError_BadInput);
    m_deleteSdRemoved = 0;
    m_deleteSdFailure.clear();
    m_deleteDone.store(0);
    m_deleteTotal.store(removeSdFiles ? switchu::titles::countSdFootprint(titleId, title) : 1);
    const bool isPt = i18n.activeLanguageTag().rfind("pt", 0) == 0;
    const std::string progressTitle = removeSdFiles
        ? i18n.tr("game.uninstall_progress_title", "Deleting software")
        : (isPt ? "Removendo atalho" : "Removing shortcut");
    m_deleteProgress->show(progressTitle,
                           i18n.tr("game.uninstall_progress", "Please wait. Do not turn off the console.") +
                               std::string("\n") + title,
                           -1.f);
    DebugLog::log("[cards] delete queued title=%016llX removeSd=%d", static_cast<unsigned long long>(titleId), removeSdFiles ? 1 : 0);
    m_deleteFuture = m_core.threadPool().submit([this, titleId, title, removeSdFiles]() {
        const Result nsRc = switchu::menu::ensureNsService("cards-delete");
        m_deleteResult = R_SUCCEEDED(nsRc) ? nsDeleteApplicationCompletely(titleId) : nsRc;
        if (removeSdFiles) {
            const auto report = switchu::titles::removeSdFootprint(titleId, &m_deleteDone, title);
            m_deleteSdRemoved = report.removed;
            m_deleteSdFailure = report.firstFailure;
        } else {
            switchu::titles::removeCacheOnly(titleId);
            m_deleteDone.store(1);
        }
    });
}

void CardsHomeActivity::pollDeleteSoftware() {
    if (!m_deleteFuture.valid())
        return;
    auto& i18n = nxui::I18n::instance();
    if (deleteRunning()) {
        const std::uint64_t total = m_deleteTotal.load();
        const std::uint64_t done = m_deleteDone.load();
        std::string message = i18n.tr("game.uninstall_progress", "Please wait. Do not turn off the console.") +
                              std::string("\n") + m_deleteTitle;
        if (total > 0) {
            char count[48];
            std::snprintf(count, sizeof(count), "\n%llu/%llu", static_cast<unsigned long long>(done),
                          static_cast<unsigned long long>(total));
            message += count;
            m_deleteProgress->updateState(message, std::min(1.f, static_cast<float>(done) / static_cast<float>(total)));
        } else {
            m_deleteProgress->updateState(message, -1.f);
        }
        return;
    }
    Result rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
    try {
        m_deleteFuture.get();
        rc = m_deleteResult;
    } catch (...) {
        DebugLog::log("[cards] delete worker exception");
    }
    m_deleteProgress->hide();
    m_overlayLatch = true;
    const bool sweepFailed = !m_deleteSdFailure.empty();
    DebugLog::log("[cards] delete ns rc=0x%08X sd-removed=%d sd-failure=%s", rc, m_deleteSdRemoved,
                  sweepFailed ? m_deleteSdFailure.c_str() : "none");
    // A port copied to the card has nothing registered with ns: the ns call
    // fails while the sweep succeeds (same rule as Classic).
    if (!sweepFailed && (R_SUCCEEDED(rc) || m_deleteSdRemoved > 0)) {
        const std::uint64_t id = m_deleteTitleId;
        auto& config = m_core.config();
        switchu::control_cache::forget(id);
        // Its pictures went with it: if the game card is still in (or comes
        // back), they are fetched again by themselves.
        m_autoArtTried.erase(std::remove(m_autoArtTried.begin(), m_autoArtTried.end(), id), m_autoArtTried.end());
        bool dirty = pages::forgetTitle(config.cards, id);
        if (config.hasCustomTitle(id)) {
            config.setCustomTitle(id, "");
            dirty = true;
        }
        if (dirty)
            saveConfig("cards delete");
        // Keep the focus where the card was; the refresh lands on a neighbour.
        const int at = m_catalog.indexOf(id);
        if (at >= 0 && m_catalog.count() > 1) {
            const int next = at + 1 < m_catalog.count() ? at + 1 : at - 1;
            m_selected = next;
            m_scroll = static_cast<float>(m_selected);
        }
        m_audio.playSfx(Sfx::ConfirmPositive);
        const bool isPt = i18n.activeLanguageTag().rfind("pt", 0) == 0;
        (void)isPt;
        const std::string toastMsg = i18n.tr("dialog.delete_software_done", "The software was deleted.");
        showToast(toastMsg);
        m_refreshQueued = true;
        m_refreshDelayFrames = 3;
        return;
    }
    char code[96];
    std::snprintf(code, sizeof(code), "\nResult: 0x%08X (module %u, description %u)", rc, R_MODULE(rc),
                  R_DESCRIPTION(rc));
    const std::string details = sweepFailed
        ? i18n.tr("settings.storage.uninstall_failed_files", "Some files could not be removed from the SD card.") +
              std::string("\n") + m_deleteSdFailure
        : i18n.tr("settings.storage.uninstall_failed", "Failed to uninstall the selected title.") + std::string(code);
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(i18n.tr("game.uninstall_failed", "Uninstall failed"), m_deleteTitle + "\n\n" + details,
                       {{i18n.tr("button.ok", "OK"), []() {}, true}}, 0, {});
    focusManager().setFocus(m_userSelect.get());
    // ns may have removed part of it: reload so the card reflects the console.
    m_refreshQueued = true;
    m_refreshDelayFrames = 3;
}
#endif

void CardsHomeActivity::typeSgdbKey() {
    auto& t = nxui::I18n::instance();
    requestText(t.tr("cards.art_sgdb_key", "SteamGridDB API key"),
                t.tr("cards.art_sgdb_key_desc", "Free at steamgriddb.com (Preferences > API)"),
                m_core.config().steamGridDbApiKey,
                [this](const std::string& entered) { saveSgdbKey(entered); });
}

// OmniLaunch-Mod: read the key from a text file on the SD card, so it can be
// pasted on a PC instead of typed with the pad. The phone pairing used the
// original author's service, which this community build cannot reach.
void CardsHomeActivity::loadSgdbKeyFromSd() {
    static constexpr const char* kKeyFile = "sdmc:/config/OmniLaunch/steamgriddb.txt";
    auto& t = nxui::I18n::instance();
    std::ifstream in(kKeyFile);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string key;
    for (char c : text)
        if (std::isxdigit(static_cast<unsigned char>(c))) key += c;
    if (key.size() != 32) {
        showToast(t.tr("cards.art_sgdb_file_missing",
                       "No valid key in config/OmniLaunch/steamgriddb.txt"));
        return;
    }
    saveSgdbKey(key);
}

void CardsHomeActivity::saveSgdbKey(const std::string& entered) {
    std::string key;
    for (char c : entered)
        if (!std::isspace(static_cast<unsigned char>(c))) key += c;
    m_core.config().steamGridDbApiKey = key;
    saveConfig("cards sgdb key");
    auto& tr = nxui::I18n::instance();
    showToast(key.empty()
        ? tr.tr("cards.art_sgdb_key_removed", "SteamGridDB key removed")
        : tr.tr("cards.art_sgdb_key_saved", "SteamGridDB key saved"));
}

void CardsHomeActivity::startSgdbKeyPairing() {
    if (!m_userSelect) return;
    auto& t = nxui::I18n::instance();
    auto cancel = [this]() {
        m_sgdbPairingOpen = false;
        m_sgdbPairing.stop();
    };
    m_sgdbPairing.start();
    m_sgdbPairingOpen = true;
    m_sgdbPairingShown = steamgriddb::KeyPairing::Phase::Requesting;
    m_userSelect->show(t.tr("settings.steamgriddb.pair_title", "SteamGridDB key from phone"),
                       t.tr("settings.steamgriddb.pair_preparing", "Preparing the code..."),
                       {{t.tr("button.cancel", "Cancel"), cancel, true}}, 0, cancel);
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::updateSgdbKeyPairing() {
    if (!m_sgdbPairingOpen || !m_userSelect)
        return;
    using Phase = steamgriddb::KeyPairing::Phase;
    std::string key;
    if (m_sgdbPairing.takeKey(key)) {
        m_sgdbPairingOpen = false;
        m_sgdbPairing.stop();
        if (m_userSelect->isActive()) m_userSelect->hide();
        saveSgdbKey(key);
        return;
    }
    const auto snap = m_sgdbPairing.snapshot();
    if (snap.phase == m_sgdbPairingShown)
        return;
    m_sgdbPairingShown = snap.phase;
    auto& t = nxui::I18n::instance();
    auto cancel = [this]() {
        m_sgdbPairingOpen = false;
        m_sgdbPairing.stop();
    };
    if (snap.phase == Phase::ShowQr) {
        m_userSelect->showQr(t.tr("settings.steamgriddb.pair_title", "SteamGridDB key from phone"),
                             t.tr("settings.steamgriddb.pair_scan",
                                  "Scan with your phone's camera and paste your SteamGridDB API key on the page that opens."),
                             snap.qrModules, snap.qrSize,
                             {{t.tr("button.cancel", "Cancel"), cancel, true}}, cancel);
        m_userSelect->setQrStatus(t.tr("settings.steamgriddb.pair_waiting", "Waiting for the phone..."));
        focusManager().setFocus(m_userSelect.get());
    } else if (snap.phase == Phase::Expired || snap.phase == Phase::Failed) {
        m_sgdbPairingOpen = false;
        m_sgdbPairing.stop();
        m_userSelect->show(t.tr("settings.steamgriddb.pair_title", "SteamGridDB key from phone"),
                           snap.phase == Phase::Expired
                               ? t.tr("settings.steamgriddb.pair_expired", "The code expired. Open it again to get a new one.")
                               : t.tr("settings.steamgriddb.pair_failed", "The code could not be created. Check the internet connection."),
                           {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
        focusManager().setFocus(m_userSelect.get());
    }
}

void CardsHomeActivity::requestText(const std::string& title, const std::string& guide, const std::string& initial,
                                    std::function<void(const std::string&)> onAccept) {
    if (!m_text)
        return;
    TextEntryScreen::Request req;
    req.title = title;
    req.guide = guide;
    req.initial = initial;
    req.maxLength = 128;
    m_text->onAccept([onAccept](const std::string& v) {
        if (onAccept)
            onAccept(v);
    });
    m_text->onCancel([]() {});
    m_text->show(req);
    m_overlayLatch = true;
    focusManager().setFocus(m_text.get());
}

void CardsHomeActivity::renameSelected() {
    if (m_selected < 0 || m_selected >= m_catalog.count())
        return;
    auto& i18n = nxui::I18n::instance();
    const std::uint64_t titleId = m_catalog.at(m_selected).app.titleId;
    requestText(i18n.tr("dialog.details_rename", "Rename"),
                i18n.tr("dialog.details_rename_guide", "Enter a name. Leave it empty to use the original."),
                m_catalog.at(m_selected).app.title, [this, titleId](const std::string& value) {
                    // Classic's store (customTitles): both frontends show the same name.
                    std::size_t a = value.find_first_not_of(" \t");
                    std::size_t b = value.find_last_not_of(" \t");
                    const std::string v = a == std::string::npos ? std::string() : value.substr(a, b - a + 1);
                    m_core.config().setCustomTitle(titleId, v);
                    saveConfig("cards rename");
                    m_catalog.rebuild(m_core.config());
                    m_selected = std::max(0, m_catalog.indexOf(titleId));
                    m_scroll = static_cast<float>(m_selected);
                });
}

// ── Users (E5 safe part, C-UI-10) and notifications (C-UI-11) ───────────────
void CardsHomeActivity::openUsersSheet() {
    m_sheet.close();
#ifdef SWITCHU_MENU
    // HomeNX's account picker (the one Classic uses): a row of avatar tiles,
    // a name bubble, the details panel and the "+" tile.
    if (!m_profiles) {
        m_profiles = std::make_shared<ProfileCarouselScreen>();
        m_profiles->setFont(&m_font);
        m_profiles->setSmallFont(&m_fontSmall);
        m_profiles->setTheme(&m_overlayTheme);
        m_profiles->onNavigateSfx([this]() { m_audio.playSfx(Sfx::Navigate); });
        m_profiles->onLockSfx([this]() { m_audio.playSfx(Sfx::ConfirmPositive); });
        m_profiles->onCloseSfx([this]() { m_audio.playSfx(Sfx::ModalHide); });
        m_profiles->onLockProfile([](std::optional<AccountUid>) {});
        m_profiles->onOpenProfile([this](AccountUid uid) {
            m_profiles->hide();
            m_core.launcher().launchUserPage(uid);
        });
        m_profiles->onAddUser([this]() {
            m_profiles->hide();
            m_core.launcher().launchUserCreator();
        });
        m_profiles->onClosed([this]() { m_overlayLatch = true; });
    }
    std::vector<HomeProfile> list;
    AccountUid uids[8] = {};
    s32 count = 0;
    if (R_SUCCEEDED(accountListAllUsers(uids, 8, &count))) {
        for (int i = 0; i < count; ++i) {
            AccountProfile profile{};
            if (R_FAILED(accountGetProfile(&profile, uids[i]))) continue;
            AccountProfileBase base{};
            AccountUserData userData{};
            if (R_SUCCEEDED(accountProfileGet(&profile, &userData, &base))) {
                HomeProfile p;
                p.uid = uids[i];
                p.nickname = base.nickname;
                u32 imgSize = 0;
                if (R_SUCCEEDED(accountProfileGetImageSize(&profile, &imgSize)) && imgSize > 0) {
                    std::vector<std::uint8_t> buf(imgSize);
                    u32 real = 0;
                    if (R_SUCCEEDED(accountProfileLoadImage(&profile, buf.data(), imgSize, &real)) && real > 0) {
                        auto tex = std::make_shared<nxui::Texture>();
                        if (tex->loadFromMemory(app().gpu(), app().renderer(), buf.data(), real))
                            p.avatar = std::move(tex);
                    }
                }
                list.push_back(std::move(p));
            }
            accountProfileClose(&profile);
        }
    }
    const bool canAdd = list.size() < 8;
    m_profiles->setProfiles(std::move(list), canAdd);
    m_audio.playSfx(Sfx::ModalShow);
    m_profiles->show();
    focusManager().setFocus(m_profiles.get());
#endif
}

void CardsHomeActivity::openNotificationsSheet() {
    auto& i18n = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    std::vector<CardsSheet::Row> rows;
#ifdef SWITCHU_MENU
    // Local sources first (Discord is Part H): low controller batteries.
    auto lowBattery = [&rows, &i18n](const std::string& who, const HidPowerInfo& info) {
        if (info.battery_level > 1 || info.is_charging)
            return;
        CardsSheet::Row r;
        r.label = i18n.tr("cards.notify_battery", "Controller battery low") + " (" + who + ")";
        r.detail = std::to_string(static_cast<int>(info.battery_level) * 25) + "%";
        rows.push_back(std::move(r));
    };
    if (hidGetNpadStyleSet(HidNpadIdType_Handheld) != 0) {
        HidPowerInfo l{}, r{};
        hidGetNpadPowerInfoSplit(HidNpadIdType_Handheld, &l, &r);
        lowBattery("L", l);
        lowBattery("R", r);
    }
    for (int player = 0; player < 8; ++player) {
        const auto id = static_cast<HidNpadIdType>(HidNpadIdType_No1 + player);
        const u32 style = hidGetNpadStyleSet(id);
        if (style == 0 || (style & HidNpadStyleTag_NpadHandheld))
            continue;
        const std::string who = "P" + std::to_string(player + 1);
        if (style & HidNpadStyleTag_NpadJoyDual) {
            HidPowerInfo l{}, r{};
            hidGetNpadPowerInfoSplit(id, &l, &r);
            lowBattery(who + " L", l);
            lowBattery(who + " R", r);
        } else {
            HidPowerInfo info{};
            hidGetNpadPowerInfoSingle(id, &info);
            lowBattery(who, info);
        }
    }
#endif
    if (rows.empty()) {
        CardsSheet::Row r;
        r.label = i18n.tr("cards.notify_empty", "All caught up");
        r.enabled = false;
        rows.push_back(std::move(r));
    }
    m_sheet.open(i18n.tr("cards.menu_notifications", "Notifications"), {{std::string(), std::move(rows)}});
}

// ── Achievements (E11, C-UI-5) ──────────────────────────────────────────────
void CardsHomeActivity::openAchievementsSheet(std::uint64_t titleId) {
    if (m_achievementsCancel) m_achievementsCancel->store(true);
    auto cancelled = std::make_shared<std::atomic<bool>>(false);
    m_achievementsCancel = cancelled;
    auto& i18n = nxui::I18n::instance();
    namespace ach = achievements;
    m_audio.playSfx(Sfx::ModalShow);
    // Play time: the cached pdm figure (ns). Launch count: one pdm query on
    // the pool; the rows show "..." until it lands.
    struct State {
        ach::Play play;               // written by the worker before `ready`
        std::atomic<bool> ready{false};
        std::atomic<bool> saveFailed{false};
        std::atomic<bool> queryFailed{false};
    };
    auto st = std::make_shared<State>();
    // Achievements are historically console-wide; do not mix a selected
    // profile's cache into their existing shared, monotonic milestone file.
    // No game chosen (menu on the Nintendo page): only the overall set.
    if (titleId != 0) try {
        // Launch count, then load -> record -> save as one serialized
        // transaction (CardsAchievements recordAndSave), all off the UI thread.
        m_core.threadPool().submit([st, titleId, cancelled]() {
#ifdef SWITCHU_MENU
            if (auto seconds = switchu::menu::playtime::query(titleId))
                st->play.seconds = *seconds / 1000000000ULL;
            else st->queryFailed.store(true);
            if (auto n = switchu::menu::playtime::queryLaunches(titleId))
                st->play.launches = *n;
            else st->queryFailed.store(true);
#endif
            if (cancelled->load()) return;
            bool ok = true;
            std::vector<const ach::Milestone*> fresh;
            try { fresh = ach::recordAndSave(ach::kPath, titleId, st->play,
                                                  static_cast<std::int64_t>(std::time(nullptr)), ok); }
            catch (...) { ok = false; }
            if (!ok) {
                st->saveFailed.store(true);
                DebugLog::log("[cards] achievements save failed (%zu new kept in memory)", fresh.size());
            }
            st->ready.store(true);
        });
    } catch (...) {
        st->queryFailed.store(true);
        st->ready.store(true);
    }
    std::vector<CardsSheet::Row> rows;
    if (titleId != 0) for (const auto& m : ach::kPerGame) {
        const ach::Milestone* mp = &m;
        CardsSheet::Row r;
        r.label = i18n.tr(m.key, m.name);
        r.detail = m.about;
        r.progress = [st, mp]() { return st->ready.load() ? ach::progress(*mp, st->play) : 0.f; };
        r.value = [st, mp]() -> std::string {
            if (!st->ready.load())
                return "...";
            if (st->saveFailed.load()) return nxui::I18n::instance().tr("cards.save_failed", "Save failed");
            if (!mp->hours && st->queryFailed.load()) return nxui::I18n::instance().tr("cards.query_failed", "Unavailable");
            const float f = ach::progress(*mp, st->play);
            if (f >= 1.f)
                return nxui::I18n::instance().tr("cards.ach_done", "Earned");
            // As build 185: "0.4 / 10 h", "6 / 10".
            char buf[48];
            if (mp->hours)
                std::snprintf(buf, sizeof(buf), "%.1f / %u h", static_cast<double>(st->play.seconds) / 3600.0, mp->goal);
            else
                std::snprintf(buf, sizeof(buf), "%u / %u", st->play.launches, mp->goal);
            return buf;
        };
        rows.push_back(std::move(r));
    }    const int idx = m_catalog.indexOf(titleId);
    const std::string title = idx >= 0 ? m_catalog.at(idx).app.title : std::string();

    // Overall milestones retain their console-wide ownership. Never sum the
    // selected profile's possibly partial sort cache into the shared awards.
    struct OverallState {
        ach::Play play;
        std::atomic<bool> ready{false}, failed{false};
    };
    auto overall = std::make_shared<OverallState>();
    std::vector<std::uint64_t> overallIds;
    for (const auto& entry : m_catalog.all()) {
        const auto id = entry.titleId;
        if (entry.isApplication() && id && !pages::isSystemId(id) && !pages::isHomebrewId(id))
            overallIds.push_back(id);
    }
    try {
        m_core.threadPool().submit([overall, cancelled, ids = std::move(overallIds)]() {
            ach::Play play;
#ifdef SWITCHU_MENU
            const auto totals = switchu::menu::playtime::queryAll(ids, cancelled.get());
            if (cancelled->load() || totals.size() != ids.size()) {
                overall->failed.store(true);
                overall->ready.store(true);
                return; // no partial aggregate is written as complete
            }
            for (const auto& [id, ns] : totals) {
                if (!ns) continue;
                ++play.launches;
                play.seconds += ns / 1000000000ULL;
            }
#endif
            if (cancelled->load()) return;
            bool ok = true;
            try { ach::recordOverallAndSave(ach::kPath, play, static_cast<std::int64_t>(std::time(nullptr)), ok); }
            catch (...) { ok = false; }
            overall->play = play;
            overall->failed.store(!ok);
            overall->ready.store(true); // release publishes play before UI reads
        });
    } catch (...) {
        overall->failed.store(true);
        overall->ready.store(true);
    }
    std::vector<CardsSheet::Row> allRows;
    for (const auto& m : ach::kOverall) {
        const ach::Milestone* mp = &m;
        CardsSheet::Row r;
        r.label = i18n.tr(m.key, m.name);
        r.detail = m.about;
        r.progress = [overall, mp]() { return overall->ready.load() ? ach::progress(*mp, overall->play) : 0.f; };
        r.value = [overall, mp]() -> std::string {
            if (!overall->ready.load()) return "...";
            if (overall->failed.load()) return nxui::I18n::instance().tr("cards.query_failed", "Unavailable");
            const float f = ach::progress(*mp, overall->play);
            if (f >= 1.f) return nxui::I18n::instance().tr("cards.ach_done", "Earned");
            char buf[48];
            if (mp->hours)
                std::snprintf(buf, sizeof(buf), "%.1f / %u h", static_cast<double>(overall->play.seconds) / 3600.0, mp->goal);
            else
                std::snprintf(buf, sizeof(buf), "%u / %u", overall->play.launches, mp->goal);
            return buf;
        };
        allRows.push_back(std::move(r));
    }
    std::vector<CardsSheet::Section> sections;
    if (titleId != 0)
        sections.push_back({title.empty() ? i18n.tr("cards.ach_this_game", "This game") : title, std::move(rows)});
    sections.push_back({i18n.tr("cards.ach_overall", "All games"), std::move(allRows)});
    m_sheet.open(i18n.tr("cards.menu_achievements", "Achievements"), std::move(sections));
}

// ── Quick settings (E6, C-UI-8) ─────────────────────────────────────────────
void CardsHomeActivity::openQuickSettings() {
    if (!m_quick) {
        m_quick = std::make_shared<QuickSettingsOverlay>();
        m_quick->setFont(&m_font);
        m_quick->setSmallFont(&m_fontSmall);
        m_quick->setIconFont(&m_fontIcons);
        m_quick->setTheme(&m_overlayTheme);
        m_quick->setInput(&app().input());
        QuickSettingsOverlay::Callbacks cbs;
        // "Music": the volume of whatever plays now (menu music or the player).
        cbs.onBgmVolumeChanged = [this](float v) {
            m_audio.setVolume(v);
            if (m_core.audioServices().queue == home::HomeAudio::Queue::Home)
                m_core.config().musicVolume = v;
            else
                m_core.config().playerVolume = v;
        };
        // Performance (OmniLaunch-Mod): sys-clk presets, never past the
        // console's official clocks.
        cbs.perfLabel = [this]() {
            auto& t = nxui::I18n::instance();
            static const char* kKeys[] = {"quicksettings.perf_auto", "quicksettings.perf_saver",
                                          "quicksettings.perf_balanced", "quicksettings.perf_max"};
            static const char* kFallback[] = {"Automatic", "Battery saver", "Balanced", "Maximum"};
            const int p = std::clamp(m_core.config().clockPreset, 0, 3);
            return t.tr(kKeys[p], kFallback[p]);
        };
        cbs.perfDetail = [this]() {
            auto& t = nxui::I18n::instance();
            if (!m_sysclkAvailable)
                return t.tr("quicksettings.perf_missing", "Needs sys-clk");
            int cpu = 0, gpu = 0;
            sysclk::presetMhz(m_core.config().clockPreset, cpu, gpu);
            if (cpu == 0)
                return t.tr("quicksettings.perf_auto_desc", "The game decides");
            return "CPU " + std::to_string(cpu) + " · GPU " + std::to_string(gpu) + " MHz";
        };
        cbs.onPerfStep = [this](int d) {
            m_sysclkAvailable = sysclk::available();
            if (!m_sysclkAvailable) {
                showToast(nxui::I18n::instance().tr("quicksettings.perf_missing_toast",
                                                    "Install sys-clk to change the performance"));
                return;
            }
            auto& c = m_core.config();
            const int next = (c.clockPreset + d + sysclk::kPresetCount) % sysclk::kPresetCount;
            if (!sysclk::applyPreset(next)) {
                showToast(nxui::I18n::instance().tr("quicksettings.perf_failed", "sys-clk did not accept the change"));
                return;
            }
            c.clockPreset = next;
            saveConfig("clock preset");
        };
        cbs.onSfxVolumeChanged = [this](float v) {
            m_core.config().sfxVolume = v;
            m_audio.setSfxVolume(m_core.config().cards.sounds ? v : 0.f);
        };
        // Every power action asks first (OmniLaunch-Mod).
        cbs.onSleepRequested = [this]() { closeQuickSettings(); confirmPowerAction(0); };
        cbs.onRebootRequested = [this]() { closeQuickSettings(); confirmPowerAction(1); };
        cbs.onShutdownRequested = [this]() { closeQuickSettings(); confirmPowerAction(2); };
        cbs.onActivityLogRequested = [this]() {
            closeQuickSettings();
            showToast(nxui::I18n::instance().tr("cards.coming_soon", "Coming in a later update"));
        };
        cbs.onClose = [this]() { closeQuickSettings(); };
        // E6 (C-UI-8): mini player, Bluetooth toggle and the Hekate tile.
        cbs.bluetoothEnabled = []() { return bluetooth::IsAvailable() && bluetooth::IsRadioEnabled(); };
        cbs.onBluetoothToggled = [this](bool on) {
            m_core.startBluetooth();
            if (R_FAILED(bluetooth::SetRadioEnabled(on)))
                showToast(nxui::I18n::instance().tr("cards.bluetooth_failed", "Bluetooth change failed"));
        };
        cbs.musicTitle = [this]() {
            const auto song = m_core.audioServices().song(); // the owner's, paused or not, before the menu's
            return song.any ? song.title : m_audio.isPlaying() ? m_audio.currentTrackTitle() : std::string();
        };
        cbs.musicPlaying = [this]() {
            return !m_core.audioServices().hasParked() && m_audio.isPlaying() && !m_audio.isPaused();
        };
        cbs.onMusicToggle = [this]() {
            if (m_core.audioServices().hasParked()) {
                m_core.audioServices().unpark(m_core.config(), true);
                return;
            }
            if (!m_audio.isPlaying()) {
                m_core.config().musicEnabled = true;
                m_audio.play();
            } else {
                m_audio.togglePlayPause();
            }
        };
        cbs.onMusicSkip = [this](int dir) {
            if (m_core.audioServices().hasParked())
                m_core.audioServices().unpark(m_core.config(), true);
            if (dir < 0) m_audio.previousTrack();
            else m_audio.nextTrack();
        };
        cbs.onHekateRequested = [this]() { closeQuickSettings(); confirmPowerAction(3); };
        cbs.onNavigateSfx = [this]() { m_audio.playSfx(Sfx::Navigate); };
        cbs.onActivateSfx = [this]() { m_audio.playSfx(Sfx::Activate); };
        cbs.onToggleOffSfx = [this]() { m_audio.playSfx(Sfx::ToggleOff); };
        m_quick->setCallbacks(cbs);
        m_quick->setExtended(true);
    }
    if (m_quick->isActive())
        return;
    m_sysclkAvailable = sysclk::available();
    m_quick->setInitialValues(0.5f, wantedMusicVolume(), m_core.config().sfxVolume, false, true);
    m_quick->setBatteryStatus(m_status.batteryPercent, m_status.charging);
    m_quick->setChargeColor(CardsChrome::chargeColor());
    m_quick->show();
    m_overlayLatch = true;
    focusManager().setFocus(m_quick.get());
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::closeQuickSettings() {
    if (!m_quick || !m_quick->isActive())
        return;
    m_quick->hide();
    saveConfig("cards quick settings");
}

// ── Settings sheet (E7, C-ST / C-UI-14) ─────────────────────────────────────
// Ten-section framework. Unimplemented controls are explicitly marked with their owning step.
std::vector<CardsSheet::Section> CardsHomeActivity::settingsSections() {
    auto& i18n = nxui::I18n::instance();
    auto reopen = [this]() {
        const int s = m_sheet.section(), r = m_sheet.row();
        m_sheet.open(m_sheet.title(), settingsSections(), s, r);
        m_sheet.onReorderSection([this](int d) { reorderSettingsSection(d); });
    };
    using Row = CardsSheet::Row;
    std::map<std::string, CardsSheet::Section> all;

    { // Tabs (OmniLaunch-Mod): their order and which ones show. Games is
      // always first; the rest move with Left / Right.
        CardsSheet::Section s{i18n.tr("cards.set_tabs", "Tabs"), {}, "grid", nxui::Color(0.5f, 0.5f, 0.5f)};
        {
            Row games;
            games.label = "1   " + retro::pageName(AppConfig::CardsPrefs::kGames);
            games.detail = i18n.tr("cards.set_tabs_games", "Always first");
            games.enabled = false;
            s.rows.push_back(std::move(games));
        }
        int pos = 1;
        for (int page : m_core.config().cards.pageOrder) {
            if (page == AppConfig::CardsPrefs::kGames)
                continue;
            ++pos;
            Row r;
            r.label = std::to_string(pos) + "   " + retro::pageName(page);
            if (retro::isRetroPage(page) && !retro::available(page))
                r.label += "  " + i18n.tr("cards.page_empty", "(no games yet)");
            r.toggle = [this, page]() { return !m_core.config().cards.pageHidden(page); };
            r.onA = [this, page, reopen]() {
                if (!pages::togglePage(m_core.config().cards, page)) {
                    showToast(nxui::I18n::instance().tr("cards.page_last", "One page always shows"));
                    return;
                }
                saveConfig("cards pages");
                if (m_core.config().cards.pageHidden(m_page))
                    goToPage(pages::first(m_core.config().cards), 0);
                reopen();
            };
            // Y picks it up, Up / Down carry it (OmniLaunch-Mod).
            r.onMove = [this, page](int d) {
                if (!pages::movePage(m_core.config().cards, page, d))
                    return false;
                saveConfig("cards page order");
                const int sec = m_sheet.section(), row = m_sheet.row() + (d > 0 ? 1 : -1);
                m_sheet.open(m_sheet.title(), settingsSections(), sec, row);
                m_sheet.onReorderSection([this](int dd) { reorderSettingsSection(dd); });
                return true;
            };
            s.rows.push_back(std::move(r));
        }
        if (!s.rows.empty()) // how to use it, once, under the list
            s.rows.back().detail = i18n.tr("cards.set_tabs_how", "A: show or hide  \u00B7  Y: pick up, then \u2191 \u2193 to move");
        all["tabs"] = std::move(s);
    }
    { // Home: sort, ask user, HOME behaviour.
        CardsSheet::Section s{i18n.tr("cards.set_home", "Home"), {}, "home", nxui::Color(0.5f, 0.5f, 0.5f)};
        {
            // The top bar's user icon (OmniLaunch-Mod): decorative, chosen here.
            Row user;
            user.label = i18n.tr("cards.set_user_icon", "User icon");
            user.value = [this]() {
                auto& t = nxui::I18n::instance();
                const int v = m_core.config().cards.topUser;
                if (v == 100) return t.tr("cards.user_icon_sd", "My picture (micro SD)");
                if (v < 0) return t.tr("cards.user_icon_last", "Last player");
#ifdef SWITCHU_MENU
                AccountUid uids[8]{};
                s32 n = 0;
                if (R_SUCCEEDED(accountListAllUsers(uids, 8, &n)) && v < n) {
                    AccountProfile prof{};
                    if (R_SUCCEEDED(accountGetProfile(&prof, uids[v]))) {
                        AccountProfileBase base{};
                        std::string name;
                        if (R_SUCCEEDED(accountProfileGet(&prof, nullptr, &base))) name = base.nickname;
                        accountProfileClose(&prof);
                        if (!name.empty()) return name;
                    }
                }
#endif
                return t.tr("cards.user_icon_last", "Last player");
            };
            user.detail = i18n.tr("cards.set_user_icon_desc", "Your picture: config/OmniLaunch/user_icon.png");
            user.onChange = [this](int d) {
                int count = 0;
#ifdef SWITCHU_MENU
                AccountUid uids[8]{};
                s32 n = 0;
                if (R_SUCCEEDED(accountListAllUsers(uids, 8, &n))) count = n;
#endif
                std::vector<int> steps = {-1};
                for (int i = 0; i < count; ++i) steps.push_back(i);
                steps.push_back(100);
                int& v = m_core.config().cards.topUser;
                int at = 0;
                for (std::size_t i = 0; i < steps.size(); ++i) if (steps[i] == v) at = static_cast<int>(i);
                at = (at + (d < 0 ? static_cast<int>(steps.size()) - 1 : 1)) % static_cast<int>(steps.size());
                v = steps[static_cast<std::size_t>(at)];
                saveConfig("cards top user");
                m_avatar.reset();
                loadAvatar();
            };
            s.rows.push_back(std::move(user));
        }
        {
            // Music screen (OmniLaunch-Mod): with music and no input for a
            // while, the menu steps aside for the wave.
            Row idle;
            idle.label = i18n.tr("cards.set_music_screen", "Music screen");
            idle.value = [this]() {
                auto& t = nxui::I18n::instance();
                const int v = m_core.config().cards.musicScreen;
                return v == 0 ? t.tr("cards.off", "Off")
                     : v == 1 ? t.tr("cards.music_screen_art", "Wave with covers")
                              : t.tr("cards.music_screen_black", "Wave on black");
            };
            idle.detail = i18n.tr("cards.set_music_screen_desc", "After 30 seconds without touching anything while music plays");
            idle.onChange = [this](int d) {
                int& v = m_core.config().cards.musicScreen;
                v = (v + (d < 0 ? 2 : 1)) % 3;
                saveConfig("cards music screen");
            };
            s.rows.push_back(std::move(idle));
        }
        {
            Row fps;
            fps.label = i18n.tr("cards.set_music_screen_30fps", "30 FPS on music screen");
            fps.value = [this]() { return onOff(m_core.config().cards.musicScreen30Fps); };
            fps.toggle = [this]() { return m_core.config().cards.musicScreen30Fps; };
            fps.detail = i18n.tr("cards.set_music_screen_30fps_desc", "Saves battery while the music screen is shown");
            fps.onChange = [this](int) {
                auto& c = m_core.config();
                c.cards.musicScreen30Fps = !c.cards.musicScreen30Fps;
                saveConfig("cards music screen 30 fps");
            };
            s.rows.push_back(std::move(fps));
        }
        Row sort;
        sort.label = i18n.tr("cards.sort_library", "Game library order");
        sort.value = [this]() {
            auto& t = nxui::I18n::instance();
            switch (m_core.config().cardsSort) {
            case 1: return t.tr("cards.sort_title", "Title");
            case 2: return t.tr("cards.sort_played", "Most played");
            case 3: return t.tr("cards.sort_mine", "My order");
            default: return t.tr("cards.sort_recent", "Last played");
            }
        };
        sort.onChange = [this](int d) {
            const int n = AppConfig::kCardsSortCount;
            const int next = (m_core.config().cardsSort + d + n) % n;
            if (m_page == AppConfig::CardsPrefs::kGames) {
                applySort(next);
            } else {
                m_core.config().cardsSort = next;
                saveConfig("cards sort");
            }
        };
        s.rows.push_back(std::move(sort));
        Row ask;
        ask.label = i18n.tr("cards.ask_user", "Ask who's playing");
        ask.value = [this]() { return onOff(m_core.config().cardsAskUser); };
        ask.toggle = [this]() { return m_core.config().cardsAskUser; };
        ask.onChange = [this](int) {
            m_core.config().cardsAskUser = !m_core.config().cardsAskUser;
            saveConfig("cards ask user");
        };
        s.rows.push_back(std::move(ask));
        Row hbClose;
        hbClose.label = i18n.tr("cards.set_hb_close", "Close homebrew when going back to HOME");
        hbClose.detail = i18n.tr("cards.set_hb_close_desc",
                                 "A homebrew left open keeps running and slows the menu down");
        hbClose.value = [this]() { return onOff(m_core.config().closeHomebrewOnHome); };
        hbClose.toggle = [this]() { return m_core.config().closeHomebrewOnHome; };
        hbClose.onChange = [this](int) {
            m_core.config().closeHomebrewOnHome = !m_core.config().closeHomebrewOnHome;
            saveConfig("cards hb close");
        };
        s.rows.push_back(std::move(hbClose));
        Row cartTarget;
        cartTarget.label = i18n.tr("cards.set_install_target", "Install game cards on");
        cartTarget.detail = i18n.tr("cards.set_install_target_desc", "With one chosen, + > Install on the console does not ask");
        cartTarget.value = [this]() {
            auto& t = nxui::I18n::instance();
            const int v = m_core.config().cartInstallTarget;
            return v == 5 ? t.tr("cards.install_sd", "micro SD card")
                 : v == 4 ? t.tr("cards.install_nand", "System memory")
                          : t.tr("cards.install_ask", "Ask every time");
        };
        cartTarget.onChange = [this](int d) {
            static const int kSteps[] = {0, 5, 4};
            int& v = m_core.config().cartInstallTarget;
            int i = v == 5 ? 1 : v == 4 ? 2 : 0;
            i = (i + (d < 0 ? 2 : 1)) % 3;
            v = kSteps[i];
            saveConfig("cards install target");
        };
        s.rows.push_back(std::move(cartTarget));
        Row scan;
        scan.label = i18n.tr("cards.set_scan", "Look for new software");
        scan.detail = i18n.tr("cards.set_scan_desc", "Reads the installed list and the Homebrew folder again");
        scan.onA = [this]() {
            m_sheet.close();
            refreshCatalogue();
            m_catalog.setPage(m_page, m_core.config());
            showToast(nxui::I18n::instance().tr("cards.set_scan_done", "Looking for new software..."));
        };
        s.rows.push_back(std::move(scan));
        Row reset;
        reset.label = i18n.tr("cards.set_reset_order", "Reset my order");
        reset.enabled = !m_core.config().cards.gamesOrder.empty();
        reset.onA = [this, reopen]() {
            auto& c = m_core.config();
            c.cards.gamesOrder.clear();
            if (c.cardsSort == 3) c.cardsSort = 0;
            saveConfig("cards reset order");
            if (m_page == AppConfig::CardsPrefs::kGames) applySort(c.cardsSort);
            showToast(nxui::I18n::instance().tr("cards.set_reset_order_done", "Order reset"));
            reopen();
        };
        s.rows.push_back(std::move(reset));
        all["home"] = std::move(s);
    }
    { // Appearance (HomeNX E8, C-SK-6/8: accent, glass, haze, motion).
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
        gl.detail = i18n.tr("cards.set_menu_bg_desc", "How much of the HOME shows behind Settings and the other menus");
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
        hz.detail = i18n.tr("cards.set_darken_desc", "Dims the game's art so the icons stand out");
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
        lockDim.detail = i18n.tr("cards.set_lock_dim_desc", "How dark the game's art is behind the clock");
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
        runColor.detail = i18n.tr("cards.set_run_color_desc", "The soft light around the game that is open");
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

        Row defBg;
        defBg.label = i18n.tr("cards.set_default_bg", "Default background");
        defBg.detail = i18n.tr("cards.set_default_bg_desc", "For games and apps without art of their own");
        defBg.value = [this]() {
            const auto& p = m_core.config().defaultBgPicture;
            return p.empty() ? nxui::I18n::instance().tr("cards.default_bg_blue", "Deep blue (drawn)")
                             : std::filesystem::path(p).filename().string();
        };
        defBg.onA = [this]() { openDefaultBgPicker(); };
        s.rows.push_back(std::move(defBg));

        Row wave;
        wave.label = i18n.tr("cards.set_wave", "Music wave");
        wave.detail = i18n.tr("cards.set_wave_desc", "Bars along the bottom of the HOME that move with the music");
        wave.value = [this]() { return onOff(m_core.config().waveEnabled); };
        wave.toggle = [this]() { return m_core.config().waveEnabled; };
        wave.onChange = [this](int) {
            m_core.config().waveEnabled = !m_core.config().waveEnabled;
            saveConfig("cards wave");
        };
        s.rows.push_back(std::move(wave));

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
        s.rows.push_back(std::move(waveC));

        Row bgm;
        bgm.label = i18n.tr("cards.set_bg_motion", "Background drift");
        bgm.value = [this]() { return onOff(m_core.config().cards.bgMotion); };
        bgm.toggle = [this]() { return m_core.config().cards.bgMotion; };
        bgm.detail = i18n.tr("cards.set_bg_motion_desc", "The background art slowly zooms and pans");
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
        Row wallRow; // HomeNX "Background"
        wallRow.label = i18n.tr("cards.set_wallpaper", "Background picture");
        wallRow.detail = i18n.tr("cards.set_wallpaper_desc", "One of your pictures behind everything");
        wallRow.value = [this]() {
            const auto& c = m_core.config().cards;
            if (c.shuffleWall)
                return nxui::I18n::instance().tr("cards.set_shuffle_wall", "Shuffle background");
            if (c.wallpaper.empty())
                return nxui::I18n::instance().tr("cards.wall_game_art", "Each game's art");
            return std::filesystem::path(c.wallpaper).filename().string();
        };
        wallRow.onA = [this]() { openWallpaperSheet(); };
        s.rows.push_back(std::move(wallRow));
        Row shuffleWall; // HomeNX "Shuffle background"
        shuffleWall.label = i18n.tr("cards.set_shuffle_wall", "Shuffle background");
        shuffleWall.detail = i18n.tr("cards.set_shuffle_wall_desc", "Another of your pictures at every start");
        shuffleWall.toggle = [this]() { return m_core.config().cards.shuffleWall; };
        shuffleWall.onChange = [this](int) {
            auto& c = m_core.config();
            c.cards.shuffleWall = !c.cards.shuffleWall;
            saveConfig("cards shuffle background");
            startWallpaper(c.cards.shuffleWall);
        };
        s.rows.push_back(std::move(shuffleWall));
        Row batt;
        batt.label = i18n.tr("cards.set_batt_color", "Battery colour while charging");
        batt.detail = i18n.tr("cards.set_batt_color_desc", "Below 20 % the battery turns red");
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
        battNum.detail = i18n.tr("cards.set_batt_number_desc", "The number inside the battery; off leaves only the level");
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
    { // Sound: shared with Classic, stored once at the top level.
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
        repeat.detail = i18n.tr("cards.set_repeat_desc", "Play the same song again");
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
        buzz.detail = i18n.tr("cards.set_rumble_desc", "A soft tap on the controller when files arrive or updates are found");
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
        led.detail = i18n.tr("cards.set_notice_led_desc", "The controller's HOME button lights up when a notice arrives");
        led.toggle = [this]() { return m_core.config().cards.noticeLed; };
        led.onChange = [this](int) {
            auto& c = m_core.config().cards;
            c.noticeLed = !c.noticeLed;
            saveConfig("cards notice led");
        };
        s.rows.push_back(std::move(led));
        // The owner's notice sound: one file in Prisma HOME/Sonidos.
        m_core.audioServices().refreshNotice(m_core.threadPool());
        Row tone;
        tone.label = i18n.tr("cards.set_notice_sound", "Notice sound");
        tone.detail = i18n.tr("cards.set_notice_sound_desc", "Plays when a notice appears; the music gets quieter meanwhile");
        tone.toggle = [this]() { return m_core.config().cards.noticeSound; };
        tone.onChange = [this](int) {
            auto& c = m_core.config().cards;
            c.noticeSound = !c.noticeSound;
            saveConfig("cards notice sound");
        };
        s.rows.push_back(std::move(tone));
        Row file;
        file.label = i18n.tr("cards.set_notice_file", "Try the sound");
        file.detail = i18n.tr("cards.set_notice_file_desc", "Put one WAV, OGG or MP3 in Prisma HOME/Sonidos (short, up to 1 MB)");
        file.value = [this]() {
            const std::string p = m_core.audioServices().noticePath();
            return p.empty() ? nxui::I18n::instance().tr("cards.notice_no_file", "No file")
                             : std::filesystem::path(p).stem().string();
        };
        file.onA = [this]() {
            if (!m_audio.playNotice(m_core.config().sfxVolume)) {
                auto& svc = m_core.audioServices();
                if (!svc.noticePath().empty())
                    showToast(nxui::I18n::instance().tr("cards.notice_bad_file", "That sound cannot be used: try a short WAV"));
                svc.refreshNotice(m_core.threadPool());
                return;
            }
            m_noticeSoundAt = m_time;
            m_noticeSounding = true;
            m_noticeDuckUntil = m_time + 3.f;
        };
        s.rows.push_back(std::move(file));
        Row bgm;
        bgm.label = i18n.tr("cards.set_menu_music", "Background music");
        bgm.detail = i18n.tr("cards.set_menu_music_desc", "The songs that play in the menu");
        bgm.value = [this]() {
            auto& t = nxui::I18n::instance();
            const auto& v = m_core.config().menuTracks;
            return v.empty() ? t.tr("cards.menu_music_default", "Default")
                 : v.size() == 1 ? std::filesystem::path(v.front()).stem().string()
                                 : std::to_string(v.size()) + " " + t.tr("cards.menu_music_count", "songs");
        };
        bgm.onA = [this]() { openMenuMusicSheet(); };
        s.rows.push_back(std::move(bgm));
        all["sound"] = std::move(s);
    }
    { // Console: the system pages that own network and controllers.
        CardsSheet::Section s{i18n.tr("cards.set_console", "Console"), {}, "power", nxui::Color(0.39f, 0.45f, 0.55f)};
        Row net;
        net.label = i18n.tr("cards.tile_internet", "Internet");
        net.onA = [this]() {
            m_sheet.close();
            openSystemTile(pages::systemId(pages::SystemTile::Internet));
        };
        s.rows.push_back(std::move(net));
        Row pads;
        pads.label = i18n.tr("cards.tile_controllers", "Controllers");
        pads.onA = [this]() {
            m_sheet.close();
            openSystemTile(pages::systemId(pages::SystemTile::Controllers));
        };
        s.rows.push_back(std::move(pads));
        Row padTest;
        padTest.label = i18n.tr("settings.controllers.test", "Test Input Devices");
        padTest.detail = i18n.tr("settings.controllers.test_desc", "Test joysticks, buttons, and the touch screen.");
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
        mtp.detail = i18n.tr("cards.set_usb_mode_desc", "Share the SD card over USB (MTP) or only charge");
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
        Row lang;
        lang.label = i18n.tr("cards.set_language", "Language");
        lang.detail = i18n.tr("cards.set_language_desc2", "Left/Right to change the OmniLaunch language");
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
        dateTime.onA = [this]() { openDateTimeEditor(); };
        s.rows.push_back(std::move(dateTime));
        Row zone;
        zone.label = i18n.tr("settings.system.timezone", "Timezone");
        const std::string zoneName = settings::system_prefs::currentTimezone();
        zone.value = [zoneName]() {
            return zoneName;
        };
        zone.onA = [this]() { openTimezonePicker(std::string()); };
        s.rows.push_back(std::move(zone));
        for (const bool docked : {false, true}) {
            Row r;
            r.label = docked ? i18n.tr("cards.set_sleep_tv", "Sleep on TV")
                             : i18n.tr("cards.set_sleep_handheld", "Sleep in handheld mode");
            r.detail = i18n.tr("cards.set_sleep_desc", "After this long without a press");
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
        bright.detail = i18n.tr("cards.set_auto_brightness_desc", "In handheld mode it follows the room light");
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
    { // About, with the section order (C-UI-14).
        CardsSheet::Section s{i18n.tr("cards.set_about", "About"), {}, "dots", nxui::Color(0.58f, 0.64f, 0.72f)};
        Row ver;
        // OmniLaunch-Mod: the mod has its own name; the project it comes from
        // (and its licence) stay credited under it.
        ver.label = "Prisma HOME";
        ver.value = []() { return std::string(SWITCHU_VERSION); };
        ver.detail = i18n.tr("cards.about_based", "Based on OmniLaunch (GPL-3.0). Automatic updates of the base project are off.");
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
        freeSd.enabled = false;
        s.rows.push_back(std::move(freeSd));
        all["about"] = std::move(s);
    }

    // OmniLaunch-Mod: the lock screen section (lock, password) was removed.
    {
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
        network.detail = i18n.tr("cards.net_network_desc", "Change it in the console network settings");
        network.onA = [this]() { m_sheet.close(); openSystemTile(pages::systemId(pages::SystemTile::Internet)); };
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
        r.onA = [this]() { m_sheet.close(); openSystemTile(pages::systemId(pages::SystemTile::Internet)); };
        s.rows.push_back(std::move(r));
        Row check;
        check.label = i18n.tr("cards.net_check", "Check connection");
        check.detail = i18n.tr("cards.net_check_desc", "Network state and a secure test request");
        check.onA = [this]() { startNetCheck(); };
        s.rows.push_back(std::move(check));
        Row speed;
        speed.label = i18n.tr("cards.speed_test", "Connection test");
        speed.detail = i18n.tr("cards.speed_test_desc", "Ping, download and upload speed");
        speed.onA = [this]() { openSpeedTest(); };
        s.rows.push_back(std::move(speed));
        Row other; // Ronda E
        other.label = i18n.tr("cards.other_title", "My other Switch");
        other.detail = i18n.tr("cards.other_desc", "Link your two consoles to send games from one to the other");
        other.value = [name = otherSwitchName()]() { return name; };
        other.onA = [this]() { openOtherSwitchSheet(); };
        s.rows.push_back(std::move(other));
        all["internet"] = std::move(s);
    }
    {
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
        controllers.label = i18n.tr("cards.tile_controllers", "Controllers");
        controllers.onA = [this]() { m_sheet.close(); openSystemTile(pages::systemId(pages::SystemTile::Controllers)); };
        s.rows.push_back(std::move(controllers));
#ifdef SWITCHU_MENU
        Row grip;
        grip.label = i18n.tr("cards.bt_grip", "Change grip/order");
        grip.onA = [this]() { m_sheet.close(); m_core.launcher().launchControllerPairing(); };
        s.rows.push_back(std::move(grip));
        Row remap;
        remap.label = i18n.tr("cards.bt_remap", "Button mapping");
        remap.onA = [this]() { m_sheet.close(); m_core.launcher().launchControllerRemapping(); };
        s.rows.push_back(std::move(remap));
        Row btAudio;
        btAudio.label = i18n.tr("cards.bt_audio", "Audio devices");
        btAudio.detail = i18n.tr("cards.bt_audio_desc", "Pair and connect Bluetooth headphones and speakers");
        btAudio.onA = [this]() { openBluetoothAudioSheet(); };
        s.rows.push_back(std::move(btAudio));
#endif
        all["bluetooth"] = std::move(s);
    }
    {
        CardsSheet::Section s{i18n.tr("cards.art_choices", "Images"), {}, "tag", nxui::Color(0.13f, 0.77f, 0.37f)};
        Row r;
        r.label = i18n.tr("cards.art_selected", "Images for the selected card");
        r.onA = [this]() {
            if (m_selected >= 0 && m_selected < m_catalog.count() && !m_catalog.at(m_selected).system)
                openArtSheet(m_catalog.at(m_selected).app.titleId);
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
        sgdbKey.onA = [this]() {
            // Typing a 32-character key with the pad is slow; a file on the SD is easier.
            auto& t = nxui::I18n::instance();
            m_audio.playSfx(Sfx::ModalShow);
            m_userSelect->show(t.tr("cards.art_sgdb_key", "SteamGridDB API key"),
                               t.tr("settings.steamgriddb.pair_choice_sd",
                                    "Put the key in config/OmniLaunch/steamgriddb.txt on the SD card, or type it here."),
                               {{t.tr("settings.steamgriddb.pair_sd", "Read from SD card"),
                                 [this]() { loadSgdbKeyFromSd(); }, true},
                                {t.tr("settings.steamgriddb.pair_type", "Type it"),
                                 [this]() { typeSgdbKey(); }, true},
                                {t.tr("button.cancel", "Cancel"), []() {}, true}},
                               0, {});
            focusManager().setFocus(m_userSelect.get());
        };
        sgdbKey.detail = i18n.tr("cards.art_sgdb_key_desc", "Free at steamgriddb.com (Preferences > API)");
        s.rows.push_back(std::move(sgdbKey));

        Row sgdbLang;
        sgdbLang.label = i18n.tr("settings.steamgriddb.language", "Search language");
        sgdbLang.detail = i18n.tr("settings.steamgriddb.language_desc",
                                 "Preferred language for SteamGridDB game title searches.");
        const std::vector<std::string> sgdbLangTags = {
            "auto", "en", "ja", "es", "fr", "de", "it", "pt-BR", "ru", "zh-Hans", "zh-Hant", "ko"
        };
        const std::vector<std::string> sgdbLangNames = {
            i18n.tr("common.auto", "Auto"),
            i18n.tr("languages.en-US", "English"),
            i18n.tr("languages.ja-JP", "Japanese"),
            i18n.tr("languages.es-ES", "Spanish"),
            i18n.tr("languages.fr-FR", "French"),
            i18n.tr("languages.de-DE", "German"),
            i18n.tr("languages.it-IT", "Italian"),
            i18n.tr("languages.pt-BR", "Portuguese (Brazil)"),
            i18n.tr("languages.ru-RU", "Russian"),
            i18n.tr("languages.zh-CN", "Simplified Chinese"),
            i18n.tr("languages.zh-TW", "Traditional Chinese"),
            i18n.tr("languages.ko-KR", "Korean")
        };
        sgdbLang.value = [this, sgdbLangTags, sgdbLangNames]() {
            const std::string& cur = m_core.config().steamGridDbLanguage;
            auto it = std::find(sgdbLangTags.begin(), sgdbLangTags.end(), cur);
            std::size_t idx = (it != sgdbLangTags.end()) ? static_cast<std::size_t>(std::distance(sgdbLangTags.begin(), it)) : 0;
            return sgdbLangNames[idx];
        };
        sgdbLang.onChange = [this, reopen, sgdbLangTags](int dir) {
            auto& c = m_core.config();
            auto it = std::find(sgdbLangTags.begin(), sgdbLangTags.end(), c.steamGridDbLanguage);
            int idx = (it != sgdbLangTags.end()) ? static_cast<int>(std::distance(sgdbLangTags.begin(), it)) : 0;
            const int n = static_cast<int>(sgdbLangTags.size());
            idx = ((idx + (dir < 0 ? -1 : 1)) % n + n) % n;
            c.steamGridDbLanguage = sgdbLangTags[static_cast<std::size_t>(idx)];
            saveConfig("cards steamgriddb language");
            reopen();
        };
        s.rows.push_back(std::move(sgdbLang));

        all["images"] = std::move(s);
    }
    {
        CardsSheet::Section s{i18n.tr("cards.set_updates", "Updates"), {}, "arrows", nxui::Color(0.98f, 0.45f, 0.09f)};
        {
            // Prisma HOME itself (OmniLaunch-Mod): check, download, restart.
            Row sys;
            sys.label = "Prisma HOME";
            sys.value = [this]() { return sysUpdateStatusText(); }; // live: checking, 45 %, ...
            {
                const int b = localBuild();
                sys.detail = b > 0 ? i18n.tr("cards.sysupd_installed", "Installed: build") + " " + std::to_string(b)
                                   : i18n.tr("cards.sysupd_installed_unknown", "Installed build unknown (installed by hand)");
            }
            sys.onA = [this, reopen]() {
                const auto st = sysUpdateState();
                if (st == SysUpdateState::Checked && sysUpdateLatest() > localBuild())
                    startSystemUpdate();
                else if (st != SysUpdateState::Downloading && st != SysUpdateState::Ready)
                    checkSystemUpdate(true);
                reopen();
            };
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
        hb.onA = [this]() { openHomebrewUpdates(); };
        s.rows.push_back(std::move(hb));
        all["updates"] = std::move(s);
    }
    // Settings, sorted (OmniLaunch-Mod): every row where one would look for
    // it. Rows move by their label; duplicates of whole sections go.
    {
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

// ── Welcome tour ───────────────────────────────────────────────────────────
// OmniLaunch-Mod: the welcome tour was removed. These stay as no-ops so the
// tutorial state in CardsHomeActivity (always 0) needs no other changes.
void CardsHomeActivity::maybeShowTutorial() {}

void CardsHomeActivity::drawTutorial(nxui::Renderer&) {}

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

void CardsHomeActivity::activatePanelShortcut() {
    activatePanelPin(0);
}

int CardsHomeActivity::naturalPage(std::uint64_t titleId, const std::string& title, const std::string& englishTitle,
                                   const std::string& nroPath) const {
    using P = AppConfig::CardsPrefs;
    if (!nroPath.empty()) {
        const std::string& roms = m_core.config().romsBasePath;
        if (pages::isThreeDsPath(nroPath, roms)) return P::k3ds;
        if (pages::isPsVitaPath(nroPath, roms)) return P::kPsVita;
        const int port = retro::portPage(nroPath);
        if (port >= 0) return port;
        return pages::isPsVitaName(title) ? P::kPsVita : P::kHomebrew;
    }
    if (pages::isPsVitaTitle(titleId, title, englishTitle)) return P::kPsVita;
    return pages::isForwarderId(titleId) ? P::kHomebrew : P::kGames;
}

int CardsHomeActivity::homePage(std::uint64_t titleId, const std::string& title, const std::string& englishTitle,
                                const std::string& nroPath) const {
    const auto& c = m_core.config().cards;
    const int moved = c.movedPage(titleId);
    if (moved >= 0) return moved;
    if (nroPath.empty() && c.isMedia(titleId)) return AppConfig::CardsPrefs::kMedia;
    return naturalPage(titleId, title, englishTitle, nroPath);
}

bool CardsHomeActivity::artOnline(const CardEntry& card) const {
    if (card.system || card.needsDownload) return false;
    if (card.isRom) return true;
    const std::uint64_t id = card.app.titleId;
    const bool own = card.isHomebrew || pages::isForwarderId(id); // not issued by Nintendo
    const int page = homePage(id, card.app.title, card.app.englishTitle, card.isHomebrew ? card.homebrewPath : std::string());
    return !own || (page != AppConfig::CardsPrefs::kHomebrew && page != AppConfig::CardsPrefs::kMedia);
}

// "Move to tab" (OmniLaunch-Mod): any card to any tab, e.g. an N64 port
// installed as a Switch title onto the N64 tab.
void CardsHomeActivity::openMoveToTabSheet(std::uint64_t titleId) {
    using Row = CardsSheet::Row;
    auto& tr = nxui::I18n::instance();
    const int idx = m_catalog.indexOf(titleId);
    if (idx < 0)
        return;
    const CardEntry& card = m_catalog.at(idx);
    const bool nro = card.isHomebrew && !card.homebrewPath.empty() && pages::isHomebrewId(titleId);
    const int natural = naturalPage(titleId, card.app.title, card.app.englishTitle, nro ? card.homebrewPath : std::string());
    auto current = [this, titleId, natural, nro]() {
        const auto& c = m_core.config().cards;
        const int mp = c.movedPage(titleId);
        if (mp >= 0) return mp;
        if (!nro && c.isMedia(titleId)) return static_cast<int>(AppConfig::CardsPrefs::kMedia);
        return natural;
    };
    std::vector<int> targets = {AppConfig::CardsPrefs::kGames, AppConfig::CardsPrefs::kHomebrew,
                                AppConfig::CardsPrefs::kMedia, AppConfig::CardsPrefs::kPsVita,
                                AppConfig::CardsPrefs::k3ds};
    for (int p = 10; p <= 19; ++p)
        if (retro::byPage(p))
            targets.push_back(p);
    std::vector<Row> rows;
    int focusRow = 0;
    for (int target : targets) {
        Row r;
        r.label = retro::pageName(target);
        if (target == current())
            focusRow = static_cast<int>(rows.size());
        r.value = [this, current, target]() {
            return target == current() ? nxui::I18n::instance().tr("cards.tab_current", "Current") : std::string();
        };
        r.onA = [this, titleId, target, natural, nro]() {
            auto& config = m_core.config();
            config.cards.setMovedPage(titleId, -1);
            if (!nro)
                pages::setMedia(config.cards, titleId, false);
            if (target == AppConfig::CardsPrefs::kMedia && !nro)
                pages::setMedia(config.cards, titleId, true);
            else if (target != natural)
                config.cards.setMovedPage(titleId, target);
            if (config.cards.pageHidden(target))
                pages::togglePage(config.cards, target);
            config.cards.normalize();
            saveConfig("cards move to tab");
            m_cardOptReturn.valid = false;
            m_sheet.close();
            m_catalog.rebuild(config);
            m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
            m_scroll = static_cast<float>(m_selected);
            showToast(nxui::I18n::instance().tr("cards.moved_to", "Moved to") + " " + retro::pageName(target));
        };
        rows.push_back(std::move(r));
    }
    m_sheet.open(tr.tr("cards.opt_move_tab", "Move to tab"), {{std::string(), std::move(rows)}}, 0, focusRow);
}

void CardsHomeActivity::openArtSheet(std::uint64_t titleId) {
    using Row = CardsSheet::Row;
    auto& tr = nxui::I18n::instance();
    auto contains = [](const std::vector<std::uint64_t>& v, std::uint64_t id) {
        return std::find(v.begin(), v.end(), id) != v.end();
    };
    auto set = [](std::vector<std::uint64_t>& v, std::uint64_t id, bool enabled) {
        v.erase(std::remove(v.begin(), v.end(), id), v.end());
        if (enabled) v.push_back(id);
    };

    std::string titleName;
    const int idx = m_catalog.indexOf(titleId);
    if (idx >= 0 && idx < m_catalog.count())
        titleName = m_catalog.at(idx).app.steamGridDbTitle(m_core.config().steamGridDbLanguage);

    Row card;
    card.label = tr.tr("cards.art_card", "Card image");
    card.value = [this, titleId, contains]() {
        auto& t = nxui::I18n::instance();
        return contains(m_core.config().cards.iconTitles, titleId) ? t.tr("cards.art_icon", "Icon")
                                                                 : t.tr("cards.art_cover", "Cover");
    };
    card.onChange = [this, titleId, contains, set](int) {
        auto& v = m_core.config().cards.iconTitles;
        set(v, titleId, !contains(v, titleId));
        m_art.invalidate();
        saveConfig("cards card image");
    };
    Row background;
    background.label = tr.tr("cards.art_background", "Background image");
    background.value = [this, titleId, contains]() {
        auto& t = nxui::I18n::instance();
        const auto& c = m_core.config().cards;
        return contains(c.plainBackgroundTitles, titleId) ? t.tr("cards.art_plain", "Plain")
             : contains(c.coverBackgroundTitles, titleId) ? t.tr("cards.art_cover", "Cover")
                                                         : t.tr("cards.art_hero", "Game art");
    };
    background.onChange = [this, titleId, contains, set](int d) {
        auto& c = m_core.config().cards;
        const int current = contains(c.plainBackgroundTitles, titleId) ? 2 : contains(c.coverBackgroundTitles, titleId) ? 1 : 0;
        const int next = (current + d + 3) % 3;
        set(c.plainBackgroundTitles, titleId, next == 2);
        set(c.coverBackgroundTitles, titleId, next == 1);
        m_art.invalidate();
        saveConfig("cards background image");
    };
    Row title;
    title.label = tr.tr("cards.art_title", "Title image");
    title.value = [this, titleId, contains]() {
        auto& t = nxui::I18n::instance();
        return contains(m_core.config().cards.logoTitles, titleId) ? t.tr("cards.art_logo", "Local logo")
                                                                 : t.tr("cards.art_text", "Text");
    };
    title.onChange = [this, titleId, contains, set](int) {
        auto& v = m_core.config().cards.logoTitles;
        set(v, titleId, !contains(v, titleId));
        m_art.invalidate();
        saveConfig("cards title image");
    };

    using Art = SteamGridDbManager::ArtworkKind;
    auto pick = [this, titleId](std::string label, Art kind) {
        Row r;
        r.label = std::move(label);
        r.onA = [this, titleId, kind]() { openArtKindSheet(titleId, kind); };
        return r;
    };
    std::vector<Row> rows = {card, background, title,
                             pick(tr.tr("cards.art_kind_icon", "Icon"), Art::Icon),
                             pick(tr.tr("cards.art_pick_cover", "Choose card cover"), Art::Cover),
                             pick(tr.tr("cards.art_pick_hero", "Choose background image"), Art::Hero),
                             pick(tr.tr("cards.art_pick_logo", "Choose title logo"), Art::Logo)};

    Row dlNow;
    dlNow.label = tr.tr("cards.art_download_now", "Download artwork for this title");
    dlNow.onA = [this, titleId, titleName]() {
        m_sheet.close();
        downloadSingleTitleArt(titleId, titleName);
    };

    if (idx >= 0 && artOnline(m_catalog.at(idx)))
        rows.push_back(std::move(dlNow));
    m_sheet.open(tr.tr("cards.art_choices", "Images"), {{std::string(), std::move(rows)}});
}

// One picture of a card (OmniLaunch-Mod): the same three choices for its
// icon, cover, background and logo, on every tab.
void CardsHomeActivity::openArtKindSheet(std::uint64_t titleId, SteamGridDbManager::ArtworkKind kind) {
    using Row = CardsSheet::Row;
    using Art = SteamGridDbManager::ArtworkKind;
    auto& tr = nxui::I18n::instance();
    const int idx = m_catalog.indexOf(titleId);
    if (idx < 0)
        return;
    const CardEntry& entry = m_catalog.at(idx);
    std::string name = entry.app.steamGridDbTitle(m_core.config().steamGridDbLanguage);
    if (entry.isRom)
        name = name.substr(0, name.find(" (")); // without the tag of a second version
    std::vector<Row> rows;
    if (artOnline(entry)) {
        auto web = [&](std::string label, std::string detail, bool retroLibrary) {
            Row r;
            r.label = std::move(label);
            r.detail = std::move(detail);
            r.onA = [this, titleId, name, kind, retroLibrary]() {
                m_sheet.close();
                if (!m_cardOptReturn.valid)
                    m_pickerFromArtSheet = titleId; // B in the picker comes back to Images
                openTitlePicker(titleId, name, kind, "", retroLibrary);
            };
            rows.push_back(std::move(r));
        };
        if (entry.isRom) // both, the owner's choice
            web(tr.tr("cards.art_web_retro", "Search RetroArch's library"),
                tr.tr("cards.art_web_retro_desc", "Boxes, title screens, snapshots and logos (libretro, no key)"), true);
        web(tr.tr("cards.art_web_grid", "Search SteamGridDB"),
            tr.tr("cards.art_web_grid_desc", "Pictures made by the community"), false);
    }
    Row sd;
    sd.label = tr.tr("cards.art_from_sd", "From the micro SD card");
    sd.detail = tr.tr("cards.art_from_sd_desc", "A picture of yours from Prisma HOME/Imagenes");
    sd.onA = [this, titleId, kind]() { openLocalImagePicker(titleId, kind); };
    rows.push_back(std::move(sd));
    if (CardsArtSources::hasOwn(titleId, kind)) {
        Row none;
        none.label = kind == Art::Icon ? tr.tr("cards.icon_remove", "Use the original icon")
                                       : tr.tr("cards.art_remove", "Remove this picture");
        none.onA = [this, titleId, kind]() {
            CardsArtSources::removeOwn(titleId, kind);
            m_art.invalidate();
            m_pinIcons.erase(titleId);
            m_catalog.dropIcon(titleId);
            m_catalog.rebuild(m_core.config());
            m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
            m_sheet.close();
            showToast(nxui::I18n::instance().tr("cards.art_removed", "Picture removed"));
        };
        rows.push_back(std::move(none));
    }
    const std::string what = kind == Art::Icon ? tr.tr("cards.art_kind_icon", "Icon")
                           : kind == Art::Cover ? tr.tr("cards.art_kind_cover", "Cover")
                           : kind == Art::Hero ? tr.tr("cards.art_kind_hero", "Background")
                                               : tr.tr("cards.art_kind_logo", "Title logo");
    m_sheet.open(what, {{std::string(), std::move(rows)}});
}

void CardsHomeActivity::showChosenArt(std::uint64_t titleId, SteamGridDbManager::ArtworkKind kind) {
    using Art = SteamGridDbManager::ArtworkKind;
    auto& c = m_core.config().cards;
    auto drop = [titleId](std::vector<std::uint64_t>& v) { return std::erase(v, titleId) > 0; };
    bool changed = false;
    if (kind == Art::Hero) {
        changed = drop(c.plainBackgroundTitles);
        changed = drop(c.coverBackgroundTitles) || changed;
        m_tileArt.erase(titleId);
        m_bgChangedAt = m_time;
    } else if (kind == Art::Cover) {
        changed = drop(c.iconTitles);
    } else if (kind == Art::Logo &&
               std::find(c.logoTitles.begin(), c.logoTitles.end(), titleId) == c.logoTitles.end()) {
        c.logoTitles.push_back(titleId);
        changed = true;
    }
    if (changed)
        saveConfig("cards chosen picture");
}

// ── Internet: connection check (HomeNX G1, C-NET-1) ─────────────────────────
// Network state plus one verified HTTPS request through NetService, on the
// Core pool. Cloudflare's 204 endpoint, as HomeNX uses for its test; the full
// speed test (C-NET-7) is G4.
void CardsHomeActivity::startNetCheck() {
    auto& tr = nxui::I18n::instance();
    if (m_netCheck.valid()) {
        showToast(tr.tr("cards.net_checking", "Checking the connection..."));
        return;
    }
    // The pool is shut down only on the main thread, after this frontend.
    if (!m_core.threadPool().acceptingTasks())
        return;
    m_sheet.close();
    showToast(tr.tr("cards.net_checking", "Checking the connection..."));
    net::NetService* service = &m_core.net();
    auto promise = std::make_shared<std::promise<std::string>>();
    m_netCheck = promise->get_future();
    // Texts are looked up here, on the main thread; the worker only picks one.
    struct Texts { std::string connecting, offline, ok, failed; };
    Texts texts{tr.tr("cards.net_connecting", "Not connected yet: the console is still connecting"),
                tr.tr("cards.net_offline", "No internet connection"),
                tr.tr("cards.net_ok", "Connected: secure request OK"),
                tr.tr("cards.net_failed", "Connected, but the test request failed: ")};
    m_core.threadPool().submit([service, promise, texts]() {
        std::string text;
        const net::NetState state = service->state();
        if (state != net::NetState::Online) {
            text = state == net::NetState::Connecting ? texts.connecting : texts.offline;
        } else {
            net::Request req;
            req.method = "HEAD";
            req.url = "https://cp.cloudflare.com/generate_204";
            req.timeoutMs = 8000;
            req.attempts = 1;
            const net::Response res = service->request(req);
            char ms[32];
            std::snprintf(ms, sizeof(ms), " (%u ms)", res.elapsedMs);
            if (res.cancelled)
                text.clear();
            else if (res.status == 204 || res.ok())
                text = texts.ok + ms;
            else
                text = texts.failed +
                       (res.error.empty() ? "HTTP " + std::to_string(res.status) : res.error);
        }
        DebugLog::log("[net] connection check: %s", text.empty() ? "cancelled" : text.c_str());
        promise->set_value(std::move(text));
    });
}

void CardsHomeActivity::pollNetCheck() {
    if (m_speedJob.valid() && m_speedJob.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try { m_speedJob.get(); } catch (...) {}
    }
    if (!m_netCheck.valid() ||
        m_netCheck.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    const std::string text = m_netCheck.get();
    if (!text.empty())
        showToast(text);
}

// ── Internet: connection test (HomeNX G4, C-NET-7) ──────────────────────────
// Ping, download and upload against the project server's keyed /speedtest/
// endpoints (themeshop::http::speedProbe, the only code that sends the key).
// HomeNX used Cloudflare/Tele2 and a STUN NAT probe; OmniLaunch measures
// against its own server only.
namespace {
std::string speedText(int kbps) {
    char buf[32];
    if (kbps >= 1000)
        std::snprintf(buf, sizeof(buf), "%.1f Mbps", static_cast<double>(kbps) / 1000.0);
    else
        std::snprintf(buf, sizeof(buf), "%d kbps", kbps);
    return buf;
}
} // namespace

void CardsHomeActivity::openSpeedTest() {
    auto& i18n = nxui::I18n::instance();
    if (!m_speed)
        m_speed = std::make_shared<SpeedTest>();
    auto st = m_speed;
    using Row = CardsSheet::Row;
    auto value = [st](int which) {
        return [st, which]() -> std::string {
            auto& tr = nxui::I18n::instance();
            const int stage = st->stage.load();
            if (stage == 0) return "-";
            const int v = which == 1 ? st->pingMs.load() : which == 2 ? st->downKbps.load() : st->upKbps.load();
            if (v >= 0) return which == 1 ? std::to_string(v) + " ms" : speedText(v);
            if (stage == which) return "...";
            if ( stage > which && st->online.load()) return tr.tr("cards.speed_failed", "Couldn't test");
            return "-";
        };
    };
    Row status;
    status.label = i18n.tr("cards.speed_status", "Connection");
    status.enabled = false;
    status.value = [st]() -> std::string {
        auto& tr = nxui::I18n::instance();
        const int stage = st->stage.load();
        if (stage == 0) return tr.tr("cards.speed_ready", "Press A on Start test");
        if (stage < 4) return tr.tr("cards.speed_running", "Testing...");
        if (!st->online.load()) return tr.tr("cards.net_offline", "No internet connection");
        return st->failed.load() ? tr.tr("cards.speed_partial", "Connected, some tests failed")
                                 : tr.tr("cards.speed_done", "Connected");
    };
    Row signal;
    signal.label = i18n.tr("cards.speed_signal", "Signal");
    signal.enabled = false;
    signal.value = [st]() -> std::string {
        const int s = st->signal.load();
        if (s < 0) return "-";
        if (s >= 4) return nxui::I18n::instance().tr("cards.speed_wired", "Wired");
        return std::string(static_cast<std::size_t>(s), '|') + std::string(static_cast<std::size_t>(3 - s), '.');
    };
    Row ping;
    ping.label = "Ping";
    ping.enabled = false;
    ping.value = value(1);
    Row down;
    down.label = i18n.tr("cards.speed_down", "Download");
    down.enabled = false;
    down.value = value(2);
    Row up;
    up.label = i18n.tr("cards.speed_up", "Upload");
    up.enabled = false;
    up.value = value(3);
    Row run;
    run.label = i18n.tr("cards.speed_start", "Start test");
    run.detail = i18n.tr("cards.speed_note", "About 20 seconds, with the OmniLaunch server");
    run.onA = [this]() { startSpeedTest(); };
    m_sheet.open(i18n.tr("cards.speed_test", "Connection test"),
                 {{std::string(), {run, status, signal, ping, down, up}}});
}

void CardsHomeActivity::startSpeedTest() {
    if (m_speedJob.valid() || !m_speed)
        return; // one run at a time; the sheet shows its progress
    if (!m_core.threadPool().acceptingTasks())
        return;
    // A fresh state per run, so a finished worker never writes into the next.
    auto st = std::make_shared<SpeedTest>();
    st->stage = 1;
    m_speed = st;
    openSpeedTest(); // rebind the rows to the new state, focus stays on Start
    net::NetService* service = &m_core.net();
    try {
        m_speedJob = m_core.threadPool().submit([st, service]() {
#ifdef SWITCHU_MENU
            NifmInternetConnectionType type{};
            u32 strength = 0;
            NifmInternetConnectionStatus status{};
            if (R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status)))
                st->signal = type == NifmInternetConnectionType_WiFi ? static_cast<int>(strength) : 4;
#endif
            st->online = service->state() == net::NetState::Online;
            if (!st->online || st->stop) {
                st->stage = 4;
                return;
            }
            using themeshop::http::SpeedProbeKind;
            auto p = themeshop::http::speedProbe(SpeedProbeKind::Ping, 8000, &st->stop);
            if (p.ok) st->pingMs = std::max(1, static_cast<int>(p.rttMs + 0.5));
            else st->failed = true;
            if (st->stop || p.cancelled) { st->stage = 4; return; }
            st->stage = 2;
            auto d = themeshop::http::speedProbe(SpeedProbeKind::Download, 8000, &st->stop);
            if (d.kbps() > 0) st->downKbps = d.kbps();
            else st->failed = true;
            if (st->stop || d.cancelled) { st->stage = 4; return; }
            st->stage = 3;
            auto u = themeshop::http::speedProbe(SpeedProbeKind::Upload, 8000, &st->stop);
            if (u.kbps() > 0) st->upKbps = u.kbps();
            else st->failed = true;
            DebugLog::log("[speedtest] result ping=%d down=%d up=%d kbps signal=%d", st->pingMs.load(),
                          st->downKbps.load(), st->upKbps.load(), st->signal.load());
            st->stage = 4;
        });
    } catch (...) {
        st->stage = 0; // pool shutting down
    }
}

void CardsHomeActivity::stopSpeedTest() {
    if (m_speed)
        m_speed->stop = true;
    if (m_speedJob.valid()) {
        m_speedJob.wait();
        try { m_speedJob.get(); } catch (...) {}
    }
}

// ── Art sources: pickers, single title download, save-all (HomeNX G2, C-NET-4, C-UI-4) ───
void CardsHomeActivity::openTitlePicker(std::uint64_t titleId, const std::string& title,
                                        SteamGridDbManager::ArtworkKind kind, const std::string& query,
                                        bool retroLibrary) {
    if (!m_picker)
        return;
    m_pickerRetro = retroLibrary;
    m_sheet.close();
    const std::string q = query.empty() ? title : query;
    m_picker->showLoading(titleId, title, q, kind);
    m_overlayLatch = true;
    focusManager().setFocus(m_picker.get());

    if (m_browseFuture.valid() &&
        m_browseFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        // A browse task is already running; the newest generation in picker discards old responses.
        return;
    }

    const std::string apiKey = m_core.config().steamGridDbApiKey;
    auto promise = std::make_shared<std::promise<SteamGridDbManager::BrowseResult>>();
    m_browseFuture = promise->get_future();
    auto cancel = artCancelToken();
    m_core.threadPool().submit([this, titleId, title, q, kind, apiKey, retroLibrary, promise, cancel]() {
        themeshop::http::ThreadCancelGuard guard(cancel.get());
        try {
            promise->set_value(CardsArtSources::browseAll(m_core.net(), apiKey,
                                                          titleId, title, q, kind, "", retroLibrary));
        } catch (...) {
            promise->set_exception(std::current_exception());
        }
    });
}

void CardsHomeActivity::applyPickerCandidate(const SteamGridDbManager::BrowseResult& browse,
                                             const SteamGridDbManager::Candidate& candidate) {
    if (!m_picker)
        return;
    m_picker->hide();
    m_overlayLatch = true;
    auto& tr = nxui::I18n::instance();

    if (m_applyFuture.valid() &&
        m_applyFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        showToast(tr.tr("cards.art_downloading", "Downloading artwork..."));
        return;
    }

    showToast(tr.tr("cards.art_downloading", "Downloading artwork..."));
    m_applyTitleId = browse.titleId;
    m_applyKind = browse.kind;
    auto promise = std::make_shared<std::promise<ArtError>>();
    m_applyFuture = promise->get_future();
    auto cancel = artCancelToken();
    m_core.threadPool().submit([this, browse, candidate, promise, cancel]() {
        themeshop::http::ThreadCancelGuard guard(cancel.get());
        try {
            ArtError error = ArtError::None;
            CardsArtSources::applyCandidate(m_core.net(), browse, candidate, cancel.get(), {}, &error);
            promise->set_value(error);
        } catch (...) {
            promise->set_exception(std::current_exception());
        }
    });
}

bool CardsHomeActivity::singleArtRunningFor(std::uint64_t titleId) const {
    return titleId != 0 && titleId == m_singleArtId && m_singleArtFuture.valid() &&
           m_singleArtFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

void CardsHomeActivity::downloadSingleTitleArt(std::uint64_t titleId, const std::string& title, bool quiet) {
    if (titleId == 0)
        return;
    auto& tr = nxui::I18n::instance();
    if (!m_core.net().online()) {
        if (!quiet)
            showToast(tr.tr("cards.net_offline", "No internet connection"));
        return;
    }
    if (m_singleArtFuture.valid() &&
        m_singleArtFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        if (!quiet)
            showToast(tr.tr("cards.art_downloading", "Downloading artwork..."));
        return;
    }

    if (!quiet)
        showToast(tr.tr("cards.art_downloading", "Downloading artwork..."));
    m_singleArtId = titleId;
    m_singleArtQuiet = quiet;
    m_singleArtStart = m_time;
    const std::string apiKey = m_core.config().steamGridDbApiKey;
    const bool boxArt = m_core.config().cards.boxArt;
    const bool titlePics = m_core.config().cards.titlePics;

    auto promise = std::make_shared<std::promise<CardsArtSources::SingleTitleResult>>();
    m_singleArtFuture = promise->get_future();
    auto cancel = artCancelToken();
    m_core.threadPool().submit([this, titleId, title, apiKey, boxArt, titlePics, promise, cancel]() {
        themeshop::http::ThreadCancelGuard guard(cancel.get());
        try {
            promise->set_value(CardsArtSources::downloadTitleArt(m_core.net(), apiKey,
                                                                 titleId, title, boxArt,
                                                                 titlePics, false, cancel.get()));
        } catch (...) {
            promise->set_exception(std::current_exception());
        }
    });
}

void CardsHomeActivity::startSaveAll(bool forceAll) {
    auto& tr = nxui::I18n::instance();
    if (saveAllRunning()) {
        showToast(tr.tr("cards.art_save_all_saving", "Saving pictures in progress..."));
        return;
    }
    if (!m_core.net().online()) {
        showToast(tr.tr("cards.net_offline", "No internet connection"));
        return;
    }
    m_saveAllStop.store(false);
    std::vector<AppEntry> apps = m_catalog.all();
    // Homebrew installed as titles keeps to the SD card (artOnline).
    std::erase_if(apps, [this](const AppEntry& a) {
        const int page = homePage(a.titleId, a.title, a.englishTitle, {});
        return pages::isForwarderId(a.titleId) &&
               (page == AppConfig::CardsPrefs::kHomebrew || page == AppConfig::CardsPrefs::kMedia);
    });
    showToast(tr.tr("cards.art_save_all_desc", "Download covers and backgrounds for all games"));

    const std::string apiKey = m_core.config().steamGridDbApiKey;
    const bool boxArt = m_core.config().cards.boxArt;
    const bool titlePics = m_core.config().cards.titlePics;
    const std::string sgdbLang = m_core.config().steamGridDbLanguage;

    auto promise = std::make_shared<std::promise<int>>();
    m_saveAllFuture = promise->get_future();
    m_core.threadPool().submit([this, apps, forceAll, apiKey, boxArt, titlePics, sgdbLang, promise]() {
        themeshop::http::ThreadCancelGuard guard(&m_saveAllStop);
        try {
            CardsArtSources::runSaveAll(m_core.net(), apiKey,
                                        apps, boxArt, titlePics, forceAll,
                                        m_saveAllDone, m_saveAllTotal, m_saveAllSaved,
                                        m_saveAllStop,
                                        sgdbLang);
            promise->set_value(m_saveAllSaved.load(std::memory_order_relaxed));
        } catch (...) {
            promise->set_exception(std::current_exception());
        }
    });
}

// One flag per batch of art jobs: cancelArtJobs() sets it, and the next job
// after that gets a fresh one, so work started after waking from sleep is not
// born cancelled.
std::shared_ptr<std::atomic<bool>> CardsHomeActivity::artCancelToken() {
    if (!m_artCancel || m_artCancel->load(std::memory_order_acquire))
        m_artCancel = std::make_shared<std::atomic<bool>>(false);
    return m_artCancel;
}

void CardsHomeActivity::cancelArtJobs() {
    if (m_artCancel)
        m_artCancel->store(true, std::memory_order_release);
    m_saveAllStop.store(true);
}

bool CardsHomeActivity::saveAllRunning() const {
    return m_saveAllFuture.valid() &&
           m_saveAllFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

void CardsHomeActivity::pollArtJobs() {
    auto& tr = nxui::I18n::instance();
    if (m_browseFuture.valid() &&
        m_browseFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            auto res = m_browseFuture.get();
            if (m_picker && m_picker->isActive())
                m_picker->setResult(std::move(res));
        } catch (const std::exception& e) {
            if (m_picker && m_picker->isActive())
                m_picker->setMessage(e.what(), false);
        } catch (...) {
            if (m_picker && m_picker->isActive())
                m_picker->setMessage("Browse failed", false);
        }
    }
    if (m_applyFuture.valid() &&
        m_applyFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        ArtError error = ArtError::Save;
        try {
            error = m_applyFuture.get();
        } catch (...) {
        }
        if (error == ArtError::None && m_applyTitleId != 0) {
            showChosenArt(m_applyTitleId, m_applyKind);
            m_art.invalidate();
            m_pinIcons.erase(m_applyTitleId);
            // The icon may be this picture (a ROM's is its cover): decode it again.
            m_catalog.dropIcon(m_applyTitleId);
            m_catalog.rebuild(m_core.config());
            m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
        }
        // The real reason when it fails; the picture there was stays.
        switch (error) {
        case ArtError::None: showToast(tr.tr("cards.art_downloaded", "Artwork updated")); break;
        case ArtError::NotFound: showToast(tr.tr("cards.art_err_gone", "That picture is no longer there: choose another")); break;
        case ArtError::Network: showToast(tr.tr("cards.art_err_network", "The download failed: check the connection")); break;
        case ArtError::TooBig: showToast(tr.tr("cards.art_err_big", "Picture too big: up to 16 MB and 3840 x 2160")); break;
        case ArtError::Format: showToast(tr.tr("cards.art_err_format", "That file is not a real JPG or PNG")); break;
        case ArtError::Damaged: showToast(tr.tr("cards.art_err_damaged", "The picture is damaged or incomplete")); break;
        case ArtError::Save: showToast(tr.tr("cards.art_err_save", "It could not be saved on the SD card")); break;
        case ArtError::Superseded: break;
        }
    }
    if (m_singleArtFuture.valid() &&
        m_singleArtFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        CardsArtSources::SingleTitleResult res{};
        try {
            res = m_singleArtFuture.get();
        } catch (...) {
        }
        m_art.invalidate();
        const std::uint64_t doneId = m_singleArtId;
        const bool quiet = m_singleArtQuiet;
        m_singleArtId = 0;
        m_singleArtQuiet = false;
        if (res.logo && !quiet) {
            showChosenArt(doneId, SteamGridDbManager::ArtworkKind::Logo);
            m_art.invalidate();
        }
        if (res.cover && retro::isRomId(doneId)) {
            // The ROM card shows its new box art right away.
            m_catalog.dropIcon(doneId);
            m_catalog.rebuild(m_core.config());
        }
        if (res.cover || res.hero || res.logo) {
            if (!quiet) // fetched by itself (a game card put in): no message
                showToast(tr.tr("cards.art_downloaded", "Artwork updated"));
        } else if (!quiet) {
            showToast(tr.tr("cards.art_download_failed", "Could not download artwork"));
        }
    }
    if (m_saveAllFuture.valid() &&
        m_saveAllFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        int savedCount = 0;
        try {
            savedCount = m_saveAllFuture.get();
        } catch (...) {
        }
        m_art.invalidate();
        if (savedCount > 0) {
            showToast(tr.tr("cards.art_save_all_done", "All pictures saved"));
        } else {
            showToast(tr.tr("cards.art_download_failed", "Could not download artwork"));
        }
    }
}

} // namespace cards
