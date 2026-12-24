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
constexpr float kSideX = 36.f, kSideTop = 104.f, kSideW = 300.f;
constexpr float kContentX = 368.f, kContentTop = 96.f, kContentBottomPad = 76.f;
constexpr float kRowH = 62.f; // OmniLaunch-Mod: air between a label and its description
constexpr int kVisibleRows = 7;
// The Settings content card is 506 px tall: nine rows fit, and the rows past
// them were only reachable by walking down blind (no sign they existed).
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

float CardsSheet::rowHeight(int i) const {
    if (isHeader(i))
        return kHeaderH;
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
    m_reorderSection = {};
    if (!refreshing) {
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
    if (window())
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
    if (handlePanel(in))
        return true;

    if (m_sections.size() > 1) {
        if (m_reorderSection && !m_focusInContent && (in.isDown(B::X) || in.isDown(B::Y))) {
            auto cb = m_reorderSection;
            cb(in.isDown(B::X) ? -1 : 1);
            return true;
        }
        const int n = static_cast<int>(m_sections.size());
        if (in.isDown(B::L) || in.isDown(B::ZL)) {
            m_section = (m_section + n - 1) % n;
            m_row = 0;
            m_scroll = 0;
            m_detailLines.clear();
            clampFocus();
            if (m_nav) m_nav();
            return true;
        }
        if (in.isDown(B::R) || in.isDown(B::ZR)) {
            m_section = (m_section + 1) % n;
            m_row = 0;
            m_scroll = 0;
            m_detailLines.clear();
            clampFocus();
            if (m_nav) m_nav();
            return true;
        }
        if (in.isDown(B::B)) {
            if (m_focusInContent && !m_direct && !m_sections.front().icon.empty()) {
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
                if (m_section > 0) {
                    --m_section;
                    m_row = 0;
                    m_scroll = 0;
                    m_detailLines.clear();
                    clampFocus();
                    if (m_nav) m_nav();
                }
                return true;
            }
            if (in.isStep(B::DDown) || in.isStep(B::LStickD)) {
                if (m_section + 1 < n) {
                    ++m_section;
                    m_row = 0;
                    m_scroll = 0;
                    m_detailLines.clear();
                    clampFocus();
                    if (m_nav) m_nav();
                }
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

    if (l && !row.onChange && m_sections.size() > 1) {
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
    for (std::size_t s = 0; s < m_secHits.size(); ++s)
        if (m_secHits[s].contains(x, y)) {
            if (static_cast<int>(s) != m_section) {
                m_section = static_cast<int>(s);
                m_row = 0;
                m_scroll = 0;
                m_detailLines.clear();
            }
            m_focusInContent = false;
            clampFocus();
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
    const bool twoCols = (m_sections.size() > 1 && !m_sections.front().icon.empty());
    const float kW = twoCols ? kMultiW : window() ? kWindow.width : kSingleW;
    const float kH = twoCols ? kMultiH : window() ? kWindow.height : kSingleH;
    const float kX = (1280.f - kW) * 0.5f;
    const float kY = (720.f - kH) * 0.5f;
    const nxui::Rect p{kX, kY + 18.f * (1.f - a), kW, kH};

    // "Menu background" setting (OmniLaunch-Mod): how much of the HOME shows
    // through the sheets. Clear / Frosted / Dark.
    const int glass = CardsChrome::currentGlass();
    const float shade = glass == 0 ? 0.30f : glass == 2 ? 0.86f : 0.58f;
    const float radius = twoCols ? 0.f : 30.f;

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
        if (!twoCols) {
            ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.45f * a});
            ren.drawLiquidGlass(nxui::GpuDevice::OFF_DIALOG, p, radius, CardsChrome::glassTint(1.f), a, 0.35f);
            drawnGlass = true;
        }
    }
#endif
    const nxui::Rect back = twoCols ? nxui::Rect{0.f, 0.f, 1280.f, 720.f} : p;
    if (twoCols) {
        // Full screen: one flat shade edge to edge (no rounded glass panel).
        const float full = glass == 0 ? 0.86f : glass == 2 ? 0.98f : 0.94f; // more opaque (OmniLaunch-Mod)
        ren.drawRect(back, {0.02f, 0.03f, 0.06f, full * a});
    } else if (!drawnGlass) {
        if (!twoCols)
            ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.45f * a});
        ren.drawRoundedRect(back, {0.06f, 0.07f, 0.10f, std::max(0.86f, shade) * a}, radius);
    } else {
        ren.drawRoundedRect(back, {0.03f, 0.04f, 0.07f, shade * a}, radius);
    }
    if (!twoCols)
        ren.drawRoundedRectOutline(p, {1.f, 1.f, 1.f, 0.16f * a}, 30.f, 1.5f);
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{0.78f, 0.80f, 0.88f, a};

    auto& tf = chrome.titleFont();
    auto& lf = chrome.labelFont();
    auto& sf = chrome.smallFont();

    if (twoCols) {
        // Two-column layout (OmniLaunch-Mod): a calm, phone-like Settings.
        // Monochrome line icons, a plain sidebar, and the rows of a section
        // in one inset card with hairline separators.
        // A compact header (Ronda 73): the title small, then who is playing
        // and which console, then the sections.
        chrome.textMarquee(ren, lf, m_title, p.x + kSideX + 12.f, p.y + 34.f, kSideW - 12.f, dim);
        const float secW = kSideW;
        const float secX = p.x + kSideX;
        float sideTop = kSideTop - 44.f;
        if (!m_profile.name.empty()) {
            const nxui::Rect card{secX, p.y + 56.f, secW, 60.f};
            ren.drawRoundedRect(card, {1.f, 1.f, 1.f, 0.06f * a}, 14.f);
            const float face = 40.f, fx = card.x + 12.f, cy = card.y + card.height * 0.5f;
            const nxui::Texture* tex = m_profile.avatar ? m_profile.avatar() : nullptr;
            if (tex && tex->valid()) {
                ren.drawTextureRounded(tex, {fx, cy - face * 0.5f, face, face}, face * 0.5f, white);
            } else {
                ren.drawCircle({fx + face * 0.5f, cy}, face * 0.5f, {1.f, 1.f, 1.f, 0.16f * a}, 32);
                const std::string first = m_profile.name.substr(0, 1);
                chrome.textMid(ren, lf, first, fx + face * 0.5f - lf.measure(first).x * 0.5f, cy, white);
            }
            const float tx = fx + face + 12.f, tw = card.right() - tx - 10.f;
            if (m_profile.console.empty()) {
                chrome.textMarquee(ren, lf, m_profile.name, tx, cy, tw, white);
            } else {
                chrome.textMarquee(ren, lf, m_profile.name, tx, cy - 11.f, tw, white);
                chrome.textMarquee(ren, sf, m_profile.console, tx, cy + 13.f, tw, dim.withAlpha(0.8f * a));
            }
            sideTop = card.bottom() - p.y + 14.f;
        }
        const float secY = p.y + sideTop;
        // Every section fits down to the bottom edge (the hints sit on the right):
        // with 13 or 14 the last one used to fall off the screen.
        const float secH = std::min(52.f, (p.height - sideTop - 16.f) / static_cast<float>(m_sections.size()) - 4.f);
        const nxui::Color soft{0.86f, 0.88f, 0.92f, 0.82f * a};

        for (std::size_t s = 0; s < m_sections.size(); ++s) {
            const auto& sec = m_sections[s];
            const nxui::Rect secR{secX, secY + static_cast<float>(s) * (secH + 4.f), secW, secH};
            m_secHits.push_back(secR);
            const bool selected = (static_cast<int>(s) == m_section);
            const bool focused = selected && !m_focusInContent;
            // The chosen section in the highlight colour (Ronda 73): full
            // while the focus is on it, faint while it is in the rows.
            if (focused)
                ren.drawRoundedRect(secR, CardsChrome::accent(0.90f * a), 12.f);
            else if (selected)
                ren.drawRoundedRect(secR, CardsChrome::accent(0.28f * a), 12.f);
            if (!sec.icon.empty())
                chrome.icon(ren, sec.icon.c_str(), secR.x + 30.f, secR.y + secH * 0.5f, 24.f,
                            selected ? white : soft);
            const float tx = sec.icon.empty() ? secR.x + 18.f : secR.x + 58.f;
            chrome.textMarquee(ren, lf, sec.title, tx, secR.y + secH * 0.5f, secW - (tx - secR.x) - 10.f,
                               selected ? white : soft);
        }
        // Hairline between the sidebar and the content.
        ren.drawRect({p.x + kContentX - 18.f, p.y + kSideTop, 1.f, p.height - kSideTop - kContentBottomPad},
                     {1.f, 1.f, 1.f, 0.08f * a});

        // A new section eases in (OmniLaunch-Mod): its content fades and
        // slides a little from the right.
        if (m_secShown != m_section) {
            m_secShown = m_section;
            m_secK = 0.f;
        }
        m_secK = std::min(1.f, m_secK + 1.f / 12.f);
        const float secEase = 1.f - (1.f - m_secK) * (1.f - m_secK);
        const float outerA = a;
        {
        const float a = outerA * secEase;
        const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
        const nxui::Color dim{0.78f, 0.80f, 0.88f, a};
        const nxui::Color soft{0.86f, 0.88f, 0.92f, 0.82f * a};
        const nxui::Rect contentR{p.x + kContentX + 28.f * (1.f - secEase), p.y + kContentTop, 1280.f - kContentX - 36.f,
                                  p.height - kContentTop - kContentBottomPad};
        {
            const auto& sec = m_sections[static_cast<std::size_t>(m_section)];
            chrome.textMid(ren, lf, sec.title, contentR.x + 4.f, contentR.y - 26.f, white);
        }

        if (const auto& panel = m_sections[static_cast<std::size_t>(m_section)].panel; panel.draw)
            panel.draw(ren, contentR, a, m_focusInContent);
        const auto& rows = m_sections[static_cast<std::size_t>(m_section)].rows;
        if (!rows.empty()) {
            m_detailLines.resize(rows.size(), 1);
            const int last = lastVisibleFrom(m_scroll);
            // The inset card wraps the rows shown (it used to fill the screen).
            // One card per group (Ronda 72): the rows between two group
            // titles share it; a title sits on the bare background above.
            {
                float y = contentR.y + 10.f, from = -1.f;
                for (int i = m_scroll; i <= last; ++i) {
                    const bool title = i < last && isHeader(i);
                    if ((i == last || title) && from >= 0.f) {
                        ren.drawRoundedRect({contentR.x, from - 10.f, contentR.width,
                                             std::min(contentR.bottom() - from + 10.f, y - from + 16.f)},
                                            {1.f, 1.f, 1.f, 0.06f * a}, 18.f);
                        from = -1.f;
                    }
                    if (i == last)
                        break;
                    if (!title && from < 0.f)
                        from = y;
                    y += rowHeight(i);
                }
            }
            float ry = contentR.y + 10.f;
            for (int i = m_scroll; i < last; ++i) {
                const auto& row = rows[static_cast<std::size_t>(i)];
                if (row.header) {
                    m_detailLines[static_cast<std::size_t>(i)] = 1;
                    chrome.textMarquee(ren, sf, row.label, contentR.x + 20.f, ry + 28.f,
                                       contentR.width - 40.f, dim.withAlpha(0.7f * a));
                    ry += rowHeight(i);
                    continue;
                }
                std::string value = (row.value && !row.toggle) ? row.value() : std::string();
                const bool stepper = isStepper(row, value);
                const bool on = usable(row);
                const float opensW = row.opens ? kOpensW : 0.f;
                const std::string valueIcon = row.valueIcon && !value.empty() ? row.valueIcon() : std::string();
                const float valueW = (value.empty() ? 0.f : sf.measure(value).x) + (valueIcon.empty() ? 0.f : kValueIconW)
                                   + (stepper ? stepperExtra(lf) : 0.f) + opensW;
                // Sliders keep one width for their value ("100%" the widest):
                // the bar no longer jumps left at 100 (OmniLaunch-Mod).
                const float vw = row.toggle ? 60.f
                               : row.slider ? std::max(valueW, sf.measure("100%").x) : valueW;
                const float picW = row.picture ? kPictureW : 0.f;
                const float textW = contentR.width - 28.f - vw - 36.f - (row.slider ? kSliderW + 16.f : 0.f) - picW;
                const std::vector<std::string> detail = row.progress || row.detail.empty()
                    ? std::vector<std::string>{} : chrome.wrap(sf, row.detail, textW, kMaxDetailLines);
                m_detailLines[static_cast<std::size_t>(i)] = std::max(1, static_cast<int>(detail.size()));
                const nxui::Rect r{contentR.x + 8.f, ry, contentR.width - 16.f, rowHeight(i) - 4.f};
                {
                    Hit h{i, r, {}, {}};
                    if (row.slider) h.slider = {r.right() - 14.f - vw - 16.f - kSliderW, r.y + r.height * 0.5f - 3.f, kSliderW, 6.f};
                    if (!value.empty()) h.value = {r.right() - 16.f - valueW, r.y, valueW, r.height};
                    m_hits.push_back(h);
                }
                const bool focus = (m_focusInContent && i == m_row);
                if (focus && m_grab) {
                    // Picked up: lifted, with a stronger edge.
                    ren.drawRoundedRect({r.x, r.y + 5.f, r.width, r.height}, {0.f, 0.f, 0.f, 0.35f * a}, 12.f);
                    ren.drawRoundedRect(r, {0.22f, 0.24f, 0.30f, a}, 12.f);
                    ren.drawRoundedRectOutline(r, CardsChrome::accent(a), 12.f, 2.5f);
                } else if (focus) {
                    ren.drawRoundedRect(r, {1.f, 1.f, 1.f, 0.13f * a}, 12.f);
                    ren.drawRoundedRectOutline(r, CardsChrome::accent(0.75f * a), 12.f, 1.5f);
                } else if (i + 1 < last && !isHeader(i + 1) && !(m_focusInContent && i + 1 == m_row)) {
                    // Hairline under the row, from the text in (as on a phone).
                    ren.drawRect({r.x + 20.f, ry + rowHeight(i) - 2.5f, r.width - 20.f, 1.f},
                                 {1.f, 1.f, 1.f, 0.08f * a});
                }
                // Ronda 73: a row that only shows something is quieter; one
                // that waits on another setting is dim; values read clearly.
                const bool info = isInfo(row);
                // (An info row reads the same whether it is marked enabled or not.)
                const nxui::Color ink = info ? soft : on ? white : dim.withAlpha(0.55f * a);
                const nxui::Color valInk = info ? dim.withAlpha(0.75f * a) : on ? white : dim.withAlpha(0.5f * a);
                const nxui::Color arrowInk = !on ? dim.withAlpha(0.4f * a)
                                           : focus ? CardsChrome::accent(a) : dim.withAlpha(0.7f * a);
                const std::string sub = row.subline && row.detail.empty() && !row.progress ? row.subline() : std::string();
                const bool twoLines = !row.detail.empty() || static_cast<bool>(row.progress) || static_cast<bool>(row.subline);
                const float labelY = twoLines ? r.y + 18.f : r.y + r.height * 0.5f;
                if (row.picture)
                    drawPicture(ren, chrome, row, {r.x + 20.f, r.y + (r.height - kPictureSide) * 0.5f, kPictureSide, kPictureSide}, a);
                if (row.onMove) // a reorder handle, as on a phone
                    for (int k = -1; k <= 1; ++k)
                        ren.drawRoundedRect({r.right() - 118.f, r.y + r.height * 0.5f + 7.f * k - 1.5f, 22.f, 3.f},
                                            {1.f, 1.f, 1.f, (focus ? 0.9f : 0.45f) * a}, 1.5f);
                if (row.toggle) drawToggle(ren, r.right() - 70.f, r.y + r.height * 0.5f, row.toggle(), on ? a : 0.4f * a);
                if (row.slider) drawSlider(ren, r.right() - 14.f - vw - 16.f - kSliderW, r.y + r.height * 0.5f,
                                           row.slider(), focus && on, on ? a : 0.4f * a);
                chrome.textMarquee(ren, lf, row.label, r.x + 20.f + picW, labelY, textW, ink);
                if (!value.empty() || row.opens)
                    drawValue(ren, chrome, row, value, valueIcon, stepper, r.right() - 16.f, valueW, r.y + r.height * 0.5f,
                              valInk, arrowInk, (on ? 1.f : 0.75f) * a);
                if (row.progress) {
                    const float f = std::clamp(row.progress(), 0.f, 1.f);
                    const nxui::Rect bar{r.x + 20.f, r.y + 40.f, std::min(300.f, r.width * 0.5f), 6.f};
                    ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.18f * a}, 3.f);
                    if (f > 0.f)
                        ren.drawRoundedRect({bar.x, bar.y, bar.width * f, bar.height},
                                            (f >= 1.f ? CardsChrome::kGreen : CardsChrome::accent(1.f)).withAlpha(a), 3.f);
                } else {
                    for (std::size_t l = 0; l < detail.size(); ++l)
                        chrome.textMid(ren, sf, detail[l], r.x + 20.f + picW,
                                       r.y + 43.f + kDetailLineH * static_cast<float>(l), dim.withAlpha(0.75f * a));
                    if (!sub.empty())
                        chrome.textMid(ren, sf, sub, r.x + 20.f + picW, r.y + 43.f, dim.withAlpha(0.75f * a));
                }
                ry += rowHeight(i);
            }
            // More rows above / below: arrows and a thin scroll bar.
            const int total = static_cast<int>(rows.size());
            if (m_scroll > 0 || last < total) {
                const nxui::Color arrow = dim.withAlpha(0.9f * a);
                const float cx = contentR.x + contentR.width * 0.5f;
                if (m_scroll > 0)
                    ren.drawTriangle({cx - 8.f, contentR.y + 8.f}, {cx + 8.f, contentR.y + 8.f},
                                     {cx, contentR.y + 1.f}, arrow);
                if (last < total)
                    ren.drawTriangle({cx - 8.f, contentR.bottom() - 8.f}, {cx + 8.f, contentR.bottom() - 8.f},
                                     {cx, contentR.bottom() - 1.f}, arrow);
                const float trackH = contentR.height - 24.f;
                const int shown = std::max(1, last - m_scroll);
                const float thumbH = std::max(30.f, trackH * static_cast<float>(shown) / static_cast<float>(total));
                const float t = std::clamp(static_cast<float>(m_scroll) /
                                           static_cast<float>(std::max(1, total - shown)), 0.f, 1.f);
                ren.drawRoundedRect({contentR.right() - 7.f, contentR.y + 12.f + (trackH - thumbH) * t, 4.f, thumbH},
                                    {1.f, 1.f, 1.f, 0.35f * a}, 2.f);
            }
        }

        } // the section's content
        (void)soft;

        if (!m_focusInContent || !m_sections[static_cast<std::size_t>(m_section)].panel.draw)
            drawHints(ren, chrome, p.right() - 36.f, p.bottom() - 20.f, a);

    } else {
        // Single-column sheet
        chrome.textMarquee(ren, tf, m_title, p.x + 32.f, p.y + 40.f, kW - 64.f, white);

        if (window()) { // its content says what the buttons do
            m_sections.front().panel.draw(ren, panelArea(), a, true);
            return;
        }
        float y = p.y + 78.f;
        const auto& rows = m_sections[static_cast<std::size_t>(m_section)].rows;
        if (!rows.empty()) {
            m_detailLines.resize(rows.size(), 1);
            const int last = lastVisibleFrom(m_scroll);
            const float rowsTop = y;
            for (int i = m_scroll; i < last; ++i) {
                const auto& row = rows[static_cast<std::size_t>(i)];
                std::string value = (row.value && !row.toggle) ? row.value() : std::string();
                const bool stepper = isStepper(row, value);
                const bool on = usable(row);
                const float opensW = row.opens ? kOpensW : 0.f;
                const std::string valueIcon = row.valueIcon && !value.empty() ? row.valueIcon() : std::string();
                const float valueW = (value.empty() ? 0.f : sf.measure(value).x) + (valueIcon.empty() ? 0.f : kValueIconW)
                                   + (stepper ? stepperExtra(lf) : 0.f) + opensW;
                // Sliders keep one width for their value ("100%" the widest):
                // the bar no longer jumps left at 100 (OmniLaunch-Mod).
                const float vw = row.toggle ? 60.f
                               : row.slider ? std::max(valueW, sf.measure("100%").x) : valueW;
                const float picW = row.picture ? kPictureW : 0.f;
                const float textW = kW - 48.f - vw - 48.f - (row.slider ? kSliderW + 16.f : 0.f) - picW;
                const std::vector<std::string> detail = row.progress || row.detail.empty()
                    ? std::vector<std::string>{} : chrome.wrap(sf, row.detail, textW, kMaxDetailLines);
                m_detailLines[static_cast<std::size_t>(i)] = std::max(1, static_cast<int>(detail.size()));
                const nxui::Rect r{p.x + 24.f, y, kW - 48.f, rowHeight(i) - 6.f};
                {
                    Hit h{i, r, {}, {}};
                    if (row.slider) h.slider = {r.right() - 16.f - vw - 16.f - kSliderW, r.y + r.height * 0.5f - 3.f, kSliderW, 6.f};
                    if (!value.empty()) h.value = {r.right() - 16.f - valueW, r.y, valueW, r.height};
                    m_hits.push_back(h);
                }
                const bool focus = i == m_row;
                if (focus) {
                    ren.drawRoundedRect(r, {1.f, 1.f, 1.f, 0.14f * a}, 16.f);
                    ren.drawRoundedRectOutline(r, CardsChrome::accent(0.9f * a), 16.f, 2.f);
                }
                const nxui::Color ink = on ? white : dim.withAlpha(0.5f * a);
                const nxui::Color arrowInk = !on ? dim.withAlpha(0.4f * a) : focus ? CardsChrome::accent(a) : dim;
                const std::string sub = row.subline && row.detail.empty() && !row.progress ? row.subline() : std::string();
                const bool twoLines = !row.detail.empty() || static_cast<bool>(row.progress) || static_cast<bool>(row.subline);
                if (row.picture)
                    drawPicture(ren, chrome, row, {r.x + 16.f, r.y + (r.height - kPictureSide) * 0.5f, kPictureSide, kPictureSide}, a);
                const float labelY = twoLines ? r.y + 18.f : r.y + r.height * 0.5f;
                if (row.toggle) drawToggle(ren, r.right() - 70.f, r.y + r.height * 0.5f, row.toggle(), on ? a : 0.4f * a);
                if (row.slider) drawSlider(ren, r.right() - 16.f - vw - 16.f - kSliderW, r.y + r.height * 0.5f,
                                           row.slider(), focus && on, on ? a : 0.4f * a);
                chrome.textMarquee(ren, lf, row.label, r.x + 16.f + picW, labelY, textW, ink);
                if (!value.empty() || row.opens)
                    drawValue(ren, chrome, row, value, valueIcon, stepper, r.right() - 16.f, valueW, r.y + r.height * 0.5f,
                              ink, arrowInk, (on ? 1.f : 0.75f) * a);
                if (row.progress) {
                    const float f = std::clamp(row.progress(), 0.f, 1.f);
                    const nxui::Rect bar{r.x + 16.f, r.y + 40.f, std::min(300.f, r.width * 0.5f), 6.f};
                    ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.18f * a}, 3.f);
                    if (f > 0.f)
                        ren.drawRoundedRect({bar.x, bar.y, bar.width * f, bar.height},
                                            (f >= 1.f ? CardsChrome::kGreen : CardsChrome::accent(1.f)).withAlpha(a), 3.f);
                } else {
                    for (std::size_t l = 0; l < detail.size(); ++l)
                        chrome.textMid(ren, sf, detail[l], r.x + 16.f + picW,
                                       r.y + 43.f + kDetailLineH * static_cast<float>(l), dim);
                    if (!sub.empty())
                        chrome.textMid(ren, sf, sub, r.x + 16.f + picW, r.y + 43.f, dim);
                }
                y += rowHeight(i);
            }

            if (m_scroll > 0)
                ren.drawTriangle({p.x + kW * 0.5f - 8.f, rowsTop - 4.f}, {p.x + kW * 0.5f + 8.f, rowsTop - 4.f},
                                 {p.x + kW * 0.5f, rowsTop - 12.f}, dim);
            if (last < static_cast<int>(rows.size()))
                ren.drawTriangle({p.x + kW * 0.5f - 8.f, y + 2.f}, {p.x + kW * 0.5f + 8.f, y + 2.f},
                                 {p.x + kW * 0.5f, y + 10.f}, dim);
        }

        drawHints(ren, chrome, p.right() - 24.f, p.bottom() - 14.f, a);
    }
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
    if (twoCols && !m_grab)
        hints.push_back({g::button(B::L) + " " + g::button(B::R), i18n.tr("hint.section", "Section")});
    if (!m_grab)
        hints.push_back({g::button(B::B), i18n.tr("hint.back", "Back")});
    g::drawHintBar(ren, chrome.iconFont(), chrome.smallFont(), hints, right, bottom, a);
}

} // namespace cards
