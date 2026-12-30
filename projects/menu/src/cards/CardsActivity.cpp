// Play activity (2.7): how long each game has been played, the most played
// first, with the totals and the last seven days. From its tile on the System
// tab. The hours and the days are the console's own (core/PlayTime); only games
// of the console have them, not ROMs nor homebrew.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "cards/CardsPages.hpp"
#include "cards/TouchScroll.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/PlayTime.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace cards {

namespace {
const nxui::Rect kPanel{60.f, 44.f, 1160.f, 632.f};
constexpr float kLeftX = 92.f, kLeftW = 336.f, kRowH = 70.f, kStep = 78.f;
constexpr int kRows = 6;
const nxui::Rect kList{456.f, 158.f, 732.f, kStep * kRows - 8.f};

int dayNumber(std::time_t at) {
    std::tm tm{};
    if (const std::tm* p = std::localtime(&at)) tm = *p;
    return (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday;
}
} // namespace

struct CardsHomeActivity::ActivityView {
    struct Item {
        std::uint64_t id = 0, played = 0, last = 0; // last: Config::lastOpened, an order and not a time
        std::string title;
    };
    struct Icon {
        std::shared_ptr<IconStreamer::DecodedIcon> decoded;
        std::future<void> job;
        std::unique_ptr<nxui::Texture> tex;
        bool failed = false;
    };
    bool open = false;
    float in = 0.f, scroll = 0.f, drawn = 0.f, grownAt = 0.f;
    int sel = 0;
    TouchScroll finger; // the list goes with it, and glides after it (4.8)
    std::vector<Item> items;
    std::uint64_t total = 0, week = 0;
    std::uint64_t days[7] = {}; // six days ago ... today
    std::string names[7];
    std::map<std::uint64_t, Icon> icons;
    std::vector<std::pair<int, std::uint64_t>> counted; // the days as they were read
    void count(const std::vector<std::pair<int, std::uint64_t>>& played) {
        counted = played;
        week = 0;
        for (int i = 0; i < 7; ++i) {
            const int day = dayNumber(std::time(nullptr) - static_cast<std::time_t>(6 - i) * 24 * 3600);
            days[i] = 0;
            for (const auto& [d, ns] : played)
                if (d == day) days[i] += ns;
            week += days[i];
        }
    }
    void follow(float px) { // where the finger has it; the chosen one, one of those in sight
        scroll = drawn = px / kStep;
        const int n = static_cast<int>(items.size()), first = std::clamp(static_cast<int>(std::ceil(scroll - 0.1f)), 0, std::max(0, n - 1));
        sel = std::clamp(sel, first, std::max(first, std::min(n - 1, static_cast<int>(scroll + 0.1f) + kRows - 1)));
    }
    float most() const { return std::max(0.f, static_cast<float>(static_cast<int>(items.size()) - kRows)); }
    nxui::Rect row(int i) const { return {kList.x, kList.y + (static_cast<float>(i) - drawn) * kStep, kList.width, kRowH}; }
};

bool CardsHomeActivity::activityOpen() const { return m_activity && m_activity->open; }

void CardsHomeActivity::openActivity() {
    if (activityOpen())
        return;
    m_activity = std::make_shared<ActivityView>();
    ActivityView& s = *m_activity;
    s.open = true;
    s.grownAt = m_time;
    const auto& config = m_core.config();
    for (const auto& [id, played] : config.playtime) {
        s.total += played;
        if (played == 0)
            continue;
        const auto& all = m_catalog.all();
        const auto it = std::find_if(all.begin(), all.end(), [id = id](const AppEntry& a) { return a.titleId == id; });
        if (it == all.end())
            continue; // no longer here: only in the total
        s.items.push_back({id, played, config.lastOpenedAt(id), config.customTitle(id, it->title)});
    }
    std::stable_sort(s.items.begin(), s.items.end(), [](const auto& a, const auto& b) { return a.played > b.played; });
    auto& t = nxui::I18n::instance();
    static const char* const kNames[7][2] = {{"cards.day_0", "Sun"}, {"cards.day_1", "Mon"}, {"cards.day_2", "Tue"}, {"cards.day_3", "Wed"},
                                             {"cards.day_4", "Thu"}, {"cards.day_5", "Fri"}, {"cards.day_6", "Sat"}};
    for (int i = 0; i < 7; ++i) {
        const std::time_t at = std::time(nullptr) - static_cast<std::time_t>(6 - i) * 24 * 3600;
        if (const std::tm* tm = std::localtime(&at)) {
            const int w = std::clamp(tm->tm_wday, 0, 6);
            s.names[i] = t.tr(kNames[w][0], kNames[w][1]);
        }
    }
    s.count(config.playDays);
    m_waitRelease = true;
    m_popupBackdropValid = false;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::closeActivity(bool sound) {
    if (!activityOpen())
        return;
    m_activity->open = false;
    m_waitRelease = true;
    if (sound)
        m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::updateActivity() {
    if (!m_activity)
        return;
    ActivityView& s = *m_activity;
    if (!s.open) {
        const bool busy = std::any_of(s.icons.begin(), s.icons.end(), [](const auto& e) { return e.second.job.valid() &&
            e.second.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready; });
        if (s.in <= 0.f && !busy)
            m_activity.reset(); // faded out
        return;
    }
    if (s.counted != m_core.config().playDays)
        s.count(m_core.config().playDays); // read while it was open
    if (float px = s.drawn * kStep; !s.finger.held() && s.finger.glide(m_inputDt, px, s.most() * kStep))
        s.follow(px);
    s.drawn += (s.scroll - s.drawn) * 0.28f;
    if (std::abs(s.scroll - s.drawn) < 0.002f)
        s.drawn = s.scroll;
    for (auto& [id, icon] : s.icons) {
        if (!icon.job.valid() || icon.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            continue;
        try { icon.job.get(); } catch (...) {}
        auto tex = std::make_unique<nxui::Texture>();
        if (icon.decoded && icon.decoded->w > 0 &&
            tex->loadFromPixels(app().gpu(), app().renderer(), icon.decoded->rgba.data(), icon.decoded->w, icon.decoded->h))
            icon.tex = std::move(tex);
        else
            icon.failed = true;
        icon.decoded.reset();
        break; // one a frame
    }
    const int first = std::max(0, static_cast<int>(s.scroll) - 1), last = std::min(first + kRows + 3, static_cast<int>(s.items.size()));
    for (int i = first; i < last; ++i) {
        const std::uint64_t id = s.items[static_cast<std::size_t>(i)].id;
        auto& icon = s.icons[id];
        if (icon.tex || icon.failed || icon.job.valid() || !m_core.threadPool().acceptingTasks())
            continue;
        icon.decoded = std::make_shared<IconStreamer::DecodedIcon>();
        try {
            icon.job = m_core.threadPool().submit([out = icon.decoded, id]() { CardsCatalog::decodeCardIcon(*out, id, {}, {}); });
        } catch (...) {
            icon.failed = true;
        }
    }
    if (s.icons.size() > 30)
        std::erase_if(s.icons, [&](const auto& e) {
            for (int i = first; i < last; ++i)
                if (s.items[static_cast<std::size_t>(i)].id == e.first) return false;
            return !e.second.job.valid();
        });
}

void CardsHomeActivity::handleActivityInput(nxui::Input& in) {
    using B = nxui::Button;
    if (m_waitRelease) {
        if (!home::anyInputHeld(in))
            m_waitRelease = false;
        return;
    }
    const auto keep = m_activity;
    ActivityView& s = *keep;
    const int n = static_cast<int>(s.items.size());
    const auto show = [&](int i) { // its card, on its tab
        if (i < 0 || i >= n)
            return;
        const std::uint64_t id = s.items[static_cast<std::size_t>(i)].id;
        closeActivity(false);
        if (m_page != AppConfig::CardsPrefs::kGames)
            goToPage(AppConfig::CardsPrefs::kGames, -1);
        if (const int at = findCard(id); at >= 0) {
            m_selected = at;
            m_detailChangedAt = m_time;
        }
        m_audio.playSfx(Sfx::Activate);
    };
    if (in.touchDown()) {
        if (n > 0 && kList.contains(in.touchX(), in.touchY())) s.finger.down(in.touchY(), m_time);
        else s.finger.stop();
    }
    if (in.isTouching()) {
        if (float px = s.drawn * kStep; s.finger.drag(in.touchY(), m_time, px, s.most() * kStep)) s.follow(px);
        return;
    }
    if (in.touchUp()) {
        if (s.finger.up(m_time) || !in.tapped())
            return; // it was moving the list
        if (!kPanel.contains(in.touchX(), in.touchY())) {
            closeActivity();
            return;
        }
        for (int i = 0; i < n; ++i)
            if (kList.contains(in.touchX(), in.touchY()) && s.row(i).contains(in.touchX(), in.touchY())) {
                if (s.sel == i) show(i);
                s.sel = i;
                return;
            }
        return;
    }
    const int to = s.sel + (in.isStep(B::DUp) || in.isStep(B::LStickU) ? -1 : in.isStep(B::DDown) || in.isStep(B::LStickD) ? 1 : 0);
    if (to != s.sel && to >= 0 && to < n) {
        s.sel = to;
        s.finger.stop();
        s.scroll = std::clamp(std::clamp(s.scroll, static_cast<float>(s.sel - kRows + 1), static_cast<float>(s.sel)), 0.f, s.most());
        m_audio.playSfx(Sfx::Navigate);
    }
    if (in.isDown(B::B))
        closeActivity();
    else if (in.isDown(B::A))
        show(s.sel);
}

void CardsHomeActivity::drawActivity(nxui::Renderer& ren) {
    if (!m_activity)
        return;
    ActivityView& s = *m_activity;
    const float a = motion::step(s.in, s.open);
    if (a <= 0.f)
        return;
    namespace pt = switchu::menu::playtime;
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const float rise = (1.f - a) * 20.f;
    const auto white = [a](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    const auto lowered = [rise](nxui::Rect r) { r.y += rise; return r; };
    const auto hours = [&](std::uint64_t ns) { const std::string h = pt::format(ns); return h.empty() ? std::string("0 min") : h; };
    drawGlassCard(ren, lowered(kPanel), 32.f, a);
    m_chrome.textMid(ren, tf, t.tr("cards.activity_title", "Play activity"), kPanel.x + 34.f, kPanel.y + 38.f + rise, white(1.f));

    // The totals.
    const auto stat = [&](float y, const std::string& label, const std::string& value) {
        const nxui::Rect r = lowered({kLeftX, y, kLeftW, 82.f});
        ren.drawRoundedRect(r, white(0.07f), 20.f);
        m_chrome.textMid(ren, sf, label, r.x + 22.f, r.y + 24.f, white(0.65f));
        m_chrome.textMid(ren, tf, m_chrome.fit(tf, value, r.width - 44.f), r.x + 22.f, r.y + 54.f, white(1.f));
    };
    stat(120.f, t.tr("cards.activity_total", "Total time"), hours(s.total));
    stat(212.f, t.tr("cards.activity_games", "Games played"), std::to_string(s.items.size()));

    // The last seven days, today at the right.
    {
        const nxui::Rect r = lowered({kLeftX, 304.f, kLeftW, 322.f});
        ren.drawRoundedRect(r, white(0.07f), 20.f);
        m_chrome.textMid(ren, sf, t.tr("cards.activity_week", "Last 7 days"), r.x + 22.f, r.y + 26.f, white(0.65f));
        m_chrome.textMid(ren, tf, hours(s.week), r.x + 22.f, r.y + 56.f, white(1.f));
        std::uint64_t top = 3600ull * 1000000000ull; // an hour at least: a few minutes are not a full bar
        for (const std::uint64_t d : s.days) top = std::max(top, d);
        const float slot = (r.width - 36.f) / 7.f, base = r.bottom() - 44.f, tall = 136.f;
        const float grow = std::clamp((m_time - s.grownAt - 0.1f) / 0.5f, 0.f, 1.f), g = 1.f - (1.f - grow) * (1.f - grow) * (1.f - grow);
        for (int i = 0; i < 7; ++i) {
            const float cx = r.x + 18.f + slot * (static_cast<float>(i) + 0.5f);
            const float h = tall * static_cast<float>(static_cast<double>(s.days[i]) / static_cast<double>(top)) * g;
            ren.drawRoundedRect({cx - 12.f, base - tall, 24.f, tall}, white(0.05f), 8.f);
            if (s.days[i] > 0)
                ren.drawRoundedRect({cx - 12.f, base - std::max(8.f, h), 24.f, std::max(8.f, h)}, CardsChrome::accent((i == 6 ? 1.f : 0.65f) * a), 8.f);
            m_chrome.textMid(ren, sf, s.names[i], cx - sf.measure(s.names[i]).x * 0.5f, base + 20.f, white(i == 6 ? 1.f : 0.6f));
        }
    }

    // The games, the most played first.
    m_chrome.textMid(ren, lf, t.tr("cards.activity_most", "Most played"), kList.x + 4.f, 134.f + rise, white(0.9f));
    const nxui::Rect list = lowered(kList);
    const int n = static_cast<int>(s.items.size());
    if (n == 0) {
        const std::string none = t.tr("cards.activity_none", "No activity yet");
        m_chrome.textMid(ren, lf, none, list.x + (list.width - lf.measure(none).x) * 0.5f, list.y + list.height * 0.5f, white(0.6f));
    }
    ren.pushClipRect({list.x - 6.f, list.y - 6.f, list.width + 12.f, list.height + 12.f});
    for (int i = std::max(0, static_cast<int>(s.drawn) - 1); i < n; ++i) {
        const nxui::Rect r = lowered(s.row(i));
        if (r.y > list.bottom())
            break;
        const auto& item = s.items[static_cast<std::size_t>(i)];
        const bool chosen = i == s.sel;
        ren.drawRoundedRect(r, white(chosen ? 0.18f : 0.06f), 18.f);
        if (chosen)
            ren.drawRoundedRectOutline(r.expanded(2.f), CardsChrome::accent(a), 20.f, 2.5f);
        const std::string place = std::to_string(i + 1);
        m_chrome.textMid(ren, lf, place, r.x + 30.f - lf.measure(place).x * 0.5f, r.y + r.height * 0.5f, white(i < 3 ? 1.f : 0.55f));
        const nxui::Rect pic{r.x + 56.f, r.y + 9.f, 52.f, 52.f};
        const auto icon = s.icons.find(item.id);
        if (icon != s.icons.end() && icon->second.tex) ren.drawTextureRounded(icon->second.tex.get(), pic, 10.f, white(1.f));
        else ren.drawRoundedRect(pic, white(0.12f), 10.f);
        const std::string time = hours(item.played);
        const float tw = lf.measure(time).x, x0 = pic.right() + 18.f, right = r.right() - 22.f, room = right - tw - 24.f - x0;
        m_chrome.textMid(ren, lf, time, right - tw, r.y + 26.f, white(1.f));
        if (chosen) m_chrome.textMarquee(ren, lf, item.title, x0, r.y + 26.f, room, white(1.f));
        else m_chrome.textMid(ren, lf, m_chrome.fit(lf, item.title, room), x0, r.y + 26.f, white(1.f));
        const float part = static_cast<float>(static_cast<double>(item.played) / static_cast<double>(std::max<std::uint64_t>(1, s.items.front().played)));
        const nxui::Rect bar{x0, r.y + 48.f, right - x0, 6.f};
        ren.drawRoundedRect(bar, white(0.12f), 3.f);
        ren.drawRoundedRect({bar.x, bar.y, std::max(6.f, bar.width * part), bar.height}, CardsChrome::accent(a), 3.f);
    }
    ren.popClipRect();
    if (s.most() > 0.f) {
        const float h = list.height, bar = std::max(30.f, h * static_cast<float>(kRows) / static_cast<float>(n));
        ren.drawRoundedRect({1200.f, list.y + (h - bar) * std::clamp(s.drawn / s.most(), 0.f, 1.f), 4.f, bar}, white(0.35f), 2.f);
    }
    std::vector<ui::glyph::ActionHint> hints;
    if (n > 0)
        hints.push_back({ui::glyph::button(nxui::Button::A), t.tr("cards.activity_show", "Show game")});
    hints.push_back({ui::glyph::button(nxui::Button::B), t.tr("hint.back", "Back")});
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, 1200.f, 656.f, a);
}

} // namespace cards
