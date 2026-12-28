// How the welcome looks (4.0): its scenes, drawn with the menu's own shapes and
// icons. One background from beginning to end; only what is on it changes.
// What happens in it is in CardsTour.cpp.
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsMotion.hpp"
#include "core/ButtonGlyph.hpp"
#include "home/HomeCore.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>

namespace cards {

namespace {
const nxui::Color kGood{0.36f, 0.86f, 0.58f, 1.f}, kCare{1.f, 0.72f, 0.30f, 1.f};
const nxui::Rect kAll{0.f, 0.f, 1280.f, 720.f};
constexpr float kMid = 640.f, kBtnY = 588.f, kBtnH = 56.f, kFootY = 684.f;

float ramp(float t, float from, float lasts) {
    t = std::clamp((t - from) / lasts, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
/// Comes with a small push past its place, for things that appear.
float pop(float t, float from) {
    t = std::clamp((t - from) / 0.45f, 0.f, 1.f);
    const float k = t - 1.f;
    return t <= 0.f ? 0.f : 1.f + 2.2f * k * k * k + 1.2f * k * k;
}
float mix(float a, float b, float t) { return a + (b - a) * t; }

void tick(nxui::Renderer& ren, float x, float y, float r, float k, float a) {
    if (k <= 0.f) return;
    ren.drawCircle({x, y}, r * k, kGood.withAlpha(a), 40);
    const nxui::Color ink{0.04f, 0.16f, 0.10f, a};
    const float u = r * k;
    ren.drawLine({x - 0.42f * u, y + 0.02f * u}, {x - 0.10f * u, y + 0.34f * u}, ink, 0.17f * u);
    ren.drawLine({x - 0.13f * u, y + 0.34f * u}, {x + 0.44f * u, y - 0.32f * u}, ink, 0.17f * u);
}

/// A little tile, as those of the HOME. `kind` chooses its colours.
void tile(nxui::Renderer& ren, CardsChrome& chrome, const nxui::Rect& r, int kind, float a) {
    static const nxui::Color kTones[] = {{0.95f, 0.42f, 0.38f, 1.f}, {0.27f, 0.62f, 0.96f, 1.f}, {0.40f, 0.76f, 0.46f, 1.f}, {0.96f, 0.68f, 0.26f, 1.f},
                                         {0.62f, 0.47f, 0.94f, 1.f}, {0.22f, 0.74f, 0.76f, 1.f}, {0.93f, 0.46f, 0.70f, 1.f}, {0.50f, 0.56f, 0.70f, 1.f}};
    static const char* const kSigns[] = {"pad", "bolt", "heart_fill", "sun", "moon", "music", "play", "gear"};
    const std::size_t k = static_cast<std::size_t>(kind) % 8;
    const float round = r.width * 0.16f;
    ren.drawRoundedRect({r.x, r.y + 4.f, r.width, r.height + 2.f}, {0.f, 0.f, 0.f, 0.28f * a}, round);
    ren.drawRoundedRect(r, kTones[k].withAlpha(a), round);
    ren.drawRoundedRect({r.x, r.y, r.width, r.height * 0.52f}, {1.f, 1.f, 1.f, 0.10f * a}, round);
    chrome.icon(ren, kSigns[k], r.x + r.width * 0.5f, r.y + r.height * 0.5f, r.width * 0.46f, CardsChrome::kWhite.withAlpha(0.94f * a));
}

void phone(nxui::Renderer& ren, float cx, float cy, float h, float a) {
    const nxui::Rect r{cx - h * 0.26f, cy - h * 0.5f, h * 0.52f, h};
    ren.drawRoundedRect(r, {0.10f, 0.11f, 0.15f, a}, h * 0.09f);
    ren.drawRoundedRect(r.expanded(-h * 0.035f), {0.36f, 0.50f, 0.86f, a}, h * 0.06f);
    ren.drawRoundedRect({cx - h * 0.07f, r.y + h * 0.055f, h * 0.14f, h * 0.022f}, {0.10f, 0.11f, 0.15f, a}, h * 0.011f);
    ren.drawRoundedRectOutline(r, {1.f, 1.f, 1.f, 0.45f * a}, h * 0.09f, 2.f);
}

/// A picture inside a room, whatever its shape.
float fitTall(CardsChrome& chrome, const char* name, float w, float h) {
    const nxui::Texture* pic = chrome.picture(name);
    return pic && pic->width() > 0 ? std::min(h, w * static_cast<float>(pic->height()) / static_cast<float>(pic->width())) : h;
}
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
    if (s.step != Tour::Hello && !s.restartWait) hint(nxui::Button::B, t.tr("cards.tour_back", "Back"), false);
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
        const float room = 150.f, top = 356.f - room * 0.5f * static_cast<float>(s.facts.size());
        for (std::size_t i = 0; i < s.facts.size(); ++i) {
            const auto& f = s.facts[i];
            const nxui::Rect r{250.f, top + room * static_cast<float>(i), 780.f, room - 18.f};
            ren.drawRoundedRect(r, {0.f, 0.f, 0.f, 0.26f}, 26.f);
            ren.drawCircle({r.x + 72.f, r.y + r.height * 0.5f}, 40.f, kCare.withAlpha(0.26f), 48);
            m_chrome.icon(ren, f.icon.c_str(), r.x + 72.f, r.y + r.height * 0.5f, 44.f, CardsChrome::kWhite);
            m_chrome.textMid(ren, lf, m_chrome.fit(lf, f.title, r.width - 170.f), r.x + 140.f, r.y + 36.f, CardsChrome::kWhite);
            float y = r.y + 68.f;
            for (const auto& l : m_chrome.wrap(m_chrome.smallFont(), f.text, r.width - 170.f, 2)) {
                m_chrome.textMid(ren, m_chrome.smallFont(), l, r.x + 140.f, y, CardsChrome::kWhite.withAlpha(0.8f));
                y += 25.f;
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
        head(t.tr("cards.tour_games", "Put your games"), t.tr("cards.tour_games_d", "There are three ways."));
        drawTourGames(ren, age, 1.f);
        break;
    case Tour::Classics: {
        const bool all = tourMegabytes() == 0;
        std::string under = s.busy ? std::to_string(std::min(s.done + 1, s.count)) + " / " +
                                         std::to_string(s.count) + ". " + t.tr("cards.tour_of_d", "You can go on: it does not stop.")
                            : all      ? t.tr("cards.tour_all_have", "They are all here.")
                            : s.failed ? t.tr("cards.tour_some_bad", "Some could not be downloaded.")
                                       : t.tr("cards.tour_classics_d", "With their emulators, your classic games open with nothing to set up.") +
                                             " (~" + std::to_string(tourMegabytes()) + " MB)";
        head(all      ? t.tr("cards.tour_classics_ok", "Classic consoles, ready")
             : s.busy ? t.tr("cards.tour_of", "Downloading the emulators")
                      : t.tr("cards.tour_classics", "Shall I download the emulators?"), under);
        drawTourClassics(ren, age, 1.f);
        break;
    }
    case Tour::More:
        head(t.tr("cards.tour_more", "And there is more"), t.tr("cards.tour_more_d", "All of it is in the tabs of your HOME."));
        drawTourMore(ren, age, 1.f);
        break;
    case Tour::Panel:
        head(t.tr("cards.tour_panel", "The Prisma panel"),
             s.panelOn ? t.tr("cards.tour_panel_on", "On. It is there after the restart.")
                       : t.tr("cards.tour_panel_d", "Volume, brightness and power at hand, inside games too. It takes the place of Nintendo's and needs a restart."));
        drawTourPanel(ren, age, 1.f);
        break;
    default: {
        const float k = pop(age, 0.05f);
        for (int i = 0; i < 3; ++i)
            ren.drawCircle({kMid, 250.f}, (74.f + 24.f * static_cast<float>(i)) * k + 4.f * std::sin(m_time * 1.4f + static_cast<float>(i)),
                           CardsChrome::accent(0.16f - 0.045f * static_cast<float>(i)), 64);
        m_chrome.icon(ren, "prisma", kMid, 250.f, 104.f * k, CardsChrome::kWhite);
        centred(big, t.tr("cards.tour_ready", "Everything is ready"), 402.f, ramp(age, 0.2f, 0.4f));
        const std::string under = s.restartWait ? t.tr("cards.tour_wait", "It restarts as soon as the emulators are downloaded") + " (" +
                                                      std::to_string(std::min(s.done + 1, s.count)) + " / " + std::to_string(s.count) + ")"
                                  : s.rehearsal ? t.tr("cards.tour_ready_trial", "Begin shows how it ends. To come back to yours: Settings, System, or restart the console.")
                                  : s.busy      ? t.tr("cards.tour_ready_busy", "The emulators go on downloading meanwhile.")
                                                : t.tr("cards.tour_ready_d", "Enjoy it.");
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
        tile(ren, m_chrome, r, i * 3 + s.tab * 5, rowIn * a);
        if (chosen > 0.5f) {
            const float hot = s.lesson == 0 && s.lessonDone < 0.f ? 0.6f + 0.4f * beat : 0.9f;
            ren.drawRoundedRectOutline(r.expanded(5.f), white((chosen - 0.5f) * 2.f * hot * rowIn), side * 0.16f + 5.f, 3.f);
        }
    }
    // What is chosen, and its buttons.
    const std::string game = t.tr("cards.tour_example", "Example game") + " " + std::to_string(s.pick + 1 + s.tab * kTourTiles);
    m_chrome.textMid(ren, lf, game, w.x + 42.f, w.y + 268.f, white(1.f));
    const nxui::Rect play{w.x + 40.f, w.y + 300.f, 132.f, 44.f}, opt{w.x + 186.f, w.y + 300.f, 158.f, 44.f};
    ren.drawRoundedRect(play, white(0.9f), 22.f);
    const std::string go = t.tr("cards.play", "Play");
    m_chrome.textMid(ren, sf, go, play.x + (play.width - sf.measure(go).x) * 0.5f, play.y + 22.f, {0.10f, 0.11f, 0.15f, a});
    const float want = s.lesson == 2 && s.lessonDone < 0.f ? beat : 0.f;
    ren.drawRoundedRect(opt, white(0.16f + 0.20f * want), 22.f);
    if (want > 0.f) ren.drawRoundedRectOutline(opt.expanded(4.f), CardsChrome::accent(want * a), 26.f, 3.f);
    const std::string plus = ui::glyph::button(nxui::Button::Plus);
    const nxui::Vec2 pm = m_fontIcons.measure(plus);
    ren.drawText(plus, {opt.x + 18.f, opt.y + 22.f - pm.y * 0.5f}, &m_fontIcons, white(1.f));
    m_chrome.textMid(ren, sf, t.tr("cards.options_btn", "Options"), opt.x + 28.f + pm.x, opt.y + 22.f, white(1.f));

    // Its options.
    if (s.optionsIn > 0.01f) {
        const float k = s.optionsIn;
        const nxui::Rect m{w.right() - 320.f + 40.f * (1.f - k), w.y + 84.f, 292.f, 262.f};
        ren.drawRect(w, {0.f, 0.f, 0.f, 0.30f * k * a});
        ren.drawRoundedRect(m, {0.15f, 0.18f, 0.27f, 0.98f * k * a}, 22.f);
        ren.drawRoundedRectOutline(m, {1.f, 1.f, 1.f, 0.22f * k * a}, 22.f, 1.5f);
        const char* const kRows[][3] = {{"copy", "cards.tour_opt1", "Change its cover"}, {"tag", "cards.tour_opt2", "Change its name"},
                                        {"arrows", "cards.tour_opt3", "Move it"}, {"friends", "cards.online_title", "Play with friends"}};
        for (int i = 0; i < 4; ++i) {
            const float y = m.y + 38.f + 61.f * static_cast<float>(i);
            if (i == 0) ren.drawRoundedRect({m.x + 10.f, y - 27.f, m.width - 20.f, 54.f}, CardsChrome::accent(0.50f * k * a), 16.f);
            m_chrome.icon(ren, kRows[i][0], m.x + 40.f, y, 25.f, white(k));
            m_chrome.textMid(ren, sf, m_chrome.fit(sf, t.tr(kRows[i][1], kRows[i][2]), m.width - 90.f), m.x + 68.f, y, white(k));
        }
    }
    ren.popClipRect();
    if (s.lessonDone >= 0.f) tick(ren, w.right() - 12.f, w.y + 12.f, 26.f, pop(m_time, s.lessonDone), a);
    else if (s.lesson >= 3) tick(ren, w.right() - 12.f, w.y + 12.f, 26.f, 1.f, a);
}

// Three ways, in turns; the game of each one ends on the same shelf.
void CardsHomeActivity::drawTourGames(nxui::Renderer& ren, float age, float a) {
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    constexpr float kTurn = 3.f, kY = 254.f, kShelfY = 518.f, kShelf = 56.f;
    const float whole = std::fmod(age, kTurn * 3.f + 1.2f), fade = 1.f - ramp(whole, kTurn * 3.f + 0.7f, 0.45f);
    const char* const kWords[][4] = {{"cards.tour_way1", "A game card", "cards.tour_way1_d", "Put it in and play. You can also install it to play without it."},
                                     {"cards.tour_way2", "From your phone or PC", "cards.tour_way2_d", "With the LocalSend app. Turn on Receive, in the System tab, and Prisma puts each game in its place."},
                                     {"cards.tour_way3", "An external drive", "cards.tour_way3_d", "exFAT is best. Settings, Storage says whether this console can."}};
    ren.drawRoundedRect({kMid - 150.f, kShelfY + kShelf * 0.5f + 7.f, 300.f, 4.f}, CardsChrome::kWhite.withAlpha(0.22f * a), 2.f);
    for (int i = 0; i < 3; ++i) {
        const float cx = 260.f + 380.f * static_cast<float>(i), u = whole - kTurn * static_cast<float>(i);
        const bool now = u >= 0.f && u < kTurn;
        const float lit = now ? 1.f : 0.62f, in = ramp(age, 0.10f * static_cast<float>(i), 0.4f);
        const auto white = [&](float k) { return CardsChrome::kWhite.withAlpha(k * in * a); };
        ren.drawCircle({cx, kY}, 92.f, CardsChrome::accent((now ? 0.24f : 0.10f) * in * a), 72);
        const float come = now ? ramp(u, 0.2f, 0.7f) : 1.f, hit = now && u > 0.9f && u < 1.3f ? std::sin((u - 0.9f) / 0.4f * 3.14159f) : 0.f;
        if (i == 0) {
            // The card goes in behind the console's upper edge.
            ren.pushClipRect({cx - 90.f, kY - 130.f, 180.f, 108.f});
            m_chrome.icon(ren, "gamecard", cx + 26.f, mix(kY - 98.f, kY - 14.f, come), 48.f, white(lit));
            ren.popClipRect();
            m_chrome.iconWide(ren, "console", cx, kY + 14.f + 5.f * hit, 72.f, white(lit));
        } else if (i == 1) {
            phone(ren, cx - 78.f, kY - 2.f, 112.f, lit * in * a);
            m_chrome.iconWide(ren, "console", cx + 46.f, kY + 12.f + 4.f * hit, 54.f, white(lit));
            if (now)
                for (int k = 0; k < 3; ++k) {
                    const float p = std::clamp((u - 0.15f - 0.16f * static_cast<float>(k)) / 0.75f, 0.f, 1.f);
                    if (p > 0.f && p < 1.f)
                        ren.drawRoundedRect({mix(cx - 60.f, cx + 40.f, p) - 9.f, kY - 12.f - 62.f * std::sin(p * 3.14159f) - 11.f, 18.f, 22.f}, white(0.95f), 4.f);
                }
        } else {
            m_chrome.iconWide(ren, "console", cx - 40.f, kY + 6.f + 4.f * hit, 58.f, white(lit));
            const float dx = mix(cx + 118.f, cx + 72.f, come);
            ren.drawLine({cx + 27.f, kY + 6.f}, {dx - 22.f, kY + 6.f}, white(0.55f * come * lit), 4.f);
            ren.drawRoundedRect({dx - 24.f, kY - 32.f, 48.f, 76.f}, nxui::Color{0.18f, 0.21f, 0.30f, lit * in * a}, 9.f);
            ren.drawRoundedRectOutline({dx - 24.f, kY - 32.f, 48.f, 76.f}, white(0.55f * lit), 9.f, 2.f);
            m_chrome.icon(ren, "usb", dx, kY - 2.f, 28.f, white(lit));
            ren.drawCircle({dx, kY + 31.f}, 3.f, kGood.withAlpha((now && come >= 1.f ? 1.f : 0.4f) * lit * in * a), 16);
        }
        m_chrome.textMid(ren, lf, kWords[i][0] ? m_chrome.fit(lf, t.tr(kWords[i][0], kWords[i][1]), 350.f) : "",
                         cx - lf.measure(t.tr(kWords[i][0], kWords[i][1])).x * 0.5f, 382.f, white(now ? 1.f : 0.78f));
        float y = 412.f;
        for (const auto& l : m_chrome.wrap(sf, t.tr(kWords[i][2], kWords[i][3]), 330.f, 3)) {
            m_chrome.textMid(ren, sf, l, cx - sf.measure(l).x * 0.5f, y, white(now ? 0.86f : 0.60f));
            y += 22.f;
        }
        // It is one more on the shelf.
        if (const float go = pop(u, 1.0f); go > 0.f) {
            const float sx = kMid + 76.f * static_cast<float>(i - 1), side = kShelf * go;
            tile(ren, m_chrome, {sx - side * 0.5f, kShelfY + kShelf * 0.5f - side, side, side}, i * 3, std::min(1.f, go * 2.f) * fade * a);
        }
    }
}

// Each console fills with light as its emulator arrives.
void CardsHomeActivity::drawTourClassics(nxui::Renderer& ren, float age, float a) {
    const auto& s = m_tour;
    auto& sf = m_chrome.smallFont();
    const int n = static_cast<int>(s.items.size());
    constexpr float kW = 196.f, kH = 150.f, kGapX = 22.f, kGapY = 20.f;
    const int row = std::max(1, (n + 1) / 2);
    for (int i = 0; i < n; ++i) {
        const auto& item = s.items[static_cast<std::size_t>(i)];
        const int line = i / row, inLine = std::min(row, n - line * row);
        const float in = pop(age, 0.05f * static_cast<float>(i));
        if (in <= 0.f) continue;
        const float x = kMid - (kW + kGapX) * static_cast<float>(inLine) * 0.5f + kGapX * 0.5f + (kW + kGapX) * static_cast<float>(i % row);
        const nxui::Rect r{x, 206.f + (kH + kGapY) * static_cast<float>(line) + 14.f * (1.f - in), kW, kH};
        const bool now = s.busy && s.current == i;
        const float part = item.have ? 1.f : now ? std::clamp(s.fraction, 0.f, 1.f) : 0.f, k = std::min(1.f, in) * a;
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, 0.10f * k}, 24.f);
        if (part > 0.f) { // from below, as a glass
            const float tall = r.height * part;
            ren.pushClipRect({r.x, r.bottom() - tall, r.width, tall});
            ren.drawRoundedRect(r, CardsChrome::accent((item.have ? 0.55f : 0.80f) * k), 24.f);
            ren.popClipRect();
        }
        if (now) ren.drawRoundedRectOutline(r, CardsChrome::kWhite.withAlpha((0.45f + 0.35f * std::sin(m_time * 4.f)) * k), 24.f, 2.f);
        const float ink = (item.have || now ? 1.f : 0.60f) * k;
        // Two of them are dark: on a light card of their own.
        if (item.icon.find("nintendo_64") != std::string::npos || item.icon.find("gameboy") != std::string::npos)
            ren.drawRoundedRect({r.x + 18.f, r.y + 38.f, r.width - 36.f, 42.f}, {0.96f, 0.97f, 1.f, 0.92f * ink}, 12.f);
        m_chrome.iconWide(ren, item.icon.c_str(), r.x + r.width * 0.5f, r.y + 59.f, fitTall(m_chrome, item.icon.c_str(), 140.f, 82.f), CardsChrome::kWhite.withAlpha(ink));
        const std::string name = m_chrome.fit(sf, item.name, r.width - 20.f);
        m_chrome.textMid(ren, sf, name, r.x + (r.width - sf.measure(name).x) * 0.5f, r.bottom() - 25.f, (item.bad ? kCare : CardsChrome::kWhite).withAlpha(std::max(0.8f * k, ink)));
        if (item.have) tick(ren, r.right() - 16.f, r.y + 16.f, 14.f, 1.f, k);
    }
}

void CardsHomeActivity::drawTourMore(nxui::Renderer& ren, float age, float a) {
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const char* const kWhat[][5] = {{"../tv", "cards.tile_tv", "Live TV", "cards.tour_m1", "Free channels, with nothing to set up."},
                                    {"../music_player", "cards.music_title", "Music", "cards.tour_m2", "Your songs. L + R opens it from anywhere."},
                                    {"../album", "cards.tile_album", "Gallery", "cards.tour_m3", "Send your captures to your phone."},
                                    {"../consoles/nintendo_ds", "cards.sys_nds", "Nintendo DS", "cards.tour_m4", "One of its screens on your phone or TV."},
                                    {"../consoles/psvita", "cards.page_ps_vita", "PS Vita", "cards.tour_m5", "Those installed with Vista have their own tab."}};
    for (int i = 0; i < 5; ++i) {
        const float cx = 180.f + 230.f * static_cast<float>(i), k = pop(age, 0.12f * static_cast<float>(i)), ink = std::min(1.f, k) * a;
        if (k <= 0.f) continue;
        const float y = 300.f + 8.f * std::sin(m_time * 1.5f + static_cast<float>(i) * 1.1f);
        ren.drawCircle({cx, y}, 88.f * k, CardsChrome::accent(0.20f * ink), 72);
        ren.drawCircle({cx, y}, 74.f * k, {1.f, 1.f, 1.f, 0.07f * ink}, 72);
        m_chrome.iconWide(ren, kWhat[i][0], cx, y, fitTall(m_chrome, kWhat[i][0], 130.f, 108.f) * k, CardsChrome::kWhite.withAlpha(ink));
        const std::string name = m_chrome.fit(lf, t.tr(kWhat[i][1], kWhat[i][2]), 216.f);
        m_chrome.textMid(ren, lf, name, cx - lf.measure(name).x * 0.5f, 430.f, CardsChrome::kWhite.withAlpha(ink));
        float ty = 462.f;
        for (const auto& l : m_chrome.wrap(sf, t.tr(kWhat[i][3], kWhat[i][4]), 204.f, 4)) {
            m_chrome.textMid(ren, sf, l, cx - sf.measure(l).x * 0.5f, ty, CardsChrome::kWhite.withAlpha(0.78f * ink));
            ty += 23.f;
        }
    }
}

// The panel comes up over a game.
void CardsHomeActivity::drawTourPanel(nxui::Renderer& ren, float age, float a) {
    const auto white = [a](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    const nxui::Rect w{350.f, 200.f, 580.f, 340.f};
    ren.drawRoundedRect(w.expanded(12.f), {0.05f, 0.06f, 0.09f, 0.95f * a}, 28.f);
    ren.pushClipRect(w);
    ren.drawGradientRect(w, {0.35f, 0.62f, 0.93f, a}, {0.80f, 0.90f, 0.98f, a});
    ren.drawCircle({w.x + 470.f, w.y + 70.f}, 34.f, {1.f, 0.93f, 0.62f, a}, 48);
    const float run = m_time * 26.f;
    for (int i = -1; i < 5; ++i) {
        const float x = w.x + 170.f * static_cast<float>(i) - std::fmod(run * 0.4f, 170.f) + 170.f;
        ren.drawCircle({x, w.bottom() + 40.f}, 150.f, {0.36f, 0.72f, 0.50f, a}, 64);
    }
    ren.drawRect({w.x, w.bottom() - 66.f, w.width, 66.f}, {0.22f, 0.52f, 0.36f, a});
    for (int i = 0; i < 7; ++i) {
        const float x = w.x + 100.f * static_cast<float>(i) - std::fmod(run, 100.f);
        ren.drawRoundedRect({x, w.bottom() - 58.f, 46.f, 7.f}, {1.f, 1.f, 1.f, 0.22f * a}, 3.5f);
    }
    const float loop = std::fmod(age, 7.f), up = ramp(loop, 0.6f, 0.45f) * (1.f - ramp(loop, 6.2f, 0.4f));
    ren.drawRect(w, {0.f, 0.f, 0.f, 0.35f * up * a});
    const nxui::Rect p{w.x + 50.f, w.bottom() - 218.f * up, w.width - 100.f, 196.f};
    ren.drawRoundedRect(p, {0.11f, 0.13f, 0.20f, 0.96f * a}, 26.f);
    ren.drawRoundedRectOutline(p, white(0.22f), 26.f, 1.5f);
    const char* const kTiles[] = {"wifi", "download", "music", "pad", "power"};
    for (int i = 0; i < 5; ++i) {
        const nxui::Rect r{p.x + 24.f + 88.f * static_cast<float>(i), p.y + 20.f, 80.f, 62.f};
        ren.drawRoundedRect(r, i == 0 ? CardsChrome::accent(0.85f * a) : white(0.12f), 18.f);
        m_chrome.icon(ren, kTiles[i], r.x + r.width * 0.5f, r.y + r.height * 0.5f, 28.f, white(1.f));
    }
    const float vol = 0.35f + 0.40f * ramp(loop, 1.6f, 0.9f) - 0.15f * ramp(loop, 4.6f, 0.7f), sun = 0.80f - 0.35f * ramp(loop, 3.0f, 0.9f);
    const auto bar = [&](float y, const char* sign, float v) {
        m_chrome.icon(ren, sign, p.x + 40.f, y, 24.f, white(0.95f));
        const nxui::Rect r{p.x + 68.f, y - 7.f, p.width - 100.f, 14.f};
        ren.drawRoundedRect(r, white(0.16f), 7.f);
        ren.drawRoundedRect({r.x, r.y, r.width * v, r.height}, white(0.92f), 7.f);
        ren.drawCircle({r.x + r.width * v, y}, 12.f, white(1.f), 32);
    };
    bar(p.y + 116.f, "speaker", vol);
    bar(p.y + 160.f, "sun", sun);
    ren.popClipRect();
    ren.drawRoundedRectOutline(w.expanded(12.f), white(0.24f), 28.f, 1.5f);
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
