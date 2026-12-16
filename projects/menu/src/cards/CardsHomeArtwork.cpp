// CardsHomeActivity, pictures of the games: choosing, framing, downloading, SteamGridDB key.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "themeshop/ThemeHttp.hpp"
#include "widgets/OverlayDialog.hpp"
#include <sys/stat.h>
#include <cstring>
#include <nxui/Application.hpp>
#include <algorithm>
#include <cmath>
#include <switch.h>
#include <sys/statvfs.h>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include <optional>
#include <atomic>
#include <chrono>
#include <iterator>

namespace cards {

void CardsHomeActivity::queueAutoArt(std::uint64_t id) {
    if (id == 0 || std::find(m_autoArtQueue.begin(), m_autoArtQueue.end(), id) != m_autoArtQueue.end() ||
        singleArtRunningFor(id))
        return;
    // No pictures (never fetched, or deleted since): fetch them. Once per
    // menu run, so a game with nothing online is not asked for again and again.
    // Only a game with all its pictures is left alone: a cover without the
    // background behind it is fetched too.
    if ((CardsArtSources::hasHero(id) && CardsArtSources::hasCover(id)) ||
        std::find(m_autoArtTried.begin(), m_autoArtTried.end(), id) != m_autoArtTried.end())
        return;
    DebugLog::log("[cards] auto art queued for %016llX", static_cast<unsigned long long>(id));
    m_autoArtQueue.push_back(id);
}

void CardsHomeActivity::pumpAutoArt() {
    if (m_autoArtQueue.empty() || !m_core.net().online())
        return;
    if (m_singleArtFuture.valid()) // running, or its result not read yet
        return;
    const std::uint64_t id = m_autoArtQueue.front();
    m_autoArtQueue.erase(m_autoArtQueue.begin());
    for (const auto& a : m_catalog.all())
        if (a.titleId == id) {
            m_autoArtTried.push_back(id);
            DebugLog::log("[cards] auto art for game card %016llX", static_cast<unsigned long long>(id));
            downloadSingleTitleArt(id, a.title, true);
            return;
        }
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

bool CardsHomeActivity::artOnline(const CardEntry& card) const {
    if (card.system || card.needsDownload) return false;
    if (card.isRom) return true;
    const std::uint64_t id = card.app.titleId;
    const bool own = card.isHomebrew || pages::isForwarderId(id); // not issued by Nintendo
    const int page = homePage(id, card.app.title, card.app.englishTitle, card.isHomebrew ? card.homebrewPath : std::string());
    return !own || (page != AppConfig::CardsPrefs::kHomebrew && page != AppConfig::CardsPrefs::kMedia);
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
