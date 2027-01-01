// How the welcome looks (4.0): its scenes, drawn with the menu's own shapes and
// icons. One background from beginning to end; only what is on it changes.
// What happens in it is in CardsTour.cpp.
#include "cards/CardsDrawings.hpp"
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsMotion.hpp"
#include "cards/CardsPalette.hpp"
#include "core/ButtonGlyph.hpp"
#include "home/HomeCore.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

using drawings::mix;
using drawings::pop;
using drawings::ramp;
using drawings::tick;

namespace {
const nxui::Color kGood{0.36f, 0.86f, 0.58f, 1.f}, kCare{1.f, 0.72f, 0.30f, 1.f};
const nxui::Rect kAll{0.f, 0.f, 1280.f, 720.f};
constexpr float kMid = 640.f, kBtnY = 588.f, kBtnH = 56.f, kFootY = 684.f;

} // namespace

std::pair<nxui::Rect, nxui::Rect> CardsHomeActivity::tourButtonRects() const {
    const auto words = tourButtons();
    constexpr float kW = 270.f, kGap = 18.f;
    if (words.first.empty() || words.second.empty()) {
        const nxui::Rect one{kMid - kW * 0.5f, kBtnY, kW, kBtnH};
        return {one, one};
    }
    return {{kMid + kGap * 0.5f, kBtnY, kW, kBtnH}, {kMid - kGap * 0.5f - kW, kBtnY, kW, kBtnH}};
}

// What is behind: the background that the HOME will have, a little darker.
void CardsHomeActivity::drawTourGround(nxui::Renderer& ren) {
    const auto& s = m_tour;
    if (s.boot) { drawIntro(ren); return; }
    if (!s.open && !tourBuilding() && !m_core.config().cards.tourBuild) { // about to begin
        ren.drawRect(kAll, {0.f, 0.f, 0.f, 1.f});
        return;
    }
    const bool intro = s.open && s.step == Tour::Hello;
    const float light = intro ? ramp(m_time - s.at, 1.5f, 1.3f) : 1.f;
    if (light > 0.f && !previewBackground(ren, 1.f)) {
        CardsChrome::drawBlueBackground(ren, driftTime(), m_core.config().cards.bgMotion);
        ren.drawRect(kAll, {0.02f, 0.03f, 0.06f, 0.30f});
    }
    if (light < 1.f) ren.drawRect(kAll, {0.f, 0.f, 0.f, 1.f - light});
}

void CardsHomeActivity::drawTour(nxui::Renderer& ren) {
    auto& s = m_tour;
    if (tourBuilding()) return;
    const float a = motion::step(s.in, s.open && !wifiOpen());
    if (a <= 0.f) return;
    const float was = ren.opacity(), age = m_time - s.at;
    // The one that goes, and the one that comes from the other side.
    const float gone = std::clamp((m_time - s.leftAt) / 0.22f, 0.f, 1.f), way = static_cast<float>(s.dir);
    const bool two = gone < 1.f && s.before != s.step;
    if (two) {
        ren.setShift(-70.f * way * gone * gone, 0.f);
        drawTourStep(ren, s.before, 30.f, a * (1.f - gone));
        ren.setShift(0.f, 0.f);
    }
    const bool slides = s.leftAt > 0.f && m_time - s.leftAt < 0.6f;
    const float in = slides ? ramp(m_time - s.leftAt, 0.14f, 0.34f) : 1.f;
    if (in > 0.f) {
        ren.setShift(70.f * way * (1.f - in), 0.f);
        drawTourStep(ren, s.step, std::max(0.f, age - 0.14f), a * in); // its clock begins as it comes in
        ren.setShift(0.f, 0.f);
    }
    ren.setOpacity(was);
    drawTourButtons(ren, a * (slides ? in : 1.f));

    // Where it goes, and the two ways out. Always in the same place.
    auto& t = nxui::I18n::instance();
    auto& sf = m_chrome.smallFont();
    const float foot = a * (s.step == Tour::Hello ? ramp(age, kTourHello, 0.4f) : 1.f);
    if (foot <= 0.f) return;
    const nxui::Color ink = CardsChrome::kWhite.withAlpha(0.72f * foot);
    const auto hint = [&](nxui::Button b, const std::string& word, bool right) {
        const std::string glyph = ui::glyph::button(b);
        const nxui::Vec2 g = m_fontIcons.measure(glyph);
        const float w = g.x + 8.f + sf.measure(word).x, x = right ? 1220.f - w : 60.f;
        ren.drawText(glyph, {x, kFootY - g.y * 0.5f}, &m_fontIcons, ink);
        m_chrome.textMid(ren, sf, word, x + g.x + 8.f, kFootY, ink);
    };
    if (s.step != Tour::Hello) hint(nxui::Button::B, t.tr("cards.tour_back", "Back"), false);
    if (s.step != Tour::Ready) hint(nxui::Button::X, t.tr("cards.tour_skip", "Skip the tour"), true);
    const int n = static_cast<int>(s.path.size()) - 1; // the last is the end, not a step
    if (n > 1 && s.step != Tour::Ready) {
        float x = kMid - 11.f * static_cast<float>(n - 1);
        for (int i = 0; i < n; ++i, x += 22.f) {
            const bool now = s.path[static_cast<std::size_t>(i)] == s.step, past = s.path[static_cast<std::size_t>(i)] < s.step;
            if (now) ren.drawRoundedRect({x - 9.f, kFootY - 4.f, 18.f, 8.f}, CardsChrome::kWhite.withAlpha(foot), 4.f);
            else ren.drawCircle({x, kFootY}, 4.f, CardsChrome::kWhite.withAlpha((past ? 0.65f : 0.28f) * foot), 20);
        }
    }
    if (s.rehearsal) {
        const std::string word = t.tr("cards.tour_rehearsal", "Just a trial");
        const float w = sf.measure(word).x + 30.f;
        ren.drawRoundedRect({kMid - w * 0.5f, 14.f, w, 28.f}, kCare.withAlpha(0.26f * foot), 14.f);
        m_chrome.textMid(ren, sf, word, kMid - w * 0.5f + 15.f, 28.f, CardsChrome::kWhite.withAlpha(foot));
    }
}

void CardsHomeActivity::drawTourButtons(nxui::Renderer& ren, float a) {
    const auto& s = m_tour;
    const auto words = tourButtons();
    const auto rects = tourButtonRects();
    const float glow = 0.5f + 0.5f * std::sin(m_time * 3.f);
    auto& lf = m_chrome.labelFont();
    const float late = s.step == Tour::Hello ? ramp(m_time - s.at, kTourHello, 0.4f)
                       : s.step == Tour::Try ? ramp(m_time, s.lesson >= 3 ? s.lessonAt : s.at + 9.f, 0.35f) : 1.f;
    const auto button = [&](const nxui::Rect& r, const std::string& word, bool main) {
        if (word.empty()) return;
        const bool focus = words.first.empty() || words.second.empty() || (s.focus == 0) == main;
        const float k = a * late, round = r.height * 0.5f;
        ren.drawRoundedRect(r, focus ? nxui::Color{1.f, 1.f, 1.f, 0.96f * k} : nxui::Color{1.f, 1.f, 1.f, 0.16f * k}, round);
        if (focus) ren.drawRoundedRectOutline(r.expanded(5.f), CardsChrome::kWhite.withAlpha((0.35f + 0.35f * glow) * k), round + 5.f, 2.5f);
        const std::string text = m_chrome.fit(lf, word, r.width - 40.f);
        m_chrome.textMid(ren, lf, text, r.x + (r.width - lf.measure(text).x) * 0.5f, r.y + r.height * 0.5f,
                         focus ? nxui::Color{0.09f, 0.11f, 0.17f, k} : CardsChrome::kWhite.withAlpha(k));
    };
    button(rects.second, words.second, false);
    button(rects.first, words.first, true);
}

void CardsHomeActivity::drawTourStep(nxui::Renderer& ren, int step, float age, float a) {
    auto& t = nxui::I18n::instance();
    const auto& s = m_tour;
    auto& big = m_fontLockText;
    auto& lf = m_chrome.labelFont();
    ren.setOpacity(a);
    const auto centred = [&](nxui::Font& f, const std::string& text, float y, float ink) {
        m_chrome.textMid(ren, f, text, kMid - f.measure(text).x * 0.5f, y, CardsChrome::kWhite.withAlpha(ink));
    };
    const auto head = [&](const std::string& title, const std::string& under) {
        centred(big, title, 84.f, 1.f);
        float y = 128.f;
        for (const auto& l : m_chrome.wrap(lf, under, 940.f, 2)) { centred(lf, l, y, 0.80f); y += 29.f; }
    };
    switch (step) {
    case Tour::Hello: drawTourHello(ren, age, 1.f); break;
    case Tour::Internet: {
        const bool on = tourOnline(), looking = m_status.wifiBars == -2;
        head(on ? t.tr("cards.tour_net_on", "You are connected") : t.tr("cards.tour_net", "Connect to the Internet"),
             on ? t.tr("cards.tour_net_on_d", "Prisma can now bring covers, updates and emulators.")
                : looking ? t.tr("cards.tour_looking", "Looking at the connection...")
                          : t.tr("cards.tour_net_d", "To download emulators, covers and updates."));
        const nxui::Vec2 mid{kMid, 356.f};
        const nxui::Color c = on ? kGood : CardsChrome::accent(1.f);
        for (int i = 0; i < 4; ++i) {
            const float p = std::fmod(m_time * 0.28f + static_cast<float>(i) * 0.25f, 1.f);
            ren.drawCircle(mid, 70.f + 130.f * p, c.withAlpha((on ? 0.05f : 0.15f) * (1.f - p)), 64);
        }
        ren.drawCircle(mid, 78.f, c.withAlpha(0.30f), 64);
        if (on) tick(ren, mid.x, mid.y, 56.f, pop(age, 0.1f), 1.f);
        else m_chrome.icon(ren, "wifi", mid.x, mid.y, 84.f, CardsChrome::kWhite);
        break;
    }
    case Tour::Trouble: {
        head(t.tr("cards.tour_trouble", "One thing before going on"), t.tr("cards.tour_trouble_d", "You can go on, but it is better to fix it first."));
        const float room = std::min(150.f, 400.f / static_cast<float>(std::max<std::size_t>(1, s.facts.size()))); // four at most
        const float top = 366.f - room * 0.5f * static_cast<float>(s.facts.size());
        for (std::size_t i = 0; i < s.facts.size(); ++i) {
            const auto& f = s.facts[i];
            const nxui::Rect r{220.f, top + room * static_cast<float>(i), 840.f, room - (room < 120.f ? 10.f : 18.f)};
            ren.drawRoundedRect(r, {0.f, 0.f, 0.f, 0.26f}, 26.f);
            const float line = room < 120.f ? 21.f : 25.f, first = r.y + r.height * 0.5f - (room < 120.f ? 23.f : 30.f);
            ren.drawCircle({r.x + 72.f, r.y + r.height * 0.5f}, std::min(40.f, r.height * 0.36f), kCare.withAlpha(0.26f), 48);
            m_chrome.icon(ren, f.icon.c_str(), r.x + 72.f, r.y + r.height * 0.5f, std::min(44.f, r.height * 0.40f), CardsChrome::kWhite);
            m_chrome.textMid(ren, lf, m_chrome.fit(lf, f.title, r.width - 170.f), r.x + 140.f, first, CardsChrome::kWhite);
            float y = first + line + 6.f;
            for (const auto& l : m_chrome.wrap(m_chrome.smallFont(), f.text, r.width - 170.f, 2)) {
                m_chrome.textMid(ren, m_chrome.smallFont(), l, r.x + 140.f, y, CardsChrome::kWhite.withAlpha(0.8f));
                y += line;
            }
        }
        break;
    }
    case Tour::Try: {
        static const char* const kSay[][4] = {{"cards.tour_try1", "Move along your games", "cards.tour_try1_d", "With the stick or the arrows."},
                                              {"cards.tour_try2", "Change tab", "cards.tour_try2_d", "With ZL and ZR: games, consoles, music, TV..."},
                                              {"cards.tour_try3", "Open the options", "cards.tour_try3_d", "With +: the cover, the name, its place."},
                                              {"cards.tour_try4", "That is all it takes", "cards.tour_try4_d", "It also works with your finger."}};
        const auto& now = kSay[std::clamp(s.lesson, 0, 3)];
        const float in = ramp(m_time, s.lessonAt, 0.3f);
        ren.setOpacity(a * in);
        head(t.tr(now[0], now[1]), t.tr(now[2], now[3]));
        ren.setOpacity(a);
        drawTourTry(ren, age, 1.f);
        break;
    }
    case Tour::Games:
        head(t.tr("cards.tour_games", "Add games"), t.tr("cards.tour_games_d", "Choose the way that suits you best."));
        drawTourGames(ren, age, 1.f);
        break;
    case Tour::Classics:
        head(t.tr("cards.tour_classics", "Emulators when you need them"),
             t.tr("cards.tour_classics_d", "The first time you open a game that needs one, its emulator can be installed."));
        drawTourClassics(ren, age, 1.f);
        break;
    case Tour::Native:
        head(t.tr("cards.tour_native", "Native games from other consoles"), t.tr("cards.tour_native_d", "They run directly on your console, without an emulator."));
        drawTourNative(ren, age, 1.f);
        break;
    case Tour::Ports:
        head(t.tr("cards.tour_ports", "Your native ports, in order"), t.tr("cards.tour_ports_d", "Games of other consoles adapted to the Switch, gathered in your HOME."));
        drawTourPorts(ren, age, 1.f);
        break;
    case Tour::More:
        head(t.tr("cards.tour_more", "And there is more"), t.tr("cards.tour_more_d", "All of it is in the tabs of your HOME."));
        drawTourMore(ren, age, 1.f);
        break;
    case Tour::Panel:
        head(t.tr("cards.tour_panel", "Prisma's own panels"), t.tr("cards.tour_panel_d", "Always at hand, inside games too."));
        drawTourPanel(ren, age, 1.f);
        break;
    default: {
        const float k = pop(age, 0.05f);
        for (int i = 0; i < 3; ++i)
            ren.drawCircle({kMid, 250.f}, (74.f + 24.f * static_cast<float>(i)) * k + 4.f * std::sin(m_time * 1.4f + static_cast<float>(i)),
                           CardsChrome::accent(0.16f - 0.045f * static_cast<float>(i)), 64);
        m_chrome.icon(ren, "prisma", kMid, 250.f, 104.f * k, CardsChrome::kWhite);
        centred(big, t.tr("cards.tour_ready", "Everything is ready"), 402.f, ramp(age, 0.2f, 0.4f));
        const std::string under = s.rehearsal ? t.tr("cards.tour_ready_trial", "Begin shows how it ends. To come back to yours: Settings, System, or restart the console.")
                                  : s.restart ? t.tr("cards.tour_ready_restart", "Restart the console to turn on Prisma's panels.")
                                              : t.tr("cards.tour_ready_d", "Explore it, make it yours and enjoy it.");
        float y = 450.f;
        for (const auto& l : m_chrome.wrap(lf, under, 860.f, 2)) { centred(lf, l, y, 0.8f * ramp(age, 0.35f, 0.4f)); y += 30.f; }
        break;
    }
    }
}

// Black; a point of light is born, stretches and becomes the wave.
void CardsHomeActivity::drawTourHello(nxui::Renderer& ren, float age, float a) {
    auto& t = nxui::I18n::instance();
    const auto white = [a](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    if (age < 2.8f) {
        const float born = ramp(age, 0.2f, 0.6f), wide = ramp(age, 0.9f, 0.8f), out = 1.f - ramp(age, 1.7f, 0.9f);
        const float half = mix(4.f, 620.f, wide), tall = mix(4.f, 1.4f, wide) * born;
        for (int i = 0; i < 5; ++i) {
            const float g = static_cast<float>(i);
            ren.drawRoundedRect({kMid - half - 5.f * g, 360.f - tall - 5.f * g, (half + 5.f * g) * 2.f, (tall + 5.f * g) * 2.f},
                                nxui::Color{0.62f, 0.80f, 1.f, (i == 0 ? 0.95f : 0.13f / g) * born * out * a}, tall + 5.f * g);
        }
    }
    const float hello = ramp(age, 2.2f, 0.7f) * (1.f - ramp(age, 4.1f, 0.5f));
    if (hello > 0.f) {
        const std::string word = t.tr("cards.tour_hello", "Hello");
        const float y = 360.f - 14.f * ramp(age, 4.1f, 0.5f) + 14.f * (1.f - ramp(age, 2.2f, 0.7f));
        m_chrome.textMid(ren, m_fontClock, word, kMid - m_fontClock.measure(word).x * 0.5f, y, white(hello));
    }
    const float name = ramp(age, 4.6f, 0.6f);
    if (name > 0.f) {
        const float dy = 18.f * (1.f - name);
        for (int i = 0; i < 3; ++i)
            ren.drawCircle({kMid, 240.f + dy}, 78.f + 26.f * static_cast<float>(i) + 4.f * std::sin(m_time * 1.4f + static_cast<float>(i)),
                           CardsChrome::accent((0.17f - 0.045f * static_cast<float>(i)) * name * a), 64);
        m_chrome.icon(ren, "prisma", kMid, 240.f + dy, 112.f, white(name));
        const std::string one = t.tr("cards.tour_hello_to", "Welcome to"), two = "Prisma HOME", three = t.tr("cards.tour_hello_d", "Let me show you how it works.");
        auto& lf = m_chrome.labelFont();
        m_chrome.textMid(ren, lf, one, kMid - lf.measure(one).x * 0.5f, 386.f + dy, white(0.85f * name));
        m_chrome.textMid(ren, m_fontLockText, two, kMid - m_fontLockText.measure(two).x * 0.5f, 428.f + dy, white(name));
        const float last = ramp(age, 5.1f, 0.5f);
        m_chrome.textMid(ren, lf, three, kMid - lf.measure(three).x * 0.5f, 480.f + dy, white(0.75f * last));
    }
}

// An example HOME in a window. It answers to the buttons (pumpLesson).
void CardsHomeActivity::drawTourTry(nxui::Renderer& ren, float age, float a) {
    auto& t = nxui::I18n::instance();
    const auto& s = m_tour;
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const auto white = [a](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    const nxui::Rect w = kTourWindow;
    const float show = pop(age, 0.f) * a, beat = 0.5f + 0.5f * std::sin(m_time * 4.f);
    ren.drawRoundedRect({w.x - 6.f, w.y + 4.f, w.width + 12.f, w.height + 12.f}, {0.f, 0.f, 0.f, 0.28f * show}, 34.f);
    ren.drawRoundedRect(w, {0.07f, 0.09f, 0.15f, 0.88f * show}, 28.f);
    ren.drawRoundedRectOutline(w, {1.f, 1.f, 1.f, 0.22f * show}, 28.f, 1.5f);
    ren.pushClipRect(w);

    // Its tabs, between ZL and ZR.
    const float ty = w.y + 40.f;
    const std::string names[kTourTabs] = {t.tr("cards.page_games", "Games"), t.tr("cards.page_nintendo", "System"), t.tr("cards.page_homebrew", "Homebrew"),
                                          t.tr("cards.page_media", "Media")};
    const std::string zl = ui::glyph::button(nxui::Button::ZL), zr = ui::glyph::button(nxui::Button::ZR);
    const float call = s.lesson == 1 && s.lessonDone < 0.f ? beat : 0.f;
    float x = w.x + 34.f;
    const auto key = [&](const std::string& g) {
        const nxui::Vec2 m = m_fontIcons.measure(g);
        if (call > 0.f) ren.drawCircle({x + m.x * 0.5f, ty}, 19.f + 5.f * call, CardsChrome::accent(0.55f * call * a), 40);
        ren.drawText(g, {x, ty - m.y * 0.5f}, &m_fontIcons, white(call > 0.f ? 1.f : 0.7f));
        x += m.x + 18.f;
    };
    key(zl);
    for (int i = 0; i < kTourTabs; ++i) {
        const float lit = std::clamp(1.f - std::abs(s.tabAt - static_cast<float>(i)), 0.f, 1.f), tw = lf.measure(names[i]).x;
        m_chrome.textMid(ren, lf, names[i], x, ty, white(0.45f + 0.55f * lit));
        ren.drawRoundedRect({x + tw * 0.5f * (1.f - lit), ty + 17.f, tw * lit, 3.f}, white(lit), 1.5f);
        x += tw + 26.f;
    }
    x -= 8.f;
    key(zr);

    // Its row: the chosen one is bigger and stays at the left.
    constexpr float kS = 92.f, kB = 134.f, kGap = 14.f;
    const float slide = 60.f * (1.f - ramp(m_time, s.tabChanged, 0.35f)), rowIn = ramp(m_time, s.tabChanged, 0.25f);
    const float x0 = w.x + 40.f - std::max(0.f, s.pickAt - 1.f) * (kS + kGap) + slide, top = w.y + 92.f;
    for (int i = 0; i < kTourTiles; ++i) {
        const float chosen = std::clamp(1.f - std::abs(s.pickAt - static_cast<float>(i)), 0.f, 1.f), at = static_cast<float>(i);
        const float side = mix(kS, kB, chosen), px = x0 + at * (kS + kGap) + (kB - kS) * std::clamp(at - s.pickAt, 0.f, 1.f);
        const nxui::Rect r{px, top, side, side};
        drawings::tile({ren, m_chrome}, r, i * 3 + s.tab * 5, rowIn * a);
        if (chosen > 0.5f) {
            const float hot = s.lesson == 0 && s.lessonDone < 0.f ? 0.6f + 0.4f * beat : 0.9f;
            ren.drawRoundedRectOutline(r.expanded(5.f), white((chosen - 0.5f) * 2.f * hot * rowIn), side * 0.16f + 5.f, 3.f);
        }
    }
    // What is chosen, and its buttons.
    const std::string game = t.tr("cards.tour_example", "Example game") + " " + std::to_string(s.pick + 1 + s.tab * kTourTiles);
    m_chrome.textMid(ren, lf, game, w.x + 42.f, w.y + 268.f, white(1.f));
    // As in the HOME: Play, Options, Settings and Power.
    const float by = w.y + 322.f;
    const nxui::Rect play{w.x + 40.f, by - 23.f, 132.f, 46.f}, opt{w.x + 184.f, by - 23.f, 158.f, 46.f};
    ren.drawRoundedRect(play, white(0.95f), 23.f);
    const std::string go = t.tr("cards.play", "Play");
    const nxui::Color ink{0.10f, 0.11f, 0.15f, a};
    m_chrome.icon(ren, "play", play.x + 32.f, by, 20.f, ink);
    m_chrome.textMid(ren, sf, m_chrome.fit(sf, go, play.width - 60.f), play.x + 50.f, by, ink);
    const float want = s.lesson == 2 && s.lessonDone < 0.f ? beat : 0.f;
    ren.drawRoundedRect(opt, white(0.16f + 0.20f * want), 23.f);
    if (want > 0.f) ren.drawRoundedRectOutline(opt.expanded(4.f), CardsChrome::accent(want * a), 27.f, 3.f);
    for (int i = 0; i < 3; ++i) {
        const float y = by - 7.f + 7.f * static_cast<float>(i);
        ren.drawCircle({opt.x + 22.f, y}, 2.f, white(1.f), 12);
        ren.drawRoundedRect({opt.x + 28.f, y - 1.25f, 13.f, 2.5f}, white(1.f), 1.25f);
    }
    m_chrome.textMid(ren, sf, m_chrome.fit(sf, t.tr("cards.options_btn", "Options"), opt.width - 62.f), opt.x + 52.f, by, white(1.f));
    const char* const kRound[] = {"gear", "power"};
    for (int i = 0; i < 2; ++i) {
        const float cx = opt.right() + 35.f + 58.f * static_cast<float>(i);
        ren.drawCircle({cx, by}, 23.f, white(0.16f), 40);
        m_chrome.icon(ren, kRound[i], cx, by, 26.f, white(1.f));
    }
    if (s.optionsIn > 0.01f) drawTourMenu(ren, game, s.pick * 3 + s.tab * 5, s.optionsIn, a);
    ren.popClipRect();
    if (s.lessonDone >= 0.f) tick(ren, w.right() - 12.f, w.y + 12.f, 26.f, pop(m_time, s.lessonDone), a);
    else if (s.lesson >= 3) tick(ren, w.right() - 12.f, w.y + 12.f, 26.f, 1.f, a);
}

// The + menu of a game, as it is (CardsHomeCardMenu.cpp), at three quarters.
void CardsHomeActivity::drawTourMenu(nxui::Renderer& ren, const std::string& game, int kind, float k, float a) {
    auto& t = nxui::I18n::instance();
    auto& sf = m_chrome.smallFont();
    const float ink = k * a;
    const nxui::Rect w = kTourWindow, m{w.x + 20.f, w.y + 14.f + 26.f * (1.f - k), 780.f, 342.f};
    constexpr float kSide = 206.f;
    ren.drawRoundedRect(w, {0.f, 0.f, 0.f, 0.55f * ink}, 28.f);
    ren.drawRoundedRect(m, palette::ground(0.99f * ink), 24.f);
    ren.pushClipRect({m.x, m.y, kSide, m.height});
    ren.drawRoundedRect({m.x, m.y, kSide + 40.f, m.height}, palette::panel(ink), 24.f);
    ren.popClipRect();
    ren.drawRoundedRectOutline(m, {1.f, 1.f, 1.f, 0.14f * ink}, 24.f, 1.5f);
    drawings::tile({ren, m_chrome}, {m.x + 25.f, m.y + 26.f, 156.f, 156.f}, kind, ink);
    const auto centred = [&](const std::string& text, float cx, float y, const nxui::Color& c) {
        m_chrome.textMid(ren, sf, text, cx - sf.measure(text).x * 0.5f, y, c);
    };
    centred(game, m.x + kSide * 0.5f, m.y + 210.f, palette::text(ink));
    centred(m_chrome.fit(sf, t.tr("cards.not_played", "Not played yet"), kSide - 20.f), m.x + kSide * 0.5f, m.y + 238.f, palette::soft(ink));

    const float x0 = m.x + kSide + 20.f, wide = m.width - kSide - 40.f;
    const std::string tabs[4] = {t.tr("cards.opt_tab_main", "Actions"), t.tr("cards.opt_group_organise", "Organise"), t.tr("cards.opt_group_pictures", "Pictures"),
                                 t.tr("cards.opt_tab_info", "Information")};
    for (int i = 0; i < 4; ++i)
        centred(tabs[i], x0 + wide * (0.125f + 0.25f * static_cast<float>(i)), m.y + 32.f, i == 0 ? palette::text(ink) : palette::soft(ink));
    ren.drawRect({x0, m.y + 54.f, wide, 1.f}, {1.f, 1.f, 1.f, 0.10f * ink});
    ren.drawRoundedRect({x0 + wide * 0.125f - 26.f, m.y + 51.f, 52.f, 3.f}, CardsChrome::accent(ink), 1.5f);

    const float half = (wide - 10.f) * 0.5f;
    const auto row = [&](float x, float y, float ww, float h, const char* icon, const std::string& text, bool main, bool red) {
        const nxui::Rect r{x, y, ww, h};
        const nxui::Color back = main ? CardsChrome::accent(ink) : palette::row(ink), c = main ? palette::on(back, ink) : red ? palette::danger(ink) : palette::text(ink);
        ren.drawRoundedRect(r, back, 13.f);
        if (main) ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::kWhite.withAlpha(ink), 16.f, 2.f);
        m_chrome.icon(ren, icon, x + 25.f, y + h * 0.5f, 19.f, c);
        m_chrome.textMid(ren, sf, m_chrome.fit(sf, text, ww - 56.f), x + 46.f, y + h * 0.5f, c);
    };
    const float x1 = x0 + half + 10.f, y0 = m.y + 72.f;
    row(x0, y0, wide, 52.f, "play", t.tr("cards.play", "Play"), true, false);
    row(x0, y0 + 64.f, half, 44.f, "send", t.tr("cards.send_go", "Send"), false, false);
    row(x1, y0 + 64.f, half, 44.f, "copy", t.tr("cards.pick_opt", "Send several"), false, false);
    row(x0, y0 + 118.f, wide, 44.f, "usb", t.tr("cards.usb_move_opt", "Move to the external storage"), false, false);
    ren.drawRect({x0, y0 + 180.f, wide, 1.f}, {1.f, 1.f, 1.f, 0.10f * ink});
    row(x0, y0 + 198.f, half, 44.f, "trash", t.tr("cards.hb_delete", "Delete"), false, true);
}

void CardsHomeActivity::drawTourGames(nxui::Renderer& ren, float age, float a) {
    using drawings::Scene;
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    struct Way { Scene scene; const char *title, *title0, *text, *text0; };
    static const Way kWays[] = {
        {Scene::Cart, "cards.tour_way1", "Game card", "cards.tour_way1_d", "Play it on insertion, or install it to play without the card."},
        {Scene::Phone, "cards.tour_way2", "Phone or PC", "cards.tour_way2_d", "Send files with LocalSend over the same Wi-Fi. Prisma stores each game in its place."},
        {Scene::Consoles, "cards.tour_way4", "Another Switch", "cards.tour_way4_d", "Share games and ROMs with a nearby console that has Prisma HOME."},
        {Scene::Drive, "cards.tour_way3", "External drive", "cards.tour_way3_d", "Play from a USB drive, exFAT recommended."}};
    constexpr float kW = 292.f, kGap = 12.f, kTop = 186.f, kTall = 356.f;
    const float x0 = kMid - (kW * 4.f + kGap * 3.f) * 0.5f;
    for (int i = 0; i < 4; ++i) {
        const Way& way = kWays[i];
        const float in = ramp(age, 0.10f * static_cast<float>(i), 0.4f), ink = in * a;
        if (in <= 0.f) continue;
        const nxui::Rect r{x0 + (kW + kGap) * static_cast<float>(i), kTop + 18.f * (1.f - in), kW, kTall};
        const float cx = r.x + kW * 0.5f;
        drawings::plate(ren, r, 26.f, false, ink);
        drawings::draw({ren, m_chrome, age + 0.9f * static_cast<float>(i), ink}, way.scene, cx, r.y + 104.f, 0.68f);
        const std::string title = m_chrome.fit(lf, t.tr(way.title, way.title0), kW - 10.f);
        m_chrome.textMid(ren, lf, title, cx - lf.measure(title).x * 0.5f, r.y + 216.f, CardsChrome::kWhite.withAlpha(ink));
        float y = r.y + 250.f;
        for (const auto& l : m_chrome.wrap(sf, t.tr(way.text, way.text0), kW - 40.f, 4)) {
            m_chrome.textMid(ren, sf, l, cx - sf.measure(l).x * 0.5f, y, CardsChrome::kWhite.withAlpha(0.78f * ink));
            y += 24.f;
        }
    }
}

// The consoles whose emulator is offered when a game needs it (offerEmulator).
void CardsHomeActivity::drawTourClassics(nxui::Renderer& ren, float age, float a) {
    static constexpr struct { const char *picture, *key, *name; } kAll[] = {
        {"nes", "cards.sys_nes", "NES"}, {"snes", "cards.sys_snes", "SNES"}, {"game_boy", "cards.sys_gb", "Game Boy"}, {"gameboy_advance", "cards.sys_gba", "Game Boy Advance"}, {"nintendo_64", "cards.sys_n64", "Nintendo 64"},
        {"nintendo_ds", "cards.sys_nds", "Nintendo DS"}, {"psx", "cards.sys_ps1", "PlayStation"}, {"psp", "cards.sys_psp", "PSP"},
        {"genesis", "cards.sys_sega", "Sega"}, {"arcade", "cards.sys_arcade", "Arcade"}, {"neogeo", nullptr, "Neo Geo"}};
    auto& t = nxui::I18n::instance();
    auto& sf = m_chrome.smallFont();
    constexpr int kN = 11, kRow = 6;
    constexpr float kW = 180.f, kH = 166.f, kGapX = 16.f, kGapY = 18.f, kPic = 100.f;
    for (int i = 0; i < kN; ++i) {
        const int line = i / kRow, inLine = std::min(kRow, kN - line * kRow);
        const float in = pop(age, 0.05f * static_cast<float>(i));
        if (in <= 0.f) continue;
        const float k = std::min(1.f, in) * a, sway = 2.5f * std::sin(m_time * 1.3f + 0.9f * static_cast<float>(i));
        const float x = kMid - ((kW + kGapX) * static_cast<float>(inLine) - kGapX) * 0.5f + (kW + kGapX) * static_cast<float>(i % kRow);
        const nxui::Rect r{x, 196.f + (kH + kGapY) * static_cast<float>(line) + 14.f * (1.f - in), kW, kH};
        drawings::plate(ren, r, 24.f, false, k);
        const nxui::Rect pic{r.x + (kW - kPic) * 0.5f, r.y + 16.f + sway, kPic, kPic};
        if (const nxui::Texture* tex = m_chrome.picture((std::string("tour/emu_") + kAll[i].picture).c_str()))
            CardsChrome::drawCover(ren, tex, pic, 20.f, CardsChrome::kWhite.withAlpha(k));
        ren.drawRoundedRectOutline(pic, {1.f, 1.f, 1.f, 0.16f * k}, 20.f, 1.2f);
        const std::string name = m_chrome.fit(sf, kAll[i].key ? t.tr(kAll[i].key, kAll[i].name) : std::string(kAll[i].name), r.width - 14.f);
        m_chrome.textMid(ren, sf, name, r.x + (r.width - sf.measure(name).x) * 0.5f, r.bottom() - 24.f, CardsChrome::kWhite.withAlpha(k));
    }
}

namespace {
/// A console that comes up from under the screen and stays afloat, very quietly.
void afloat(nxui::Renderer& ren, CardsChrome& chrome, const char* name, float cx, float cy, float tall, float age, float late, float time, float a) {
    const float up = ramp(age, late, 1.1f), ink = ramp(age, late, 0.5f) * a;
    if (ink <= 0.f) return;
    const float y = cy + (1.f - up) * (760.f - cy) + up * 6.f * std::sin(time * 1.15f + late * 7.f);
    for (int i = 0; i < 3; ++i) // a soft light behind it
        ren.drawCircle({cx, y}, tall * (0.34f + 0.13f * static_cast<float>(i)), CardsChrome::accent(0.055f * up * ink), 56);
    chrome.iconWide(ren, name, cx, y, tall, CardsChrome::kWhite.withAlpha(ink));
}

/// A plate with a sign, a title and up to three lines.
void note(nxui::Renderer& ren, CardsChrome& chrome, const nxui::Rect& r, const char* sign, const std::string& title, const std::string& text, float k) {
    if (k <= 0.f) return;
    auto& lf = chrome.labelFont();
    auto& sf = chrome.smallFont();
    drawings::plate(ren, r, 22.f, false, k);
    const float left = sign ? 66.f : 24.f, room = r.width - left - 22.f;
    if (sign) chrome.icon(ren, sign, r.x + 36.f, r.y + 34.f, 30.f, CardsChrome::accent(k));
    chrome.textMid(ren, lf, chrome.fit(lf, title, room), r.x + left, r.y + 34.f, CardsChrome::kWhite.withAlpha(k));
    float y = r.y + 65.f;
    for (const auto& l : chrome.wrap(sf, text, room, 3)) {
        chrome.textMid(ren, sf, l, r.x + left, y, CardsChrome::kWhite.withAlpha(0.80f * k));
        y += 24.f;
    }
}
} // namespace

void CardsHomeActivity::drawTourNative(nxui::Renderer& ren, float age, float a) {
    auto& t = nxui::I18n::instance();
    constexpr float kW = 480.f, kH = 140.f, kLeft = 370.f, kRight = 910.f, kTop = 428.f;
    afloat(ren, m_chrome, "tour/vita", kLeft, 292.f, 214.f, age, 0.10f, m_time, a);
    afloat(ren, m_chrome, "tour/3ds", kRight, 292.f, 226.f, age, 0.28f, m_time, a);
    note(ren, m_chrome, {kLeft - kW * 0.5f, kTop, kW, kH}, nullptr, t.tr("cards.page_ps_vita", "PS Vita"),
         t.tr("cards.tour_native_vita", "They are installed and opened with the Vista app, and appear in their own tab. The Guide explains how to begin."), ramp(age, 0.75f, 0.4f) * a);
    note(ren, m_chrome, {kRight - kW * 0.5f, kTop, kW, kH}, nullptr, "Nintendo 3DS",
         t.tr("cards.tour_native_3ds", "The 3ds-nx app prepares your games on a PC. Then, send them to the console and they appear in their own tab."), ramp(age, 0.90f, 0.4f) * a);
}

void CardsHomeActivity::drawTourPorts(nxui::Renderer& ren, float age, float a) {
    static constexpr struct { const char *picture, *name; float tall; } kAll[] = {
        {"tour/gamecube", "GameCube", 120.f}, {"tour/ps2", "PlayStation 2", 122.f}, {"tour/wii", "Wii", 176.f}, {"tour/wiiu", "Wii U", 112.f}, {"tour/xbox360", "Xbox 360", 176.f}};
    auto& t = nxui::I18n::instance();
    auto& sf = m_chrome.smallFont();
    constexpr float kEach = 230.f;
    for (int i = 0; i < 5; ++i) {
        const float x = kMid + kEach * static_cast<float>(i - 2), late = 0.10f + 0.12f * static_cast<float>(i);
        afloat(ren, m_chrome, kAll[i].picture, x, 270.f, kAll[i].tall, age, late, m_time, a);
        m_chrome.textMid(ren, sf, kAll[i].name, x - sf.measure(kAll[i].name).x * 0.5f, 392.f, CardsChrome::kWhite.withAlpha(0.85f * ramp(age, late + 0.7f, 0.4f) * a));
    }
    constexpr float kW = 540.f, kH = 138.f, kTop = 428.f;
    note(ren, m_chrome, {kMid - 12.f - kW, kTop, kW, kH}, "grid", t.tr("cards.tour_ports_tabs", "Each one in its tab"),
         t.tr("cards.tour_ports_tabs_d", "Press + on a port and select Move to tab to keep it with its console."), ramp(age, 0.95f, 0.4f) * a);
    note(ren, m_chrome, {kMid + 12.f, kTop, kW, kH}, "gauge", t.tr("cards.tour_ports_boost", "Boost mode"),
         t.tr("cards.tour_ports_boost_d", "If a port runs slowly, turn on Boost in the HOME panel to give the console more power."), ramp(age, 1.10f, 0.4f) * a);
}

void CardsHomeActivity::drawTourMore(nxui::Renderer& ren, float age, float a) {
    using drawings::Scene;
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    struct Thing { Scene scene; const char *title, *title0, *text, *text0; };
    static const Thing kThings[] = {{Scene::Tv, "cards.tile_tv", "Live TV", "cards.tour_m1", "Free channels, with nothing to set up."},
                                    {Scene::Music, "cards.music_title", "Music", "cards.tour_m2", "L + R opens the player from any screen."},
                                    {Scene::Gallery, "cards.tile_album", "Gallery", "cards.tour_m3", "Sends captures and videos to the phone."},
                                    {Scene::Ds, "cards.sys_nds", "Nintendo DS", "cards.tour_m4", "A second screen on the phone or the TV."},
                                    {Scene::Vita, "cards.page_ps_vita", "PS Vita", "cards.tour_m5", "Games installed with Vista, in their own tab."},
                                    {Scene::Look, "cards.tour_m6", "Appearance", "cards.tour_m6_d", "Backgrounds, covers, colours and music."}};
    constexpr float kW = 370.f, kH = 166.f, kGap = 18.f, kTop = 192.f;
    for (int i = 0; i < 6; ++i) {
        const Thing& thing = kThings[i];
        const float in = ramp(age, 0.07f * static_cast<float>(i), 0.35f), ink = in * a;
        if (in <= 0.f) continue;
        const nxui::Rect r{kMid - kW * 1.5f - kGap + (kW + kGap) * static_cast<float>(i % 3), kTop + (kH + kGap) * static_cast<float>(i / 3) + 14.f * (1.f - in), kW, kH};
        drawings::plate(ren, r, 24.f, false, ink);
        drawings::draw({ren, m_chrome, age + 0.7f * static_cast<float>(i), ink}, thing.scene, r.x + 88.f, r.y + kH * 0.5f, 0.42f);
        const auto lines = m_chrome.wrap(sf, t.tr(thing.text, thing.text0), 188.f, 3);
        float y = r.y + kH * 0.5f - 12.f * static_cast<float>(lines.size());
        m_chrome.textMid(ren, lf, m_chrome.fit(lf, t.tr(thing.title, thing.title0), 188.f), r.x + 170.f, y, CardsChrome::kWhite.withAlpha(ink));
        y += 31.f;
        for (const auto& l : lines) {
            m_chrome.textMid(ren, sf, l, r.x + 170.f, y, CardsChrome::kWhite.withAlpha(0.78f * ink));
            y += 23.f;
        }
    }
}

// Each of Prisma's panels over a game, in turns, and how the notices come in.
void CardsHomeActivity::drawTourPanel(nxui::Renderer& ren, float age, float a) {
    using drawings::Over;
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const bool top = m_core.config().cards.noticesTop;
    const auto white = [a](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    static constexpr Over kTurns[] = {Over::Panel, Over::Shot, Over::Pad, Over::Volume, Over::Power};
    static constexpr int kRowOf[] = {0, 1, 1, 2, 3};
    const float at = std::max(0.f, m_time - m_tour.panelFrom) / kTourPanelEach;
    const int now = static_cast<int>(at) % 5;
    drawings::drawOver({ren, m_chrome, (at - std::floor(at)) * kTourPanelEach, a}, kTurns[now], {92.f, 206.f, 560.f, 315.f}, top);

    const char* const kRows[][5] = {{"home", "cards.tour_p1", "HOME panel", "cards.tour_p1_d", "Hold the HOME button"},
                                    {"bell", "cards.tour_p2", "Notices", "cards.tour_p2_d", "Captures, videos and controllers"},
                                    {"speaker", "cards.tour_p3", "Volume", "cards.tour_p3_d", "The volume buttons"},
                                    {"power", "cards.tour_p4", "Power", "cards.tour_p4_d", "Hold the power button"}};
    for (int i = 0; i < 4; ++i) {
        const float in = ramp(age, 0.08f * static_cast<float>(i), 0.35f);
        const nxui::Rect r{700.f, 194.f + 60.f * static_cast<float>(i), 470.f, 54.f};
        const bool lit = kRowOf[now] == i;
        if (lit) drawings::plate(ren, r, 16.f, true, in * a);
        m_chrome.icon(ren, kRows[i][0], r.x + 32.f, r.y + 27.f, 26.f, white((lit ? 1.f : 0.7f) * in));
        const std::string name = t.tr(kRows[i][1], kRows[i][2]);
        m_chrome.textMid(ren, lf, name, r.x + 62.f, r.y + 27.f, white((lit ? 1.f : 0.8f) * in));
        const float room = r.width - 62.f - 18.f - 16.f - lf.measure(name).x;
        const std::string how = m_chrome.fit(sf, t.tr(kRows[i][3], kRows[i][4]), room);
        m_chrome.textMid(ren, sf, how, r.right() - 18.f - sf.measure(how).x, r.y + 27.f, white(0.72f * in));
    }

    // How they come in: the same choice as in Settings, Notifications.
    const nxui::Rect b = kTourNotices;
    m_chrome.textMid(ren, sf, t.tr("cards.set_notice_from", "How notices come in"), b.x + 6.f, b.y - 18.f, white(0.80f));
    ren.drawRoundedRect(b, palette::ground(0.66f * a), 25.f);
    const std::string words[2] = {t.tr("cards.notice_from_button", "Beside the button"), t.tr("cards.notice_from_top", "From the top island")};
    for (int i = 0; i < 2; ++i) {
        const nxui::Rect h{b.x + b.width * 0.5f * static_cast<float>(i), b.y, b.width * 0.5f, b.height};
        const bool on = top == (i == 1);
        if (on) ren.drawRoundedRect(h.expanded(-4.f), CardsChrome::accent(a), 21.f);
        const std::string text = m_chrome.fit(sf, words[i], h.width - 28.f);
        m_chrome.textMid(ren, sf, text, h.x + (h.width - sf.measure(text).x) * 0.5f, h.y + h.height * 0.5f, on ? palette::on(CardsChrome::accent(1.f), a) : white(0.8f));
    }
}

// The last touch of the HOME coming together: a light that crosses it.
void CardsHomeActivity::drawBuildShine(nxui::Renderer& ren) {
    const float k = buildK(BuildPart::Shine);
    if (k <= 0.f || k >= 1.f) return;
    const float x = mix(-420.f, 1500.f, k * k * (3.f - 2.f * k)), lean = 220.f, half = 130.f, top = 0.13f * std::sin(k * 3.14159f);
    const nxui::Color none{1.f, 1.f, 1.f, 0.f}, lit{1.f, 1.f, 1.f, top};
    const nxui::Vec2 p[12] = {{x - half + lean, 0.f}, {x + lean, 0.f}, {x - half, 720.f}, {x + lean, 0.f}, {x, 720.f}, {x - half, 720.f},
                              {x + lean, 0.f}, {x + half + lean, 0.f}, {x, 720.f}, {x + half + lean, 0.f}, {x + half, 720.f}, {x, 720.f}};
    const nxui::Color c[12] = {none, lit, none, lit, lit, none, lit, none, lit, none, none, lit};
    ren.drawMesh(p, c, 12);
}

} // namespace cards
