// The cards of the first time (4.1): when somebody new meets something of
// Prisma HOME, a small card says in a sentence what it can do, once. "Learn
// more" opens that topic of the Guide. Only for who has done the welcome with
// 4.1 or later (cards.tips), one at a time, and never over something else.
// What has happened is looked at here (tipNow), so nothing else has to know.
#include "cards/CardsDrawings.hpp"
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsMotion.hpp"
#include "cards/CardsPages.hpp"
#include "cards/RetroSystems.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

namespace {
struct Tip {
    drawings::Scene scene;
    const char *title, *title0, *text, *text0;
    const char* topic; // of the Guide, and its page
    int page = 0;
};
// In the order of CardsHomeActivity::TipKind: the place is its bit in cards.tips.
constexpr Tip kTips[] = {
    {drawings::Scene::Cart, "cards.tip_cart", "Game card inserted", "cards.tip_cart_d", "Press + on the game to install it and play without the card.", "carts"},
    {drawings::Scene::Drive, "cards.tip_drive", "External drive ready", "cards.tip_drive_d", "Press + on a game to move it to the drive.", "drive"},
    {drawings::Scene::Phone, "cards.tip_receive", "Receive is on", "cards.tip_receive_d", "Send files from LocalSend or from another Switch with Prisma HOME.", "localsend"},
    {drawings::Scene::Ds, "cards.tip_ds", "Nintendo DS", "cards.tip_ds_d", "Inside the game, ZL + ZR opens the menu and the Second screen.", "ds"},
    {drawings::Scene::Tv, "cards.tip_tv", "Live TV", "cards.tip_tv_d", "While watching, B opens the channel guide.", "tv"},
    {drawings::Scene::Music, "cards.tip_music", "Your music, always at hand", "cards.tip_music_d", "L + R opens the player from any screen of the menu.", "look", 4},
    {drawings::Scene::Gallery, "cards.tip_gallery", "Share captures", "cards.tip_gallery_d", "Select several and send them together to your phone.", "localsend", 2},
    {drawings::Scene::Classic, "cards.tip_classic", "Play with friends", "cards.tip_classic_d", "Press + on a game to create a room online or on the same Wi-Fi.", "online"},
    {drawings::Scene::Classic, "cards.tip_disc", "GameCube, Wii and Wii U", "cards.tip_disc_d", "Inside the game, + and - together open its settings. Held, they close it.", "roms", 3},
    {drawings::Scene::Classic, "cards.tip_3ds", "Nintendo 3DS", "cards.tip_3ds_d", "The first time, each game takes up to a minute. Inside, + and - together open its menu.", "roms", 5}};
constexpr int kNds = 19;                          // its page (RetroSystems.cpp)
constexpr float kSettle = 0.9f, kApart = 12.f;    // seconds: how long it has to stay, and between two cards
// In the middle of the screen, and only one of its two buttons takes it away (4.4).
const nxui::Rect kCard{220.f, 210.f, 840.f, 300.f};
const nxui::Rect kGo{kCard.right() - 34.f - 206.f, kCard.bottom() - 84.f, 206.f, 52.f};
const nxui::Rect kMore{kGo.x - 16.f - 196.f, kGo.y, 196.f, 52.f};
} // namespace

// What is in front of the person now that has a card not seen yet; -1, nothing.
int CardsHomeActivity::tipNow() {
    static_assert(std::size(kTips) == kTipCount);
    const int seen = m_core.config().cards.tips;
    const auto fresh = [seen](TipKind k) { return (seen & (1 << k)) == 0; };
    if (m_musicSheet.isOpen())
        return fresh(TipMusic) ? TipMusic : -1;
    if (m_shareOpen)
        return m_shareAlbumMode && m_sharePreview < 0 && !m_shots.empty() && fresh(TipGallery) ? TipGallery : -1;
    const bool receiving = m_core.config().receiveInBackground;
    if (!m_tip.knowsReceive) {
        m_tip.knowsReceive = true;
        m_tip.receiving = receiving; // already on: nobody has just turned it on
    }
    if (!receiving) m_tip.receiving = false;
    else if (!m_tip.receiving && fresh(TipReceive)) return TipReceive;
    if (fresh(TipCart))
        for (int i = 0; i < m_catalog.count(); ++i)
            if (m_catalog.at(i).app.isGameCardInserted()) return TipCart;
#ifdef SWITCHU_MENU
    if (fresh(TipDrive)) { // a worker asks, now and then, and only until it is seen
        if (m_time - m_tip.driveAsked > 6.f) {
            m_tip.driveAsked = m_time;
            refreshSettingsFacts();
        }
        pollSettingsFacts();
        if (m_factsKnown && (m_facts.drive.count > 0 || m_facts.drive.needsFormat)) return TipDrive;
    }
#endif
    if (m_topZone || m_panelZone || m_selected < 0 || m_selected >= m_catalog.count())
        return -1;
    const CardEntry& card = m_catalog.at(m_selected);
    if (card.app.titleId == pages::systemId(pages::SystemTile::LiveTv))
        return fresh(TipTv) ? TipTv : -1;
    if (!card.isRom)
        return -1;
    if (card.romPage == kNds)
        return fresh(TipDs) ? TipDs : -1;
    if (retro::isDiscPage(card.romPage))
        return fresh(TipDisc) ? TipDisc : -1;
    if (card.romPage == retro::k3dsPage)
        return fresh(Tip3ds) ? Tip3ds : -1;
#ifdef SWITCHU_MENU
    if (fresh(TipClassic)) {
        if (m_tip.asked != card.app.titleId) { // it looks at the card: once for each game
            m_tip.asked = card.app.titleId;
            m_tip.online = !onlineCore(card).empty();
        }
        if (m_tip.online) return TipClassic;
    }
#endif
    return -1;
}

void CardsHomeActivity::pumpTips() {
    auto& s = m_tip;
    auto& prefs = m_core.config().cards;
    if (prefs.tips < 0 || prefs.tips == (1 << kTipCount) - 1 || s.open)
        return;
    if (m_time - s.closedAt < kApart || leaveSplashActive() || m_lock.isLocked() || overlayActive() || m_launching || m_leaving || m_sheet.isOpen() ||
        m_newsSheet.isOpen() || m_mini || m_powerOpen || m_dotsOpen || m_cardOptOpen || m_tutorialCard > 0 || m_moving || dockHeld() || m_framing || m_catalog.loading() ||
        m_musicIdle || m_switchFade >= 0.f || !m_whatsNew.checked) {
        s.kind = -1;
        return;
    }
    if (m_time - s.lookedAt < 0.25f)
        return;
    s.lookedAt = m_time;
    const int now = tipNow();
    if (now != s.kind) {
        s.kind = now;
        s.since = m_time;
        return;
    }
    if (now < 0 || m_time - s.since < kSettle)
        return;
    prefs.tips |= 1 << now; // shown: not again, whatever happens next
    saveConfig("first time card");
    s.open = true;
    s.shown = now;
    s.bad = now == TipDrive && m_facts.drive.count == 0;
    s.at = m_time;
    s.focus = 0;
    if (now == TipReceive) s.receiving = true;
    m_waitRelease = true;
    m_popupBackdropValid = false;
    m_audio.playSfx(Sfx::ModalShow);
    DebugLog::log("[tip] %s", kTips[now].topic);
}

void CardsHomeActivity::closeTip(bool more) {
    auto& s = m_tip;
    if (!s.open)
        return;
    s.open = false;
    s.kind = -1;
    s.closedAt = m_time;
    m_waitRelease = true;
    if (more) openGuide(kTips[s.shown].topic, kTips[s.shown].page);
    else m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::handleTipInput(nxui::Input& in) {
    using B = nxui::Button;
    auto& s = m_tip;
    if (m_waitRelease) {
        if (!home::anyInputHeld(in) && !in.isTouching())
            m_waitRelease = false;
        return;
    }
    if (m_time - s.at < 0.45f)
        return; // it came up on its own: not closed by accident
    if (in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        if (kMore.expanded(6.f).contains(x, y)) closeTip(true);
        else if (kGo.expanded(6.f).contains(x, y)) closeTip(false);
        return;
    }
    if (in.isDown(B::A)) { closeTip(s.focus == 1); return; }
    const bool left = in.isStep(B::DLeft) || in.isStep(B::LStickL), right = in.isStep(B::DRight) || in.isStep(B::LStickR);
    if (const int to = left ? 1 : right ? 0 : s.focus; to != s.focus) {
        s.focus = to;
        m_audio.playSfx(Sfx::Navigate);
    }
}

void CardsHomeActivity::drawTip(nxui::Renderer& ren) {
    auto& s = m_tip;
    const float a = motion::step(s.in, s.open);
    if (a <= 0.f)
        return;
    auto& t = nxui::I18n::instance();
    auto& bf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    const Tip& tip = kTips[s.shown];
    const auto white = [a](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.45f * a}); // the menu waits behind it
    nxui::Rect card = kCard;
    card.y += motion::rise(s.in, 60.f);
    drawGlassCard(ren, card, 34.f, a);
    drawings::draw({ren, m_chrome, m_time - s.at, a}, tip.scene, card.x + 166.f, card.y + card.height * 0.5f, 0.78f);
    const float x = card.x + 332.f, room = card.right() - 34.f - x;
    const std::string title = s.bad ? t.tr("cards.tip_drive_bad", "External drive not compatible") : t.tr(tip.title, tip.title0);
    m_chrome.textMid(ren, bf, m_chrome.fit(bf, title, room), x, card.y + 58.f, white(1.f));
    float y = card.y + 104.f;
    for (const auto& l : m_chrome.wrap(lf, s.bad ? t.tr("cards.tip_drive_bad_d", "Format it as exFAT in Settings › Storage.") : t.tr(tip.text, tip.text0), room, 3)) {
        m_chrome.textMid(ren, lf, l, x, y, white(0.78f));
        y += 32.f;
    }
    const float glow = 0.5f + 0.5f * std::sin(m_time * 3.f), dy = card.y - kCard.y;
    const auto button = [&](nxui::Rect r, const std::string& word, bool focus) {
        r.y += dy;
        ren.drawRoundedRect(r, white(focus ? 0.96f : 0.14f), r.height * 0.5f);
        if (focus) ren.drawRoundedRectOutline(r.expanded(4.f), white(0.35f + 0.35f * glow), r.height * 0.5f + 4.f, 2.f);
        const std::string text = m_chrome.fit(lf, word, r.width - 28.f);
        m_chrome.textMid(ren, lf, text, r.x + (r.width - lf.measure(text).x) * 0.5f, r.y + r.height * 0.5f, focus ? nxui::Color{0.09f, 0.11f, 0.17f, a} : white(1.f));
    };
    button(kMore, t.tr("cards.card_more", "Learn more"), s.focus == 1);
    button(kGo, t.tr("cards.card_ok", "Got it"), s.focus == 0);
}

} // namespace cards
