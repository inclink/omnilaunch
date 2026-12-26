// CardsHomeActivity, the row under the cards: Play, options and pinned shortcuts.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "core/IconPack.hpp"
#include "cards/CardsPages.hpp"
#include "core/PlayTime.hpp"
#include "core/ButtonGlyph.hpp"
#include "home/HomeCore.hpp"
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

// The panel's right button (C-SK-5): News by default, a pinned title's icon, or nothing.
void CardsHomeActivity::drawPanelButton(nxui::Renderer& ren, float cy) {
    // Shortcuts next to Play (OmniLaunch-Mod): up to three apps, each with its
    // own icon, wherever its card lives.
    const int n = pinCount();
    for (int i = 0; i < n; ++i) {
        const bool focus = m_panelZone && m_panelIndex == 2 + i;
        const float cx = layout::kPanelBtnCx + layout::kPinPitch * static_cast<float>(i);
        const nxui::Texture* pic = pinIcon(i);
        m_chrome.glassCircle(ren, cx, cy, layout::kBtnD, focus, pic ? nullptr : "play", 24.f, m_time);
        if (pic) {
            const float s = 36.f;
            ren.drawTextureRounded(pic, {cx - s * 0.5f, cy - s * 0.5f, s, s}, 10.f, CardsChrome::kWhite);
        }
    }
}

int CardsHomeActivity::pinCount() const {
    // OmniLaunch-Mod: the shortcuts next to Play gave their place to Settings
    // and Power.
    return 0;
}

void CardsHomeActivity::activatePanelSlot(int index) {
    if (index == 2) {
        openSettingsSheet();
    } else if (index == 3) {
        m_topIndex = static_cast<int>(TopButton::Power);
        openPowerMenu();
    } else if (index == 4 && canCloseChosen()) {
#ifdef SWITCHU_MENU
        confirmCloseSuspended();
#endif
    }
}

bool CardsHomeActivity::canCloseChosen() const {
#ifdef SWITCHU_MENU
    return m_selected >= 0 && m_selected < m_catalog.count() && isRunningCard(m_catalog.at(m_selected).app.titleId);
#else
    return false;
#endif
}

const nxui::Texture* CardsHomeActivity::pinIcon(int i) {
    const auto& c = m_core.config().cards;
    if (i < 0 || i >= static_cast<int>(c.panelPins.size()))
        return nullptr;
    const std::uint64_t id = c.panelPins[static_cast<std::size_t>(i)];
    // On this page: its card's icon.
    const int idx = m_catalog.indexOf(id);
    if (idx >= 0 && m_catalog.at(idx).icon && m_catalog.at(idx).icon->valid())
        return m_catalog.at(idx).icon.get();
    auto it = m_pinIcons.find(id);
    if (it != m_pinIcons.end())
        return it->second && it->second->valid() ? it->second.get() : nullptr;
    // Elsewhere: decode it once (small: 256 px) on the pool, then keep it.
    auto job = m_pinJobs.find(id);
    if (job == m_pinJobs.end()) {
        const std::string how = i < static_cast<int>(c.panelPinIcons.size())
                                    ? c.panelPinIcons[static_cast<std::size_t>(i)] : std::string();
        std::string file, hb;
        bool plainTitle = false;
        if (how.rfind("file:", 0) == 0)
            file = how.substr(5);
        else if (how.rfind("hb:", 0) == 0)
            hb = how.substr(3);
        else if (pages::isSystemId(id) && !CardsCatalog::customTileIcon(id).empty())
            file = CardsCatalog::customTileIcon(id);
        else if (pages::isSystemId(id)) {
            if (const char* rel = systemTileIcon(id))
                file = iconpack::resolve(rel, std::string(kAssets) + "/icons/" + rel);
        } else if (!pages::isHomebrewId(id)) {
            plainTitle = true;
        }
        if (file.empty() && hb.empty() && !plainTitle) {
            m_pinIcons[id] = nullptr;
            return nullptr;
        }
        PinJob pj;
        pj.icon = std::make_shared<IconStreamer::DecodedIcon>();
        auto out = pj.icon;
        try {
            pj.done = m_core.threadPool().submit([out, id, file, hb]() {
                CardsCatalog::decodeCardIcon(*out, id, file, hb);
            });
        } catch (...) {
            m_pinIcons[id] = nullptr;
            return nullptr;
        }
        m_pinJobs.emplace(id, std::move(pj));
        return nullptr;
    }
    if (job->second.done.valid() && job->second.done.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return nullptr;
    const auto icon = job->second.icon;
    m_pinJobs.erase(job);
    auto tex = std::make_unique<nxui::Texture>();
    if (!icon || icon->w <= 0 || !tex->loadFromPixels(app().gpu(), app().renderer(), icon->rgba.data(), icon->w, icon->h))
        tex.reset();
    auto& slot = m_pinIcons[id];
    slot = std::move(tex);
    return slot ? slot.get() : nullptr;
}

void CardsHomeActivity::togglePin(const CardEntry& card) {
    auto& c = m_core.config().cards;
    const std::uint64_t id = card.app.titleId;
    auto& t = nxui::I18n::instance();
    const auto it = std::find(c.panelPins.begin(), c.panelPins.end(), id);
    c.panelPinIcons.resize(c.panelPins.size());
    if (it != c.panelPins.end()) {
        const auto k = static_cast<std::size_t>(it - c.panelPins.begin());
        c.panelPins.erase(it);
        c.panelPinIcons.erase(c.panelPinIcons.begin() + static_cast<std::ptrdiff_t>(k));
        showToast(t.tr("cards.panel_unpinned", "Removed from the shortcuts"));
    } else {
        if (c.panelPins.size() >= 3) {
            showToast(t.tr("cards.panel_full", "3 shortcuts maximum"));
            return;
        }
        c.panelPins.push_back(id);
        c.panelPinIcons.push_back(!card.iconFile.empty() ? "file:" + card.iconFile
                                  : !card.homebrewPath.empty() ? "hb:" + card.homebrewPath : std::string());
        c.panelButtonEnabled = true;
        showToast(t.tr("cards.panel_pinned_toast", "Placed next to Play"));
    }
    c.panelTitleId = c.panelPins.empty() ? 0 : c.panelPins.front();
    m_pinIcons.erase(id);
    m_pinJobs.erase(id);
    if (m_panelIndex >= 2 + pinCount())
        m_panelIndex = 1;
    saveConfig("cards panel pins");
}

// Icon file of a System page tile (and the other built-in tiles).
const char* CardsHomeActivity::systemTileIcon(std::uint64_t id) {
    using T = pages::SystemTile;
    switch (pages::systemTileOf(id)) {
    case T::Album: return "album.png";
    case T::Controllers: return "controller.png";
    case T::MiiEditor: return "mii_editor.png";
    case T::Internet: return "network.png";
    case T::Users: return "switch_logo_white.png";
    case T::QuickSettings: return "settings.png"; // retired: a shortcut kept from before opens Settings
    case T::Activity: return "cards/gauge.png";
    case T::Receive: return "cards/download.png";
    case T::Music: return "music_player.png";
    case T::Updates: return "cards/arrows.png";
    case T::LiveTv: return "tv.png";
    default: return nullptr;
    }
}

std::string CardsHomeActivity::pinTitle(int i) const {
    const auto& c = m_core.config().cards;
    if (i < 0 || i >= static_cast<int>(c.panelPins.size()))
        return {};
    const std::uint64_t id = c.panelPins[static_cast<std::size_t>(i)];
    const int idx = m_catalog.indexOf(id);
    if (idx >= 0)
        return m_catalog.at(idx).app.title;
    for (const auto& a : m_catalog.all())
        if (a.titleId == id)
            return a.title;
    auto& t = nxui::I18n::instance();
    using T = pages::SystemTile;
    if (pages::isSystemId(id)) {
        switch (pages::systemTileOf(id)) {
        case T::Music: return t.tr("cards.menu_music", "Music");
        case T::Receive: return t.tr("cards.tile_receive", "Receive files");
        case T::QuickSettings: return t.tr("sidebar.settings", "Settings");
        case T::Activity: return t.tr("cards.tile_activity", "Activity");
        case T::Album: return t.tr("cards.tile_album", "Album");
        case T::Controllers: return t.tr("cards.tile_controllers", "Controllers");
        case T::Internet: return t.tr("cards.tile_internet", "Internet");
        case T::Users: return t.tr("cards.tile_users", "Users");
        case T::MiiEditor: return t.tr("cards.tile_mii", "Mii Maker");
        case T::Updates: return t.tr("cards.menu_updates", "Updates");
        case T::LiveTv: return t.tr("cards.tile_tv", "Live TV");
        default: break;
        }
    }
    const std::string how = i < static_cast<int>(c.panelPinIcons.size()) ? c.panelPinIcons[static_cast<std::size_t>(i)]
                                                                          : std::string();
    if (how.rfind("hb:", 0) == 0) {
        const std::string p = how.substr(3);
        const auto slash = p.find_last_of('/');
        const auto dot = p.find_last_of('.');
        return p.substr(slash + 1, dot != std::string::npos && dot > slash ? dot - slash - 1 : std::string::npos);
    }
    return t.tr("cards.panel_shortcut", "Shortcut");
}

// + on a shortcut next to Play: remove it or move it within the row.
void CardsHomeActivity::openPinOptions(int i) {
    if (!m_userSelect || i < 0 || i >= pinCount())
        return;
    auto& t = nxui::I18n::instance();
    auto move = [this, i](int d) {
        auto& c = m_core.config().cards;
        c.panelPinIcons.resize(c.panelPins.size());
        const int j = i + d;
        if (j < 0 || j >= static_cast<int>(c.panelPins.size()))
            return;
        std::swap(c.panelPins[static_cast<std::size_t>(i)], c.panelPins[static_cast<std::size_t>(j)]);
        std::swap(c.panelPinIcons[static_cast<std::size_t>(i)], c.panelPinIcons[static_cast<std::size_t>(j)]);
        c.panelTitleId = c.panelPins.front();
        m_panelIndex = 2 + j;
        saveConfig("cards panel pins order");
        m_audio.playSfx(Sfx::Navigate);
    };
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({t.tr("button.cancel", "Cancel"), []() {}, true});
    if (i > 0)
        buttons.push_back({t.tr("cards.pin_left", "Move left"), [move]() { move(-1); }, true});
    if (i + 1 < pinCount())
        buttons.push_back({t.tr("cards.pin_right", "Move right"), [move]() { move(1); }, true});
    buttons.push_back({t.tr("cards.panel_unpin2", "Remove from the shortcuts"), [this, i]() {
        auto& c = m_core.config().cards;
        c.panelPinIcons.resize(c.panelPins.size());
        if (i < static_cast<int>(c.panelPins.size())) {
            m_pinIcons.erase(c.panelPins[static_cast<std::size_t>(i)]);
            m_pinJobs.erase(c.panelPins[static_cast<std::size_t>(i)]);
            c.panelPins.erase(c.panelPins.begin() + i);
            c.panelPinIcons.erase(c.panelPinIcons.begin() + i);
        }
        c.panelTitleId = c.panelPins.empty() ? 0 : c.panelPins.front();
        m_panelIndex = pinCount() > 0 ? std::min(m_panelIndex, 1 + pinCount()) : 1;
        saveConfig("cards panel pins");
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(nxui::I18n::instance().tr("cards.panel_unpinned", "Removed from the shortcuts"));
    }, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(pinTitle(i), t.tr("cards.pin_options_body", "Shortcut next to Play"), std::move(buttons), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::activatePanelPin(int i) {
    const auto& c = m_core.config().cards;
    if (i < 0 || i >= pinCount())
        return;
    std::uint64_t id = c.panelPins[static_cast<std::size_t>(i)];
    // Remember where this shortcut was used: the return comes back here,
    // even though the launch first moves to the card's own page.
    m_launchOrigin.valid = true;
    m_launchOrigin.page = m_page;
    m_launchOrigin.focusId = (m_selected >= 0 && m_selected < m_catalog.count())
        ? m_catalog.at(m_selected).app.titleId : 0;
    m_launchOrigin.panel = 2 + i;
    m_launchOriginAt = m_time;
    if (id == pages::systemId(pages::SystemTile::Browser))
        id = pages::homebrewId(home::kBrowserNro);
    // System tiles (Music, Receive files, Album...) open right here.
    if (pages::isSystemId(id)) {
        openSystemTile(id);
        return;
    }
    const std::string how = i < static_cast<int>(c.panelPinIcons.size()) ? c.panelPinIcons[static_cast<std::size_t>(i)]
                                                                          : std::string();
    const bool builtInMedia = id == pages::homebrewId(home::kBrowserNro);
    const int page = (builtInMedia || c.isMedia(id)) ? AppConfig::CardsPrefs::kMedia
                   : (pages::isHomebrewId(id) || how.rfind("hb:", 0) == 0) ? AppConfig::CardsPrefs::kHomebrew
                                                                             : AppConfig::CardsPrefs::kGames;
    if (m_page != page)
        goToPage(page, 0);
    const int index = findCard(id); // in the library when it is not a recent one
    if (index < 0) {
        showToast(nxui::I18n::instance().tr("cards.panel_missing", "Software unavailable"));
        return;
    }
    m_selected = index;
    m_scroll = static_cast<float>(index);
    activateSelected();
}

void CardsHomeActivity::drawPanel(nxui::Renderer& ren) {
    // PS5-style info area at the lower left: big logo or title, one info
    // line, then Play / Resume, the "..." button and the shortcut button.
    // No glass box: the background scrim keeps it readable over the art.
    auto& i18n = nxui::I18n::instance();
    const float x0 = layout::kInfoX;
    if (m_catalog.count() == 0) {
        const std::string msg = m_catalog.loading() ? i18n.tr("cards.loading", "Loading...")
                                                    : i18n.tr("cards.empty", "No software installed");
        m_chrome.textMid(ren, m_chrome.titleFont(), msg, x0, layout::kLogoTop + layout::kLogoMaxH * 0.5f,
                         CardsChrome::kWhite);
        drawPanelButton(ren, layout::kBtnCy);
        return;
    }
    const auto& entry = m_catalog.at(m_selected);
    const std::uint64_t id = entry.app.titleId;
    const float d = std::min(1.f, (m_time - m_detailChangedAt) / 0.25f);
    const float dx = 18.f * (1.f - d);
    const nxui::Color white = CardsChrome::kWhite.withAlpha(d);
    const nxui::Color dim{0.84f, 0.86f, 0.92f, d};

    // Logo (SteamGridDB) bottom-aligned in its box, or the title in large type.
    // A game with a logo never shows its title first: the place stays empty
    // the moment it takes to load, and the logo comes in as the text does. The
    // one before fades out meanwhile.
    const auto& prefs = m_core.config().cards;
    const float boxBottom = layout::kLogoTop + layout::kLogoMaxH;
    auto drawLogo = [&](const nxui::Texture* logo, float slide, float alpha) {
        const float scale = std::min(layout::kLogoMaxW / static_cast<float>(logo->width()),
                                     layout::kLogoMaxH / static_cast<float>(logo->height()));
        const float w = logo->width() * scale, h = logo->height() * scale;
        ren.drawTexture(logo, {x0 + slide, boxBottom - h, w, h}, CardsChrome::kWhite.withAlpha(alpha));
    };
    if (m_logoId != id) {
        m_logoPrevId = m_logoId;
        m_logoPrevA = m_logoA;
        m_logoLeftAt = m_time;
        m_logoId = id;
        m_logoA = 0.f;
        m_titleWaitedAt = -10.f;
    }
    if (const float a = m_logoPrevA * (1.f - (m_time - m_logoLeftAt) / 0.18f); a > 0.f && prefs.titlePics)
        if (const auto* logo = m_art.logo(m_logoPrevId))
            drawLogo(logo, 0.f, a);
    const bool hasLogo = prefs.titlePics && !m_art.logoMissing(id) &&
                         std::find(prefs.logoTitles.begin(), prefs.logoTitles.end(), id) != prefs.logoTitles.end();
    const auto* logo = prefs.titlePics ? m_art.logo(id) : nullptr;
    if (logo) {
        const float since = m_time - std::max(m_detailChangedAt, m_art.logoShownAt(id));
        m_logoA = std::clamp(since / 0.25f, 0.f, 1.f);
        drawLogo(logo, 18.f * (1.f - m_logoA), m_logoA);
    } else if (hasLogo && m_time - m_detailChangedAt < 2.f) {
        m_titleWaitedAt = m_time;
    } else {
        // Its logo could not be read after all: the title fades in then.
        const float t = std::min(d, std::clamp((m_time - m_titleWaitedAt) / 0.25f, 0.f, 1.f));
        const nxui::Color ink = CardsChrome::kWhite.withAlpha(t);
        const float slide = 18.f * (1.f - t);
        constexpr float kBig = 1.45f;
        auto& tf = m_chrome.titleFont();
        const auto lines = m_chrome.wrap(tf, entry.app.title, layout::kLogoMaxW / kBig, 2);
        const float lineH = tf.measure("Ag").y * kBig;
        float y = boxBottom - lineH * static_cast<float>(lines.size());
        for (const auto& ln : lines) {
            ren.drawText(ln, {x0 + slide, y}, &tf, ink, kBig);
            y += lineH;
        }
    }

#ifdef SWITCHU_MENU
    const bool suspended = isRunningCard(id) ||
        (m_leavePreviewSuspendedTitleId != 0 && m_leavePreviewSuspendedTitleId == id);
#else
    const bool suspended = false;
#endif

    // What only an open one has comes and goes softly (2.9).
    if (m_closeK < 0.f || !prefs.motion)
        m_closeK = suspended ? 1.f : 0.f;
    m_closeK += ((suspended ? 1.f : 0.f) - m_closeK) * 0.15f;
    if (m_closeK < 0.004f) m_closeK = 0.f;
    if (m_closeK > 0.f) {
        // "Now playing" pill above the logo (OmniLaunch-Mod).
        const float was = ren.opacity();
        ren.setOpacity(was * m_closeK);
        auto& sf = m_chrome.smallFont();
        const std::string tag = i18n.tr("cards.now_playing", "Now playing");
        const float tw = sf.measure(tag).x;
        // A light glass capsule: noticeable, but quieter than the art.
        const nxui::Rect pill{x0 + dx, layout::kLogoTop - 40.f, tw + 46.f, 32.f};
        ren.drawRoundedRect(pill, nxui::Color(1.f, 1.f, 1.f, 0.14f * d), 16.f);
        ren.drawRoundedRectOutline(pill, nxui::Color(1.f, 1.f, 1.f, 0.22f * d), 16.f, 1.f);
        const float pulse = 0.7f + 0.3f * std::sin(driftTime() * 3.f);
        const nxui::Color dot = m_core.config().cards.runGlowWhite ? nxui::Color(1.f, 1.f, 1.f, 1.f) : CardsChrome::kGreen;
        ren.drawCircle({pill.x + 17.f, pill.y + 16.f}, 5.f, dot.withAlpha(pulse * d), 20);
        m_chrome.textMid(ren, sf, tag, pill.x + 30.f, pill.y + 16.f, white);
        ren.setOpacity(was);
    }

    // Play time and recency, as "1h 35m    Played 54 minutes ago".
    std::string line;
    const std::uint64_t played = m_core.config().playtimeOf(id);
    if (entry.system) {
        line = i18n.tr("cards.system_tile", "Nintendo");
    } else if (entry.needsDownload) {
        line = entry.author;
    } else if (entry.isHomebrew && !suspended) {
        line = entry.author.empty() ? i18n.tr("cards.hb_kind", "Homebrew")
                                    : i18n.tr("cards.hb_by", "Homebrew by {author}");
        const auto at = line.find("{author}");
        if (at != std::string::npos)
            line.replace(at, 8, entry.author);
        if (m_hbState && !m_hbJob) {
            if (const auto* offer = hbupdate::pendingOffer(
                    *m_hbState, hbupdate::Installed{entry.homebrewPath, std::string(), entry.version})) {
                std::string up = i18n.tr("cards.hb_update_to", "Update to {version} (+)");
                const auto vp = up.find("{version}");
                if (vp != std::string::npos)
                    up.replace(vp, 9, offer->latest);
                line += "    " + up;
            }
        }
    } else if (suspended) {
        const std::string openNow = i18n.tr("cards.open_now_desc", "Paused");
        line = played > 0 ? switchu::menu::playtime::format(played) + "    " + openNow : openNow;
    } else if (played > 0) {
        line = switchu::menu::playtime::format(played);
    } else {
        line = i18n.tr("cards.not_played", "Not played yet");
    }
    // The part read later from the system (last played, version) joins with
    // the same slide and fade as the rest, timed from when it arrived, so it
    // never pops in on its own path.
    std::string extra;
    if (!entry.isHomebrew && m_details.titleId == id && m_details.lastPlayed && *m_details.lastPlayed > 0) {
        const std::string ago = lastPlayedText(*m_details.lastPlayed);
        if (!ago.empty())
            extra += "    " + ago;
    }
    const std::string versionTag = entry.isHomebrew ? entry.version
        : (m_details.titleId == id ? m_details.version : std::string());
    if (!versionTag.empty())
        extra += "    v" + versionTag;
    auto& lf0 = m_chrome.labelFont();
    const std::string base = m_chrome.fit(lf0, line, layout::kLogoMaxW + 120.f);
    m_chrome.textMid(ren, lf0, base, x0 + dx, layout::kInfoLineY, dim);
    if (!extra.empty()) {
        const bool late = !entry.isHomebrew && m_detailsAt > m_detailChangedAt;
        const float e = late ? std::min(1.f, (m_time - m_detailsAt) / 0.25f) : d;
        const float ex = 18.f * (1.f - e);
        const float bw = lf0.measure(base).x;
        const std::string tail = m_chrome.fit(lf0, extra, std::max(0.f, layout::kLogoMaxW + 120.f - bw));
        m_chrome.textMid(ren, lf0, tail, x0 + dx + bw + ex, layout::kInfoLineY,
                         nxui::Color(0.84f, 0.86f, 0.92f, std::min(d, e)));
    }

    // Play / Resume: a white pill with dark text.
    const nxui::Rect button = layout::kPlay;
    const float cy = layout::kBtnCy;
    const bool playFocus = m_panelZone && m_panelIndex == 0;
    const bool dotsFocus = m_panelZone && m_panelIndex == 1;
    // The button stays put while browsing (no fade on every focus change);
    // only its words change when the action does. (OmniLaunch-Mod)
    ren.drawRoundedRect(button, {1.f, 1.f, 1.f, playFocus ? 1.f : 0.88f}, button.height * 0.5f);
    if (playFocus) {
        const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
        ren.drawRoundedRectOutline(button.expanded(5.f), CardsChrome::accent(pulse), button.height * 0.5f + 5.f, 3.f);
    }
    const std::string label = suspended ? i18n.tr("cards.resume", "Resume")
        : entry.needsDownload ? i18n.tr("cards.download", "Download")
        : (entry.isHomebrew || entry.system) ? i18n.tr("cards.open", "Open")
                                              : i18n.tr("cards.play", "Play");
    auto& lf = m_chrome.labelFont();
    const float lw = lf.measure(label).x;
    const float cx = button.x + button.width * 0.5f;
    const nxui::Color ink{0.10f, 0.11f, 0.15f, 1.f};
    const float triX = cx - (lw + 24.f) * 0.5f;
    ren.drawTriangle({triX, cy - 8.f}, {triX, cy + 8.f}, {triX + 13.f, cy}, ink);
    m_chrome.textMid(ren, lf, label, triX + 24.f, cy, ink);
    {
        // "Options" (OmniLaunch-Mod): a glass pill that says what it opens,
        // with a small list icon (the game's + menu).
        const nxui::Rect ob = layout::kOptBtn;
        ren.drawRoundedRect(ob, {0.f, 0.f, 0.f, 0.30f}, ob.height * 0.5f);
        ren.drawRoundedRect(ob, {1.f, 1.f, 1.f, dotsFocus ? 0.26f : 0.12f}, ob.height * 0.5f);
        if (dotsFocus) {
            const float pulse = 0.8f + 0.2f * std::sin(m_time * 5.f);
            ren.drawRoundedRectOutline(ob.expanded(5.f), CardsChrome::accent(pulse), ob.height * 0.5f + 5.f, 3.f);
        }
        // Icon: three lines with a dot each (a menu of options).
        const float ix = ob.x + 30.f;
        for (int k = 0; k < 3; ++k) {
            const float ly = cy - 9.f + 9.f * static_cast<float>(k);
            ren.drawCircle({ix - 7.f, ly}, 2.4f, CardsChrome::kWhite, 12);
            ren.drawRoundedRect({ix - 2.f, ly - 1.5f, 14.f, 3.f}, CardsChrome::kWhite, 1.5f);
        }
        const std::string optLabel = i18n.tr("cards.options_btn", "Options");
        m_chrome.textMarquee(ren, lf, optLabel, ob.x + 52.f, cy, ob.width - 66.f, CardsChrome::kWhite);
    }
    m_chrome.glassCircle(ren, layout::kGearCx, cy, layout::kBtnD, m_panelZone && m_panelIndex == 2, "gear", 36.f, m_time);
    m_chrome.glassCircle(ren, layout::kPowerCx, cy, layout::kBtnD, m_panelZone && m_panelIndex == 3, "power", 34.f, m_time);
    m_closeHit = {};
    if (m_closeK > 0.f) {
        // Close (2.9): a red button like the others, with X on it; it grows out
        // of Power and goes back the same way. Short in the list view, where
        // the names begin at its right.
        const bool list = layout::isList(), focus = m_panelZone && m_panelIndex == 4;
        auto& f = list ? m_chrome.smallFont() : lf;
        const std::string word = i18n.tr("button.close", "Close");
        const std::string key = ui::glyph::button(nxui::Button::X);
        const nxui::Vec2 ks = m_fontIcons.measure(key);
        const float pad = list ? 12.f : 24.f, gap = list ? 7.f : 11.f;
        const float whole = std::min(list ? 112.f : 240.f, pad * 2.f + ks.x + gap + f.measure(word).x);
        const float e = m_closeK * m_closeK * (3.f - 2.f * m_closeK);
        const nxui::Rect b{layout::kCloseX - 16.f * (1.f - e), layout::kBtnTop, layout::kBtnD + (whole - layout::kBtnD) * e, layout::kBtnD};
        if (suspended)
            m_closeHit = {layout::kCloseX, b.y, whole, b.height};
        const float was = ren.opacity();
        ren.setOpacity(was * e);
        const float round = b.height * 0.5f;
        ren.drawRoundedRect(b, {0.f, 0.f, 0.f, 0.30f}, round);
        ren.drawRoundedRect(b, focus ? nxui::Color(0.93f, 0.27f, 0.30f, 1.f) : nxui::Color(0.80f, 0.20f, 0.24f, 0.88f), round);
        if (focus)
            ren.drawRoundedRectOutline(b.expanded(5.f), CardsChrome::accent(0.8f + 0.2f * std::sin(m_time * 5.f)), round + 5.f, 3.f);
        ren.pushClipRect(b);
        ren.drawText(key, {b.x + pad, cy - ks.y * 0.5f}, &m_fontIcons, CardsChrome::kWhite);
        m_chrome.textMarquee(ren, f, word, b.x + pad + ks.x + gap, cy, whole - pad * 1.5f - ks.x - gap, CardsChrome::kWhite);
        ren.popClipRect();
        ren.setOpacity(was);
    }
}

void CardsHomeActivity::activatePanelShortcut() {
    activatePanelPin(0);
}

} // namespace cards
