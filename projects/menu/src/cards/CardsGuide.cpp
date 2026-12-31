// The Guide (4.1): what Prisma HOME does and how, in short pages with a drawing
// each. In the System tab, in Settings › System and from the cards of the first
// time (CardsFirstTime.cpp). Its words travel with the version, in
// romfs/notes/guia.json: a topic is an id, a drawing (CardsDrawings.hpp), a
// title and its pages; a page with "rows" is a table. The last place of the
// covers repeats the welcome.
#include "cards/CardsDrawings.hpp"
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "cards/CardsMotion.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace cards {

using drawings::ramp;

namespace {
constexpr int kCols = 4;
constexpr float kW = 276.f, kH = 122.f, kGap = 16.f, kGapY = 10.f, kLeft = 64.f, kTop = 134.f, kFootY = 684.f, kMid = 640.f;
constexpr float kRest = 1.7f; // the moment at which a drawing that is not the chosen one stays

nxui::Rect cover(int i) {
    return {kLeft + (kW + kGap) * static_cast<float>(i % kCols), kTop + (kH + kGapY) * static_cast<float>(i / kCols), kW, kH};
}
} // namespace

bool CardsHomeActivity::loadGuide() {
    auto& topics = m_guide.topics;
    if (!topics.empty())
        return true;
    try {
        std::ifstream f(std::string(kAssets) + "/notes/guia.json");
        const auto j = nlohmann::json::parse(f);
        const std::string lang = nxui::I18n::instance().tr("cards.whatsnew_lang", "en");
        for (const auto& e : j.at(j.contains(lang) ? lang : std::string("en"))) {
            Guide::Topic topic{e.at("id"), e.at("scene"), e.at("title"), {}};
            for (const auto& p : e.at("pages")) {
                Guide::Page page{p.at("scene"), p.at("title"), p.at("text"), {}};
                if (p.contains("rows")) page.rows = p.at("rows").get<std::vector<std::vector<std::string>>>();
                topic.pages.push_back(std::move(page));
            }
            if (!topic.pages.empty()) topics.push_back(std::move(topic));
        }
    } catch (const std::exception& e) {
        DebugLog::log("[guide] %s", e.what());
        topics.clear();
    }
    return !topics.empty();
}

// `topic`: straight to that one, on its `page`; empty, the covers.
void CardsHomeActivity::openGuide(const std::string& topic, int page) {
    auto& s = m_guide;
    if (!loadGuide()) {
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(nxui::I18n::instance().tr("cards.guide_missing", "The Guide is not available. Update Prisma HOME"));
        return;
    }
    ensureClockFont();
    s.open = true;
    s.topic = -1;
    s.straight = s.slid = false;
    s.slide = 0.f;
    s.finger.stop();
    s.at = m_time;
    s.dir = 1;
    for (std::size_t i = 0; i < s.topics.size(); ++i)
        if (s.topics[i].id == topic) {
            s.focus = s.topic = static_cast<int>(i);
            s.page = std::clamp(page, 0, static_cast<int>(s.topics[i].pages.size()) - 1);
            s.straight = true;
        }
    m_waitRelease = true;
    m_audio.playSfx(Sfx::ModalShow);
    DebugLog::log("[guide] open %s", topic.c_str());
}

void CardsHomeActivity::closeGuide() {
    if (!m_guide.open)
        return;
    m_guide.open = false;
    m_waitRelease = true;
    m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::pressGuide(int i) {
    auto& s = m_guide;
    s.focus = i;
    if (i >= static_cast<int>(s.topics.size())) {
        repeatTour();
        return;
    }
    s.topic = i;
    s.page = 0;
    s.slide = 0.f;
    s.slid = false;
    s.at = m_time;
    s.dir = 1;
    m_audio.playSfx(Sfx::Activate);
}

void CardsHomeActivity::turnGuide(int by) {
    auto& s = m_guide;
    const int last = static_cast<int>(s.topics[static_cast<std::size_t>(s.topic)].pages.size()) - 1, to = s.page + by;
    if (to < 0)
        return;
    if (to > last) { // read: the covers again
        s.slide = 0.f;
        backGuide();
        return;
    }
    s.page = to;
    s.slid = by > 0 ? s.slide < 0.f : s.slide > 0.f; // with the finger: the two of them go on together
    s.slide = s.slid ? s.slide + 1280.f * static_cast<float>(by) : 0.f;
    s.at = s.slid ? m_time - kRest : m_time;
    s.dir = by;
    m_audio.playSfx(Sfx::PageChange);
}

// To the covers; from them, or when it was opened on a topic, out.
void CardsHomeActivity::backGuide() {
    auto& s = m_guide;
    if (s.topic < 0 || s.straight) {
        closeGuide();
        return;
    }
    s.topic = -1;
    s.slide = 0.f;
    s.slid = false;
    s.at = m_time;
    s.dir = -1;
    m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::handleGuideInput(nxui::Input& in) {
    using B = nxui::Button;
    auto& s = m_guide;
    if (m_waitRelease) {
        if (!home::anyInputHeld(in) && !in.isTouching())
            m_waitRelease = false;
        return;
    }
    const int places = static_cast<int>(s.topics.size()) + 1;
    // The pages, as one long strip under the finger.
    const float most = s.topic < 0 ? 0.f : 1280.f * static_cast<float>(s.topics[static_cast<std::size_t>(s.topic)].pages.size() - 1);
    float strip = 1280.f * static_cast<float>(s.page) - s.slide;
    if (in.touchDown()) {
        if (s.topic >= 0) s.finger.down(in.touchX(), m_time);
        else s.finger.stop();
    }
    if (in.isTouching() && s.finger.drag(in.touchX(), m_time, strip, most)) s.slide = 1280.f * static_cast<float>(s.page) - strip;
    if (!in.isTouching() && !in.touchUp()) {
        s.slide *= std::exp(-std::min(m_inputDt, 1.f / 30.f) * 13.f);
        if (std::abs(s.slide) < 0.5f) s.slide = 0.f;
    }
    if (in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        const bool dragged = s.finger.moved() && !in.tapped(); // a press that trembled is still one
        if (s.finger.held()) s.finger.up(m_time);
        if (dragged) { // far enough, or quick
            const float v = s.finger.speed();
            const bool end = strip > most;
            const int by = end ? (s.slide < -70.f ? 1 : 0) : s.slide < -240.f || (s.slide < 0.f && v > 500.f) ? 1 : s.slide > 240.f || (s.slide > 0.f && v < -500.f) ? -1 : 0;
            s.finger.stop();
            if (by != 0) turnGuide(by);
            return;
        }
        if (!in.tapped()) return;
        if (y > 650.f) { if (x < 240.f) backGuide(); else if (s.topic >= 0 && x > 1000.f) turnGuide(1); }
        else if (s.topic < 0)
            for (int i = 0; i < places; ++i)
                if (cover(i).contains(x, y)) { pressGuide(i); break; }
        return;
    }
    if (in.isTouching())
        return;
    if (in.isDown(B::B)) { backGuide(); return; }
    const int dx = (in.isStep(B::DRight) || in.isStep(B::LStickR) ? 1 : 0) - (in.isStep(B::DLeft) || in.isStep(B::LStickL) ? 1 : 0);
    if (s.topic >= 0) {
        if (in.isDown(B::A)) turnGuide(1);
        else if (dx < 0 || in.isDown(B::L)) turnGuide(-1);
        else if ((dx > 0 || in.isDown(B::R)) && s.page + 1 < static_cast<int>(s.topics[static_cast<std::size_t>(s.topic)].pages.size())) turnGuide(1);
        return;
    }
    if (in.isDown(B::A)) { pressGuide(s.focus); return; }
    const int dy = (in.isStep(B::DDown) || in.isStep(B::LStickD) ? 1 : 0) - (in.isStep(B::DUp) || in.isStep(B::LStickU) ? 1 : 0);
    int to = s.focus;
    if (dx != 0 && to / kCols == (to + dx + kCols) / kCols - 1) to = std::clamp(to + dx, 0, places - 1); // it stays in its row
    if (dy != 0 && to + dy * kCols >= 0 && to + dy * kCols < places) to += dy * kCols;
    if (to != s.focus) {
        s.focus = to;
        s.focusAt = m_time;
        m_audio.playSfx(Sfx::Navigate);
    }
}

void CardsHomeActivity::drawGuide(nxui::Renderer& ren) {
    auto& s = m_guide;
    const float a = motion::step(s.in, s.open);
    if (a <= 0.f)
        return;
    auto& t = nxui::I18n::instance();
    auto& sf = m_chrome.smallFont();
    if (!previewBackground(ren, a)) CardsChrome::drawBlueBackground(ren, driftTime(), m_core.config().cards.bgMotion, a);
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.02f, 0.03f, 0.06f, 0.42f * a});

    const float age = m_time - s.at, in = ramp(age, 0.f, 0.30f);
    ren.setShift(s.slid ? s.slide : 46.f * static_cast<float>(s.dir) * (1.f - in) + s.slide, 0.f);
    if (s.topic < 0) drawGuideCovers(ren, a * in);
    else drawGuidePage(ren, s.page, age, a * in);
    if (const int beside = s.page + (s.slide < 0.f ? 1 : -1); s.topic >= 0 && s.slide != 0.f && beside >= 0 &&
        beside < static_cast<int>(s.topics[static_cast<std::size_t>(s.topic)].pages.size())) {
        ren.setShift(s.slide + (s.slide < 0.f ? 1280.f : -1280.f), 0.f);
        drawGuidePage(ren, beside, kRest, a);
    }
    ren.setShift(0.f, 0.f);

    const nxui::Color ink = CardsChrome::kWhite.withAlpha(0.72f * a);
    const auto hint = [&](nxui::Button b, const std::string& word, bool right) {
        const std::string glyph = ui::glyph::button(b);
        const nxui::Vec2 g = m_fontIcons.measure(glyph);
        const float w = g.x + 8.f + sf.measure(word).x, x = right ? 1216.f - w : kLeft;
        ren.drawText(glyph, {x, kFootY - g.y * 0.5f}, &m_fontIcons, ink);
        m_chrome.textMid(ren, sf, word, x + g.x + 8.f, kFootY, ink);
    };
    hint(nxui::Button::B, t.tr("cards.tour_back", "Back"), false);
    if (s.topic < 0) {
        hint(nxui::Button::A, t.tr("cards.open", "Open"), true);
        return;
    }
    const auto& pages = s.topics[static_cast<std::size_t>(s.topic)].pages;
    const int n = static_cast<int>(pages.size());
    hint(nxui::Button::A, s.page + 1 < n ? t.tr("cards.tour_next", "Next") : t.tr("cards.card_ok", "Got it"), true);
    float x = kMid - 11.f * static_cast<float>(n - 1);
    for (int i = 0; n > 1 && i < n; ++i, x += 22.f) {
        if (i == s.page) ren.drawRoundedRect({x - 9.f, kFootY - 4.f, 18.f, 8.f}, CardsChrome::kWhite.withAlpha(a), 4.f);
        else ren.drawCircle({x, kFootY}, 4.f, CardsChrome::kWhite.withAlpha(0.32f * a), 20);
    }
}

void CardsHomeActivity::drawGuideCovers(nxui::Renderer& ren, float a) {
    auto& t = nxui::I18n::instance();
    const auto& s = m_guide;
    auto& lf = m_chrome.labelFont();
    m_chrome.textMid(ren, m_fontLockText, t.tr("cards.guide", "Guide"), kLeft, 62.f, CardsChrome::kWhite.withAlpha(a));
    m_chrome.textMid(ren, lf, t.tr("cards.guide_pick", "Select a topic"), kLeft, 102.f, CardsChrome::kWhite.withAlpha(0.72f * a));
    const int n = static_cast<int>(s.topics.size());
    for (int i = 0; i <= n; ++i) {
        const bool on = i == s.focus, tour = i == n;
        const nxui::Rect r = cover(i).expanded(on ? 4.f : 0.f);
        const float cx = r.x + r.width * 0.5f;
        drawings::plate(ren, r, 22.f, on, a);
        const float ink = (on ? 1.f : 0.86f) * a;
        if (tour) m_chrome.icon(ren, "prisma", cx, r.y + 49.f, 54.f, CardsChrome::kWhite.withAlpha(ink));
        else drawings::draw({ren, m_chrome, on ? kRest + (m_time - std::max(s.at, s.focusAt)) : kRest, ink},
                            drawings::sceneOf(s.topics[static_cast<std::size_t>(i)].scene), cx, r.y + 50.f, 0.39f);
        const std::string whole = tour ? t.tr("cards.guide_tour", "Repeat the tour") : s.topics[static_cast<std::size_t>(i)].title;
        auto& nf = lf.measure(whole).x > r.width - 24.f ? m_chrome.smallFont() : lf;
        const std::string name = m_chrome.fit(nf, whole, r.width - 16.f);
        m_chrome.textMid(ren, nf, name, cx - nf.measure(name).x * 0.5f, r.bottom() - 20.f, CardsChrome::kWhite.withAlpha(ink));
    }
}

void CardsHomeActivity::drawGuidePage(nxui::Renderer& ren, int index, float age, float a) {
    const auto& s = m_guide;
    const auto& topic = s.topics[static_cast<std::size_t>(s.topic)];
    const auto& page = topic.pages[static_cast<std::size_t>(index)];
    auto& big = m_fontLockText;
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const auto white = [a](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    m_chrome.textMid(ren, lf, topic.title, kLeft, 62.f, white(0.72f));

    if (!page.rows.empty()) {
        m_chrome.textMid(ren, big, page.title, kLeft, 106.f, white(1.f));
        const bool three = page.rows.front().size() > 2;
        const int n = static_cast<int>(page.rows.size());
        const float tall = std::min(62.f, 490.f / static_cast<float>(n)), wide = three ? 1152.f : 760.f, x0 = kMid - wide * 0.5f;
        const float top = 146.f + (490.f - tall * static_cast<float>(n)) * 0.5f;
        drawings::plate(ren, {x0, top - 8.f, wide, tall * static_cast<float>(n) + 16.f}, 24.f, false, a);
        for (int i = 0; i < n; ++i) {
            const auto& row = page.rows[static_cast<std::size_t>(i)];
            const float y = top + tall * (static_cast<float>(i) + 0.5f), in = ramp(age, 0.03f * static_cast<float>(i), 0.25f);
            if (i > 0) ren.drawRect({x0 + 28.f, y - tall * 0.5f, wide - 56.f, 1.f}, white(0.09f));
            m_chrome.textMid(ren, lf, row[0], x0 + 32.f, y, white(in));
            if (row.size() > 1) m_chrome.textMid(ren, lf, m_chrome.fit(lf, row[1], three ? 330.f : wide - 292.f), x0 + (three ? 340.f : 260.f), y, white((three ? 0.95f : 0.80f) * in));
            if (row.size() > 2) m_chrome.textMid(ren, sf, m_chrome.fit(sf, row[2], 420.f), x0 + 700.f, y, white(0.72f * in));
        }
        return;
    }

    const nxui::Rect art{kLeft, 146.f, 560.f, 440.f};
    drawings::plate(ren, art, 30.f, false, a);
    drawings::draw({ren, m_chrome, age, a}, drawings::sceneOf(page.scene), art.x + art.width * 0.5f, art.y + art.height * 0.5f, 1.36f);

    // Laid out once for its width, and centred beside the drawing.
    constexpr float kX = kLeft + 560.f + 48.f, kRoom = 1216.f - kX;
    auto& lines = m_guide.lines[&page];
    if (lines.empty()) {
        std::istringstream parts(page.text);
        for (std::string part; std::getline(parts, part);) {
            if (!lines.empty()) lines.push_back({});
            for (auto& l : m_chrome.wrap(lf, part, kRoom, 9)) lines.push_back(std::move(l));
        }
    }
    const auto title = m_chrome.wrap(big, page.title, kRoom, 2);
    float tall = 46.f * static_cast<float>(title.size()) + 14.f;
    for (const auto& l : lines) tall += l.empty() ? 14.f : 32.f;
    float y = art.y + (art.height - tall) * 0.5f + 23.f;
    for (const auto& l : title) { m_chrome.textMid(ren, big, l, kX, y, white(1.f)); y += 46.f; }
    y += 10.f;
    for (const auto& l : lines) {
        if (l.empty()) { y += 14.f; continue; }
        m_chrome.textMid(ren, lf, l, kX, y, white(0.84f));
        y += 32.f;
    }
}

} // namespace cards
