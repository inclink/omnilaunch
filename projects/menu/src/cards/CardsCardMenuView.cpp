// The + menu of a card, as seen and handled (what is in it: CardsHomeCardMenu.cpp).
// One window with four tabs at most, nothing behind another menu (2.2; its
// look, 2.3): the game on the left; on the right what can be done with it, its place, its
// pictures as they are now and what is known about it.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "cards/CardsPalette.hpp"
#include "cards/CardsPages.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/PlayTime.hpp"
#include "home/HomeCore.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace cards {

namespace {
const nxui::Rect kWin{120.f, 60.f, 1040.f, 600.f};
constexpr float kSide = 300.f, kLeftW = 240.f;
const nxui::Rect kTabs{kWin.x + kSide + 28.f, kWin.y + 22.f, 684.f, 54.f};
const nxui::Rect kList{kTabs.x, kWin.y + 100.f, kTabs.width, 444.f};
constexpr float kRowH = 58.f, kGap = 12.f, kMainH = 76.f, kTallH = 78.f, kDeleteH = 54.f, kInfo = 3;
constexpr float kTileGap = 12.f, kTileW = (684.f - 3.f * kTileGap) / 4.f, kTileH = kTileW + 38.f;
} // namespace

float CardsHomeActivity::layoutCardOptions(std::vector<nxui::Rect>& out) {
    out.assign(m_cardOptItems.size(), nxui::Rect());
    std::vector<std::size_t> here; // the ones of this tab
    for (std::size_t i = 0; i < m_cardOptItems.size(); ++i)
        if (m_cardOptItems[i].tab() == m_cardOptTab) here.push_back(i);
    float y = 0.f;
    for (std::size_t k = 0; k < here.size();) {
        const auto& it = m_cardOptItems[here[k]];
        const auto* next = k + 1 < here.size() ? &m_cardOptItems[here[k + 1]] : nullptr;
        if (it.picture) {
            float x = 0.f;
            for (; k < here.size() && m_cardOptItems[here[k]].picture; ++k, x += kTileW + kTileGap)
                out[here[k]] = {x, y, kTileW, kTileH};
            y += kTileH + 14.f;
            continue;
        }
        if (it.group == 9) { // apart, at the foot of the window when there is room
            y = std::max(y + 14.f, kList.height - kDeleteH);
            out[here[k++]] = {0.f, y, (kList.width - kGap) * 0.5f, kDeleteH};
            y += kDeleteH + kGap;
            continue;
        }
        // Two on a line (2.6): one alone on it was far too wide for its words.
        const float w = (kList.width - kGap) * 0.5f;
        // One whose words do not fit in half a line takes all of it (4.3).
        const auto wide = [&](const CardOptionItem& i) { return !i.primary && i.about.empty() && m_chrome.labelFont().measure(i.label).x > w - 66.f; };
        if (wide(it)) {
            out[here[k++]] = {0.f, y, kList.width, kRowH};
            y += kRowH + kGap;
            continue;
        }
        const bool two = next && !next->picture && next->group != 9 && !wide(*next);
        const auto tall = [](const CardOptionItem& i) { return i.primary ? kMainH : i.about.empty() ? kRowH : kTallH; };
        const float h = two ? std::max(tall(it), tall(*next)) : tall(it);
        const bool main = it.primary || (two && next->primary);
        out[here[k++]] = {0.f, y, w, h};
        if (two) out[here[k++]] = {w + kGap, y, w, h};
        y += h + (main ? 14.f : kGap);
    }
    return std::max(0.f, y - kGap);
}

void CardsHomeActivity::showCardOptTab(int tab, int sel, int dir) {
    if (std::find(m_cardOptTabs.begin(), m_cardOptTabs.end(), tab) == m_cardOptTabs.end())
        tab = m_cardOptTabs.empty() ? 0 : m_cardOptTabs.front();
    if (dir != 0) {
        m_cardOptListIn = 0.f;
        m_cardOptDir = dir;
    }
    if (tab != m_cardOptTab)
        m_cardOptScroll = 0.f;
    m_cardOptTab = tab;
    m_cardOptFree = false;
    m_cardOptFinger.stop();
    const int n = static_cast<int>(m_cardOptItems.size());
    if (sel < 0 || sel >= n || m_cardOptItems[static_cast<std::size_t>(sel)].tab() != tab || tab == static_cast<int>(kInfo)) {
        sel = -1;
        for (int i = 0; i < n && sel < 0 && tab != static_cast<int>(kInfo); ++i)
            if (m_cardOptItems[static_cast<std::size_t>(i)].tab() == tab) sel = i;
    }
    m_cardOptSel = sel;
}

// Last step of opening it. The order: what is used most first, Delete last.
void CardsHomeActivity::finishCardOptions() {
    std::stable_sort(m_cardOptItems.begin(), m_cardOptItems.end(),
                     [](const CardOptionItem& a, const CardOptionItem& b) { return a.group < b.group; });
    m_cardOptTabs.clear();
    for (int tab = 0; tab < static_cast<int>(kInfo); ++tab)
        if (std::any_of(m_cardOptItems.begin(), m_cardOptItems.end(), [tab](const CardOptionItem& i) { return i.tab() == tab; }))
            m_cardOptTabs.push_back(tab);
    if (!m_cardOptSystem)
        m_cardOptTabs.push_back(static_cast<int>(kInfo));
    if (m_cardOptSwitching) { // a setting of it changed: the same window, where it was
        m_cardOptSwitching = false;
        m_cardOptOpen = true;
        return;
    }
    m_cardOptTab = 0;
    m_cardOptScroll = 0.f;
    showCardOptTab(0, 0, 0);
    m_cardOptListIn = 1.f;
    m_cardOptTabX = -1.f;
    m_cardOptIn = 0.f;
    m_popupBackdropValid = false;
    m_cardOptOpen = true;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::runCardOption(int item) {
    if (item < 0 || item >= static_cast<int>(m_cardOptItems.size()))
        return;
    const auto run = m_cardOptItems[static_cast<std::size_t>(item)].run;
    if (m_cardOptItems[static_cast<std::size_t>(item)].stays) {
        if (run) run();
        m_cardOptSwitching = true;
        openCardOptions();
        m_cardOptSwitching = false;
        return;
    }
    m_cardOptReturn = {true, m_cardOptTab, item,
                       m_selected >= 0 && m_selected < m_catalog.count() ? m_catalog.at(m_selected).app.titleId : 0};
    closeCardOptions();
    if (run) run();
}

bool CardsHomeActivity::handleCardOptionsInput(nxui::Input& in) {
    if (!m_cardOptOpen) return false;
    using B = nxui::Button;
    std::vector<nxui::Rect> at;
    const float height = layoutCardOptions(at);
    const float most = std::max(0.f, height - kList.height);
    const int n = static_cast<int>(m_cardOptItems.size());
    if (m_cardOptFree && !m_cardOptFinger.held()) m_cardOptFinger.glide(m_inputDt, m_cardOptScroll, most);
    const auto step = [&](int d) { // to the tab beside it
        const auto it = std::find(m_cardOptTabs.begin(), m_cardOptTabs.end(), m_cardOptTab);
        const int to = static_cast<int>(it - m_cardOptTabs.begin()) + d;
        if (to < 0 || to >= static_cast<int>(m_cardOptTabs.size())) return;
        showCardOptTab(m_cardOptTabs[static_cast<std::size_t>(to)], -1, d);
        m_audio.playSfx(Sfx::Navigate);
    };

    // By finger: a press on what is there; a drag moves the list.
    if (in.touchDown() || in.isTouching() || in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        if (in.touchDown()) {
            if (most > 0.f && kList.contains(x, y)) m_cardOptFinger.down(y, m_time);
            else m_cardOptFinger.stop();
            if (!kWin.contains(x, y)) {
                m_cardOptReturn.valid = false;
                closeCardOptions();
            }
            return true;
        }
        if (in.isTouching()) {
            if (m_cardOptFinger.drag(y, m_time, m_cardOptScroll, most)) m_cardOptFree = true;
            return true;
        }
        if ((m_cardOptFinger.held() && m_cardOptFinger.up(m_time)) || !in.tapped())
            return true; // it was moving the list
        for (std::size_t i = 0; i < m_cardOptTabRects.size() && i < m_cardOptTabs.size(); ++i)
            if (m_cardOptTabRects[i].contains(x, y)) {
                if (m_cardOptTabs[i] != m_cardOptTab) {
                    showCardOptTab(m_cardOptTabs[i], -1, m_cardOptTabs[i] > m_cardOptTab ? 1 : -1);
                    m_audio.playSfx(Sfx::Navigate);
                }
                return true;
            }
        if (kList.contains(x, y))
            for (int i = 0; i < n; ++i) {
                const nxui::Rect& r = at[static_cast<std::size_t>(i)];
                if (r.width > 0.f && nxui::Rect{kList.x + r.x, kList.y + r.y - m_cardOptScroll, r.width, r.height}.contains(x, y)) {
                    m_cardOptSel = i;
                    runCardOption(i);
                    return true;
                }
            }
        return true;
    }

    if (in.isDown(B::L) || in.isDown(B::R)) {
        step(in.isDown(B::R) ? 1 : -1);
        return true;
    }
    const int dy = in.isStep(B::DUp) || in.isStep(B::LStickU) ? -1 : in.isStep(B::DDown) || in.isStep(B::LStickD) ? 1 : 0;
    const int dx = in.isStep(B::DLeft) || in.isStep(B::LStickL) ? -1 : in.isStep(B::DRight) || in.isStep(B::LStickR) ? 1 : 0;
    if ((dx || dy) && m_cardOptSel >= 0 && m_cardOptSel < n) {
        // The nearest one that way; past the last one, a new press goes round
        // (up and down) or to the next tab (left and right).
        const nxui::Rect& me = at[static_cast<std::size_t>(m_cardOptSel)];
        int best = -1, far = -1;
        float bestAt = 1e9f, farAt = -1.f;
        for (int i = 0; i < n; ++i) {
            const nxui::Rect& r = at[static_cast<std::size_t>(i)];
            if (i == m_cardOptSel || r.width <= 0.f) continue;
            const float ax = (r.x + r.width * 0.5f) - (me.x + me.width * 0.5f), ay = r.y - me.y;
            if (dx) {
                if (std::fabs(ay) < 1.f && ax * static_cast<float>(dx) > 0.f && std::fabs(ax) < bestAt) { bestAt = std::fabs(ax); best = i; }
            } else {
                const float along = ay * static_cast<float>(dy);
                if (along > 1.f && along + std::fabs(ax) * 0.01f < bestAt) { bestAt = along + std::fabs(ax) * 0.01f; best = i; }
                if (along < -1.f && -along - std::fabs(ax) * 0.01f > farAt) { farAt = -along - std::fabs(ax) * 0.01f; far = i; }
            }
        }
        if (best < 0 && dy && !in.isRepeating()) best = far;
        if (best >= 0) {
            m_cardOptSel = best;
            m_cardOptFree = false;
            m_cardOptFinger.stop();
            m_audio.playSfx(Sfx::Navigate);
        } else if (dx && !in.isRepeating()) {
            step(dx);
        }
    } else if (dx && !in.isRepeating()) {
        step(dx);
    }
    if (in.isDown(B::B) || in.isDown(B::Plus)) {
        m_cardOptReturn.valid = false; // closed on purpose: nothing to come back to
        closeCardOptions();
        return true;
    }
    if (in.isDown(B::A))
        runCardOption(m_cardOptSel);
    return true;
}

void CardsHomeActivity::drawCardOptions(nxui::Renderer& ren) {
    const float a = motion::step(m_cardOptIn, m_cardOptOpen);
    if (a <= 0.f) return;
    auto& tr = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const auto white = [a](float k) { return palette::text(k * a); };
    const auto soft = [a](float k) { return palette::soft(k * a); };
    drawGlassCard(ren, kWin, 28.f, a);
    // How much of the HOME shows through follows "Menu background".
    const int glass = CardsChrome::currentGlass();
    const float solid = glass == 0 ? 0.72f : glass == 2 ? 0.98f : 0.90f;
    ren.drawRoundedRect(kWin, palette::ground(solid * a), 28.f);
    ren.pushClipRect({kWin.x, kWin.y, kSide, kWin.height});
    ren.drawRoundedRect({kWin.x, kWin.y, kSide + 60.f, kWin.height}, palette::panel(solid * a), 28.f);
    ren.popClipRect();
    const std::uint64_t id = m_cardOptTitleId;
    const CardEntry* entry = m_cardOptIndex >= 0 && m_cardOptIndex < m_catalog.count() ? &m_catalog.at(m_cardOptIndex) : nullptr;

    // ── The game ────────────────────────────────────────────────────────────
    // Its box art, on every tab and in the shape it has (2.6: the ones of a
    // Super Nintendo are wide); without one, its square tile.
    const float mid = kWin.x + kSide * 0.5f;
    const nxui::Texture* box = m_cardOptSystem ? nullptr : m_art.cover(id);
    const bool square = !box || box->width() <= 0 || box->height() <= 0;
    const float boxH = square ? kLeftW : std::clamp(kLeftW * static_cast<float>(box->height()) / static_cast<float>(box->width()), 150.f, 336.f);
    const nxui::Rect art{mid - kLeftW * 0.5f, kWin.y + 36.f, kLeftW, boxH};
    const float rad = 16.f;
    ren.drawRoundedRect({art.x - 3.f, art.y + 8.f, art.width + 6.f, art.height + 6.f}, {0.f, 0.f, 0.f, 0.34f * a}, rad + 3.f);
    const auto tile = [&](const nxui::Rect& r, float round) {
        const bool has = entry && entry->icon && entry->icon->valid();
        if (has && (!entry->system || entry->customIcon)) {
            ren.drawTextureRounded(entry->icon.get(), r, round, white(1.f));
            return;
        }
        ren.drawRoundedRect(r, {0.20f, 0.23f, 0.31f, 0.92f * a}, round);
        if (has) {
            const float side = r.width * 0.56f;
            ren.drawTextureRounded(entry->icon.get(), {r.x + (r.width - side) * 0.5f, r.y + (r.height - side) * 0.5f, side, side}, 12.f, white(1.f));
        }
    };
    if (square)
        tile(art, rad);
    else
        CardsChrome::drawCover(ren, box, art, rad, white(1.f));
    float ty = art.bottom() + 32.f;
    for (const auto& line : m_chrome.wrap(lf, m_cardOptTitle, kLeftW, square ? 3 : 2)) {
        const float w = std::min(kLeftW, lf.measure(line).x);
        m_chrome.textMarquee(ren, lf, line, mid - w * 0.5f, ty, kLeftW, white(1.f));
        ty += 28.f;
    }
    const auto kind = [&]() -> std::string {
        if (m_cardOptIsHomebrew) return tr.tr("cards.hb_kind", "Homebrew");
        if (!entry) return {};
        if (entry->isRom) return entry->author; // its console
        return entry->app.isGameCard() ? tr.tr("cards.info_cart", "Game card")
             : entry->app.isUsbGame()  ? tr.tr("cards.info_usb", "External storage") : tr.tr("cards.info_installed", "Installed");
    };
    if (!m_cardOptSystem) {
        const std::uint64_t played = m_core.config().playtimeOf(id);
        const std::string about = m_cardOptIsHomebrew ? m_cardOptAuthor
                                : played > 0          ? tr.tr("cards.played", "Played") + " " + switchu::menu::playtime::format(played)
                                                      : tr.tr("cards.not_played", "Not played yet");
        if (!about.empty()) {
            const float w = std::min(kLeftW, sf.measure(about).x);
            m_chrome.textMarquee(ren, sf, about, mid - w * 0.5f, ty + 2.f, kLeftW, soft(1.f));
            ty += 32.f;
        }
        // Open now, or what it is.
        const bool paused = !m_cardOptItems.empty() && m_cardOptItems.front().primary && m_cardOptItems.front().half;
        const std::string what = m_chrome.fit(sf, paused ? tr.tr("cards.install_paused", "Paused") : kind(), kLeftW - 28.f);
        if (!what.empty()) {
            const float w = sf.measure(what).x + 28.f;
            ren.drawRoundedRect({mid - w * 0.5f, ty - 8.f, w, 30.f}, white(0.10f), 15.f);
            m_chrome.textMid(ren, sf, what, mid - w * 0.5f + 14.f, ty + 7.f, white(0.95f));
        }
    }

    // ── The tabs ────────────────────────────────────────────────────────────
    const std::string names[4] = {tr.tr("cards.opt_tab_main", "Actions"), tr.tr("cards.opt_group_organise", "Organise"),
                                  tr.tr("cards.opt_group_pictures", "Pictures"), tr.tr("cards.opt_tab_info", "Information")};
    m_cardOptTabRects.clear();
    if (m_cardOptTabs.size() > 1) {
        const float each = kTabs.width / static_cast<float>(m_cardOptTabs.size()), cy = kTabs.y + 26.f, line = 68.f;
        ren.drawRect({kTabs.x, kTabs.bottom(), kTabs.width, 1.f}, white(0.09f));
        float toX = kTabs.x;
        for (std::size_t i = 0; i < m_cardOptTabs.size(); ++i) {
            const nxui::Rect r{kTabs.x + each * static_cast<float>(i), kTabs.y - 6.f, each, kTabs.height + 12.f};
            m_cardOptTabRects.push_back(r);
            const bool chosen = m_cardOptTabs[i] == m_cardOptTab;
            if (chosen) toX = r.x + (each - line) * 0.5f;
            const std::string name = m_chrome.fit(lf, names[m_cardOptTabs[i]], each - 14.f);
            m_chrome.textMid(ren, lf, name, r.x + (each - lf.measure(name).x) * 0.5f, cy, chosen ? white(1.f) : soft(0.9f));
        }
        m_cardOptTabX = m_cardOptTabX < 0.f ? toX : m_cardOptTabX + (toX - m_cardOptTabX) * 0.28f;
        ren.drawRoundedRect({m_cardOptTabX, kTabs.bottom() - 4.f, line, 4.f}, CardsChrome::accent(a), 2.f);
    }

    // ── What the tab has ────────────────────────────────────────────────────
    m_cardOptListIn = std::min(1.f, m_cardOptListIn + 1.f / 13.f);
    const float in = 1.f - (1.f - m_cardOptListIn) * (1.f - m_cardOptListIn) * (1.f - m_cardOptListIn);
    const float slide = 46.f * (1.f - in) * static_cast<float>(m_cardOptDir), la = a * in;
    const auto ink = [la](float k) { return palette::text(k * la); };

    if (m_cardOptTab == static_cast<int>(kInfo)) {
        std::vector<std::pair<std::string, std::string>> facts;
        const auto fact = [&](const std::string& label, const std::string& value) {
            if (!value.empty()) facts.emplace_back(label, value);
        };
        fact(tr.tr("cards.info_kind", "Kind"), kind());
        if (m_cardOptIsHomebrew) {
            fact(tr.tr("cards.info_author", "Author"), m_cardOptAuthor);
            fact(tr.tr("cards.info_version", "Version"), m_cardOptVersion);
            if (entry) fact(tr.tr("cards.info_file", "File"), entry->homebrewPath.substr(std::min(entry->homebrewPath.size(), std::size_t{5})));
        } else {
            const bool known = m_details.titleId == id;
            const std::uint64_t played = m_core.config().playtimeOf(id);
            fact(tr.tr("cards.info_played", "Time played"), played > 0 ? switchu::menu::playtime::format(played) : tr.tr("cards.not_played", "Not played yet"));
            if (known && m_details.lastPlayed && *m_details.lastPlayed > 0)
                fact(tr.tr("cards.info_last", "Last played"), lastPlayedText(*m_details.lastPlayed));
            fact(tr.tr("cards.info_version", "Version"), !m_cardOptVersion.empty() ? m_cardOptVersion : known ? m_details.version : std::string());
            if (known && m_details.sizeBytes > 0) { // game, update and DLC together
                char size[32];
                const double b = static_cast<double>(m_details.sizeBytes);
                if (b >= 1024.0 * 1024.0 * 1024.0) std::snprintf(size, sizeof(size), "%.1f GB", b / (1024.0 * 1024.0 * 1024.0));
                else std::snprintf(size, sizeof(size), "%.0f MB", b / (1024.0 * 1024.0));
                fact(tr.tr("cards.info_size", "Size"), size);
            }
            if (known && !(entry && entry->isRom)) {
                std::string extra = m_details.hasUpdate ? tr.tr("cards.info_update", "Update") : std::string();
                if (m_details.hasDlc) extra += (extra.empty() ? "" : " + ") + tr.tr("cards.info_dlc", "DLC");
                fact(tr.tr("cards.info_extras", "Extras"), extra.empty() ? tr.tr("cards.info_none", "None") : extra);
            }
            if (entry && entry->isRom) fact(tr.tr("cards.info_file", "File"), entry->romPath.substr(std::min(entry->romPath.size(), std::size_t{5})));
        }
        // Blocks, two on a line; one too long for half a line takes all of it.
        constexpr float kBlockH = 92.f;
        const float half = (kList.width - kGap) * 0.5f;
        float x = 0.f, y = 0.f;
        for (std::size_t i = 0; i < facts.size(); ++i) {
            const auto& [label, value] = facts[i];
            const bool wide = lf.measure(value).x > half - 44.f;
            if (wide && x > 0.f) {
                x = 0.f;
                y += kBlockH + kGap;
            }
            if (y + kBlockH > kList.height + 1.f) break;
            const nxui::Rect r{kList.x + slide + x, kList.y + y, wide ? kList.width : half, kBlockH};
            ren.drawRoundedRect(r, palette::row(la), 16.f);
            m_chrome.textMid(ren, sf, label, r.x + 22.f, r.y + 28.f, palette::soft(la));
            m_chrome.textMarquee(ren, lf, value, r.x + 22.f, r.y + 61.f, r.width - 44.f, ink(1.f));
            if (wide || x > 0.f) {
                x = 0.f;
                y += kBlockH + kGap;
            } else {
                x = half + kGap;
            }
        }
    } else {
        std::vector<nxui::Rect> at;
        const float height = layoutCardOptions(at), most = std::max(0.f, height - kList.height);
        if (!m_cardOptFree) {
            // The chosen one in view, with a little of what comes next.
            float to = m_cardOptScroll;
            if (m_cardOptSel >= 0 && m_cardOptSel < static_cast<int>(at.size())) {
                const nxui::Rect& r = at[static_cast<std::size_t>(m_cardOptSel)];
                if (r.y - 8.f < to) to = r.y - 8.f;
                if (r.bottom() + 24.f > to + kList.height) to = r.bottom() + 24.f - kList.height;
            }
            to = std::clamp(to, 0.f, most);
            m_cardOptScroll += (to - m_cardOptScroll) * 0.3f;
            if (std::fabs(to - m_cardOptScroll) < 0.5f) m_cardOptScroll = to;
        }
        ren.pushClipRect({kList.x - 8.f, kList.y - 6.f, kList.width + 16.f, kList.height + 12.f});
        for (std::size_t i = 0; i < m_cardOptItems.size(); ++i) {
            const auto& it = m_cardOptItems[i];
            if (at[i].width <= 0.f) continue;
            const nxui::Rect r{kList.x + at[i].x + slide, kList.y + at[i].y - m_cardOptScroll, at[i].width, at[i].height};
            if (r.bottom() < kList.y - 6.f || r.y > kList.bottom() + 6.f) continue;
            const bool chosen = static_cast<int>(i) == m_cardOptSel;
            if (it.picture) {
                // The picture as it is now, with its name under it.
                const nxui::Rect p{r.x, r.y, r.width, r.width};
                const nxui::Texture* tex = it.picture == 2 ? m_art.cover(id) : it.picture == 3 ? m_art.background(id) : it.picture == 4 ? m_art.logo(id) : nullptr;
                if (it.picture == 1) {
                    tile(p, 18.f);
                } else {
                    ren.drawRoundedRect(p, palette::row(la), 16.f);
                    if (tex && tex->valid() && it.picture == 4) {
                        const float k = std::min((p.width - 24.f) / static_cast<float>(tex->width()), (p.height - 40.f) / static_cast<float>(tex->height()));
                        const float w = tex->width() * k, h = tex->height() * k;
                        ren.drawTexture(tex, {p.x + (p.width - w) * 0.5f, p.y + (p.height - h) * 0.5f, w, h}, ink(1.f));
                    } else if (tex && tex->valid()) {
                        CardsChrome::drawCover(ren, tex, p, 18.f, ink(1.f));
                    } else if (it.icon) {
                        m_chrome.icon(ren, it.icon, p.x + p.width * 0.5f, p.y + p.height * 0.5f, 34.f, ink(0.45f));
                    }
                }
                ren.drawRoundedRectOutline(chosen ? p.expanded(4.f) : p, chosen ? CardsChrome::accent(la) : ink(0.12f), chosen ? 22.f : 18.f, chosen ? 3.f : 1.f);
                const std::string name = m_chrome.fit(sf, it.label, r.width);
                m_chrome.textMid(ren, sf, name, r.x + (r.width - sf.measure(name).x) * 0.5f, r.bottom() - 15.f, chosen ? ink(1.f) : palette::soft(la));
                continue;
            }
            const float round = 16.f, cy = r.y + r.height * 0.5f;
            if (it.group == 9) ren.drawRect({r.x, r.y - 14.f, kList.width, 1.f}, ink(0.09f));
            const nxui::Color strong = CardsChrome::accent(la);
            if (it.primary) {
                ren.drawRoundedRect(r, strong, round);
            } else {
                ren.drawRoundedRect(r, palette::row(la), round);
                if (chosen) ren.drawRoundedRect(r, it.danger ? nxui::Color(0.95f, 0.30f, 0.27f, 0.28f * la) : CardsChrome::accent(palette::kChosen * la), round);
            }
            if (chosen)
                ren.drawRoundedRectOutline(r.expanded(3.f), it.primary ? ink(0.95f) : it.danger ? palette::danger(la) : strong, round + 3.f, 2.5f);
            const nxui::Color words = it.primary ? palette::on(strong, la) : it.danger ? palette::danger(la) : ink(1.f);
            if (it.icon)
                m_chrome.icon(ren, it.icon, r.x + 34.f, cy, it.primary ? 28.f : 24.f, words);
            // "Name: value" settings show the value on the right, dimmer.
            std::string label = it.label, value;
            if (const auto colon = label.find(": "); colon != std::string::npos) {
                value = label.substr(colon + 2);
                label.resize(colon);
            }
            float right = r.right() - 22.f;
            if (it.opens) {
                const nxui::Color k = ink(0.45f);
                ren.drawLine({right - 7.f, cy - 6.f}, {right - 1.f, cy}, k, 2.2f);
                ren.drawLine({right - 1.f, cy}, {right - 7.f, cy + 6.f}, k, 2.2f);
                right -= 20.f;
            }
            if (!value.empty()) {
                const float vw = std::min(sf.measure(value).x, r.width * 0.42f);
                m_chrome.textMarquee(ren, sf, value, right - vw, cy, vw, chosen ? ink(0.85f) : palette::soft(la));
                right -= vw + 14.f;
            }
            const float tx = r.x + 64.f;
            const float ly = it.about.empty() ? cy : cy - 12.f, ay = cy + 15.f;
            if (chosen) m_chrome.textMarquee(ren, lf, label, tx, ly, right - tx, words);
            else m_chrome.textMid(ren, lf, m_chrome.fit(lf, label, right - tx), tx, ly, words);
            if (!it.about.empty() && chosen) m_chrome.textMarquee(ren, sf, it.about, tx, ay, right - tx, ink(0.8f));
            else if (!it.about.empty()) m_chrome.textMid(ren, sf, m_chrome.fit(sf, it.about, right - tx), tx, ay, palette::soft(la));
        }
        ren.popClipRect();
        if (m_cardOptScroll < most - 1.f) // there is more below
            ren.drawGradientRect({kList.x - 8.f, kList.bottom() - 24.f, kList.width + 16.f, 30.f}, palette::ground(0.f), palette::ground(0.75f * la));
    }
    std::vector<ui::glyph::ActionHint> hints;
    if (m_cardOptSel >= 0)
        hints.push_back({ui::glyph::button(nxui::Button::A), tr.tr("hint.select", "Select")});
    if (m_cardOptTabs.size() > 1)
        hints.push_back({ui::glyph::button(nxui::Button::L) + " " + ui::glyph::button(nxui::Button::R), tr.tr("hint.tab", "Tab")});
    hints.push_back({ui::glyph::button(nxui::Button::B), tr.tr("hint.back", "Back")});
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, kWin.right() - 28.f, kWin.bottom() - 14.f, a);
}

} // namespace cards
