// The welcome (3.9): on a console that never had Prisma HOME it says hello, helps
// with the Wi-Fi, looks at what the console has, downloads what is not in the
// package (the emulators, the browser) and offers the Prisma panel. Each step is
// remembered: turned off halfway, it goes on where it was.
// Settings › System can open it as on somebody else's console (a rehearsal, see
// CardsTourSystem.cpp, where the downloads and the package are as well).
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsMotion.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

namespace {
const nxui::Rect kCard{116.f, 44.f, 1048.f, 632.f};
constexpr float kSide = 288.f;
const nxui::Rect kBody{kCard.x + kSide + 34.f, kCard.y + 34.f, kCard.width - kSide - 68.f, kCard.height - 130.f};
const nxui::Rect kMain{kCard.right() - 34.f - 280.f, kCard.bottom() - 76.f, 280.f, 50.f};
const nxui::Rect kOther{kMain.x - 16.f - 250.f, kMain.y, 250.f, 50.f};
constexpr float kLine = 25.f, kItemW = 314.f, kItemH = 58.f, kItemStep = 64.f, kItemsTop = 104.f;
const nxui::Color kGood{0.36f, 0.86f, 0.58f, 1.f}, kCare{1.f, 0.72f, 0.30f, 1.f};

nxui::Rect itemRect(int i) {
    return {kBody.x + static_cast<float>(i % 2) * (kItemW + 18.f), kBody.y + kItemsTop + static_cast<float>(i / 2) * kItemStep, kItemW, kItemH};
}
} // namespace

// Needed: this console never finished it nor had Prisma HOME before it existed.
bool CardsHomeActivity::tourNeeded() const {
    const auto& p = m_core.config().cards;
    return !p.tutorialDone && p.whatsNewSeen == 0;
}

void CardsHomeActivity::pumpTour() {
    auto& s = m_tour;
    if (s.open) {
        pollTour();
        return;
    }
    if (s.checked || m_time < 1.2f)
        return;
    if (!tourNeeded()) {
        s.checked = true;
        return;
    }
    if (leaveSplashActive() || m_lock.isLocked() || overlayActive() || m_launching || m_leaving || m_sheet.isOpen() || m_musicSheet.isOpen() ||
        m_newsSheet.isOpen() || m_powerOpen || m_dotsOpen || m_cardOptOpen || m_moving || m_switchFade >= 0.f)
        return;
    s.checked = true;
    s.rehearsal = tourRehearsal();
    s.open = true;
    s.in = 0.f;
    m_popupBackdropValid = false;
    m_waitRelease = true;
    goTour(std::clamp(m_core.config().cards.tourStep, 0, static_cast<int>(Tour::Ready)));
    m_audio.playSfx(Sfx::ModalShow);
    DebugLog::log("[tour] open at %d%s", s.step, s.rehearsal ? " (rehearsal)" : "");
}

void CardsHomeActivity::goTour(int step) {
    auto& s = m_tour;
    s.step = std::clamp(step, 0, static_cast<int>(Tour::Ready));
    s.at = m_time;
    s.focus = 0;
    if (s.step == Tour::Console) s.facts = tourFacts();
    if (s.step == Tour::Extras) {
        if (s.items.empty()) s.items = tourItems();
        s.focus = static_cast<int>(s.items.size()); // on the button
    }
    if (m_core.config().cards.tourStep != s.step) {
        m_core.config().cards.tourStep = s.step;
        saveConfig("tour step");
    }
}

void CardsHomeActivity::endTour() {
    auto& p = m_core.config().cards;
    m_tour.open = false;
    m_waitRelease = true;
    p.tutorialDone = true;
    p.tourStep = 0;
    // What came with this version is not news here.
    if (loadWhatsNew(std::string(kAssets) + "/notes/novedades.json")) p.whatsNewSeen = std::max(p.whatsNewSeen, m_whatsNew.id);
    m_whatsNew.checked = true;
    saveConfig("tour done");
    m_audio.playSfx(Sfx::ModalHide);
    DebugLog::log("[tour] done");
}

// The network as the tour sees it. In a rehearsal the first time there is none:
// that is what most will find.
bool CardsHomeActivity::tourOnline() const {
    return m_status.wifiBars >= 0 && (!m_tour.rehearsal || m_tour.wifiSeen);
}

int CardsHomeActivity::tourMegabytes() const {
    int mb = 0;
    for (const auto& i : m_tour.items)
        if (i.want && !i.have) mb += i.mb;
    return mb;
}

// The words of both buttons, for what they do now. An empty second: there is none.
std::pair<std::string, std::string> CardsHomeActivity::tourButtons() const {
    auto& t = nxui::I18n::instance();
    const auto& s = m_tour;
    const std::string next = t.tr("cards.tour_next", "Next");
    switch (s.step) {
    case Tour::Hello: return {t.tr("cards.tour_start", "Start"), t.tr("cards.tour_skip", "Skip it all")};
    case Tour::Internet:
        return tourOnline() ? std::pair{next, t.tr("cards.tour_other_net", "Change network")}
                            : std::pair{t.tr("cards.tour_choose_net", "Choose a network"), t.tr("cards.tour_later", "Later")};
    case Tour::Extras:
        if (s.busy) return {t.tr("button.cancel", "Cancel"), {}};
        if (tourMegabytes() == 0) return {next, {}};
        if (!tourOnline()) return {t.tr("cards.tour_go_net", "Connect first"), t.tr("cards.tour_later", "Later")};
        return {s.failed ? t.tr("cards.tour_retry", "Try again") : t.tr("cards.tour_download", "Download"), t.tr("cards.tour_later", "Later")};
    case Tour::Panel:
        if (s.panelOn) return {next, {}};
        return {t.tr("cards.ovl_go", "Turn on"), t.tr("cards.tour_not_now", "Not now")};
    case Tour::Ready:
        if (s.rehearsal) return {t.tr("cards.tour_mine", "Back to my Prisma"), t.tr("cards.tour_stay", "Keep looking")};
        if (s.restart) return {t.tr("cards.tour_restart", "Restart and begin"), t.tr("cards.tour_no_restart", "Without restarting")};
        return {t.tr("cards.tour_begin", "Begin"), {}};
    default: return {next, {}};
    }
}

void CardsHomeActivity::pressTour(bool main) {
    auto& s = m_tour;
    if (!main && tourButtons().second.empty())
        return;
    m_audio.playSfx(Sfx::Activate);
    switch (s.step) {
    case Tour::Hello:
        if (main) goTour(s.step + 1);
        else goTour(Tour::Ready);
        return;
    case Tour::Internet:
        if (main == tourOnline()) { goTour(s.step + 1); return; }
        s.wifiSeen = true;
        openWifi(false);
        return;
    case Tour::Extras:
        if (s.busy) { cancelTourDownloads(); return; }
        if (!main || tourMegabytes() == 0) { goTour(s.step + 1); return; }
        if (!tourOnline()) { goTour(Tour::Internet); return; }
        startTourDownloads();
        return;
    case Tour::Panel:
        if (main && !s.panelOn && !turnTourPanelOn()) return; // it says why
        goTour(s.step + 1);
        return;
    case Tour::Ready: {
        const bool mine = main && s.rehearsal, restart = main && s.restart && !s.rehearsal;
        endTour();
        if (mine) endRehearsal();
        else if (restart) startPowerOut(true, [this]() { m_core.launcher().reboot(); });
        return;
    }
    default: goTour(s.step + 1);
    }
}

void CardsHomeActivity::handleTourInput(nxui::Input& in) {
    using B = nxui::Button;
    auto& s = m_tour;
    if (m_waitRelease) {
        if (!home::anyInputHeld(in) && !in.isTouching())
            m_waitRelease = false;
        return;
    }
    if (m_time - s.at < 0.3f)
        return;
    const int n = s.step == Tour::Extras ? static_cast<int>(s.items.size()) : 0;
    const auto toggle = [&](int i) {
        auto& item = s.items[static_cast<std::size_t>(i)];
        if (item.have || s.busy) return;
        item.want = !item.want;
        s.failed = false;
        m_audio.playSfx(item.want ? Sfx::Activate : Sfx::ToggleOff);
    };
    if (in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        for (int i = 0; i < n; ++i)
            if (itemRect(i).contains(x, y)) { s.focus = i; toggle(i); return; }
        if (kMain.expanded(8.f).contains(x, y)) pressTour(true);
        else if (kOther.expanded(8.f).contains(x, y)) pressTour(false);
        return;
    }
    if (in.isTouching())
        return;
    if (in.isDown(B::A)) {
        if (s.focus < n) toggle(s.focus);
        else pressTour(true);
        return;
    }
    if (in.isDown(B::Plus)) { pressTour(true); return; }
    if (in.isDown(B::X)) { pressTour(false); return; }
    if (in.isDown(B::B)) {
        if (s.busy) { pressTour(true); return; }
        if (s.step > 0) { m_audio.playSfx(Sfx::ModalHide); goTour(s.step - 1); }
        return;
    }
    if (n > 0) {
        const bool up = in.isStep(B::DUp) || in.isStep(B::LStickU), down = in.isStep(B::DDown) || in.isStep(B::LStickD);
        const bool side = in.isStep(B::DLeft) || in.isStep(B::DRight) || in.isStep(B::LStickL) || in.isStep(B::LStickR);
        int f = s.focus;
        if (up) f = f >= n ? n - 1 : f - 2 >= 0 ? f - 2 : f;
        if (down) f = f >= n ? n : f + 2 < n ? f + 2 : n;
        if (side && f < n) f = (f ^ 1) < n ? f ^ 1 : f;
        if (f != s.focus) { s.focus = f; m_audio.playSfx(Sfx::Navigate); }
    }
}

void CardsHomeActivity::drawTour(nxui::Renderer& ren) {
    auto& s = m_tour;
    const float a = motion::step(s.in, s.open && !wifiOpen());
    if (a <= 0.f)
        return;
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const float dy = motion::rise(s.in, 26.f), age = m_time - s.at, breathe = 0.5f + 0.5f * std::sin(m_time * 1.4f);
    const auto white = [a](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    nxui::Rect card = kCard;
    card.y += dy;
    drawGlassCard(ren, card, 32.f, a);

    // On the left, where it goes.
    const nxui::Rect side{card.x + 10.f, card.y + 10.f, kSide - 10.f, card.height - 20.f};
    ren.drawRoundedRect(side, CardsChrome::accent(0.16f * a), 24.f);
    const float cx = side.x + side.width * 0.5f;
    for (int i = 0; i < 3; ++i)
        ren.drawCircle({cx, card.y + 96.f}, 46.f + 13.f * static_cast<float>(i) + 4.f * breathe, CardsChrome::accent((0.13f - 0.035f * static_cast<float>(i)) * a), 48);
    m_chrome.icon(ren, "prisma", cx, card.y + 96.f, 66.f, white(1.f));
    m_chrome.textMid(ren, lf, "Prisma HOME", cx - lf.measure("Prisma HOME").x * 0.5f, card.y + 186.f, white(1.f));
    static const char* const kSteps[][3] = {{"cards.tour_s_hello", "Welcome", "heart_fill"}, {"cards.tour_s_net", "Internet", "wifi"},
                                            {"cards.tour_s_console", "Your console", "gear"}, {"cards.tour_s_extras", "Emulators and more", "download"},
                                            {"cards.tour_s_panel", "Prisma panel", "grid"}, {"cards.tour_s_ready", "All set", "play"}};
    for (int i = 0; i <= Tour::Ready; ++i) {
        const float y = card.y + 246.f + 52.f * static_cast<float>(i);
        const bool now = i == s.step, past = i < s.step;
        if (now) ren.drawRoundedRect({side.x + 14.f, y - 21.f, side.width - 28.f, 42.f}, CardsChrome::accent(0.42f * a), 21.f);
        m_chrome.icon(ren, kSteps[i][2], side.x + 40.f, y, 20.f, past ? kGood.withAlpha(a) : white(now ? 1.f : 0.45f));
        m_chrome.textMid(ren, sf, m_chrome.fit(sf, t.tr(kSteps[i][0], kSteps[i][1]), side.width - 86.f), side.x + 64.f, y, white(now ? 1.f : past ? 0.8f : 0.5f));
    }
    if (s.rehearsal) {
        const std::string word = t.tr("cards.tour_rehearsal", "Just a trial");
        const float w = sf.measure(word).x + 32.f;
        ren.drawRoundedRect({cx - w * 0.5f, card.bottom() - 52.f, w, 30.f}, kCare.withAlpha(0.26f * a), 15.f);
        m_chrome.textMid(ren, sf, word, cx - w * 0.5f + 16.f, card.bottom() - 37.f, white(1.f));
    }

    // On the right, the step; it comes in from the side.
    const float k = std::clamp(age / 0.3f, 0.f, 1.f), in = k * k * (3.f - 2.f * k) * a, x = kBody.x + 26.f * (1.f - k) * (1.f - k);
    const auto ink = [in](float v) { return CardsChrome::kWhite.withAlpha(v * in); };
    float y = kBody.y + dy + 14.f;
    const auto title = [&](const std::string& text) { m_chrome.textMid(ren, tf, m_chrome.fit(tf, text, kBody.width), x, y, ink(1.f)); y += 40.f; };
    const auto words = [&](const std::string& text, int lines) {
        for (const auto& l : m_chrome.wrap(sf, text, kBody.width, lines)) { m_chrome.textMid(ren, sf, l, x, y, ink(0.72f)); y += kLine; }
    };
    const auto row = [&](const char* icon, const nxui::Color& c, const std::string& head, const std::string& text) {
        ren.drawCircle({x + 24.f, y + 22.f}, 23.f, c.withAlpha(0.20f * in), 36);
        m_chrome.icon(ren, icon, x + 24.f, y + 22.f, 23.f, ink(1.f));
        m_chrome.textMid(ren, lf, m_chrome.fit(lf, head, kBody.width - 66.f), x + 62.f, y + 10.f, ink(1.f));
        float ty = y + 36.f;
        for (const auto& l : m_chrome.wrap(sf, text, kBody.width - 66.f, 2)) { m_chrome.textMid(ren, sf, l, x + 62.f, ty, ink(0.68f)); ty += 23.f; }
        y = std::max(y + 66.f, ty + 6.f);
    };
    const nxui::Color blue = CardsChrome::accent(1.f);
    switch (s.step) {
    case Tour::Hello:
        title(t.tr("cards.tour_hello", "Welcome to Prisma HOME"));
        words(t.tr("cards.tour_hello_d", "A new HOME for your console. In a couple of minutes it is ready to use."), 3);
        y += 22.f;
        row("pad", blue, t.tr("cards.tour_h1", "All your games together"), t.tr("cards.tour_h1_d", "Those of Switch, the classic ones and your homebrew, each in its tab."));
        row("music", blue, t.tr("cards.tour_h2", "Music, TV and gallery"), t.tr("cards.tour_h2_d", "With your own songs and pictures."));
        row("wifi", blue, t.tr("cards.tour_h3", "Files without cables"), t.tr("cards.tour_h3_d", "Send games and pictures from your phone or PC with LocalSend."));
        break;
    case Tour::Internet: {
        const bool on = tourOnline(), looking = m_status.wifiBars == -2;
        title(on ? t.tr("cards.tour_net_on", "You are connected") : t.tr("cards.tour_net", "Connect to the Internet"));
        words(on ? t.tr("cards.tour_net_on_d", "Prisma can now bring covers, updates and whatever is missing.")
                 : t.tr("cards.tour_net_d", "It is needed to download the emulators, the covers and the updates. You can also do it later, in Settings."), 3);
        const nxui::Vec2 mid{x + kBody.width * 0.5f, kBody.y + dy + 290.f};
        const nxui::Color c = on ? kGood : blue;
        for (int i = 0; i < 3; ++i) {
            const float p = std::fmod(m_time * 0.4f + static_cast<float>(i) / 3.f, 1.f);
            ren.drawCircle(mid, 56.f + 64.f * p, c.withAlpha((on ? 0.05f : 0.16f) * (1.f - p) * in), 56);
        }
        ren.drawCircle(mid, 60.f, c.withAlpha(0.24f * in), 56);
        m_chrome.icon(ren, on ? "wifi" : "wifi_off", mid.x, mid.y, 62.f, ink(1.f));
        if (looking && !on) {
            const std::string w = t.tr("cards.tour_looking", "Looking at the connection...");
            m_chrome.textMid(ren, sf, w, mid.x - sf.measure(w).x * 0.5f, mid.y + 120.f, ink(0.6f));
        }
        break;
    }
    case Tour::Console:
        title(t.tr("cards.tour_console", "This is your console"));
        words(t.tr("cards.tour_console_d", "Prisma looked at what it needs. What is in orange is not required, or can wait."), 2);
        y += 14.f;
        for (const auto& f : s.facts)
            row(f.icon.c_str(), f.good ? kGood : kCare, f.title, f.text);
        break;
    case Tour::Extras: {
        title(t.tr("cards.tour_extras", "What do you want to use?"));
        words(t.tr("cards.tour_extras_d", "Choose what to download. The games are yours to add. Nintendo DS and Live TV are already included."), 2);
        for (int i = 0; i < static_cast<int>(s.items.size()); ++i) {
            const auto& item = s.items[static_cast<std::size_t>(i)];
            nxui::Rect r = itemRect(i);
            r.x += x - kBody.x;
            r.y += dy;
            const bool focused = s.focus == i && !s.busy, on = item.have || item.want;
            ren.drawRoundedRect(r, on ? CardsChrome::accent((item.have ? 0.16f : 0.30f) * in) : ink(0.07f), 16.f);
            if (focused) ren.drawRoundedRectOutline(r.expanded(3.f), ink(0.6f + 0.35f * breathe), 19.f, 2.5f);
            // Those of the consoles have each its shape: inside the same room.
            float tall = 28.f;
            if (const nxui::Texture* pic = m_chrome.picture(item.icon.c_str()); pic && pic->width() > 0)
                tall = std::min(30.f, 44.f * static_cast<float>(pic->height()) / static_cast<float>(pic->width()));
            m_chrome.iconWide(ren, item.icon.c_str(), r.x + 32.f, r.y + r.height * 0.5f, tall, ink(on ? 1.f : 0.55f));
            m_chrome.textMid(ren, sf, m_chrome.fit(sf, item.name, r.width - 120.f), r.x + 64.f, r.y + 20.f, ink(on ? 1.f : 0.7f));
            const bool now = s.busy && i == s.current;
            const std::string under = item.have  ? t.tr("cards.tour_have", "Ready")
                                      : now      ? t.tr("cards.fetch_downloading", "Downloading...")
                                      : item.bad ? t.tr("cards.tour_bad", "It could not be downloaded")
                                                 : "~" + std::to_string(item.mb) + " MB";
            m_chrome.textMid(ren, sf, m_chrome.fit(sf, under, r.width - 120.f), r.x + 64.f, r.y + 41.f, (item.bad && !now ? kCare : item.have ? kGood : CardsChrome::kWhite).withAlpha(0.75f * in));
            const nxui::Vec2 dot{r.right() - 30.f, r.y + r.height * 0.5f};
            if (item.have) {
                ren.drawCircle(dot, 13.f, kGood.withAlpha(0.26f * in), 32);
                ren.drawLine({dot.x - 6.f, dot.y}, {dot.x - 1.5f, dot.y + 5.f}, kGood.withAlpha(in), 3.f);
                ren.drawLine({dot.x - 1.5f, dot.y + 5.f}, {dot.x + 6.5f, dot.y - 5.f}, kGood.withAlpha(in), 3.f);
            } else {
                ren.drawCircle(dot, 13.f, ink(0.22f), 32);
                ren.drawCircle(dot, item.want ? 9.f : 10.5f, item.want ? CardsChrome::kWhite.withAlpha(in) : nxui::Color{0.08f, 0.09f, 0.14f, 0.8f * in}, 32);
            }
            if (now) {
                const nxui::Rect bar{r.x + 14.f, r.bottom() - 6.f, r.width - 28.f, 4.f};
                ren.drawRoundedRect(bar, ink(0.16f), 2.f);
                ren.drawRoundedRect({bar.x, bar.y, std::max(4.f, bar.width * std::clamp(s.fraction, 0.f, 1.f)), 4.f}, ink(0.95f), 2.f);
            }
        }
        const int mb = tourMegabytes();
        std::string foot = s.busy && s.count > 0 ? t.tr("cards.tour_of", "Downloading") + " " + std::to_string(std::min(s.done + 1, s.count)) + " / " + std::to_string(s.count)
                           : mb > 0              ? t.tr("cards.tour_total", "To download") + ": ~" + std::to_string(mb) + " MB"
                                                 : t.tr("cards.tour_nothing", "Nothing left to download");
        m_chrome.textMid(ren, sf, foot, x, kBody.bottom() + dy - 12.f, ink(0.8f));
        break;
    }
    case Tour::Panel:
        title(t.tr("cards.tour_panel", "The Prisma panel"));
        words(s.panelOn ? t.tr("cards.tour_panel_on", "It is already on.")
                        : t.tr("cards.tour_panel_d", "It replaces Nintendo's volume bar, power menu and quick panel, also inside games. It needs a restart, at the end."), 4);
        y += 20.f;
        row("speaker", blue, t.tr("cards.tour_p1", "Quick panel"), t.tr("cards.tour_p1_d", "With the HOME button, without leaving the game."));
        row("power", blue, t.tr("cards.tour_p2", "Volume and power"), t.tr("cards.tour_p2_d", "The volume bar and the menu to restart or turn off."));
        row("gear", blue, t.tr("cards.tour_p3", "You can change your mind"), t.tr("cards.tour_p3_d", "It is in Settings, System, Prisma menus."));
        break;
    default:
        title(t.tr("cards.tour_ready", "Everything is ready"));
        words(s.rehearsal ? t.tr("cards.tour_ready_trial", "This is how it ends for them. Go back to your own, or keep looking: restarting the console also brings yours back.")
                          : t.tr("cards.tour_ready_d", "These are the buttons you will use the most."), 3);
        y += 18.f;
        row("arrows", blue, "ZL / ZR", t.tr("cards.tour_k1", "Change tab: games, homebrew, consoles, media."));
        row("dots", blue, "+", t.tr("cards.tour_k2", "Options of the chosen game: cover, name, move it."));
        row("music", blue, "L + R", t.tr("cards.tour_k3", "The music player, from anywhere."));
        row("gear", blue, t.tr("sidebar.settings", "Settings"), t.tr("cards.tour_k4", "Up, among the icons at the top."));
        break;
    }

    // Both buttons.
    const auto pair = tourButtons();
    const auto button = [&](const nxui::Rect& at, const std::string& word, nxui::Button glyphOf, bool main) {
        nxui::Rect r = at;
        r.y += dy;
        const bool focused = main && (s.step != Tour::Extras || s.focus >= static_cast<int>(s.items.size()) || s.busy);
        ren.drawRoundedRect(r, main ? CardsChrome::accent((focused ? 0.92f : 0.5f) * a) : white(0.12f), r.height * 0.5f);
        if (focused) ren.drawRoundedRectOutline(r.expanded(4.f), white(0.55f + 0.35f * breathe), r.height * 0.5f + 4.f, 2.5f);
        const std::string glyph = ui::glyph::button(glyphOf), text = m_chrome.fit(lf, word, r.width - 70.f);
        const nxui::Vec2 gm = m_fontIcons.measure(glyph);
        const float gx = r.x + (r.width - gm.x - 10.f - lf.measure(text).x) * 0.5f, gy = r.y + r.height * 0.5f;
        ren.drawText(glyph, {gx, gy - gm.y * 0.5f}, &m_fontIcons, white(1.f));
        m_chrome.textMid(ren, lf, text, gx + gm.x + 10.f, gy, white(1.f));
    };
    button(kMain, pair.first, s.step == Tour::Extras && s.focus < static_cast<int>(s.items.size()) ? nxui::Button::Plus : nxui::Button::A, true);
    if (!pair.second.empty()) button(kOther, pair.second, nxui::Button::X, false);
    if (s.step > 0 && !s.busy) {
        const std::string glyph = ui::glyph::button(nxui::Button::B);
        const nxui::Vec2 gm = m_fontIcons.measure(glyph);
        const float gy = kMain.y + dy + kMain.height * 0.5f;
        ren.drawText(glyph, {kBody.x, gy - gm.y * 0.5f}, &m_fontIcons, white(0.7f));
        m_chrome.textMid(ren, sf, t.tr("cards.tour_back", "Back"), kBody.x + gm.x + 8.f, gy, white(0.7f));
    }
}

} // namespace cards
