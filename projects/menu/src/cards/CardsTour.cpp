// The welcome (4.0): a short tour on the whole screen, one idea at a time, on a
// console that never had Prisma HOME. At the end the HOME comes together by
// itself (the "build": its parts come to their place, one after another).
// Here is what happens; how it looks is in CardsTourScenes.cpp and what it does
// to the console (the check, the package) in CardsTourSystem.cpp.
// Each step is remembered: turned off halfway, it goes on where it was.
// Settings › System can open it as on somebody else's console (a rehearsal).
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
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
// The build, in seconds from its beginning.
constexpr float kBarAt = 0.35f, kTabsAt = 0.70f, kTabStep = 0.07f, kCardsAt = 1.20f, kCardStep = 0.11f, kCardFall = 0.36f;
constexpr int kCardsMost = 9;
// Turning on (5.7): bigger, one after the other, from where they come to where they stay.
constexpr float kBootCardsAt = 0.55f, kBootStep = 0.085f, kBootFall = 0.62f;
float smooth(float t) { t = std::clamp(t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }
} // namespace

// Needed: this console never finished it nor had Prisma HOME before it existed.
bool CardsHomeActivity::tourNeeded() const {
    const auto& p = m_core.config().cards;
    return !p.tutorialDone && p.whatsNewSeen == 0;
}

// The HOME is not seen: the tour is on it, or about to be, or it has not begun
// to come together.
bool CardsHomeActivity::tourCovers() const {
    return m_tour.open || m_tour.intro || m_tour.buildWait || (!m_tour.checked && (tourNeeded() || m_core.config().cards.tourBuild));
}
bool CardsHomeActivity::tourBuilding() const { return m_tour.intro || m_tour.buildWait || m_tour.buildAt >= 0.f; }

void CardsHomeActivity::pumpTour() {
    auto& s = m_tour;
    pumpStartWave();
    if (s.intro) {
        pumpIntro();
        return;
    }
    if (tourBuilding()) {
        pumpBuild();
        return;
    }
    if (s.open) {
        pumpLesson();
        return;
    }
    if (s.checked)
        return;
    auto& p = m_core.config().cards;
    if (!tourNeeded()) {
        s.checked = true;
        if (p.tourBuild) { // it ended in a restart: the HOME comes together now
            p.tourBuild = false;
            saveConfig("tour build");
            s.buildWait = true;
            s.buildFrom = m_time;
        }
        return;
    }
    if (m_time < 0.3f || leaveSplashActive() || m_lock.isLocked() || overlayActive() || m_launching || m_leaving || m_sheet.isOpen() ||
        m_musicSheet.isOpen() || m_newsSheet.isOpen() || m_powerOpen || m_dotsOpen || m_cardOptOpen || m_moving || m_switchFade >= 0.f)
        return;
    s.checked = true;
    s.rehearsal = tourRehearsal();
    s.open = true;
    s.in = 0.f;
    m_popupBackdropValid = false;
    m_waitRelease = true;
    ensureClockFont();
    const int step = std::clamp(p.tourStep, 0, static_cast<int>(Tour::Ready));
    if (step != Tour::Hello) planTour();
    goTour(step, 1);
    if (step == Tour::Hello) s.at = m_time; // from the black
    DebugLog::log("[tour] open at %d%s", s.step, s.rehearsal ? " (rehearsal)" : "");
}

// Which steps this console needs. Known on leaving the first one: by then the
// network has said whether it is there.
void CardsHomeActivity::planTour() {
    auto& s = m_tour;
    s.path = {Tour::Hello};
    if (!tourOnline()) s.path.push_back(Tour::Internet);
    s.facts.clear();
    for (auto& f : tourFacts())
        if (!f.good && f.icon != "gamecard" && s.facts.size() < 4) s.facts.push_back(std::move(f));
    if (!s.facts.empty()) s.path.push_back(Tour::Trouble);
    s.path.push_back(Tour::Try);
    s.path.push_back(Tour::Games);
    s.path.push_back(Tour::Classics);
    s.path.push_back(Tour::Native);
    s.path.push_back(Tour::Ports);
    s.path.push_back(Tour::More);
    s.path.push_back(Tour::Panel);
    s.path.push_back(Tour::Ready);
}

void CardsHomeActivity::goTour(int step, int dir) {
    auto& s = m_tour;
    if (!s.path.empty() && std::find(s.path.begin(), s.path.end(), step) == s.path.end()) { // one this console does not need
        const auto next = std::find_if(s.path.begin(), s.path.end(), [step](int p) { return p > step; });
        step = next == s.path.end() ? static_cast<int>(Tour::Ready) : *next;
    }
    s.before = s.step;
    s.leftAt = m_time;
    s.dir = dir;
    s.step = step;
    s.at = m_time;
    s.focus = 0;
    if (step == Tour::Hello) s.at = m_time - kTourHello; // its beginning is not played again
    if (step == Tour::Panel) s.panelFrom = m_time;
    if (step == Tour::Ready) s.restart = !s.rehearsal && overlayOn() && !overlayRunning(); // placed in this first start
    if (step == Tour::Try) { s.lesson = 0; s.moves = 0; s.lessonDone = -1.f; s.options = false; s.pick = 0; s.tab = 0; }
    if (m_core.config().cards.tourStep != step) {
        m_core.config().cards.tourStep = step;
        saveConfig("tour step");
    }
}

void CardsHomeActivity::nextTour(int dir) {
    auto& s = m_tour;
    if (s.step == Tour::Hello || s.path.empty()) planTour();
    const auto at = std::find(s.path.begin(), s.path.end(), s.step);
    const int i = at == s.path.end() ? 0 : static_cast<int>(at - s.path.begin()), n = i + dir;
    if (n < 0 || n >= static_cast<int>(s.path.size())) return;
    goTour(s.path[static_cast<std::size_t>(n)], dir);
}

// Over: the HOME comes together, now or after the restart.
void CardsHomeActivity::leaveTour(bool restart) {
    auto& p = m_core.config().cards;
    auto& s = m_tour;
    s.open = false;
    m_waitRelease = true;
    p.tutorialDone = true;
    p.tourStep = 0;
    p.tourBuild = restart;
    if (p.tips < 0 && !s.again) p.tips = 0; // from here on, the cards of the first time
    // What came with this version is not news here.
    if (loadWhatsNew(std::string(kAssets) + "/notes/novedades.json")) p.whatsNewSeen = std::max(p.whatsNewSeen, m_whatsNew.id);
    m_whatsNew.checked = true;
    saveConfig("tour done");
    DebugLog::log("[tour] done%s", restart ? ", restarting" : "");
    if (restart) {
        s.open = true; // what is seen while it turns off
        startPowerOut(true, [this]() { m_core.launcher().reboot(); });
        return;
    }
    s.buildWait = true;
    s.buildFrom = m_time;
}

// The network as the tour sees it. In a rehearsal the first time there is none:
// that is what most will find.
bool CardsHomeActivity::tourOnline() const {
    return m_status.wifiBars >= 0 && (!m_tour.rehearsal || m_tour.wifiSeen);
}

// The words of both buttons, for what they do now. Empty: there is none.
std::pair<std::string, std::string> CardsHomeActivity::tourButtons() const {
    auto& t = nxui::I18n::instance();
    const auto& s = m_tour;
    const float age = m_time - s.at;
    const std::string next = t.tr("cards.tour_next", "Next");
    switch (s.step) {
    case Tour::Hello: return {age >= kTourHello ? t.tr("cards.tour_start", "Start") : std::string(), {}};
    case Tour::Internet:
        return tourOnline() ? std::pair{next, std::string()}
                            : std::pair{t.tr("cards.tour_choose_net", "Choose a network"), t.tr("cards.tour_later", "Later")};
    case Tour::Try: // it is there once done, or after a while
        return {s.lesson >= 3 || age > 9.f ? next : std::string(), {}};
    case Tour::Ready:
        if (s.rehearsal) return {t.tr("cards.tour_begin", "Begin"), t.tr("cards.tour_mine", "Back to my Prisma")};
        if (s.restart) return {t.tr("cards.tour_restart", "Restart and begin"), t.tr("cards.tour_no_restart", "Without restarting")};
        return {t.tr("cards.tour_begin", "Begin"), {}};
    default: return {next, {}};
    }
}

void CardsHomeActivity::pressTour(bool main) {
    auto& s = m_tour;
    const auto words = tourButtons();
    if ((main ? words.first : words.second).empty())
        return;
    m_audio.playSfx(Sfx::Activate);
    switch (s.step) {
    case Tour::Internet:
        if (!main || tourOnline()) break;
        s.wifiSeen = true;
        openWifi(false);
        return;
    case Tour::Ready:
        if (s.rehearsal && !main) { leaveTour(false); endRehearsal(); return; }
        if (main && s.restart && !s.rehearsal) {
            leaveTour(true);
            return;
        }
        leaveTour(false);
        return;
    default: break;
    }
    nextTour(1);
}

// ── "This is how it goes": the example HOME answers for real ────────────────
void CardsHomeActivity::pumpLesson() {
    auto& s = m_tour;
    if (s.step != Tour::Try) return;
    const auto to = [](float& v, float want) { v += (want - v) * 0.20f; };
    to(s.pickAt, static_cast<float>(s.pick));
    to(s.tabAt, static_cast<float>(s.tab));
    to(s.optionsIn, s.options ? 1.f : 0.f);
    if (s.lesson >= 3) return;
    const bool did = s.lesson == 0 ? s.moves >= 2 : s.lesson == 1 ? s.moves >= 1 : s.options;
    if (did && s.lessonDone < 0.f) {
        s.lessonDone = m_time;
        m_audio.playSfx(Sfx::ConfirmPositive);
    }
    if (s.lessonDone >= 0.f && m_time - s.lessonDone > (s.lesson == 2 ? 1.3f : 0.9f)) {
        ++s.lesson;
        s.moves = 0;
        s.lessonDone = -1.f;
        s.lessonAt = m_time;
        if (s.lesson < 3) s.options = false;
    }
}

void CardsHomeActivity::lessonMove(int by) {
    auto& s = m_tour;
    if (s.options) return;
    const int to = std::clamp(s.pick + by, 0, kTourTiles - 1);
    if (to == s.pick) return;
    s.pick = to;
    if (s.lesson == 0) ++s.moves;
    m_audio.playSfx(Sfx::Navigate);
}

void CardsHomeActivity::lessonTab(int by) {
    auto& s = m_tour;
    s.options = false;
    s.tab = (s.tab + by + kTourTabs) % kTourTabs;
    s.tabChanged = m_time;
    s.pick = 0;
    s.pickAt = 0.f;
    if (s.lesson == 1) ++s.moves;
    m_audio.playSfx(Sfx::PageChange);
}

void CardsHomeActivity::handleTourInput(nxui::Input& in) {
    using B = nxui::Button;
    auto& s = m_tour;
    if (m_waitRelease) {
        if (!home::anyInputHeld(in) && !in.isTouching())
            m_waitRelease = false;
        return;
    }
    if (s.intro) { // any button: the HOME now
        if (s.introT > 0.4f && (in.isDown(B::A) || in.isDown(B::B) || in.isDown(B::Plus) || in.touchUp())) skipIntro();
        return;
    }
    if (tourBuilding()) { // any button: all in its place
        if (s.buildAt >= 0.f && (in.isDown(B::A) || in.isDown(B::B) || in.isDown(B::X) || in.isDown(B::Y) || in.isDown(B::Plus) || in.isDown(B::DLeft) ||
                                 in.isDown(B::DRight) || in.isDown(B::LStickL) || in.isDown(B::LStickR) || in.touchUp())) {
            endBuild();
            m_waitRelease = true;
        }
        return;
    }
    if (!s.open) // about to come: what is under it is not seen
        return;
    const float age = m_time - s.at;
    if (s.step == Tour::Hello && age < kTourHello) { // straight to its words
        if (age > 0.4f && (in.isDown(B::A) || in.isDown(B::Plus) || in.touchUp())) s.at = m_time - kTourHello;
        return;
    }
    if (age < 0.3f)
        return;
    const bool trying = s.step == Tour::Try;
    const auto words = tourButtons();
    const auto rects = tourButtonRects();
    if (in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        if (!words.first.empty() && rects.first.expanded(8.f).contains(x, y)) { pressTour(true); return; }
        if (!words.second.empty() && rects.second.expanded(8.f).contains(x, y)) { pressTour(false); return; }
        if (s.step != Tour::Ready && x > 1040.f && y > 660.f) { skipTour(); return; }
        if (x < 240.f && y > 660.f) { backTour(); return; }
        if (s.step == Tour::Panel && kTourNotices.expanded(8.f).contains(x, y)) tourNotices(x > kTourNotices.x + kTourNotices.width * 0.5f);
        if (trying) {
            const nxui::Rect w = kTourWindow;
            if (const float dx = x - in.touchStartX(); std::abs(dx) > 40.f) lessonMove(dx < 0.f ? 1 : -1);
            else if (!w.contains(x, y)) return;
            else if (s.options) { s.options = false; m_audio.playSfx(Sfx::ModalHide); }
            else if (y < w.y + 74.f) lessonTab(1);
            else if (y > w.y + 250.f) { s.options = true; m_audio.playSfx(Sfx::ModalShow); }
            else lessonMove(x > w.x + 210.f ? 1 : -1);
        }
        return;
    }
    if (in.isTouching())
        return;
    if (trying) {
        if (in.isDown(B::ZL) || in.isDown(B::ZR)) { lessonTab(in.isDown(B::ZR) ? 1 : -1); return; }
        if (in.isDown(B::Plus)) {
            s.options = !s.options;
            m_audio.playSfx(s.options ? Sfx::ModalShow : Sfx::ModalHide);
            return;
        }
        if (s.options && in.isDown(B::B)) { s.options = false; m_audio.playSfx(Sfx::ModalHide); return; }
    }
    if (in.isDown(B::A)) { pressTour(words.second.empty() || (s.focus == 0 && !words.first.empty())); return; }
    if (in.isDown(B::B)) { backTour(); return; }
    if (in.isDown(B::X) && s.step != Tour::Ready) { skipTour(); return; }
    const bool left = in.isStep(B::DLeft) || in.isStep(B::LStickL), right = in.isStep(B::DRight) || in.isStep(B::LStickR);
    if (trying) {
        if (left || right) lessonMove(right ? 1 : -1);
        return;
    }
    if (s.step == Tour::Panel) {
        if (left || right) tourNotices(right);
        return;
    }
    // The main one is at the right.
    if ((left || right) && !words.second.empty() && !words.first.empty())
        if (const int f = right ? 0 : 1; f != s.focus) { s.focus = f; m_audio.playSfx(Sfx::Navigate); }
}

// Beside the button of each one, or all from the island at the top. The same as
// in Settings, Notifications; it is shown at once.
void CardsHomeActivity::tourNotices(bool fromTop) {
    auto& p = m_core.config().cards;
    if (p.noticesTop == fromTop) return;
    p.noticesTop = fromTop;
    saveConfig("tour notices");
    m_tour.panelFrom = m_time - kTourPanelEach;
    m_audio.playSfx(Sfx::Navigate);
}

void CardsHomeActivity::backTour() {
    if (m_tour.step == Tour::Hello) return;
    m_audio.playSfx(Sfx::ModalHide);
    nextTour(-1);
}

void CardsHomeActivity::skipTour() {
    m_audio.playSfx(Sfx::Activate);
    if (m_tour.path.empty()) planTour();
    goTour(Tour::Ready, 1);
}

// Not a rehearsal: it is this console's own.
void CardsHomeActivity::repeatTour() {
    auto& s = m_tour;
    if (tourBuilding()) return;
    m_guide.open = false;
    m_guide.in = 0.f;
    m_sheet.close();
    if (m_musicSheet.isOpen()) m_musicSheet.beginClose();
    s.path.clear();
    s.again = s.checked = s.open = true;
    s.rehearsal = tourRehearsal();
    s.restart = false;
    s.in = 0.f;
    m_waitRelease = true;
    ensureClockFont();
    goTour(Tour::Hello, 1);
    s.at = m_time; // from the black
    m_audio.playSfx(Sfx::Activate);
}

// ── The HOME comes together ─────────────────────────────────────────────────
void CardsHomeActivity::pumpBuild() {
    auto& s = m_tour;
    if (s.buildAt < 0.f) {
        if (m_lock.isLocked() || leaveSplashActive()) { s.buildFrom = m_time; return; }
        // Its icons first, but not forever.
        const float waited = m_time - s.buildFrom;
        if (waited < 0.5f || (waited < 4.f && (m_catalog.loading() || m_catalog.count() == 0 || !rowReady()))) return;
        s.buildWait = false;
        bool games = false;
        for (int i = 0; i < m_catalog.count(); ++i) games |= !m_catalog.at(i).system;
        if (!games && !s.boot) { // none yet: the console's own icons
            m_pageQuiet = true;
            goToPage(AppConfig::CardsPrefs::kNintendo, 1);
            m_pageQuiet = false;
            m_pageIn = 1.f;
            m_rowGhosts.clear();
        }
        if (!s.boot) {
            m_selected = 0;
            m_scroll = 0.f;
        }
        m_topZone = m_panelZone = false;
        s.buildCards = std::clamp(m_catalog.count(), 1, kCardsMost);
        s.landed = 0;
        s.buildAt = m_time;
        DebugLog::log("[tour] the HOME comes together: %d of %d after %.1f s", s.buildCards, m_catalog.count(), waited);
        if (m_time >= m_bootSoundUntil) m_audio.playSfx(s.boot ? Sfx::HomeReturn : Sfx::ModalShow);
        return;
    }
    const float t = m_time - s.buildAt;
    if (!s.boot && s.landed < s.buildCards && t >= kCardsAt + kCardStep * static_cast<float>(s.landed) + kCardFall) {
        ++s.landed;
        m_audio.playSfx(s.landed == s.buildCards ? Sfx::ConfirmPositive : Sfx::Navigate);
    }
    if (t >= buildFocusAt() + 1.7f) endBuild();
}

float CardsHomeActivity::buildFocusAt() const {
    if (m_tour.boot) return kBootCardsAt + kBootStep * static_cast<float>(m_tour.buildCards - 1) + kBootFall - 0.12f;
    return kCardsAt + kCardStep * static_cast<float>(m_tour.buildCards - 1) + kCardFall + 0.05f;
}

void CardsHomeActivity::endBuild() {
    m_tour.buildAt = -1.f;
    m_tour.boot = false;
    m_unlockEnterAt = -10.f;
}

// How much of a part is there, 0 to 1. Always 1 with nothing being built.
float CardsHomeActivity::buildK(BuildPart part, int which) const {
    if (m_tour.buildAt < 0.f) return 1.f;
    const float t = m_time - m_tour.buildAt;
    switch (part) {
    case BuildPart::Ground: return smooth(t / 0.9f);
    case BuildPart::Bar: return smooth((t - kBarAt) / 0.5f);
    case BuildPart::Tab: return smooth((t - kTabsAt - kTabStep * static_cast<float>(std::min(which, 9))) / 0.35f);
    case BuildPart::Focus: return smooth((t - buildFocusAt()) / 0.35f);
    case BuildPart::Info: return smooth((t - buildFocusAt() - 0.15f) / 0.5f);
    case BuildPart::Shine: return std::clamp((t - buildFocusAt() - 0.5f) / 0.9f, 0.f, 1.f);
    }
    return 1.f;
}

// Card `i` of the row falling to its place. False: not yet.
bool CardsHomeActivity::buildCard(int i, nxui::Rect& r, float& ink) const {
    ink = 1.f;
    if (m_tour.buildAt < 0.f) return true;
    if (m_tour.boot) {
        // From the one that has the focus outwards: close to the eye and low, it goes back into the
        // row, a little too far, and settles.
        const int away = std::min(std::abs(i - m_selected), kCardsMost);
        const float k = std::clamp((m_time - m_tour.buildAt - kBootCardsAt - kBootStep * static_cast<float>(away)) / kBootFall, 0.f, 1.f);
        if (k <= 0.f) return false;
        const float u = k - 1.f, e = 1.f + 2.1f * u * u * u + 1.1f * u * u; // past 1, and back
        ink = smooth(k * 2.2f);
        float grown = 1.f + 0.55f * (1.f - e);
        if (i == m_selected) grown *= 1.f - layout::extra() * (1.f - buildK(BuildPart::Focus)) / std::max(1.f, r.width);
        const float w = r.width * grown, h = r.height * grown;
        r = {r.x + (r.width - w) * 0.5f + 120.f * (1.f - e), r.y + (r.height - h) * 0.5f + 90.f * (1.f - e), w, h};
        return true;
    }
    const float t = m_time - m_tour.buildAt - kCardsAt - kCardStep * static_cast<float>(std::min(i, kCardsMost));
    if (t <= 0.f) return false;
    const float k = std::min(1.f, t / kCardFall);
    ink = std::min(1.f, k * 3.f);
    r.y -= 170.f * (1.f - k * k); // faster and faster
    if (const float after = (t - kCardFall) / 0.20f; after > 0.f && after < 1.f) r.y += 7.f * std::sin(after * 3.14159f);
    if (i == m_selected) { // as the others until its turn
        const float small = layout::extra() * (1.f - buildK(BuildPart::Focus)), k2 = 1.f - small / std::max(1.f, r.width);
        r.width *= k2;
        r.height *= k2;
    }
    return true;
}

} // namespace cards
