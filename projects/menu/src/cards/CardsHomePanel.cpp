// CardsHomeActivity, what is under the cards: the logo, a line about it, Play and
// Options. The rest of that row is CardsDock.cpp.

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

void CardsHomeActivity::activatePanelSlot(int index) {
    const int place = index - 2, pins = pinCount();
    if (place < 0)
        return;
    if (place >= pins + 2) {
#ifdef SWITCHU_MENU
        if (canCloseChosen()) confirmCloseSuspended();
#endif
    } else if (const int pin = pinAtPlace(place); pin >= 0) {
        activateDock(pin);
    } else if (place == m_core.config().cards.dockPair) {
        openSettingsSheet();
    } else {
        m_topIndex = static_cast<int>(TopButton::Power);
        openPowerMenu();
    }
}

bool CardsHomeActivity::canCloseChosen() const {
#ifdef SWITCHU_MENU
    return m_selected >= 0 && m_selected < m_catalog.count() && isRunningCard(m_catalog.at(m_selected).app.titleId);
#else
    return false;
#endif
}

// Icon file of a System page tile (and the other built-in tiles).
const char* CardsHomeActivity::systemTileIcon(std::uint64_t id) {
    using T = pages::SystemTile;
    switch (pages::systemTileOf(id)) {
    case T::Album: return "album.png";
    case T::Controllers: return "controller.png";
    case T::MiiEditor: return "mii_editor.png";
    case T::Internet: return "network.png";
    case T::Users: return "users.png";
    case T::QuickSettings: return "settings.png"; // retired: a shortcut kept from before opens Settings
    case T::Activity: return "activity.png";
    case T::Receive: return "receive.png";
    case T::Guide: return "guide.png";
    case T::Music: return "music_player.png";
    case T::Updates: return "updates.png";
    case T::LiveTv: return "tv.png";
    default: return nullptr;
    }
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
        drawDock(ren);
        drawDockLift(ren);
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
        // "Now playing" pill, right under its icon (3.1); in the list, whose
        // icons are on the other side, above the logo.
        const float was = ren.opacity();
        ren.setOpacity(was * m_closeK);
        auto& sf = m_chrome.smallFont();
        const std::string tag = i18n.tr("cards.now_playing", "Now playing");
        const float tw = sf.measure(tag).x;
        // A light glass capsule: noticeable, but quieter than the art.
        const nxui::Rect pill{x0 + dx, layout::nowPlayingTop(), tw + 46.f, 32.f};
        ren.drawRoundedRect(pill, nxui::Color(1.f, 1.f, 1.f, 0.14f * d), 16.f);
        ren.drawRoundedRectOutline(pill, nxui::Color(1.f, 1.f, 1.f, 0.22f * d), 16.f, 1.f);
        const float pulse = 0.7f + 0.3f * std::sin(driftTime() * 3.f);
        const nxui::Color dot = CardsChrome::kGreen;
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
    } else if (entry.isVita && !suspended) {
        line = entry.vita.installed ? std::string("PS Vita") : i18n.tr("cards.vita_waiting", "PS Vita  \u00B7  Not installed");
        if (!entry.vita.installed && entry.vita.bytes > 0)
            line += "  \u00B7  " + vita::sizeText(entry.vita.bytes);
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
        : entry.isVita && !entry.vita.installed ? i18n.tr("cards.vita_install", "Install")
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
    drawDock(ren);
    m_closeHit = {};
    if (m_closeK > 0.f) {
        // Close (2.9): a red button like the others, with X on it; it grows out
        // of the last one and goes back the same way. Short in the list view, where
        // the names begin at its right.
        const bool list = layout::isList(), focus = m_panelZone && m_panelIndex == 4 + pinCount();
        auto& f = list ? m_chrome.smallFont() : lf;
        const std::string word = i18n.tr("button.close", "Close");
        const std::string key = ui::glyph::button(nxui::Button::X);
        const nxui::Vec2 ks = m_fontIcons.measure(key);
        const float pad = list ? 12.f : 24.f, gap = list ? 7.f : 11.f;
        const float whole = std::min(list ? 112.f : 240.f, pad * 2.f + ks.x + gap + f.measure(word).x);
        const float e = m_closeK * m_closeK * (3.f - 2.f * m_closeK);
        const nxui::Rect b{dockCloseX() - 16.f * (1.f - e), layout::kBtnTop, layout::kBtnD + (whole - layout::kBtnD) * e, layout::kBtnD};
        if (suspended)
            m_closeHit = {layout::closeX(pinCount()), b.y, whole, b.height};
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
    drawDockLift(ren);
}

} // namespace cards
