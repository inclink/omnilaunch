#include "cards/CardsSheet.hpp"
#include "cards/CardsChrome.hpp"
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
// Settings (two columns) fill the screen (OmniLaunch-Mod).
constexpr float kMultiW  = 1280.f;
constexpr float kMultiH  = 720.f;
constexpr float kSideX = 48.f, kSideTop = 116.f, kSideW = 276.f, kPageH = 54.f;
// The start screen of Settings: two lines of big tiles.
constexpr int kHubCols = 5;
constexpr float kHubX = 60.f, kHubTop = 148.f, kHubGap = 16.f, kHubH = 236.f;
constexpr float kContentX = 368.f, kContentTop = 96.f, kContentBottomPad = 76.f;
constexpr float kRowH = 62.f; // OmniLaunch-Mod: air between a label and its description
constexpr int kVisibleRows = 7;
// Room is left under them for what the chosen row does (2.2): one line there
// instead of a second line in every row.
constexpr int kVisibleRowsTwoCols = 8;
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
    return m_sections.size() > 1 && !m_sections.front().icon.empty();
}

bool CardsSheet::window() const {
    return m_sections.size() == 1 && m_sections.front().panel.draw;
}

int CardsSheet::visibleRows() const {
    return twoColumns() ? kVisibleRowsTwoCols : kVisibleRows;
}

std::vector<int> CardsSheet::pages() const {
    std::vector<int> out;
    const int here = m_sections[static_cast<std::size_t>(m_section)].category;
    for (std::size_t i = 0; i < m_sections.size(); ++i)
        if (m_categories.empty() || m_sections[i].category == here)
            out.push_back(static_cast<int>(i));
    return out;
}

void CardsSheet::showPage(int section) {
    m_section = section;
    m_row = 0;
    m_scroll = 0;
    m_detailLines.clear();
    clampFocus();
}

void CardsSheet::enterPlace(int category) {
    for (std::size_t i = 0; i < m_sections.size(); ++i)
        if (m_sections[i].category == category) {
            m_inPage = true;
            m_wayIn = 1;
            m_levelK = 0.f;
            showPage(static_cast<int>(i));
            // One page alone: straight into it. Several: first which one.
            m_focusInContent = pages().size() == 1;
            m_direct = false;
            m_secShown = m_section;
            m_secK = 1.f;
            if (m_act) m_act();
            return;
        }
}

void CardsSheet::leavePlace() {
    m_tile = m_sections[static_cast<std::size_t>(m_section)].category;
    m_inPage = false;
    m_focusInContent = m_direct = false;
    m_wayIn = -1;
    m_levelK = 0.f;
    m_repeatDir = 0;
    if (m_nav) m_nav();
}

void CardsSheet::leaveContent() {
    if (window()) beginClose();
    else if (pages().size() > 1) m_focusInContent = m_direct = false;
    else leavePlace();
}

void CardsSheet::enterPage() {
    m_inPage = true;
    m_tile = m_sections[static_cast<std::size_t>(m_section)].category;
    m_focusInContent = true;
    m_levelK = 1.f;
    m_secShown = m_section;
    m_secK = 1.f;
}

nxui::Rect CardsSheet::tileRect(int i) const {
    const float w = (1280.f - 2.f * kHubX - kHubGap * static_cast<float>(kHubCols - 1)) / static_cast<float>(kHubCols);
    return {kHubX + (w + kHubGap) * static_cast<float>(i % kHubCols), kHubTop + (kHubH + kHubGap) * static_cast<float>(i / kHubCols), w, kHubH};
}

bool CardsSheet::handleHub(nxui::Input& in) {
    using B = nxui::Button;
    const int n = static_cast<int>(m_categories.size());
    if (in.touchDown() || in.isTouching() || in.touchUp()) {
        if (in.touchUp())
            for (int i = 0; i < n; ++i)
                if (tileRect(i).contains(in.touchX(), in.touchY())) {
                    m_tile = i;
                    enterPlace(i);
                    break;
                }
        return true;
    }
    const int dx = in.isStep(B::DLeft) || in.isStep(B::LStickL) ? -1 : in.isStep(B::DRight) || in.isStep(B::LStickR) ? 1 : 0;
    const int dy = in.isStep(B::DUp) || in.isStep(B::LStickU) ? -1 : in.isStep(B::DDown) || in.isStep(B::LStickD) ? 1 : 0;
    int to = m_tile + dx;
    if (dy) to = m_tile + dy * kHubCols;
    if ((dx || dy) && to >= 0 && to < n) {
        m_tile = to;
        if (m_nav) m_nav();
    }
    if (in.isDown(B::A))
        enterPlace(m_tile);
    else if (in.isDown(B::B))
        beginClose();
    return true;
}

float CardsSheet::rowHeight(int i) const {
    if (isHeader(i))
        return kHeaderH;
    if (twoColumns())
        return kRowH; // what it does is said under the list
    const int lines = i >= 0 && i < static_cast<int>(m_detailLines.size())
        ? std::clamp(m_detailLines[static_cast<std::size_t>(i)], 1, kMaxDetailLines) : 1;
    return kRowH + kDetailLineH * static_cast<float>(lines - 1);
}

float CardsSheet::rowsAreaHeight() const {
    return kRowH * static_cast<float>(visibleRows());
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
    m_title = std::move(title);
    m_sections = std::move(sections);
    if (m_sections.empty())
        m_sections.push_back({});
    m_section = section;
    m_row = row;
    m_scroll = 0;
    if (!refreshing) {
        m_detailLines.clear(); // a refresh keeps the measured heights (no jump)
        m_profile = {};
    }
    if (!refreshing) {
        m_categories.clear();
        m_inPage = false;
        m_tile = 0;
        m_levelK = 1.f;
        m_grab = false;
        m_focusInContent = m_sections.size() == 1 || m_sections.front().icon.empty();
        m_direct = false;
        m_panelTouch = false;
        m_in = 0.f;
        m_backdropCacheValid = false;
    }
    m_open = true;
    m_closing = false;
    m_repeatDir = 0;
    clampFocus();
}

void CardsSheet::close() {
    // Programmatic close (a sheet replaced by another view): no animation.
    m_open = false;
    m_closing = false;
    m_backdropCacheValid = false;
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
    if (pages().size() == 1)
        return {(1280.f - 876.f) * 0.5f, kContentTop, 876.f, 720.f - kContentTop - kContentBottomPad}; // nothing beside it
    return {kContentX, kContentTop, 1280.f - kContentX - 36.f, 720.f - kContentTop - kContentBottomPad};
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
        return window(); // another section, where there is
    if (panel.input(in))
        return true;
    if (window() || pages().size() == 1)
        return !in.isDown(B::B); // nothing beside it
    if (in.isStep(B::DLeft) || in.isStep(B::LStickL)) {
        m_focusInContent = false;
        m_direct = false;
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
    if (m_grab && !(in.isDown(B::DUp) || in.isDown(B::LStickU) || in.isDown(B::DDown) || in.isDown(B::LStickD) ||
                    in.isDown(B::A) || in.isDown(B::B) || in.isDown(B::Y)))
        return true; // carrying a row: nothing else
    if (m_grab)
        goto carry;
    if (hub())
        return handleHub(in);
    if (handlePanel(in))
        return true;

    if (m_sections.size() > 1) {
        const std::vector<int> here = pages();
        const int n = static_cast<int>(here.size());
        const int at = static_cast<int>(std::find(here.begin(), here.end(), m_section) - here.begin());
        const auto go = [&](int to) {
            showPage(here[static_cast<std::size_t>(to)]);
            if (m_nav) m_nav();
        };
        const bool prev = in.isDown(B::L) || in.isDown(B::ZL), next = in.isDown(B::R) || in.isDown(B::ZR);
        if (prev || next) {
            if (n > 1) go((at + (next ? 1 : n - 1)) % n);
            return true;
        }
        if (in.isDown(B::B)) {
            if (m_focusInContent && !m_direct && !m_sections.front().icon.empty() && n > 1) {
                m_focusInContent = false;
                m_repeatDir = 0;
                if (m_nav) m_nav();
                return true;
            }
            if (!m_direct && m_inPage && !m_categories.empty()) {
                leavePlace();
                return true;
            }
            beginClose();
            return true;
        }
        if (!m_focusInContent) {
            if (in.isStep(B::DUp) || in.isStep(B::LStickU)) {
                if (at > 0) go(at - 1);
                return true;
            }
            if (in.isStep(B::DDown) || in.isStep(B::LStickD)) {
                if (at + 1 < n) go(at + 1);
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

    if (l && !row.onChange && m_sections.size() > 1 && (!twoColumns() || pages().size() > 1)) {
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
        m_scroll0 = m_scroll;
        m_touchSlider = -1;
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
        const float dy = y - m_touchY0;
        if (!m_dragged && (std::abs(dy) > 14.f || std::abs(x - m_touchX0) > 14.f))
            m_dragged = true;
        if (m_dragged && !list.empty()) {
            // Drag the rows like a list on a phone.
            const int n = static_cast<int>(list.size());
            const int step = static_cast<int>(std::lround(-dy / 64.f));
            int first = std::clamp(m_scroll0 + step, 0, std::max(0, n - 1));
            while (first > 0 && lastVisibleFrom(first - 1) >= n) --first; // no empty space under the last row
            m_scroll = first;
            if (m_row < m_scroll) m_row = m_scroll;
            if (m_row >= lastVisibleFrom(m_scroll)) m_row = std::max(m_scroll, lastVisibleFrom(m_scroll) - 1);
            if (isHeader(m_row)) m_row = standable(m_row, m_row + 1 < lastVisibleFrom(m_scroll) ? 1 : -1);
        }
        return true;
    }
    // Released.
    m_touching = false;
    if (!in.touchUp())
        return true;
    if (m_touchSlider >= 0 || m_dragged) {
        if (m_touchSlider >= 0 && m_touchSlider < static_cast<int>(list.size())) {
            const Row row = list[static_cast<std::size_t>(m_touchSlider)];
            if (row.sliderDone) row.sliderDone();
            if (m_act) m_act();
        }
        m_touchSlider = -1;
        return true;
    }
    if (twoColumns() && m_inPage && m_backHit.contains(x, y)) {
        leavePlace();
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
    if (m_closing) {
        m_in = std::max(0.f, m_in - dt / 0.20f);
        if (m_in <= 0.f) {
            m_open = false;
            m_closing = false;
            m_backdropCacheValid = false;
        }
        return;
    }
    m_in = std::min(1.f, m_in + dt / 0.24f);
    // Row heights are measured while drawing; keep the focused row on screen
    // once a wrapped detail has made the rows above it taller.
    clampFocus();
}

namespace {
constexpr float kSliderW = 220.f;
// Slider (OmniLaunch-Mod) for values like volumes and dimming.
void drawSlider(nxui::Renderer& ren, float x, float cy, float v, bool focus, float a) {
    v = std::clamp(v, 0.f, 1.f);
    const nxui::Rect track{x, cy - 3.f, kSliderW, 6.f};
    ren.drawRoundedRect(track, nxui::Color(1.f, 1.f, 1.f, 0.20f * a), 3.f);
    if (v > 0.f)
        ren.drawRoundedRect({track.x, track.y, track.width * v, track.height},
                            (focus ? CardsChrome::accent(1.f) : nxui::Color(1.f, 1.f, 1.f, 0.85f)).withAlpha(a), 3.f);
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
    m_backHit = {};
    if (twoColumns()) {
        // Settings covers the screen (2.2): a calm, solid background. Nothing
        // of the HOME shows through, so it is not drawn either (covers()).
        ren.drawGradientRect({0.f, 0.f, 1280.f, 720.f}, {0.088f, 0.102f, 0.145f, a}, {0.050f, 0.058f, 0.088f, a});
        m_levelK = std::min(1.f, m_levelK + 1.f / 14.f);
        if (hub()) renderHub(ren, chrome, a);
        else renderPage(ren, chrome, a);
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
#ifdef SWITCHU_MENU
    if (ren.gpu().offscreenReady()) {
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
    } else {
        ren.drawRoundedRect(p, {0.03f, 0.04f, 0.07f, shade * a}, radius);
    }
    ren.drawRoundedRectOutline(p, {1.f, 1.f, 1.f, 0.16f * a}, radius, 1.5f);
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{0.78f, 0.80f, 0.88f, a};

    auto& tf = chrome.titleFont();
    auto& lf = chrome.labelFont();
    auto& sf = chrome.smallFont();

    chrome.textMarquee(ren, tf, m_title, p.x + 32.f, p.y + 40.f, kW - 64.f, white);

    if (window()) { // its content says what the buttons do
        m_sections.front().panel.draw(ren, panelArea(), a, true);
        return;
    }
    const auto& rows = m_sections[static_cast<std::size_t>(m_section)].rows;
    if (!rows.empty()) {
        m_detailLines.resize(rows.size(), 1);
        const float rowsTop = p.y + 78.f, mid = p.x + kW * 0.5f;
        float y = rowsTop;
        const int last = lastVisibleFrom(m_scroll);
        for (int i = m_scroll; i < last; ++i) {
            drawRow(ren, chrome, i, p.x + 24.f, y, kW - 48.f, false, a);
            y += rowHeight(i);
        }
        if (m_scroll > 0)
            ren.drawTriangle({mid - 8.f, rowsTop - 4.f}, {mid + 8.f, rowsTop - 4.f}, {mid, rowsTop - 12.f}, dim);
        if (last < static_cast<int>(rows.size()))
            ren.drawTriangle({mid - 8.f, y + 2.f}, {mid + 8.f, y + 2.f}, {mid, y + 10.f}, dim);
    }
    drawHints(ren, chrome, p.right() - 24.f, p.bottom() - 14.f, a);
}

// One row: its picture, its name, what it is set to and how it is changed. In
// Settings what it does is said under the list, for the chosen one only.
void CardsSheet::drawRow(nxui::Renderer& ren, CardsChrome& chrome, int i, float x, float y, float w, bool settings, float a) const {
    auto& lf = chrome.labelFont();
    auto& sf = chrome.smallFont();
    const auto& row = m_sections[static_cast<std::size_t>(m_section)].rows[static_cast<std::size_t>(i)];
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{0.78f, 0.80f, 0.88f, a};
    if (row.header) {
        m_detailLines[static_cast<std::size_t>(i)] = 1;
        chrome.textMarquee(ren, sf, row.label, x + 12.f, y + 28.f, w - 24.f, dim.withAlpha(0.7f * a));
        return;
    }
    const float pad = settings ? 20.f : 16.f;
    std::string value = (row.value && !row.toggle) ? row.value() : std::string();
    const bool stepper = isStepper(row, value);
    const bool on = usable(row);
    const float opensW = row.opens ? kOpensW : 0.f;
    const std::string valueIcon = row.valueIcon && !value.empty() ? row.valueIcon() : std::string();
    const float valueW = (value.empty() ? 0.f : sf.measure(value).x) + (valueIcon.empty() ? 0.f : kValueIconW)
                       + (stepper ? stepperExtra(lf) : 0.f) + opensW;
    // Sliders keep one width for their value ("100%" the widest): the bar no
    // longer jumps left at 100 (OmniLaunch-Mod).
    const float vw = row.toggle ? 60.f : row.slider ? std::max(valueW, sf.measure("100%").x) : valueW;
    const float picW = row.picture ? kPictureW : 0.f;
    const float textW = w - 2.f * pad - vw - (vw > 0.f ? 18.f : 0.f) - (row.slider ? kSliderW + 16.f : 0.f) - picW - (row.onMove ? 48.f : 0.f);
    const std::vector<std::string> detail = settings || row.progress || row.detail.empty()
        ? std::vector<std::string>{} : chrome.wrap(sf, row.detail, textW, kMaxDetailLines);
    m_detailLines[static_cast<std::size_t>(i)] = std::max(1, static_cast<int>(detail.size()));
    const nxui::Rect r{x, y, w, rowHeight(i) - 6.f};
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
        if (settings || focus)
            ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (focus ? 0.14f : 0.055f) * a}, round);
        if (focus)
            ren.drawRoundedRectOutline(r, CardsChrome::accent(0.9f * a), round, 2.f);
    }
    // Ronda 73: a row that only shows something is quieter; one that waits on
    // another setting is dim; values read clearly.
    const bool info = settings && isInfo(row);
    const nxui::Color ink = info ? nxui::Color(0.86f, 0.88f, 0.92f, 0.82f * a) : on ? white : dim.withAlpha(0.5f * a);
    const nxui::Color valInk = info ? white : ink;
    const nxui::Color arrowInk = !on ? dim.withAlpha(0.4f * a) : focus ? CardsChrome::accent(a) : dim.withAlpha(0.7f * a);
    const std::string sub = row.subline && row.detail.empty() && !row.progress ? row.subline() : std::string();
    const bool twoLines = !detail.empty() || static_cast<bool>(row.progress) || static_cast<bool>(row.subline);
    if (row.picture)
        drawPicture(ren, chrome, row, {r.x + pad, cy - kPictureSide * 0.5f, kPictureSide, kPictureSide}, a);
    if (row.onMove) // a reorder handle, as on a phone
        for (int k = -1; k <= 1; ++k)
            ren.drawRoundedRect({end - 60.f - 40.f, cy + 7.f * static_cast<float>(k) - 1.5f, 22.f, 3.f}, {1.f, 1.f, 1.f, (focus ? 0.9f : 0.35f) * a}, 1.5f);
    if (row.toggle) drawToggle(ren, end - 56.f, cy, row.toggle(), on ? a : 0.4f * a);
    if (row.slider) drawSlider(ren, end - vw - 16.f - kSliderW, cy, row.slider(), focus && on, on ? a : 0.4f * a);
    chrome.textMarquee(ren, lf, row.label, r.x + pad + picW, twoLines ? r.y + 18.f : cy, textW, ink);
    if (!value.empty() || row.opens)
        drawValue(ren, chrome, row, value, valueIcon, stepper, end, valueW, cy, valInk, arrowInk, (on ? 1.f : 0.75f) * a);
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

// The start screen of Settings: who and which console, and the places.
void CardsSheet::renderHub(nxui::Renderer& ren, CardsChrome& chrome, float outer) const {
    const float k = 1.f - (1.f - m_levelK) * (1.f - m_levelK), a = outer * k;
    const float dx = 34.f * (1.f - k) * static_cast<float>(m_wayIn), dy = 18.f * (1.f - outer);
    auto& tf = chrome.titleFont();
    auto& lf = chrome.labelFont();
    auto& sf = chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{0.78f, 0.80f, 0.88f, 0.85f * a};
    chrome.textMid(ren, tf, m_title, kHubX + dx, 78.f + dy, white);
    if (!m_profile.name.empty()) {
        const float face = 52.f, right = 1280.f - kHubX + dx, cy = 78.f + dy;
        const nxui::Texture* tex = m_profile.avatar ? m_profile.avatar() : nullptr;
        const nxui::Rect at{right - face, cy - face * 0.5f, face, face};
        if (tex && tex->valid()) {
            ren.drawTextureRounded(tex, at, face * 0.5f, white);
        } else {
            ren.drawCircle({at.x + face * 0.5f, cy}, face * 0.5f, {1.f, 1.f, 1.f, 0.16f * a}, 36);
            const std::string first = m_profile.name.substr(0, 1);
            chrome.textMid(ren, lf, first, at.x + (face - lf.measure(first).x) * 0.5f, cy, white);
        }
        const float w1 = std::min(360.f, lf.measure(m_profile.name).x), w2 = std::min(360.f, sf.measure(m_profile.console).x);
        chrome.textMarquee(ren, lf, m_profile.name, at.x - 16.f - w1, m_profile.console.empty() ? cy : cy - 12.f, 360.f, white);
        if (!m_profile.console.empty())
            chrome.textMarquee(ren, sf, m_profile.console, at.x - 16.f - w2, cy + 14.f, 360.f, dim);
    }
    for (int i = 0; i < static_cast<int>(m_categories.size()); ++i) {
        const auto& c = m_categories[static_cast<std::size_t>(i)];
        const bool focus = i == m_tile;
        nxui::Rect r = tileRect(i);
        r.x += dx;
        r.y += dy;
        ren.drawRoundedRect(focus ? r.expanded(4.f) : r, {1.f, 1.f, 1.f, (focus ? 0.15f : 0.06f) * a}, focus ? 27.f : 24.f);
        if (focus) ren.drawRoundedRectOutline(r.expanded(4.f), CardsChrome::accent(a), 27.f, 3.f);
        const nxui::Vec2 disc{r.x + 48.f, r.y + 52.f};
        ren.drawCircle(disc, 28.f, focus ? CardsChrome::accent(a) : nxui::Color(1.f, 1.f, 1.f, 0.11f * a), 40);
        if (!c.icon.empty()) chrome.icon(ren, c.icon.c_str(), disc.x, disc.y, 30.f, white);
        chrome.textMarquee(ren, lf, c.title, r.x + 20.f, r.y + 116.f, r.width - 32.f, white);
        float y = r.y + 148.f;
        for (const auto& line : chrome.wrap(sf, c.about, r.width - 36.f, 3)) {
            chrome.textMid(ren, sf, line, r.x + 20.f, y, dim);
            y += 24.f;
        }
    }
    drawHints(ren, chrome, 1280.f - 48.f, 700.f, outer);
}

// A place: its pages on the left (when there are several), one page of rows
// on the right and, under it, what the chosen row does.
void CardsSheet::renderPage(nxui::Renderer& ren, CardsChrome& chrome, float outer) const {
    const float lk = 1.f - (1.f - m_levelK) * (1.f - m_levelK), a = outer * lk;
    const float dx = 34.f * (1.f - lk) * static_cast<float>(m_wayIn), dy = 18.f * (1.f - outer);
    auto& tf = chrome.titleFont();
    auto& lf = chrome.labelFont();
    auto& sf = chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{0.78f, 0.80f, 0.88f, a};
    const auto& sec = m_sections[static_cast<std::size_t>(m_section)];
    const std::vector<int> here = pages();
    const bool alone = here.size() == 1;
    const nxui::Rect area = panelArea();

    // The name of the place, with the way back.
    const std::string place = sec.category >= 0 && sec.category < static_cast<int>(m_categories.size())
        ? m_categories[static_cast<std::size_t>(sec.category)].title : m_title;
    const float tx = (alone ? area.x : kSideX) + dx, ty = 58.f + dy;
    ren.drawLine({tx + 12.f, ty - 9.f}, {tx + 3.f, ty}, dim, 3.f);
    ren.drawLine({tx + 3.f, ty}, {tx + 12.f, ty + 9.f}, dim, 3.f);
    const float placeW = std::min(tf.measure(place).x, alone ? 700.f : kSideW - 12.f);
    chrome.textMarquee(ren, tf, place, tx + 28.f, ty, placeW, white);
    if (!m_categories.empty()) m_backHit = {tx - 12.f, ty - 30.f, placeW + 64.f, 60.f};

    if (!alone) {
        float y = kSideTop + dy;
        for (const int i : here) {
            const nxui::Rect r{kSideX + dx, y, kSideW, kPageH};
            m_secHits.emplace_back(i, r);
            const bool chosen = i == m_section, focus = chosen && !m_focusInContent;
            if (chosen)
                ren.drawRoundedRect(r, focus ? CardsChrome::accent(0.92f * a) : nxui::Color(1.f, 1.f, 1.f, 0.12f * a), 16.f);
            chrome.textMarquee(ren, lf, m_sections[static_cast<std::size_t>(i)].title, r.x + 20.f, r.y + kPageH * 0.5f, kSideW - 36.f,
                               white.withAlpha((chosen ? 1.f : 0.72f) * a));
            y += kPageH + 8.f;
        }
    }

    // Another page eases in, a little from below.
    if (m_secShown != m_section) {
        m_secShown = m_section;
        m_secK = 0.f;
    }
    m_secK = std::min(1.f, m_secK + 1.f / 12.f);
    const float k = 1.f - (1.f - m_secK) * (1.f - m_secK), ca = a * k;
    const nxui::Rect content{area.x + dx, area.y + dy + 14.f * (1.f - k), area.width, area.height};
    if (sec.panel.draw) {
        sec.panel.draw(ren, content, ca, m_focusInContent);
    } else if (!sec.rows.empty()) {
        m_detailLines.resize(sec.rows.size(), 1);
        const int last = lastVisibleFrom(m_scroll), total = static_cast<int>(sec.rows.size());
        const float top = content.y + kSideTop - kContentTop; // level with the pages
        float y = top;
        for (int i = m_scroll; i < last; ++i) {
            drawRow(ren, chrome, i, content.x, y, content.width - (total > last - m_scroll ? 14.f : 0.f), true, ca);
            y += rowHeight(i);
        }
        if (m_scroll > 0 || last < total) { // more of them: a thin bar
            const float track = rowsAreaHeight() - 6.f, shown = static_cast<float>(std::max(1, last - m_scroll));
            const float thumb = std::max(36.f, track * shown / static_cast<float>(total));
            const float t = std::clamp(static_cast<float>(m_scroll) / std::max(1.f, static_cast<float>(total) - shown), 0.f, 1.f);
            ren.drawRoundedRect({content.right() - 5.f, top, 5.f, track}, {1.f, 1.f, 1.f, 0.07f * ca}, 2.5f);
            ren.drawRoundedRect({content.right() - 5.f, top + (track - thumb) * t, 5.f, thumb}, {1.f, 1.f, 1.f, 0.42f * ca}, 2.5f);
        }
        if (m_focusInContent && m_row >= 0 && m_row < total && !sec.rows[static_cast<std::size_t>(m_row)].detail.empty()) {
            float dyLine = y + 20.f; // right under the last one
            for (const auto& line : chrome.wrap(sf, sec.rows[static_cast<std::size_t>(m_row)].detail, content.width - 40.f, 2)) {
                chrome.textMid(ren, sf, line, content.x + 20.f, dyLine, dim.withAlpha(0.85f * ca));
                dyLine += 24.f;
            }
        }
    }
    if (!m_focusInContent || !sec.panel.draw)
        drawHints(ren, chrome, 1280.f - 48.f, 700.f, outer);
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
    if (hub()) {
        hints.push_back({g::button(B::A), i18n.tr("hint.open", "Open")});
    } else if (m_grab) {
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
    if (twoCols && !m_grab && !hub() && pages().size() > 1)
        hints.push_back({g::button(B::L) + " " + g::button(B::R), i18n.tr("hint.section", "Section")});
    if (!m_grab)
        hints.push_back({g::button(B::B), i18n.tr("hint.back", "Back")});
    g::drawHintBar(ren, chrome.iconFont(), chrome.smallFont(), hints, right, bottom, a);
}

} // namespace cards
