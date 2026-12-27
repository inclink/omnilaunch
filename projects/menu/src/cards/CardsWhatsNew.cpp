// What's new (3.2): the first time the menu starts with a new version it says,
// in plain words, what is new, better and fixed. The texts travel with the
// version (romfs/notes/novedades.json, written by hand in each round), so it
// works with no network; the "id" in it is what tells one round from another.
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
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>

namespace cards {

namespace {
const nxui::Rect kCard{150.f, 56.f, 980.f, 608.f};
constexpr float kSide = 292.f;                                    // the part with the name and the version
const nxui::Rect kList{kCard.x + kSide + 26.f, kCard.y + 26.f, kCard.width - kSide - 52.f, kCard.height - 26.f - 92.f};
const nxui::Rect kGo{kCard.right() - 26.f - 220.f, kCard.bottom() - 70.f, 220.f, 48.f};
constexpr float kHead = 46.f, kLine = 23.f;                       // a group; a line of text

nxui::Color groupColor(int group) {
    return group == 0 ? nxui::Color{0.36f, 0.68f, 1.f, 1.f} : group == 1 ? nxui::Color{0.68f, 0.52f, 1.f, 1.f} : nxui::Color{0.36f, 0.86f, 0.58f, 1.f};
}
} // namespace

// Reads the notes that came with this version. False: none, or not readable.
bool CardsHomeActivity::loadWhatsNew(const std::string& path) {
    auto& s = m_whatsNew;
    s.items.clear();
    try {
        std::ifstream f(path);
        if (!f)
            return false;
        const auto j = nlohmann::json::parse(f);
        s.id = j.value("id", 0);
        s.version = j.value("version", std::string());
        const std::string lang = nxui::I18n::instance().tr("cards.whatsnew_lang", "en");
        for (const auto& e : j.at(j.contains(lang) ? lang : std::string("en"))) {
            WhatsNew::Item item;
            item.group = std::clamp(e.at(0).get<int>(), 0, 2);
            item.icon = e.at(1).get<std::string>();
            item.title = e.at(2).get<std::string>();
            item.text = e.at(3).get<std::string>();
            s.items.push_back(std::move(item));
        }
    } catch (const std::exception& e) {
        DebugLog::log("[whatsnew] notes: %s", e.what());
        s.items.clear();
        return false;
    }
    std::stable_sort(s.items.begin(), s.items.end(), [](const auto& a, const auto& b) { return a.group < b.group; });
    return s.id > 0 && !s.items.empty();
}

// Once per version, with the HOME in sight and quiet.
void CardsHomeActivity::pumpWhatsNew() {
    auto& s = m_whatsNew;
    if (s.checked || m_time < 1.6f || m_tour.open || tourNeeded()) // the welcome first
        return;
    auto& prefs = m_core.config().cards;
    if (!s.read) {
        s.read = true;
        if (!loadWhatsNew(std::string(kAssets) + "/notes/novedades.json") || s.id <= prefs.whatsNewSeen) {
            s.checked = true;
            return;
        }
        if (!prefs.tutorialDone) { // the first time ever there is nothing "new"
            s.checked = true;
            prefs.whatsNewSeen = s.id;
            saveConfig("whats new: first start");
            return;
        }
    }
    if (leaveSplashActive() || m_lock.isLocked() || overlayActive() || m_launching || m_leaving || m_sheet.isOpen() || m_shareOpen ||
        m_musicSheet.isOpen() || m_newsSheet.isOpen() || m_mini || m_powerOpen || m_dotsOpen || m_cardOptOpen || m_tutorialCard > 0 ||
        m_moving || m_framing || m_catalog.loading() || m_musicIdle || m_switchFade >= 0.f)
        return;
    s.checked = true;
    prefs.whatsNewSeen = s.id; // shown: not again, whatever happens next
    saveConfig("whats new seen");
    openWhatsNew();
}

void CardsHomeActivity::openWhatsNew() {
    auto& s = m_whatsNew;
    s.open = true;
    s.in = 0.f;
    s.at = m_time;
    s.scroll = s.scrollTo = 0.f;
    s.finger.stop();
    m_popupBackdropValid = false;
    m_waitRelease = true;
    // It comes in with the notice sound; without one of the owner's, with the windows' own.
    const float before = m_noticeSoundAt;
    notifyBuzz();
    if (m_noticeSoundAt == before)
        m_audio.playSfx(Sfx::ModalShow);
    DebugLog::log("[whatsnew] %s (%d)", s.version.c_str(), s.id);
}

void CardsHomeActivity::closeWhatsNew() {
    if (!m_whatsNew.open)
        return;
    m_whatsNew.open = false;
    m_waitRelease = true;
    m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::handleWhatsNewInput(nxui::Input& in) {
    using B = nxui::Button;
    auto& s = m_whatsNew;
    if (m_waitRelease) { // a press that was for something else
        if (!home::anyInputHeld(in) && !in.isTouching())
            m_waitRelease = false;
        return;
    }
    if (m_time - s.at < 0.5f)
        return; // it came up on its own: not closed by accident
    const float y = in.touchY();
    if (in.touchDown() && kList.expanded(20.f).contains(in.touchX(), y)) s.finger.down(y, m_time);
    if (in.isTouching()) {
        if (s.finger.drag(y, m_time, s.scroll, s.most)) s.scrollTo = s.scroll;
        return;
    }
    if (in.touchUp()) {
        if (!s.finger.up(m_time) && kGo.expanded(8.f).contains(in.touchX(), y)) closeWhatsNew();
        return;
    }
    if (in.isDown(B::A) || in.isDown(B::B) || in.isDown(B::Plus)) {
        closeWhatsNew();
        return;
    }
    const float by = (in.isStep(B::DDown) || in.isStep(B::LStickD) || in.isStep(B::RStickD) ? 1.f : 0.f) -
                     (in.isStep(B::DUp) || in.isStep(B::LStickU) || in.isStep(B::RStickU) ? 1.f : 0.f);
    if (by != 0.f && s.most > 0.f) {
        s.finger.stop();
        const float to = std::clamp(s.scrollTo + by * 120.f, 0.f, s.most);
        if (to != s.scrollTo) m_audio.playSfx(Sfx::Navigate);
        s.scrollTo = to;
        s.byButtons = true;
    }
}

void CardsHomeActivity::drawWhatsNew(nxui::Renderer& ren) {
    auto& s = m_whatsNew;
    const float a = motion::step(s.in, s.open);
    if (a <= 0.f)
        return;
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const float dy = motion::rise(s.in, 26.f), age = m_time - s.at;
    const auto white = [a](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    const auto centred = [&](nxui::Font& f, const std::string& text, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, text, cx - f.measure(text).x * 0.5f, cy, c);
    };
    nxui::Rect card = kCard;
    card.y += dy;
    drawGlassCard(ren, card, 32.f, a);

    // The name and the version, with a light that breathes behind.
    const nxui::Rect side{card.x + 10.f, card.y + 10.f, kSide - 10.f, card.height - 20.f};
    ren.drawRoundedRect(side, CardsChrome::accent(0.16f * a), 24.f);
    const float cx = side.x + side.width * 0.5f, breathe = 0.5f + 0.5f * std::sin(m_time * 1.4f);
    const nxui::Vec2 mid{cx, card.y + 206.f};
    for (int i = 0; i < 4; ++i)
        ren.drawCircle(mid, 62.f + 17.f * static_cast<float>(i) + 5.f * breathe, CardsChrome::accent((0.13f - 0.027f * static_cast<float>(i)) * a), 48);
    const float pop = std::clamp(age / 0.45f, 0.f, 1.f), size = 92.f * (1.f - 0.35f * (1.f - pop) * (1.f - pop) * (1.f - pop));
    m_chrome.icon(ren, "prisma", mid.x, mid.y, size, white(1.f));
    centred(tf, "Prisma HOME", cx, card.y + 346.f, white(1.f));
    centred(lf, t.tr("cards.sysupd_version", "Version") + " " + s.version, cx, card.y + 382.f, CardsChrome::accent(1.f).withAlpha(a));
    float hy = card.y + 424.f;
    for (const auto& line : m_chrome.wrap(sf, t.tr("cards.whatsnew_hello", "The update is ready. This is what changed."), side.width - 48.f, 3)) {
        centred(sf, line, cx, hy, white(0.66f));
        hy += 24.f;
    }

    // The list, laid out once for its width.
    if (s.lines == 0) {
        for (auto& item : s.items) {
            item.lines = m_chrome.wrap(sf, item.text, kList.width - 74.f, 4);
            ++s.lines;
        }
    }
    s.most = std::max(0.f, s.content - kList.height);
    if (s.byButtons) {
        s.scroll += (s.scrollTo - s.scroll) * 0.22f;
        if (std::abs(s.scrollTo - s.scroll) < 0.5f) {
            s.scroll = s.scrollTo;
            s.byButtons = false;
        }
    } else {
        s.finger.glide(std::min(m_inputDt, 0.05f), s.scroll, s.most);
        s.scrollTo = std::clamp(s.scroll, 0.f, s.most);
    }
    const nxui::Rect list{kList.x, kList.y + dy, kList.width, kList.height};
    ren.pushClipRect(list);
    float y = list.y - s.scroll;
    int group = -1, shown = 0;
    for (const auto& item : s.items) {
        // One after another, from a little below.
        const float k = std::clamp((age - 0.12f - 0.05f * static_cast<float>(std::min(shown, 8))) / 0.32f, 0.f, 1.f), in = k * k * (3.f - 2.f * k) * a;
        const float off = 16.f * (1.f - k) * (1.f - k);
        ++shown;
        if (item.group != group) {
            if (group >= 0) y += 10.f;
            group = item.group;
            const nxui::Color c = groupColor(group);
            const std::string name = group == 0 ? t.tr("cards.sysupd_new_things", "New") : group == 1 ? t.tr("cards.sysupd_better", "Improved") : t.tr("cards.sysupd_fixed", "Fixed");
            const float w = sf.measure(name).x + 30.f;
            ren.drawRoundedRect({list.x, y + off + 4.f, w, 30.f}, c.withAlpha(0.24f * in), 15.f);
            m_chrome.textMid(ren, sf, name, list.x + 15.f, y + off + 19.f, nxui::Color{0.5f + c.r * 0.5f, 0.5f + c.g * 0.5f, 0.5f + c.b * 0.5f, in});
            y += kHead;
        }
        const float tall = 30.f + kLine * static_cast<float>(item.lines.size()) + 14.f;
        if (y + tall > list.y - 10.f && y < list.bottom() + 10.f && in > 0.f) {
            const nxui::Color c = groupColor(item.group);
            ren.drawCircle({list.x + 24.f, y + off + 24.f}, 22.f, c.withAlpha(0.20f * in), 36);
            m_chrome.icon(ren, item.icon.c_str(), list.x + 24.f, y + off + 24.f, 22.f, CardsChrome::kWhite.withAlpha(in));
            m_chrome.textMid(ren, lf, m_chrome.fit(lf, item.title, list.width - 74.f), list.x + 62.f, y + off + 13.f, CardsChrome::kWhite.withAlpha(in));
            for (std::size_t i = 0; i < item.lines.size(); ++i)
                m_chrome.textMid(ren, sf, item.lines[i], list.x + 62.f, y + off + 39.f + kLine * static_cast<float>(i), CardsChrome::kWhite.withAlpha(0.68f * in));
        }
        y += tall;
    }
    s.content = y + s.scroll - list.y;
    ren.popClipRect();
    if (s.most > 0.f) { // how far down, and that there is more below
        const float h = list.height * list.height / std::max(list.height, s.content), at = std::clamp(s.scroll / s.most, 0.f, 1.f);
        ren.drawRoundedRect({card.right() - 16.f, list.y + (list.height - h) * at, 4.f, h}, white(0.34f), 2.f);
        const float more = std::clamp((s.most - s.scroll) / 40.f, 0.f, 1.f);
        ren.drawGradientRect({list.x, list.bottom() - 36.f, list.width, 36.f}, {0.07f, 0.08f, 0.12f, 0.f}, {0.07f, 0.08f, 0.12f, 0.62f * more * a});
    }
    nxui::Rect go = kGo;
    go.y += dy;
    ren.drawRoundedRect(go, CardsChrome::accent(0.92f * a), go.height * 0.5f);
    ren.drawRoundedRectOutline(go.expanded(4.f), white(0.55f + 0.35f * breathe), go.height * 0.5f + 4.f, 2.5f);
    const std::string glyph = ui::glyph::button(nxui::Button::A), word = t.tr("cards.whatsnew_go", "Continue");
    const nxui::Vec2 gm = m_fontIcons.measure(glyph);
    const float gx = go.x + (go.width - gm.x - 10.f - lf.measure(word).x) * 0.5f, gy = go.y + go.height * 0.5f;
    ren.drawText(glyph, {gx, gy - gm.y * 0.5f}, &m_fontIcons, white(1.f));
    m_chrome.textMid(ren, lf, word, gx + gm.x + 10.f, gy, white(1.f));
}

} // namespace cards
