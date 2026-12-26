// Library (OmniLaunch-Mod). The HOME row shows only the last ones used and
// ends in a "Library" tile, as on the PS5. That tile opens this full-screen
// grid with all of them, in the order chosen with Y. The same on every page
// (games, retro systems, homebrew, media...): it is the page of CardsCatalog
// in library mode, so icons, launch and the running badge work as on the row.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsLayout.hpp"
#include "cards/CardsPages.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>

namespace cards {

namespace {
constexpr float kRepeatDelay = 0.35f; // as on the HOME row
constexpr float kRepeatRate = 0.09f;
constexpr const char* kReturnStateFile = "sdmc:/config/OmniLaunch/return_view.txt";
}

void CardsHomeActivity::saveReturnState() {
    std::error_code ec;
    std::filesystem::remove(kReturnStateFile, ec);
    // One line: "<library|row> <time> <page> <focused id hex> <panel index>".
    std::uint64_t focus = (m_selected >= 0 && m_selected < m_catalog.count())
        ? m_catalog.at(m_selected).app.titleId : 0;
    int panel = m_panelZone ? m_panelIndex : -1;
    int page = m_page;
    bool library = m_libraryOpen;
    // Launched by a bottom-bar shortcut a moment ago: come back to it.
    if (m_launchOrigin.valid && m_time - m_launchOriginAt < 5.f) {
        focus = m_launchOrigin.focusId;
        panel = m_launchOrigin.panel;
        page = m_launchOrigin.page;
        library = false;
    }
    m_launchOrigin.valid = false;
    if (FILE* f = std::fopen(kReturnStateFile, "w")) {
        std::fprintf(f, "%s %lld %d %016llX %d\n", library ? "library" : "row",
                     static_cast<long long>(std::time(nullptr)), page,
                     static_cast<unsigned long long>(focus), panel);
        std::fclose(f);
    }
}

void CardsHomeActivity::loadReturnState() {
    m_returnToLibrary = false;
    m_returnOrigin = {};
    FILE* f = std::fopen(kReturnStateFile, "r");
    if (!f)
        return;
    char word[16] = {};
    long long at = 0;
    int page = -1, panel = -1;
    unsigned long long focus = 0;
    const int got = std::fscanf(f, "%15s %lld %d %llx %d", word, &at, &page, &focus, &panel);
    std::fclose(f);
    // Kept (OmniLaunch-Mod): a menu opened by HOME and closed again before it
    // was ready used to eat it, so quitting the game later lost its tab. The
    // next launch overwrites it.
    const long long now = static_cast<long long>(std::time(nullptr));
    const bool fresh = got >= 2 && at > 0 && now >= at && now - at < 12LL * 3600LL;
    if (!fresh)
        return;
    m_returnToLibrary = std::string(word) == "library";
    if (got >= 5 && page >= 0) {
        m_returnOrigin.valid = true;
        m_returnOrigin.page = page;
        m_returnOrigin.focusId = focus;
        m_returnOrigin.panel = panel;
        DebugLog::log("[cards] return origin: page %d focus %016llX panel %d%s", page, focus, panel,
                      m_returnToLibrary ? " (library)" : "");
    }
}

void CardsHomeActivity::showLibraryCard(int index) {
    m_selected = std::max(0, index);
    m_scroll = static_cast<float>(m_selected);
    m_libraryScroll = layout::libraryTarget(m_selected, 0.f);
}

int CardsHomeActivity::findCard(std::uint64_t id) {
    int index = m_catalog.indexOf(id);
    if (index < 0 && m_catalog.onlyInLibrary(id)) {
        openLibrary(true);
        index = m_catalog.indexOf(id);
        showLibraryCard(index);
    }
    return index;
}

void CardsHomeActivity::resumeLibrary(std::uint64_t id) {
    // The files of a page (ROMs, homebrew) arrive a moment after it: asked
    // again then.
    if (!m_returnToLibrary || m_libraryOpen || m_catalog.indexOf(pages::libraryId()) < 0)
        return;
    m_returnToLibrary = false;
    openLibrary(true);
    showLibraryCard(id != 0 ? m_catalog.indexOf(id) : -1);
}

void CardsHomeActivity::openLibrary(bool quiet) {
    if (m_libraryOpen)
        return;
    m_libraryOpen = true;
    m_libraryOutAt = -1.f;
    m_libraryPage = m_page;
    m_returnToLibrary = false;
    m_libraryIn = m_time; // open time, for the fade-in
    m_libraryScroll = 0.f;
    m_topZone = false;
    m_panelZone = false;
    m_catalog.setLibraryMode(true);
    m_catalog.setPage(m_libraryPage, m_core.config());
    m_selected = 0;
    m_scroll = 0.f;
    if (!quiet)
        m_audio.playSfx(Sfx::ModalShow);
    else
        m_libraryIn = m_time - 1.f; // already there: no fade-in
    m_waitRelease = !quiet; // the A that opened it must not launch the first game
    DebugLog::log("[cards] library open (%d entries, page %d)", m_catalog.count(), m_libraryPage);
}

void CardsHomeActivity::closeLibrary() {
    if (!m_libraryOpen)
        return;
    const bool played = m_libraryOutAt >= 0.f; // it already went out, with its sound
    m_libraryOpen = false;
    m_libraryOutAt = -1.f;
    m_pick = false;
    m_libraryClosedAt = m_time; // the row springs back in
    m_catalog.setLibraryMode(false);
    m_catalog.setPage(m_libraryPage, m_core.config());
    const int lib = m_catalog.indexOf(pages::libraryId());
    m_selected = lib >= 0 ? lib : 0;
    m_scroll = static_cast<float>(m_selected);
    if (!played)
        m_audio.playSfx(Sfx::ModalHide);
    m_waitRelease = true;
}

// B: it goes as it came, backwards, and then the row comes in (2.7).
void CardsHomeActivity::leaveLibrary() {
    if (!m_libraryOpen || m_libraryOutAt >= 0.f)
        return;
    if (!m_core.config().cards.motion) {
        closeLibrary();
        return;
    }
    m_libraryOutAt = m_time;
    m_audio.playSfx(Sfx::ModalHide);
}

namespace {
constexpr float kLibraryOut = 0.40f;
} // namespace

void CardsHomeActivity::updateLibraryOut() {
    if (m_libraryOutAt >= 0.f && (m_time - m_libraryOutAt >= kLibraryOut || !m_libraryOpen))
        closeLibrary();
}

bool CardsHomeActivity::libraryCellRect(int index, nxui::Rect& out) const {
    if (index < 0)
        return false;
    const int col = index / layout::kLibRows, row = index % layout::kLibRows;
    const float x = layout::kLibX + (static_cast<float>(col) - m_libraryScroll) * layout::kLibPitchX;
    if (x < -layout::kLibPitchX || x > 1280.f)
        return false;
    out = {x, layout::kLibTop + static_cast<float>(row) * layout::kLibPitchY, layout::kLibTile, layout::kLibTile};
    return true;
}

void CardsHomeActivity::handleLibraryInput() {
    auto& in = app().input();
    using B = nxui::Button;
    if (m_libraryOutAt >= 0.f)
        return; // on its way out
    const int n = m_catalog.count();
#ifdef SWITCHU_MENU
    if (m_pick && handlePick(in))
        return;
#endif
    if (in.isDown(B::Plus) && n > 0) {
        openCardOptions();
        return;
    }
    if (in.isDown(B::B)) {
        leaveLibrary();
        return;
    }
    if (in.isDown(B::Y)) {
        // Recent -> A-Z -> most played -> recent.
        auto& cfg = m_core.config();
        cfg.cardsSort = cfg.cardsSort == 0 ? 1 : cfg.cardsSort == 1 ? 2 : 0;
        // A new order starts at its beginning: the view stays at the top,
        // on the first game (OmniLaunch-Mod), not on wherever the old one went.
        m_catalog.sort(cfg);
        m_selected = 0;
        m_scroll = 0.f;
        m_libraryScroll = 0.f;
        m_audio.playSfx(Sfx::SpaceChange);
        saveConfig("library sort");
        return;
    }
    if (n == 0)
        return;
    if (in.isDown(B::A)) {
        activateSelected();
        return;
    }
#ifdef SWITCHU_MENU
    if (in.isDown(B::X) && isRunningCard(m_catalog.at(m_selected).app.titleId)) {
        confirmCloseSuspended();
        return;
    }
#endif
    // Held down it keeps going, as on the row: a library can have thousands.
    const auto held = [&in](B a, B b, B c) { return in.isHeld(a) || in.isHeld(b) || in.isHeld(c); };
    constexpr int kRows = layout::kLibRows;
    const int step = heldStep(held(B::DLeft, B::LStickL, B::RStickL)    ? -kRows
                              : held(B::DRight, B::LStickR, B::RStickR) ? kRows
                              : held(B::DUp, B::LStickU, B::RStickU)    ? -1
                              : held(B::DDown, B::LStickD, B::RStickD)  ? 1
                                                                        : 0,
                              kRepeatDelay, kRepeatRate);
    int next = m_selected;
    if (step == 1 || step == -1) { // within its column
        const int row = m_selected % kRows + step;
        if (row >= 0 && row < kRows && m_selected + step < n) next = m_selected + step;
    } else if (step < 0) {
        next = m_selected + step >= 0 ? m_selected + step : m_selected;
    } else if (step > 0 && m_selected / kRows < (n - 1) / kRows) {
        next = std::min(n - 1, m_selected + kRows);
    }
    if (next != m_selected) {
        m_selected = next;
        m_scroll = static_cast<float>(m_selected); // the background follows at once
        m_detailChangedAt = m_time;
        m_audio.playSfx(Sfx::Navigate);
    }

    // Touch: a finger drags the columns; a tap selects a tile, and a tap on the
    // selected one opens it.
    if (in.touchDown())
        m_libraryDrag = {true, false, m_libraryScroll};
    if (m_libraryDrag.on && in.isTouching()) {
        const float dx = in.touchX() - in.touchStartX();
        if (std::abs(dx) > 14.f) m_libraryDrag.moved = true;
        if (m_libraryDrag.moved) {
            const float most = std::max(0.f, static_cast<float>((n - 1) / kRows - (layout::kLibColsVisible - 2)));
            m_libraryScroll = std::clamp(m_libraryDrag.from - dx / layout::kLibPitchX, 0.f, most);
            // The chosen one stays on screen.
            const int col = std::clamp(m_selected / kRows, static_cast<int>(std::ceil(m_libraryScroll)),
                                       static_cast<int>(std::floor(m_libraryScroll)) + layout::kLibColsVisible - 2);
            if (col != m_selected / kRows) {
                m_selected = std::min(n - 1, col * kRows + m_selected % kRows);
                m_scroll = static_cast<float>(m_selected);
            }
        }
    }
    if (in.touchUp()) {
        const bool dragged = m_libraryDrag.moved;
        m_libraryDrag = {};
        if (dragged)
            return;
        const float x = in.touchX(), y = in.touchY();
        for (int i = 0; i < n; ++i) {
            nxui::Rect r;
            if (libraryCellRect(i, r) && r.contains(x, y)) {
#ifdef SWITCHU_MENU
                if (m_pick) {
                    m_selected = i;
                    m_scroll = static_cast<float>(i);
                    togglePick(i);
                    return;
                }
#endif
                if (i == m_selected) {
                    activateSelected();
                } else {
                    m_selected = i;
                    m_scroll = static_cast<float>(i);
                    m_audio.playSfx(Sfx::Navigate);
                }
                return;
            }
        }
    }
}

void CardsHomeActivity::drawLibrary(nxui::Renderer& ren) {
    auto& tr = nxui::I18n::instance();
    const int n = m_catalog.count();
    // Out: the same, backwards.
    const bool leaving = m_libraryOutAt >= 0.f;
    const float gone = m_time - m_libraryOutAt;
    const float in = leaving ? 1.f - nxui::Easing::inOutCubic(std::clamp((gone - 0.12f) / 0.26f, 0.f, 1.f))
                             : nxui::Easing::outCubic(std::clamp((m_time - m_libraryIn) / 0.25f, 0.f, 1.f));

    // The chosen column stays on screen, smoothly.
    const float target = m_libraryDrag.moved ? m_libraryScroll : layout::libraryTarget(m_selected, m_libraryScroll);
    m_libraryScroll += (target - m_libraryScroll) * 0.25f;
    if (std::abs(target - m_libraryScroll) < 0.002f)
        m_libraryScroll = target;

    // Darker than HOME so the grid reads over any art.
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.02f, 0.03f, 0.06f, 0.62f * in));

    // Header: title + count on the left, sort and buttons on the right.
    const nxui::Color white = CardsChrome::kWhite.withAlpha(in);
    const nxui::Color dim{1.f, 1.f, 1.f, 0.65f * in};
    auto& tf = m_chrome.titleFont();
    const std::string title = m_pick ? tr.tr("cards.pick_title", "Choose what to send") : m_libraryPage == AppConfig::CardsPrefs::kGames
        ? tr.tr("cards.library", "Game library")
        : retro::pageName(m_libraryPage) + " " + tr.tr("cards.library_full", "Full library");
    ren.drawText(title, {60.f, 22.f - 10.f * (1.f - in)}, &tf, white);
    const std::string count = m_pick ? std::to_string(m_picked.size()) + " " + tr.tr("cards.pick_marked", "chosen") : std::to_string(n) + " " +
        tr.tr(m_libraryPage == AppConfig::CardsPrefs::kGames ? "cards.library_games" : "cards.library_items",
              m_libraryPage == AppConfig::CardsPrefs::kGames ? "games" : "items");
    m_chrome.textMid(ren, m_chrome.labelFont(), count, 61.f, 82.f - 10.f * (1.f - in), CardsChrome::kWhite.withAlpha(0.78f * in));
    const int sortMode = m_core.config().cardsSort;
    const std::string sortName = m_pick ? (m_picked.empty() ? tr.tr("cards.pick_all", "Choose all") : tr.tr("cards.pick_clear", "Clear"))
                               : sortMode == 1 ? tr.tr("cards.sort_title", "Title")
                               : sortMode == 2 ? tr.tr("cards.sort_played", "Most played")
                                               : tr.tr("cards.sort_recent", "Recently played");
    // Button hints: glyphs from the Switch icon font, labels in the UI font.
    auto& sf = m_chrome.smallFont();
    const float gs = 1.0f;
    const std::string gy = ui::glyph::button(nxui::Button::Y);
    const std::string gb = ui::glyph::button(nxui::Button::B);
    const std::string gp = ui::glyph::button(nxui::Button::Plus);
    const std::string back = tr.tr("hint.back", "Back");
    const std::string opts = m_pick ? tr.tr("cards.send_go", "Send") : tr.tr("hint.options", "Options");
    const float total = (m_fontIcons.measure(gy).x + m_fontIcons.measure(gb).x + m_fontIcons.measure(gp).x) * gs +
                        8.f * 3.f + sf.measure(sortName).x + sf.measure(back).x + sf.measure(opts).x + 34.f * 2.f;
    float hx = 1220.f - total;
    const float hy = 64.f;
    auto glyph = [&](const std::string& g) {
        const nxui::Vec2 m = m_fontIcons.measure(g);
        ren.drawText(g, {hx, hy - m.y * gs * 0.5f}, &m_fontIcons, white, gs);
        hx += m.x * gs + 8.f;
    };
    glyph(gp);
    m_chrome.textMid(ren, sf, opts, hx, hy, dim);
    hx += sf.measure(opts).x + 34.f;
    glyph(gy);
    m_chrome.textMid(ren, sf, sortName, hx, hy, dim);
    hx += sf.measure(sortName).x + 34.f;
    glyph(gb);
    m_chrome.textMid(ren, sf, back, hx, hy, dim);
    ren.drawRect({60.f, 112.f, 1160.f, 1.f}, nxui::Color(1.f, 1.f, 1.f, 0.14f * in));

    if (n == 0) {
        const std::string empty = tr.tr("cards.library_empty", "No games installed");
        m_chrome.textMid(ren, m_chrome.labelFont(), empty, 640.f - m_chrome.labelFont().measure(empty).x * 0.5f, 360.f,
                         dim);
        return;
    }

    // Tiles: under the header; a partial column says there is more.
    ren.pushClipRect({0.f, 118.f, 1280.f, 602.f});
    const int firstCol = std::max(0, static_cast<int>(std::floor(m_libraryScroll)) - 1);
    const int end = std::min(n, (firstCol + layout::kLibColsVisible + 3) * layout::kLibRows);
    for (int i = firstCol * layout::kLibRows; i < end; ++i) { // only the columns on screen
        nxui::Rect r;
        if (!libraryCellRect(i, r))
            continue;
        // Cascade in (OmniLaunch-Mod, the library only): tiles pop up column by
        // column, without going past their size. Out, the last ones go first.
        {
            const int col = std::clamp(i / layout::kLibRows - static_cast<int>(std::floor(m_libraryScroll)), 0, layout::kLibColsVisible);
            const int order = col * 2 + i % layout::kLibRows;
            constexpr int kLast = layout::kLibColsVisible * 2 + layout::kLibRows;
            const float t = leaving ? 1.f - std::clamp((gone - 0.010f * static_cast<float>(kLast - order)) / 0.20f, 0.f, 1.f)
                                    : std::clamp((m_time - m_libraryIn - 0.03f * static_cast<float>(order)) / 0.36f, 0.f, 1.f);
            if (t <= 0.f)
                continue;
            if (t < 1.f) {
                const float k = 0.6f + 0.4f * nxui::Easing::outCubic(t);
                const float cx = r.x + r.width * 0.5f, cy = r.y + r.height * 0.5f;
                r = {cx - r.width * k * 0.5f, cy - r.height * k * 0.5f + 34.f * (1.f - nxui::Easing::outCubic(t)),
                     r.width * k, r.height * k};
            }
        }
        const bool focused = i == m_selected;
        drawCard(ren, i, r, focused ? 1.f : 0.5f);
        if (m_pick) {
            // The mark, on the corner: a circle, with a tick when it goes.
            const bool on = std::find(m_picked.begin(), m_picked.end(), m_catalog.at(i).app.titleId) != m_picked.end();
            if (on)
                ren.drawRoundedRectOutline(r.expanded(2.f), CardsChrome::accent(0.95f * in), layout::kCardRadius + 2.f, 4.f);
            const nxui::Vec2 c{r.right() - 22.f, r.y + 22.f};
            ren.drawCircle(c, 17.f, nxui::Color(0.f, 0.f, 0.f, 0.55f * in), 32);
            if (on) {
                ren.drawCircle(c, 14.f, CardsChrome::accent(in), 32);
                for (int k = 0; k <= 12; ++k) { // two strokes
                    const float f = static_cast<float>(k) / 12.f;
                    ren.drawCircle({c.x - 6.f + 4.5f * f, c.y + 0.5f + 4.5f * f}, 1.5f, white, 10);
                    ren.drawCircle({c.x - 1.5f + 8.f * f, c.y + 5.f - 9.5f * f}, 1.5f, white, 10);
                }
            } else {
                ren.drawRoundedRectOutline({c.x - 13.f, c.y - 13.f, 26.f, 26.f}, white.withAlpha(0.7f * in), 13.f, 2.f);
            }
        }
    }
    ren.popClipRect();

    // Where one is among all of them.
    if (const int cols = (n - 1) / layout::kLibRows + 1; cols > layout::kLibColsVisible - 1) {
        const float whole = 1160.f, part = std::max(60.f, whole * static_cast<float>(layout::kLibColsVisible - 1) / static_cast<float>(cols));
        const float most = static_cast<float>(cols - (layout::kLibColsVisible - 1));
        ren.drawRoundedRect({60.f, 706.f, whole, 4.f}, nxui::Color(1.f, 1.f, 1.f, 0.10f * in), 2.f);
        ren.drawRoundedRect({60.f + (whole - part) * std::clamp(m_libraryScroll / most, 0.f, 1.f), 706.f, part, 4.f}, nxui::Color(1.f, 1.f, 1.f, 0.55f * in), 2.f);
    }

    // Name of the focused game under its tile, PS5 style.
    nxui::Rect fr;
    if (m_selected >= 0 && m_selected < n && libraryCellRect(m_selected, fr) && !leaving) {
        const std::string name = m_chrome.fit(sf, m_catalog.at(m_selected).app.title, layout::kLibTile + 22.f);
        const float w = sf.measure(name).x;
        m_chrome.textMid(ren, sf, name, fr.x + (fr.width - w) * 0.5f, fr.bottom() + 17.f, white);
    }
}

} // namespace cards
