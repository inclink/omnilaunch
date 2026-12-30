#include "cards/CardsSheet.hpp"
#include "cards/CardsChrome.hpp"
#include "cards/CardsPalette.hpp"
#include "core/ButtonGlyph.hpp"
#include <nxui/core/Font.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Renderer.hpp>
#include <nxui/core/Texture.hpp>
#ifdef SWITCHU_MENU
#include <nxui/core/GpuDevice.hpp>
#endif
#include <algorithm>
#include <cmath>

namespace cards {

namespace {
constexpr float kSingleW = 760.f;
constexpr float kSingleH = 560.f;
// Settings (2.3): the places always on the left, and on the right everything
// the chosen one has, in one list.
constexpr float kSideX = 24.f, kSideY = 24.f, kSideW = 290.f, kSideH = 672.f, kSideTop = 98.f, kSidePitch = 58.f;
constexpr float kPageX = 338.f, kPageW = 906.f; // the page keeps its size: the list of places that shrank (4.6) made it too wide
constexpr float kPageTop = 94.f, kPageBottom = 624.f, kHeadY = 62.f, kAboutY = 650.f;
constexpr float kSetRowH = 60.f, kSetHeadH = 44.f, kSetGap = 14.f; // a row, a group's title, and the air after a group
constexpr float kHeroH = 214.f; // Row::hero
constexpr float kSwitchW = 150.f; // one of the pages of a place that has their own content
constexpr float kRowH = 62.f; // OmniLaunch-Mod: air between a label and its description
constexpr int kVisibleRows = 7;
constexpr float kValueIconW = 32.f; // Row::valueIcon and its gap
constexpr float kPictureSide = 46.f; // Row::picture (Ronda 75)
constexpr float kPictureW = kPictureSide + 14.f; // and its gap before the label
// A detail longer than its row wraps instead of ending in "...": each extra
// line makes that row this much taller, up to kMaxDetailLines lines.
constexpr float kDetailLineH = 21.f;
constexpr int kMaxDetailLines = 3;
constexpr float kHeaderH = 48.f; // a group title (Row::header) and the gap above it
const nxui::Rect kWindow{170.f, 24.f, 940.f, 672.f}; // a sheet that is only one section's own content
constexpr float kRepeatDelay = 0.35f;
constexpr float kRepeatRate = 0.075f;
} // namespace

bool CardsSheet::twoColumns() const {
    return sections() > 1 && !m_sections.front().icon.empty();
}

int CardsSheet::sections() const {
    return static_cast<int>(std::count_if(m_sections.begin(), m_sections.end(), [](const Section& s) { return !s.inside; }));
}

bool CardsSheet::window() const {
    return sections() == 1 && m_sections.front().panel.draw;
}

void CardsSheet::goInside(const std::string& key) {
    const int to = find(key);
    if (to < 0 || to == m_section) return;
    m_insideFrom = m_section;
    showPage(to);
    m_focusInContent = true;
}

void CardsSheet::leaveInside() {
    showPage(std::clamp(m_insideFrom, 0, static_cast<int>(m_sections.size()) - 1));
    m_focusInContent = true;
}

int CardsSheet::visibleRows() const {
    return kVisibleRows;
}

int CardsSheet::placeOf(int section) const {
    return m_categories.empty() ? section : m_sections[static_cast<std::size_t>(section)].category;
}

int CardsSheet::places() const {
    return static_cast<int>(m_categories.empty() ? m_sections.size() : m_categories.size());
}

std::vector<int> CardsSheet::pages() const {
    std::vector<int> out;
    for (std::size_t i = 0; i < m_sections.size(); ++i)
        if (!m_sections[i].inside && (!twoColumns() || placeOf(static_cast<int>(i)) == placeOf(m_section)))
            out.push_back(static_cast<int>(i));
    return out;
}

void CardsSheet::showPage(int section) {
    m_section = section;
    m_row = 0;
    m_scroll = 0;
    m_scrollY = -1.f;
    m_free = false;
    m_finger.stop();
    m_detailLines.clear();
    clampFocus();
}

void CardsSheet::showPlace(int place) {
    for (std::size_t i = 0; i < m_sections.size(); ++i)
        if (placeOf(static_cast<int>(i)) == place) {
            showPage(static_cast<int>(i));
            if (m_nav) m_nav();
            return;
        }
}

// To the first row of the next group, or of this one and then the one before.
void CardsSheet::jumpGroup(int dir) {
    const int n = static_cast<int>(m_sections[static_cast<std::size_t>(m_section)].rows.size());
    int to = -1;
    if (dir > 0) {
        for (int i = m_row + 1; i < n && to < 0; ++i)
            if (isHeader(i)) to = i + 1;
    } else {
        for (int i = m_row - 2; i >= 0 && to < 0; --i)
            if (isHeader(i)) to = i + 1;
    }
    if (to < 0 || to >= n || to == m_row) return;
    m_row = to;
    m_scroll = to - 1; // its title at the top
    clampFocus();
    if (m_nav) m_nav();
}

void CardsSheet::leaveContent() {
    if (isInside()) leaveInside();
    else if (window()) beginClose();
    else m_focusInContent = false;
}

void CardsSheet::enterPage() {
    m_focusInContent = true;
    m_secShown = m_section;
    m_secK = 1.f;
}

float CardsSheet::rowHeight(int i) const {
    if (const auto& rows = m_sections[static_cast<std::size_t>(m_section)].rows; i >= 0 && i < static_cast<int>(rows.size()) && rows[static_cast<std::size_t>(i)].hero)
        return kHeroH;
    if (twoColumns()) // what it does is said under the list
        return isHeader(i) ? kSetHeadH + (i > 0 ? kSetGap : 0.f) : kSetRowH;
    if (isHeader(i))
        return kHeaderH;
    const int lines = i >= 0 && i < static_cast<int>(m_detailLines.size())
        ? std::clamp(m_detailLines[static_cast<std::size_t>(i)], 1, kMaxDetailLines) : 1;
    return kRowH + kDetailLineH * static_cast<float>(lines - 1);
}

float CardsSheet::rowsAreaHeight() const {
    return twoColumns() ? kPageBottom - kPageTop : kRowH * static_cast<float>(visibleRows());
}

int CardsSheet::lastVisibleFrom(int first) const {
    const int n = static_cast<int>(m_sections[static_cast<std::size_t>(m_section)].rows.size());
    const float area = rowsAreaHeight() + 0.5f;
    float used = 0.f;
    int i = std::max(0, first);
    for (; i < n; ++i) {
        used += rowHeight(i);
        if (used > area && i > first)
            break;
    }
    i = std::min(i, n);
    if (i - 1 > first && isHeader(i - 1)) // a group title alone at the bottom waits for its rows
        --i;
    return i;
}

void CardsSheet::open(std::string title, std::vector<Section> sections, int section, int row) {
    const bool refreshing = m_open && m_title == title;
    const bool ground = m_open && (m_onGround || (twoColumns() && !m_closing)); // Settings, or already over it
    const bool wasSub = m_open && m_onGround;
    m_title = std::move(title);
    const bool samePage = refreshing && section == m_section; // the list stays where it was
    m_sections = std::move(sections);
    if (m_sections.empty())
        m_sections.push_back({});
    m_section = section;
    m_row = row;
    if (!samePage) {
        m_scroll = 0;
        m_scrollY = -1.f;
        m_free = false;
        m_finger.stop();
    }
    if (!refreshing) {
        m_detailLines.clear(); // a refresh keeps the measured heights (no jump)
        m_profile = {};
    }
    if (!refreshing) {
        m_categories.clear();
        m_secShown = -1;
        m_grab = false;
        m_focusInContent = this->sections() == 1 || m_sections.front().icon.empty();
        m_panelTouch = false;
        m_onGround = ground && !twoColumns();
        m_in = wasSub && twoColumns() ? 1.f : 0.f; // back to Settings: it never left
        m_holdLeft = twoColumns() && m_in <= 0.f ? 0.20f : 0.f;
        m_fresh = true;
        m_backdropCacheValid = false;
    }
    m_open = true;
    m_closing = m_goHome = false;
    m_repeatDir = 0;
    clampFocus();
}

void CardsSheet::close() {
    // Programmatic close (a sheet replaced by another view): no animation.
    m_open = false;
    m_closing = m_goHome = false;
    m_onGround = false;
    m_backdropCacheValid = false;
}

void CardsSheet::leaveHome() {
    if (!m_open || m_closing)
        return;
    m_closing = m_goHome = true;
    m_grab = m_free = m_touching = m_panelTouch = false;
    m_finger.stop();
    m_repeatDir = 0;
}

bool CardsSheet::setRows(const std::string& key, std::vector<Row> rows) {
    const int at = find(key);
    if (at < 0) return true;
    if (m_touching || m_grab || m_closing) return false;
    auto& now = m_sections[static_cast<std::size_t>(at)].rows;
    if (at != m_section) {
        now = std::move(rows);
        return true;
    }
    const std::string chosen = m_row >= 0 && m_row < static_cast<int>(now.size()) ? now[static_cast<std::size_t>(m_row)].label : std::string();
    now = std::move(rows);
    m_hits.clear(); // they were of the rows before
    for (std::size_t i = 0; i < now.size(); ++i)
        if (!now[i].header && now[i].label == chosen) {
            m_row = static_cast<int>(i);
            break;
        }
    clampFocus();
    return true;
}

// B: slide/fade out, then close (OmniLaunch-Mod: smooth in and out).
void CardsSheet::beginClose() {
    m_closing = true;
    m_repeatDir = 0;
    if (m_onClosed) m_onClosed();
}

void CardsSheet::changeRow(const Row& row, int dir) {
    row.onChange(dir);
    if (row.toggle) {
        if (m_toggled) m_toggled(row.toggle());
        else if (m_act) m_act();
    } else if (m_stepped) {
        m_stepped(dir);
    } else if (m_act) {
        m_act();
    }
}

bool CardsSheet::isHeader(int i) const {
    if (m_sections.empty())
        return false;
    const auto& rows = m_sections[static_cast<std::size_t>(std::clamp(m_section, 0, static_cast<int>(m_sections.size()) - 1))].rows;
    return i >= 0 && i < static_cast<int>(rows.size()) && rows[static_cast<std::size_t>(i)].header;
}

// The nearest row one can stand on from `i`, looking `dir` first (group
// titles are skipped); `i` itself when there is none.
int CardsSheet::standable(int i, int dir) const {
    const int n = static_cast<int>(m_sections[static_cast<std::size_t>(m_section)].rows.size());
    for (int j = i; j >= 0 && j < n; j += dir)
        if (!isHeader(j))
            return j;
    for (int j = i; j >= 0 && j < n; j -= dir)
        if (!isHeader(j))
            return j;
    return i;
}

void CardsSheet::clampFocus() {
    m_section = std::clamp(m_section, 0, static_cast<int>(m_sections.size()) - 1);
    const int n = static_cast<int>(m_sections[static_cast<std::size_t>(m_section)].rows.size());
    m_row = n > 0 ? standable(std::clamp(m_row, 0, n - 1), 1) : 0;
    m_scroll = std::min(m_scroll, std::max(0, n - 1));
    if (m_row < m_scroll)
        m_scroll = m_row;
    m_scroll = std::max(0, m_scroll);
    while (m_scroll < m_row && m_row >= lastVisibleFrom(m_scroll))
        ++m_scroll;
    // The group title right above the focus stays in sight.
    if (m_scroll == m_row && isHeader(m_row - 1))
        --m_scroll;
}

void CardsSheet::moveRow(int dir) {
    const int n = static_cast<int>(m_sections[static_cast<std::size_t>(m_section)].rows.size());
    if (n == 0)
        return;
    int next = std::clamp(m_row + dir, 0, n - 1);
    while (isHeader(next) && next + dir >= 0 && next + dir < n)
        next += dir;
    if (isHeader(next)) { // only titles past this row: show them, stay put
        next = m_row;
        if (dir < 0 && m_scroll > 0) {
            m_scroll = 0;
            clampFocus();
        }
    }
    if (next != m_row) {
        m_row = next;
        clampFocus();
        if (m_nav) m_nav();
    }
}

nxui::Rect CardsSheet::panelArea() const {
    if (window())
        return {(1280.f - 876.f) * 0.5f, 84.f, 876.f, 548.f}; // the same size
    return {kPageX + 15.f, 96.f, kPageW - 30.f, 548.f};
}

// A section with its own content: true if the frame's input was for it.
bool CardsSheet::handlePanel(nxui::Input& in) {
    const Panel panel = m_sections[static_cast<std::size_t>(m_section)].panel; // a copy: it may open another sheet
    if (!panel.draw || !panel.input)
        return false;
    if (panel.busy && panel.busy()) {
        m_focusInContent = true;
        panel.input(in);
        return true;
    }
    if (in.touchDown())
        m_panelTouch = panelArea().contains(in.touchX(), in.touchY());
    if (m_panelTouch) {
        m_focusInContent = true;
        if (!in.isTouching())
            m_panelTouch = false; // this frame, the finger went up
        panel.input(in);
        return true;
    }
    if (!m_focusInContent || in.isTouching() || in.touchUp() || m_touching)
        return false;
    using B = nxui::Button;
    if (in.isDown(B::L) || in.isDown(B::R) || in.isDown(B::ZL) || in.isDown(B::ZR))
        return window() || isInside(); // another section, where there is
    if (panel.input(in))
        return true;
    if (window())
        return !in.isDown(B::B); // nothing beside it
    if (in.isStep(B::DLeft) || in.isStep(B::LStickL)) {
        if (isInside()) leaveInside(); // one step back, not two
        else m_focusInContent = false;
        if (m_nav) m_nav();
        return true;
    }
    return !in.isDown(B::B); // B: back to the sections, or out
}

bool CardsSheet::handleInput(nxui::Input& in, float dt) {
    if (!m_open)
        return false;
    if (m_closing)
        return true;
    using B = nxui::Button;
    if (m_free && !in.isTouching())
        for (const B b : {B::DUp, B::DDown, B::DLeft, B::DRight, B::LStickU, B::LStickD, B::LStickL, B::LStickR, B::A, B::B, B::Y, B::ZL, B::ZR})
            if (in.isDown(b)) { // the buttons have it again
                m_free = false;
                m_finger.stop();
            }
    if (m_grab && !(in.isDown(B::DUp) || in.isDown(B::LStickU) || in.isDown(B::DDown) || in.isDown(B::LStickD) ||
                    in.isDown(B::A) || in.isDown(B::B) || in.isDown(B::Y)))
        return true; // carrying a row: nothing else
    if (m_grab)
        goto carry;
    if (handlePanel(in))
        return true;
    if (isInside() && in.isDown(B::B)) {
        leaveInside();
        if (m_nav) m_nav();
        return true;
    }

    if (sections() > 1) {
        const std::vector<int> here = pages();
        const int n = static_cast<int>(here.size()), all = places(), place = placeOf(m_section);
        const auto turn = [&](int d) { // among the pages of this place
            const int at = static_cast<int>(std::find(here.begin(), here.end(), m_section) - here.begin());
            showPage(here[static_cast<std::size_t>((at + n + d) % n)]);
            if (m_nav) m_nav();
        };
        const int shoulder = in.isDown(B::L) ? -1 : in.isDown(B::R) ? 1 : 0, trigger = in.isDown(B::ZL) ? -1 : in.isDown(B::ZR) ? 1 : 0;
        if (shoulder || trigger) {
            if (!twoColumns()) turn(shoulder ? shoulder : trigger);
            else if (shoulder) showPlace((place + all + shoulder) % all);
            else if (n > 1) turn(trigger);
            else if (m_focusInContent) jumpGroup(trigger);
            return true;
        }
        if (in.isDown(B::B)) {
            if (m_focusInContent && twoColumns()) {
                m_focusInContent = false;
                m_repeatDir = 0;
                if (m_nav) m_nav();
                return true;
            }
            beginClose();
            return true;
        }
        if (!m_focusInContent) {
            if (in.isStep(B::DUp) || in.isStep(B::LStickU)) {
                if (place > 0) showPlace(place - 1);
                return true;
            }
            if (in.isStep(B::DDown) || in.isStep(B::LStickD)) {
                if (place + 1 < all) showPlace(place + 1);
                return true;
            }
            if (in.isDown(B::DRight) || in.isDown(B::LStickR) || in.isDown(B::A)) {
                m_focusInContent = true;
                m_row = 0;
                m_scroll = 0;
                clampFocus();
                if (m_act) m_act();
                return true;
            }
            if (!in.isTouching() && !in.touchUp() && !m_touching) return true;
        }
    } else {
        if (in.isDown(B::B) || (window() && in.touchDown() && !kWindow.contains(in.touchX(), in.touchY()))) {
            beginClose();
            return true;
        }
    }

    if (handleTouch(in))
        return true;

carry:
    if (m_grab) {
        // Carrying a row: Up / Down move it, A / B / Y put it down.
        auto& list = m_sections[static_cast<std::size_t>(m_section)].rows;
        const bool u = in.isDown(B::DUp) || in.isDown(B::LStickU);
        const bool d = in.isDown(B::DDown) || in.isDown(B::LStickD);
        if ((u || d) && m_row < static_cast<int>(list.size()) && list[static_cast<std::size_t>(m_row)].onMove) {
            const auto mv = list[static_cast<std::size_t>(m_row)].onMove;
            if (mv(u ? -1 : 1)) { // the owner reopened the sheet with the row moved
                m_grab = true;
                if (m_nav) m_nav();
            }
        }
        if (in.isDown(B::A) || in.isDown(B::B) || in.isDown(B::Y)) {
            m_grab = false;
            if (m_act) m_act();
        }
        return true;
    }
    auto& rows = m_sections[static_cast<std::size_t>(m_section)].rows;
    const bool up = in.isHeld(B::DUp) || in.isHeld(B::LStickU);
    const bool down = in.isHeld(B::DDown) || in.isHeld(B::LStickD);
    const int dir = up == down ? 0 : (up ? -1 : 1);
    if (dir != 0 && dir != m_repeatDir) {
        m_repeatDir = dir;
        m_repeatTimer = kRepeatDelay;
        moveRow(dir);
    } else if (dir != 0) {
        m_repeatTimer -= dt;
        if (m_repeatTimer <= 0.f) {
            m_repeatTimer = kRepeatRate;
            moveRow(dir);
        }
    } else {
        m_repeatDir = 0;
    }
    if (rows.empty())
        return true;

    // Copy: a handler may reopen the sheet and replace `rows`.
    Row row = rows[static_cast<std::size_t>(m_row)];
    if (row.active && !row.active()) { // waits on another setting: nothing to change
        row.onChange = {};
        row.onA = {};
    }
    const bool l = in.isDown(B::DLeft) || in.isDown(B::LStickL);
    const bool r = in.isDown(B::DRight) || in.isDown(B::LStickR);

    if (l && !row.onChange && sections() > 1) {
        m_focusInContent = false;
        if (m_nav) m_nav();
        return true;
    }

    if ((l || r) && row.onChange) {
        changeRow(row, l ? -1 : 1);
        return true;
    }
    if (in.isDown(B::Y) && row.onMove) {
        m_grab = true;
        if (m_act) m_act();
        return true;
    }
    if (in.isDown(B::A)) {
        if (row.onA) {
            if (m_act) m_act();
            const auto run = row.onA; // a copy: it may open another sheet over this one
            run();
        } else if (row.onChange) {
            changeRow(row, 1);
        }
    }
    return true;
}

bool CardsSheet::handleTouch(nxui::Input& in) {
    const float x = in.touchX(), y = in.touchY();
    auto& list = m_sections[static_cast<std::size_t>(m_section)].rows;
    if (in.touchDown()) {
        m_touching = true;
        m_dragged = false;
        m_touchX0 = x;
        m_touchY0 = y;
        m_touchSlider = -1;
        // The rows go with the finger, point by point (Settings 3.1, the small ones 4.8).
        if (twoColumns() ? x >= kPageX - 8.f : std::abs(x - 640.f) <= kSingleW * 0.5f) m_finger.down(y, m_clock);
        else m_finger.stop();
        for (const auto& h : m_hits)
            if (h.slider.width > 0.f && nxui::Rect{h.slider.x - 18.f, h.slider.y - 26.f, h.slider.width + 36.f, h.slider.height + 52.f}.contains(x, y)) {
                m_touchSlider = h.row;
                m_focusInContent = true;
                m_row = h.row;
                dragSlider(h.row, x);
            }
        return true;
    }
    if (!m_touching)
        return false;
    if (in.isTouching()) {
        if (m_touchSlider >= 0) {
            dragSlider(m_touchSlider, x);
            return true;
        }
        float at = m_free ? m_scrollY : std::max(0.f, m_scrollY);
        if (!list.empty() && m_finger.drag(y, m_clock, at, rowsMost())) {
            m_dragged = m_free = true;
            m_scrollY = at;
            followFinger();
        } else if (!m_dragged && (std::abs(x - m_touchX0) > 14.f || std::abs(y - m_touchY0) > 14.f)) {
            m_dragged = true; // somewhere else: not a tap
        }
        return true;
    }
    // Released.
    m_touching = false;
    if (!in.touchUp())
        return true;
    if (m_finger.held() && m_finger.up(m_clock) && m_touchSlider < 0)
        m_dragged = true; // it was moving them, or stopped them
    if (m_touchSlider >= 0 || m_dragged) {
        if (m_touchSlider >= 0 && m_touchSlider < static_cast<int>(list.size())) {
            const Row row = list[static_cast<std::size_t>(m_touchSlider)];
            if (row.sliderDone) row.sliderDone();
            if (m_act) m_act();
        }
        m_touchSlider = -1;
        return true;
    }
    for (const auto& [place, box] : m_placeHits)
        if (box.contains(x, y)) {
            if (place != placeOf(m_section)) showPlace(place);
            else if (m_nav) m_nav();
            m_focusInContent = false;
            return true;
        }
    for (const auto& [s, box] : m_secHits)
        if (box.contains(x, y)) {
            if (s != m_section)
                showPage(s);
            m_focusInContent = false;
            if (m_nav) m_nav();
            return true;
        }
    for (const auto& h : m_hits) {
        if (!h.rect.contains(x, y) || h.row >= static_cast<int>(list.size()))
            continue;
        m_focusInContent = true;
        m_row = h.row;
        const Row row = list[static_cast<std::size_t>(h.row)];
        if (!usable(row)) {
            if (m_nav) m_nav();
            return true;
        }
        // One tap does it, as on a phone: a switch flips, a value steps (the
        // left half of it back, the right half on), a button acts.
        if (row.onA) {
            if (m_act) m_act();
            const auto run = row.onA; // a copy: it may open another sheet over this one
            run();
        } else if (row.onChange && !row.slider) {
            const int dir = (h.value.width > 0.f && x < h.value.x + h.value.width * 0.5f) ? -1 : 1;
            changeRow(row, dir);
        } else if (m_nav) {
            m_nav();
        }
        return true;
    }
    return true;
}

float CardsSheet::rowsMost() const {
    float all = 0.f;
    const int n = static_cast<int>(m_sections[static_cast<std::size_t>(m_section)].rows.size());
    for (int i = 0; i < n; ++i) all += rowHeight(i);
    return std::max(0.f, all - rowsAreaHeight());
}

// The first row and the chosen one, after the finger moved them.
void CardsSheet::followFinger() {
    const int n = static_cast<int>(m_sections[static_cast<std::size_t>(m_section)].rows.size());
    float y = 0.f;
    int first = 0;
    while (first + 1 < n && y + rowHeight(first) * 0.5f < m_scrollY) y += rowHeight(first++);
    m_scroll = first;
    const int last = lastVisibleFrom(first);
    if (m_row < first) m_row = first;
    if (m_row >= last) m_row = std::max(first, last - 1);
    if (isHeader(m_row)) m_row = standable(m_row, m_row + 1 < last ? 1 : -1);
}

void CardsSheet::dragSlider(int rowIndex, float x) {
    auto& list = m_sections[static_cast<std::size_t>(m_section)].rows;
    if (rowIndex < 0 || rowIndex >= static_cast<int>(list.size()))
        return;
    const Row row = list[static_cast<std::size_t>(rowIndex)];
    if (!row.slider || !row.onChange || !usable(row))
        return;
    nxui::Rect track;
    for (const auto& h : m_hits)
        if (h.row == rowIndex) track = h.slider;
    if (track.width <= 0.f)
        return;
    const float target = std::clamp((x - track.x) / track.width, 0.f, 1.f);
    if (row.setSlider) { // exact and smooth: no steps, no saving each move
        row.setSlider(target);
        return;
    }
    // Step toward the finger with the row's own steps (any step size).
    for (int guard = 0; guard < 60; ++guard) {
        const float v = row.slider();
        const int dir = target > v ? 1 : -1;
        row.onChange(dir);
        const float nv = row.slider();
        if (nv == v || (dir > 0 ? nv >= target : nv <= target)) {
            // Keep the closer of the last two.
            if (std::abs(nv - target) > std::abs(v - target) && nv != v)
                row.onChange(-dir);
            break;
        }
    }
}

void CardsSheet::update(float dt) {
    if (!m_open)
        return;
    dt = std::min(dt, 1.f / 30.f); // a slow frame never skips part of the way (2.9)
    m_clock += dt;
    if (m_free && !m_finger.held()) {
        float at = m_scrollY;
        if (m_finger.glide(dt, at, rowsMost())) {
            m_scrollY = at;
            followFinger();
        }
    }
    if (m_closing) {
        m_in = std::max(0.f, m_in - dt / (m_goHome ? 0.36f : twoColumns() ? 0.26f : 0.20f));
        if (m_in <= 0.f) {
            m_open = false;
            m_closing = m_goHome = false;
            m_onGround = false;
            m_backdropCacheValid = false;
        }
        return;
    }
    if (m_holdLeft > 0.f && m_in <= 0.f && m_fresh) {
        m_holdLeft -= dt;
        clampFocus();
        return;
    }
    m_in = std::min(1.f, m_in + dt / (twoColumns() ? 0.32f : 0.24f));
    // Row heights are measured while drawing; keep the focused row on screen
    // once a wrapped detail has made the rows above it taller.
    clampFocus();
}

namespace {
constexpr float kSliderW = 220.f;
// Slider (OmniLaunch-Mod) for values like volumes and dimming.
void drawSlider(nxui::Renderer& ren, float x, float cy, float v, bool focus, bool coloured, float a) {
    v = std::clamp(v, 0.f, 1.f);
    const nxui::Rect track{x, cy - 3.f, kSliderW, 6.f};
    ren.drawRoundedRect(track, nxui::Color(1.f, 1.f, 1.f, 0.20f * a), 3.f);
    if (v > 0.f)
        ren.drawRoundedRect({track.x, track.y, track.width * v, track.height},
                            (focus || coloured ? CardsChrome::accent(1.f) : nxui::Color(1.f, 1.f, 1.f, 0.85f)).withAlpha(a), 3.f);
    ren.drawCircle({track.x + track.width * v, cy}, focus ? 11.f : 9.f, nxui::Color(1.f, 1.f, 1.f, a), 28);
}

// Ronda 75: a row's picture (a song's cover), or its icon on a plain square.
void drawPicture(nxui::Renderer& ren, CardsChrome& chrome, const CardsSheet::Row& row, const nxui::Rect& box, float a) {
    const nxui::Texture* tex = row.picture ? row.picture() : nullptr;
    const float k = tex ? std::clamp(row.pictureK ? row.pictureK() : 1.f, 0.f, 1.f) : 0.f;
    if (k < 1.f) {
        ren.drawRoundedRect(box, nxui::Color(1.f, 1.f, 1.f, 0.10f * a), 8.f);
        if (!row.pictureIcon.empty())
            chrome.icon(ren, row.pictureIcon.c_str(), box.x + box.width * 0.5f, box.y + box.height * 0.5f,
                        box.width * 0.48f, nxui::Color(1.f, 1.f, 1.f, 0.55f * a * (1.f - k)));
    }
    if (tex && k > 0.f)
        CardsChrome::drawCover(ren, tex, box, 8.f, CardsChrome::kWhite.withAlpha(a * k));
}

// HomeNX on/off switch: a pill with a knob, green when on.
void drawToggle(nxui::Renderer& ren, float x, float cy, bool on, float a) {
    const nxui::Rect pill{x, cy - 16.f, 56.f, 32.f};
    ren.drawRoundedRect(pill, on ? CardsChrome::kGreen.withAlpha(a) : nxui::Color(1.f, 1.f, 1.f, 0.22f * a), 16.f);
    ren.drawCircle({on ? pill.right() - 16.f : pill.x + 16.f, cy}, 12.5f, nxui::Color(1.f, 1.f, 1.f, a), 28);
}

// Ronda 73: how a row's value is drawn. A value Left / Right steps sits
// between two arrows of its own; a row that opens a screen ends in "›".
constexpr float kStepGap = 12.f;  // between an arrow and the value
constexpr float kOpensW = 30.f;   // room for the "›" of a row that opens a screen
const char* const kLeftArrow = "\u2039";
const char* const kRightArrow = "\u203A";

bool isStepper(const CardsSheet::Row& row, const std::string& value) {
    return row.onChange && !row.slider && !row.toggle && !value.empty();
}
// Only shows something: no A, no Left / Right, no switch, no slider.
bool isInfo(const CardsSheet::Row& row) {
    return !row.onA && !row.onChange && !row.toggle && !row.slider && !row.onMove;
}
// The arrows use the label size: at the value size they were hard to see.
float stepperExtra(nxui::Font& lf) {
    return 2.f * (lf.measure(kLeftArrow).x + kStepGap);
}
// How wide what goes at the right of the words is: `valueW` the value with its
// picture, arrows and "›"; `slot` the room it takes.
struct ValueRoom { float valueW, slot; };
ValueRoom valueRoom(CardsChrome& chrome, const CardsSheet::Row& row, const std::string& value, bool icon) {
    auto& sf = chrome.smallFont();
    const float w = (value.empty() ? 0.f : sf.measure(value).x) + (icon ? kValueIconW : 0.f)
                  + (isStepper(row, value) ? stepperExtra(chrome.labelFont()) : 0.f) + (row.opens ? kOpensW : 0.f);
    // Sliders keep one width for their value ("100%" the widest): the bar no
    // longer jumps left at 100 (OmniLaunch-Mod).
    return {w, row.toggle || (row.busy && row.busy()) ? 60.f : row.slider ? std::max(w, sf.measure("100%").x) : w};
}
// What is left for the words, in a row `w` wide with `pad` at each side.
float wordRoom(const CardsSheet::Row& row, float w, float pad, float slot) {
    return w - 2.f * pad - slot - (slot > 0.f ? 18.f : 0.f) - (row.slider ? kSliderW + 16.f : 0.f) - (row.picture ? kPictureW : 0.f) - (row.onMove ? 48.f : 0.f);
}
// The lines its detail takes in a small sheet.
int detailLines(CardsChrome& chrome, const CardsSheet::Row& row, float w) {
    if (row.header || row.progress || row.detail.empty()) return 1;
    const std::string value = (row.value && !row.toggle) ? row.value() : std::string();
    const bool icon = row.valueIcon && !value.empty() && !row.valueIcon().empty();
    return std::max(1, static_cast<int>(chrome.wrap(chrome.smallFont(), row.detail, wordRoom(row, w, 16.f, valueRoom(chrome, row, value, icon).slot), kMaxDetailLines).size()));
}
// The value, its picture, its arrows and the "›" of a row that opens a
// screen, all ending at `right` (`width` as measured for the row).
void drawValue(nxui::Renderer& ren, CardsChrome& chrome, const CardsSheet::Row& row, const std::string& value,
               const std::string& icon, bool stepper, float right, float width, float cy, const nxui::Color& ink,
               const nxui::Color& arrow, float iconA) {
    auto& sf = chrome.smallFont();
    auto& lf = chrome.labelFont();
    float x = right - width;
    if (stepper) {
        chrome.textMid(ren, lf, kLeftArrow, x, cy, arrow);
        x += lf.measure(kLeftArrow).x + kStepGap;
    }
    if (!icon.empty()) {
        chrome.icon(ren, icon.c_str(), x + 12.f, cy, 26.f, CardsChrome::kWhite.withAlpha(iconA));
        x += kValueIconW;
    }
    if (!value.empty()) {
        chrome.textMid(ren, sf, value, x, cy, ink);
        x += sf.measure(value).x;
    }
    if (stepper)
        chrome.textMid(ren, lf, kRightArrow, x + kStepGap, cy, arrow);
    if (row.opens) {
        chrome.textMid(ren, lf, kRightArrow, right - kOpensW * 0.5f - lf.measure(kRightArrow).x * 0.5f + 4.f, cy,
                       arrow);
    }
}
} // namespace

void CardsSheet::render(nxui::Renderer& ren, CardsChrome& chrome) const {
    if (!m_open)
        return;
    const float a = 1.f - (1.f - m_in) * (1.f - m_in);

    m_hits.clear();
    m_secHits.clear();
    m_placeHits.clear();
    if (twoColumns()) {
        // Settings covers the screen: a calm, solid background. Nothing of the
        // HOME shows through, so it is not drawn either (covers()).
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, palette::ground(a));
        {
            const auto& rows = m_sections[static_cast<std::size_t>(m_section)].rows;
            const bool here = m_focusInContent && m_row >= 0 && m_row < static_cast<int>(rows.size()) && rows[static_cast<std::size_t>(m_row)].ground;
            if (here) m_ground = rows[static_cast<std::size_t>(m_row)].ground;
            m_groundK = std::clamp(m_groundK + (here ? 1.f / 20.f : -1.f / 14.f), 0.f, 1.f);
            if (m_groundK > 0.f && !(m_ground && m_ground(ren, a * m_groundK * m_groundK * (3.f - 2.f * m_groundK)))) m_groundK = 0.f;
        }
        chrome.setNewPerFrame(5);
        renderSide(ren, chrome, a);
        renderPage(ren, chrome, a);
        m_fresh = chrome.newLeft() < 5;
        chrome.setNewPerFrame(-1);
        return;
    }
    const float kW = window() ? kWindow.width : kSingleW;
    const float kH = window() ? kWindow.height : kSingleH;
    const float kX = (1280.f - kW) * 0.5f;
    const float kY = (720.f - kH) * 0.5f;
    const nxui::Rect p{kX, kY + 18.f * (1.f - a), kW, kH};

    // "Menu background" setting (OmniLaunch-Mod): how much of the HOME shows
    // through the sheets. Clear / Frosted / Dark.
    const int glass = CardsChrome::currentGlass();
    const float shade = glass == 0 ? 0.30f : glass == 2 ? 0.86f : 0.58f;
    constexpr float radius = 30.f;

    // Cached backdrop for sheets (HomeNX E8, C-PF-3).
    bool drawnGlass = false;
    if (m_onGround) { // from Settings: solid, and what is behind stays Settings' own
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, palette::ground(m_goHome ? a : 1.f));
        ren.drawRoundedRect(p, palette::panel(a), radius);
        drawnGlass = true;
    }
#ifdef SWITCHU_MENU
    if (!m_onGround && ren.gpu().offscreenReady()) {
        if (!m_backdropCacheValid) {
            ren.captureToOffscreenSharp();
            ren.applyBlur(2.5f, 2);
            ren.copyOffscreen(nxui::GpuDevice::OFF_SHARP_A, nxui::GpuDevice::OFF_DIALOG);
            m_backdropCacheValid = true;
        }
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.45f * a});
        ren.drawLiquidGlass(nxui::GpuDevice::OFF_DIALOG, p, radius, CardsChrome::glassTint(1.f), a, 0.35f);
        drawnGlass = true;
    }
#endif
    if (!drawnGlass) {
        ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.45f * a});
        ren.drawRoundedRect(p, {0.06f, 0.07f, 0.10f, std::max(0.86f, shade) * a}, radius);
    } else if (!m_onGround) {
        ren.drawRoundedRect(p, {0.03f, 0.04f, 0.07f, shade * a}, radius);
    }
    ren.drawRoundedRectOutline(p, {1.f, 1.f, 1.f, 0.16f * a}, radius, 1.5f);
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{0.78f, 0.80f, 0.88f, a};

    auto& tf = chrome.titleFont();
    auto& lf = chrome.labelFont();
    auto& sf = chrome.smallFont();

    const auto& shown = m_sections[static_cast<std::size_t>(m_section)];
    chrome.textMarquee(ren, tf, shown.inside ? shown.title : m_title, p.x + 32.f, p.y + 40.f, kW - 64.f, white);

    if (window()) { // its content says what the buttons do
        shown.panel.draw(ren, panelArea(), a, true);
        return;
    }
    const auto& rows = m_sections[static_cast<std::size_t>(m_section)].rows;
    if (!rows.empty()) {
        const float left = p.x + 24.f, width = kW - 48.f;
        // How tall each one is, before any moves: one that was measured only
        // when it came into sight pushed the others down.
        m_detailLines.resize(rows.size(), 0);
        for (std::size_t i = 0; i < rows.size(); ++i)
            if (m_detailLines[i] == 0)
                m_detailLines[i] = detailLines(chrome, rows[i], width);
        const float rowsTop = p.y + 78.f, view = rowsAreaHeight(), mid = p.x + kW * 0.5f;
        float all = 0.f;
        const float most = followRows(all);
        ren.pushClipRect({left - 6.f, rowsTop - 1.f, width + 12.f, view + 2.f});
        float y = rowsTop - m_scrollY;
        for (int i = 0; i < static_cast<int>(rows.size()); y += rowHeight(i++))
            if (y + rowHeight(i) > rowsTop && y < rowsTop + view)
                drawRow(ren, chrome, i, left, y, width, false, a);
        ren.popClipRect();
        clipHits(rowsTop, rowsTop + view);
        if (m_scrollY > 1.f)
            ren.drawTriangle({mid - 8.f, rowsTop - 4.f}, {mid + 8.f, rowsTop - 4.f}, {mid, rowsTop - 12.f}, dim);
        if (m_scrollY < most - 1.f)
            ren.drawTriangle({mid - 8.f, rowsTop + view + 2.f}, {mid + 8.f, rowsTop + view + 2.f}, {mid, rowsTop + view + 10.f}, dim);
    }
    drawHints(ren, chrome, p.right() - 24.f, p.bottom() - 14.f, a);
}

// Where the rows are now: with the finger, or on their way to where the chosen
// one is seen. `all` is how tall they are together.
float CardsSheet::followRows(float& all) const {
    const int n = static_cast<int>(m_sections[static_cast<std::size_t>(m_section)].rows.size());
    float to = 0.f;
    all = 0.f;
    for (int i = 0; i < n; ++i) {
        if (i == m_scroll) to = all;
        all += rowHeight(i);
    }
    const float most = std::max(0.f, all - rowsAreaHeight());
    to = std::min(to, most);
    if (m_free) return most;
    if (m_scrollY < 0.f) m_scrollY = to;
    m_scrollY += (to - m_scrollY) * 0.28f;
    if (std::fabs(to - m_scrollY) < 0.5f) m_scrollY = to;
    return most;
}

void CardsSheet::clipHits(float top, float bottom) const {
    for (auto& h : m_hits) {
        const float from = std::max(h.rect.y, top), end = std::min(h.rect.bottom(), bottom);
        if (h.slider.width > 0.f && (h.slider.y < from || h.slider.bottom() > end)) h.slider = {};
        h.rect = {h.rect.x, from, h.rect.width, std::max(0.f, end - from)};
    }
}

// One row: its picture, its name, what it is set to and how it is changed. In
// Settings what it does is said under the list, for the chosen one only.
// The quiet words with no box behind: clearer while a background shows there.
nxui::Color CardsSheet::overGround(float a) const {
    const nxui::Color from = palette::soft(a), to = palette::text(a);
    const float k = m_groundK * 0.9f;
    return {from.r + (to.r - from.r) * k, from.g + (to.g - from.g) * k, from.b + (to.b - from.b) * k, a};
}

void CardsSheet::drawRow(nxui::Renderer& ren, CardsChrome& chrome, int i, float x, float y, float w, bool settings, float a) const {
    auto& lf = chrome.labelFont();
    auto& sf = chrome.smallFont();
    const auto& row = m_sections[static_cast<std::size_t>(m_section)].rows[static_cast<std::size_t>(i)];
    const nxui::Color white = settings ? palette::text(a) : CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim = settings ? palette::soft(a) : nxui::Color(0.78f, 0.80f, 0.88f, a);
    if (row.header) {
        m_detailLines[static_cast<std::size_t>(i)] = 1;
        if (settings) {
            chrome.textMarquee(ren, sf, row.label, x + 8.f, y + rowHeight(i) - 19.f, w - 24.f, m_groundK > 0.f ? overGround(a) : dim);
            return;
        }
        chrome.textMarquee(ren, sf, row.label, x + 12.f, y + 28.f, w - 24.f, dim.withAlpha(0.7f * a));
        return;
    }
    if (row.hero) {
        m_detailLines[static_cast<std::size_t>(i)] = 1;
        const nxui::Rect all{x, y, w, rowHeight(i)};
        m_hits.push_back({i, all, {}, {}});
        const bool focus = i == m_row && (!settings || m_focusInContent);
        if (focus) {
            ren.drawRoundedRect(all, CardsChrome::accent(palette::kChosen * 0.55f * a), 16.f);
            ren.drawRoundedRectOutline(all.shrunk(1.f), CardsChrome::accent(0.9f * a), 16.f, 2.f);
        }
        row.hero(ren, all, a, focus);
        return;
    }
    const float pad = settings ? 22.f : 16.f;
    std::string value = (row.value && !row.toggle) ? row.value() : std::string();
    const bool stepper = isStepper(row, value);
    const bool on = usable(row);
    const std::string valueIcon = row.valueIcon && !value.empty() ? row.valueIcon() : std::string();
    const auto [valueW, vw] = valueRoom(chrome, row, value, !valueIcon.empty());
    const float picW = row.picture ? kPictureW : 0.f;
    const float textW = wordRoom(row, w, pad, vw);
    const std::vector<std::string> detail = settings || row.progress || row.detail.empty()
        ? std::vector<std::string>{} : chrome.wrap(sf, row.detail, textW, kMaxDetailLines);
    m_detailLines[static_cast<std::size_t>(i)] = std::max(1, static_cast<int>(detail.size()));
    const nxui::Rect r{x, y, w, rowHeight(i) - (settings ? 0.f : 6.f)};
    const float cy = r.y + r.height * 0.5f, end = r.right() - pad;
    {
        Hit h{i, r, {}, {}};
        if (row.slider) h.slider = {end - vw - 16.f - kSliderW, cy - 3.f, kSliderW, 6.f};
        if (!value.empty()) h.value = {end - valueW, r.y, valueW, r.height};
        m_hits.push_back(h);
    }
    const bool focus = i == m_row && (!settings || m_focusInContent);
    const float round = 16.f;
    if (focus && m_grab) { // picked up: lifted, with a stronger edge
        ren.drawRoundedRect({r.x, r.y + 5.f, r.width, r.height}, {0.f, 0.f, 0.f, 0.35f * a}, round);
        ren.drawRoundedRect(r, {0.22f, 0.24f, 0.30f, a}, round);
        ren.drawRoundedRectOutline(r, CardsChrome::accent(a), round, 2.5f);
    } else {
        if (focus)
            ren.drawRoundedRect(r, settings ? CardsChrome::accent(palette::kChosen * a) : nxui::Color(1.f, 1.f, 1.f, 0.14f * a), round);
        if (focus)
            ren.drawRoundedRectOutline(settings ? r.shrunk(1.f) : r, CardsChrome::accent(0.9f * a), round, 2.f);
    }
    // Ronda 73: a row that only shows something is quieter; one that waits on
    // another setting is dim; values read clearly.
    const bool info = settings && isInfo(row);
    const nxui::Color ink = info ? dim : on ? white : dim.withAlpha(0.5f * a);
    const nxui::Color valInk = info ? white : settings && on && row.onA && !focus ? dim : ink;
    const nxui::Color arrowInk = !on ? dim.withAlpha(0.4f * a) : focus ? (settings ? white : CardsChrome::accent(a)) : dim.withAlpha(0.7f * a);
    const std::string sub = row.subline && row.detail.empty() && !row.progress ? row.subline() : std::string();
    const bool twoLines = !detail.empty() || static_cast<bool>(row.progress) || static_cast<bool>(row.subline);
    if (row.picture)
        drawPicture(ren, chrome, row, {r.x + pad, cy - kPictureSide * 0.5f, kPictureSide, kPictureSide}, a);
    if (row.onMove) // a reorder handle, as on a phone
        for (int k = -1; k <= 1; ++k)
            ren.drawRoundedRect({end - 60.f - 40.f, cy + 7.f * static_cast<float>(k) - 1.5f, 22.f, 3.f}, {1.f, 1.f, 1.f, (focus ? 0.9f : 0.35f) * a}, 1.5f);
    if (row.toggle) drawToggle(ren, end - 56.f, cy, row.toggle(), on ? a : 0.4f * a);
    if (row.slider) drawSlider(ren, end - vw - 16.f - kSliderW, cy, row.slider(), focus && on, settings, on ? a : 0.4f * a);
    chrome.textMarquee(ren, lf, row.label, r.x + pad + picW, twoLines ? r.y + 18.f : cy, textW, ink);
    if (!row.badge.empty()) {
        const float bx = r.x + pad + picW + std::min(textW, lf.measure(row.label).x) + 12.f, by = twoLines ? r.y + 18.f : cy;
        ren.drawRoundedRect({bx, by - 13.f, sf.measure(row.badge).x + 20.f, 26.f}, CardsChrome::accent(0.26f * a), 13.f);
        chrome.textMid(ren, sf, row.badge, bx + 10.f, by, CardsChrome::accent(a));
    }
    if (!value.empty() || row.opens)
        drawValue(ren, chrome, row, value, valueIcon, stepper, end, valueW, cy, valInk, arrowInk, (on ? 1.f : 0.75f) * a);
    if (row.busy && row.busy())
        for (int k = 0; k < 3; ++k) {
            const float s = 0.5f + 0.5f * std::sin(m_clock * 5.2f - 0.9f * static_cast<float>(k));
            ren.drawCircle({end - 34.f + 14.f * static_cast<float>(k), cy}, 3.2f + 1.3f * s, CardsChrome::accent((0.35f + 0.65f * s) * a), 20);
        }
    if (row.progress) {
        const float f = std::clamp(row.progress(), 0.f, 1.f);
        const nxui::Rect bar{r.x + pad, r.y + 40.f, std::min(300.f, r.width * 0.5f), 6.f};
        ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.18f * a}, 3.f);
        if (f > 0.f)
            ren.drawRoundedRect({bar.x, bar.y, bar.width * f, bar.height},
                                (f >= 1.f ? CardsChrome::kGreen : CardsChrome::accent(1.f)).withAlpha(a), 3.f);
    } else {
        for (std::size_t l = 0; l < detail.size(); ++l)
            chrome.textMid(ren, sf, detail[l], r.x + pad + picW, r.y + 43.f + kDetailLineH * static_cast<float>(l), dim);
        if (!sub.empty())
            chrome.textMid(ren, sf, sub, r.x + pad + picW, r.y + 43.f, dim);
    }
}

// The places of Settings, always in sight, with the user's picture beside the
// title.
void CardsSheet::renderSide(nxui::Renderer& ren, CardsChrome& chrome, float a) const {
    auto& tf = chrome.titleFont();
    auto& lf = chrome.labelFont();
    const float dx = -24.f * (1.f - a);
    ren.drawRoundedRect({kSideX + dx, kSideY, kSideW, kSideH}, palette::panel(a * (1.f - 0.30f * m_groundK)), 24.f);
    chrome.textMarquee(ren, tf, m_title, kSideX + 24.f + dx, kHeadY, 190.f, palette::text(a));
    if (!m_profile.name.empty()) {
        const float face = 38.f;
        const nxui::Rect at{kSideX + kSideW - 24.f - face + dx, kHeadY - face * 0.5f, face, face};
        const nxui::Texture* tex = m_profile.avatar ? m_profile.avatar() : nullptr;
        if (tex && tex->valid()) {
            ren.drawTextureRounded(tex, at, face * 0.5f, CardsChrome::kWhite.withAlpha(a));
        } else {
            ren.drawCircle({at.x + face * 0.5f, kHeadY}, face * 0.5f, {1.f, 1.f, 1.f, 0.14f * a}, 32);
            const std::string first = m_profile.name.substr(0, 1);
            chrome.textMid(ren, lf, first, at.x + (face - lf.measure(first).x) * 0.5f, kHeadY, palette::text(a));
        }
    }
    const int n = places(), here = placeOf(m_section);
    const float pitch = std::min(kSidePitch, (kSideY + kSideH - 16.f - kSideTop) / static_cast<float>(std::max(1, n)));
    for (int i = 0; i < n; ++i) {
        const auto at = static_cast<std::size_t>(i);
        const std::string& name = m_categories.empty() ? m_sections[at].title : m_categories[at].title;
        const std::string& icon = m_categories.empty() ? m_sections[at].icon : m_categories[at].icon;
        const nxui::Rect r{kSideX + 12.f + dx, kSideTop + pitch * static_cast<float>(i), kSideW - 24.f, pitch - 6.f};
        m_placeHits.emplace_back(i, r);
        const bool chosen = i == here, focus = chosen && !m_focusInContent;
        if (focus) {
            ren.drawRoundedRect(r, CardsChrome::accent(palette::kChosen * a), 15.f);
            ren.drawRoundedRectOutline(r, CardsChrome::accent(a), 15.f, 2.f);
        } else if (chosen) {
            ren.drawRoundedRect(r, {1.f, 1.f, 1.f, 0.09f * a}, 15.f);
        }
        const float cy = r.y + r.height * 0.5f;
        if (!icon.empty())
            chrome.icon(ren, icon.c_str(), r.x + 30.f, cy, 25.f, focus ? palette::text(a) : chosen ? CardsChrome::accent(a) : palette::soft(a));
        chrome.textMarquee(ren, lf, name, r.x + 58.f, cy, kSideW - 94.f, chosen ? palette::text(a) : palette::soft(a));
    }
}

// The chosen place: all it has in one list, each group with its title and on a
// card of its own; under it, always in the same spot, what the chosen row does.
void CardsSheet::renderPage(nxui::Renderer& ren, CardsChrome& chrome, float a) const {
    auto& tf = chrome.titleFont();
    auto& sf = chrome.smallFont();
    constexpr float left = kPageX, width = kPageW;
    const auto& sec = m_sections[static_cast<std::size_t>(m_section)];
    const std::vector<int> here = pages();
    if (m_secShown != m_section) { // another one eases in, a little from below
        m_secShown = m_section;
        m_secK = 0.f;
    }
    m_secK = std::min(1.f, m_secK + 1.f / 12.f);
    const float k = 1.f - (1.f - m_secK) * (1.f - m_secK), ca = a * k, rise = 14.f * (1.f - k) + 18.f * (1.f - a);

    const int place = placeOf(m_section);
    const std::string& name = m_categories.empty() || sec.inside ? sec.title : m_categories[static_cast<std::size_t>(std::clamp(place, 0, places() - 1))].title;
    chrome.textMarquee(ren, tf, name, left + 6.f, kHeadY, 500.f, palette::text(a));
    if (here.size() > 1 && !sec.inside) { // with their own content: one or the other
        const float w = kSwitchW * static_cast<float>(here.size());
        const nxui::Rect box{left + width - w, kHeadY - 20.f, w, 40.f};
        ren.drawRoundedRect(box, palette::panel(a), 20.f);
        for (std::size_t i = 0; i < here.size(); ++i) {
            const nxui::Rect r{box.x + kSwitchW * static_cast<float>(i), box.y, kSwitchW, box.height};
            const bool chosen = here[i] == m_section;
            if (chosen) ren.drawRoundedRect(r.shrunk(3.f), CardsChrome::accent(palette::kChosen * a), 17.f);
            const std::string t = chrome.fit(sf, m_sections[static_cast<std::size_t>(here[i])].title, kSwitchW - 20.f);
            chrome.textMid(ren, sf, t, r.x + (r.width - sf.measure(t).x) * 0.5f, kHeadY, chosen ? palette::text(a) : palette::soft(a));
            m_secHits.emplace_back(here[i], nxui::Rect{r.x, r.y - 10.f, r.width, r.height + 20.f});
        }
    }

    if (sec.panel.draw) {
        nxui::Rect area = panelArea();
        area.y += rise;
        sec.panel.draw(ren, area, ca, m_focusInContent);
    } else if (!sec.rows.empty()) {
        const int n = static_cast<int>(sec.rows.size());
        m_detailLines.resize(sec.rows.size(), 1);
        const float view = rowsAreaHeight();
        float all = 0.f;
        const float most = followRows(all);
        ren.pushClipRect({left - 6.f, kPageTop - 1.f, width + 12.f, view + 2.f});
        const float bottom = kPageTop + view;
        float y = kPageTop + rise - m_scrollY;
        for (int i = 0; i < n;) { // group by group
            if (isHeader(i)) {
                if (y + rowHeight(i) > kPageTop && y < bottom) drawRow(ren, chrome, i, left, y, width, true, ca);
                y += rowHeight(i++);
                continue;
            }
            int end = i;
            while (end < n && !isHeader(end)) ++end;
            float tall = 0.f;
            for (int j = i; j < end; ++j) tall += rowHeight(j);
            if (y + tall > kPageTop && y < bottom)
                ren.drawRoundedRect({left, y, width, tall}, palette::row(ca * (1.f - 0.30f * m_groundK)), 18.f);
            for (const int first = i; i < end; y += rowHeight(i++)) {
                if (y + rowHeight(i) <= kPageTop || y >= bottom) continue;
                const bool near = m_focusInContent && (i == m_row || i - 1 == m_row); // no line against the chosen one
                if (i > first && !near) ren.drawRect({left + 22.f, y, width - 44.f, 1.f}, {1.f, 1.f, 1.f, 0.06f * ca});
                drawRow(ren, chrome, i, left, y, width, true, ca);
            }
        }
        ren.popClipRect();
        clipHits(kPageTop, bottom);
        if (most > 0.f) { // more of them: a thin bar
            const float track = view - 8.f, thumb = std::max(36.f, track * view / all);
            ren.drawRoundedRect({1252.f, kPageTop + 4.f, 5.f, track}, {1.f, 1.f, 1.f, 0.07f * ca}, 2.5f);
            ren.drawRoundedRect({1252.f, kPageTop + 4.f + (track - thumb) * std::clamp(m_scrollY / most, 0.f, 1.f), 5.f, thumb}, {1.f, 1.f, 1.f, 0.42f * ca}, 2.5f);
        }
        if (m_focusInContent && m_row >= 0 && m_row < n) {
            const Row& row = sec.rows[static_cast<std::size_t>(m_row)];
            const std::string about = !row.detail.empty() ? row.detail : row.subline && !row.picture ? row.subline() : std::string();
            if (!about.empty()) chrome.textMarquee(ren, sf, about, left + 8.f, kAboutY, width - 20.f, overGround(ca));
        }
    }
    if (!m_focusInContent || !sec.panel.draw)
        drawHints(ren, chrome, 1280.f - 48.f, 700.f, a);
}

// The button bar says what the buttons do on what is in focus (Ronda 73).
void CardsSheet::drawHints(nxui::Renderer& ren, CardsChrome& chrome, float right, float bottom, float a) const {
    using B = nxui::Button;
    namespace g = ui::glyph;
    auto& i18n = nxui::I18n::instance();
    const bool twoCols = twoColumns();
    std::vector<g::ActionHint> hints;
    const auto& rows = m_sections[static_cast<std::size_t>(m_section)].rows;
    const bool inRows = !twoCols || m_focusInContent;
    if (m_grab) {
        // The hint font has no "‹ ›"; its D-pad glyph is the direction pad.
        hints.push_back({g::dpad(), i18n.tr("hint.move", "Move")});
        hints.push_back({g::button(B::A), i18n.tr("hint.place", "Place")});
    } else if (!inRows) {
        hints.push_back({g::button(B::A), i18n.tr("hint.open", "Open")});
    } else if (m_row >= 0 && m_row < static_cast<int>(rows.size())) {
        const Row& row = rows[static_cast<std::size_t>(m_row)];
        if (usable(row)) {
            if (row.toggle)
                hints.push_back({g::button(B::A), i18n.tr("hint.change", "Change")});
            else if (row.onA)
                hints.push_back({g::button(B::A), row.opens ? i18n.tr("hint.open", "Open") : i18n.tr("hint.select", "Select")});
            else if (row.onChange)
                hints.push_back({g::dpad(), i18n.tr("hint.change", "Change")});
            if (row.onMove)
                hints.push_back({g::button(B::Y), i18n.tr("hint.move", "Move")});
        }
    }
    if (twoCols && !m_grab) {
        const bool groups = m_focusInContent && std::any_of(rows.begin(), rows.end(), [](const Row& r) { return r.header; });
        if (groups || pages().size() > 1)
            hints.push_back({g::button(B::ZL) + " " + g::button(B::ZR), i18n.tr("hint.section", "Section")});
        hints.push_back({g::button(B::L) + " " + g::button(B::R), i18n.tr("cards.hint_place", "Category")});
    }
    if (!m_grab)
        hints.push_back({g::button(B::B), i18n.tr("hint.back", "Back")});
    g::drawHintBar(ren, chrome.iconFont(), chrome.smallFont(), hints, right, bottom, a);
}

} // namespace cards
