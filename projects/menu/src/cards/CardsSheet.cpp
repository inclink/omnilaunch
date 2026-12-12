#include "cards/CardsSheet.hpp"
#include "cards/CardsChrome.hpp"
#include "core/ButtonGlyph.hpp"
#include <nxui/core/Font.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Renderer.hpp>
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
// A detail longer than its row wraps instead of ending in "...": each extra
// line makes that row this much taller, up to kMaxDetailLines lines.
constexpr float kDetailLineH = 21.f;
constexpr int kMaxDetailLines = 3;
constexpr float kRepeatDelay = 0.35f;
constexpr float kRepeatRate = 0.075f;
} // namespace

bool CardsSheet::twoColumns() const {
    return m_sections.size() > 1 && !m_sections.front().icon.empty();
}

int CardsSheet::visibleRows() const {
    return twoColumns() ? kVisibleRowsTwoCols : kVisibleRows;
}

float CardsSheet::rowHeight(int i) const {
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
    return std::min(i, n);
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
    if (!refreshing)
        m_detailLines.clear(); // a refresh keeps the measured heights (no jump)
    m_reorderSection = {};
    if (!refreshing) {
        m_focusInContent = m_sections.size() == 1 || m_sections.front().icon.empty();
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

void CardsSheet::clampFocus() {
    m_section = std::clamp(m_section, 0, static_cast<int>(m_sections.size()) - 1);
    const int n = static_cast<int>(m_sections[static_cast<std::size_t>(m_section)].rows.size());
    m_row = n > 0 ? std::clamp(m_row, 0, n - 1) : 0;
    if (m_row < m_scroll)
        m_scroll = m_row;
    m_scroll = std::max(0, m_scroll);
    while (m_scroll < m_row && m_row >= lastVisibleFrom(m_scroll))
        ++m_scroll;
}

void CardsSheet::moveRow(int dir) {
    const int n = static_cast<int>(m_sections[static_cast<std::size_t>(m_section)].rows.size());
    if (n == 0)
        return;
    const int next = std::clamp(m_row + dir, 0, n - 1);
    if (next != m_row) {
        m_row = next;
        clampFocus();
        if (m_nav) m_nav();
    }
}

bool CardsSheet::handleInput(nxui::Input& in, float dt) {
    if (!m_open)
        return false;
    if (m_closing)
        return true;
    using B = nxui::Button;

    if (m_sections.size() > 1) {
        if (m_reorderSection && (in.isDown(B::X) || in.isDown(B::Y))) {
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
            if (m_focusInContent && !m_sections.front().icon.empty()) {
                m_focusInContent = false;
                m_repeatDir = 0;
                if (m_nav) m_nav();
                return true;
            }
            beginClose();
            return true;
        }
        if (!m_focusInContent) {
            if (in.isDown(B::DUp) || in.isDown(B::LStickU)) {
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
            if (in.isDown(B::DDown) || in.isDown(B::LStickD)) {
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
            if (!in.touchDown()) return true;
        }
    } else {
        if (in.isDown(B::B)) {
            beginClose();
            return true;
        }
    }

    if (in.touchDown()) {
        const float x = in.touchX(), y = in.touchY();
        const bool twoCols = (m_sections.size() > 1 && !m_sections.front().icon.empty());
        const float kW = twoCols ? kMultiW : kSingleW;
        const float kH = twoCols ? kMultiH : kSingleH;
        const float kX = (1280.f - kW) * 0.5f;
        const float kY = (720.f - kH) * 0.5f;
        const float py = kY + 18.f * (1.f - m_in) * (1.f - m_in);

        // Sidebar tap in twoCols
        if (twoCols && x >= kSideX && x <= kSideX + kSideW && y >= py + kSideTop) {
            const float secH = std::min(56.f, (kH - kSideTop - 40.f) / static_cast<float>(m_sections.size()));
            const int s = static_cast<int>((y - (py + kSideTop)) / (secH + 4.f));
            if (s >= 0 && s < static_cast<int>(m_sections.size())) {
                m_section = s;
                m_focusInContent = false;
                m_row = 0;
                m_scroll = 0;
                m_detailLines.clear();
                clampFocus();
                if (m_nav) m_nav();
                return true;
            }
        }

        const float top = twoCols ? py + kContentTop + 10.f : py + 78.f + (m_sections.size() > 1 ? 52.f : 0.f);
        const float rowLeft = twoCols ? (kContentX + 14.f) : (kX + 24.f);
        const float rowRight = twoCols ? (1280.f - 48.f) : (kX + kW - 24.f);
        if (x >= rowLeft && x <= rowRight && y >= top && y < top + rowsAreaHeight()) {
            const int last = lastVisibleFrom(m_scroll);
            int i = m_scroll;
            for (float rowBottom = top; i < last; ++i) {
                rowBottom += rowHeight(i);
                if (y < rowBottom) break;
            }
            const auto& list = m_sections[static_cast<std::size_t>(m_section)].rows;
            if (i < last && i < static_cast<int>(list.size())) {
                const bool activate = i == m_row;
                m_focusInContent = true;
                m_row = i;
                const Row row = list[static_cast<std::size_t>(i)];
                if (activate && row.enabled) {
                    if (row.onA) { if (m_act) m_act(); row.onA(); }
                    else if (row.onChange) changeRow(row, 1);
                } else if (m_nav) m_nav();
                return true;
            }
        }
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
    const Row row = rows[static_cast<std::size_t>(m_row)];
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
    if (in.isDown(B::A)) {
        if (row.onA) {
            if (m_act) m_act();
            row.onA();
        } else if (row.onChange) {
            changeRow(row, 1);
        }
    }
    return true;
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

// HomeNX on/off switch: a pill with a knob, green when on.
void drawToggle(nxui::Renderer& ren, float x, float cy, bool on, float a) {
    const nxui::Rect pill{x, cy - 16.f, 56.f, 32.f};
    ren.drawRoundedRect(pill, on ? CardsChrome::kGreen.withAlpha(a) : nxui::Color(1.f, 1.f, 1.f, 0.22f * a), 16.f);
    ren.drawCircle({on ? pill.right() - 16.f : pill.x + 16.f, cy}, 12.5f, nxui::Color(1.f, 1.f, 1.f, a), 28);
}
} // namespace

void CardsSheet::render(nxui::Renderer& ren, CardsChrome& chrome) const {
    if (!m_open)
        return;
    const float a = 1.f - (1.f - m_in) * (1.f - m_in);

    const bool twoCols = (m_sections.size() > 1 && !m_sections.front().icon.empty());
    const float kW = twoCols ? kMultiW : kSingleW;
    const float kH = twoCols ? kMultiH : kSingleH;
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
        const float full = glass == 0 ? 0.62f : glass == 2 ? 0.94f : 0.80f;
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
        chrome.textMarquee(ren, tf, m_title, p.x + kSideX + 12.f, p.y + 52.f, 400.f, white);

        const float secW = kSideW;
        const float secX = p.x + kSideX;
        const float secY = p.y + kSideTop;
        const float secH = std::min(52.f, (p.height - kSideTop - 40.f) / static_cast<float>(m_sections.size()));
        const nxui::Color soft{0.86f, 0.88f, 0.92f, 0.82f * a};

        for (std::size_t s = 0; s < m_sections.size(); ++s) {
            const auto& sec = m_sections[s];
            const nxui::Rect secR{secX, secY + static_cast<float>(s) * (secH + 4.f), secW, secH};
            const bool selected = (static_cast<int>(s) == m_section);
            const bool focused = selected && !m_focusInContent;
            if (focused)
                ren.drawRoundedRect(secR, {1.f, 1.f, 1.f, 0.16f * a}, 12.f);
            else if (selected)
                ren.drawRoundedRect(secR, {1.f, 1.f, 1.f, 0.07f * a}, 12.f);
            if (focused) // a slim accent mark, not a ring
                ren.drawRoundedRect({secR.x + 3.f, secR.y + secH * 0.25f, 3.f, secH * 0.5f}, CardsChrome::accent(a), 1.5f);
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

        const auto& rows = m_sections[static_cast<std::size_t>(m_section)].rows;
        if (!rows.empty()) {
            m_detailLines.resize(rows.size(), 1);
            const int last = lastVisibleFrom(m_scroll);
            // The inset card wraps the rows shown (it used to fill the screen).
            float used = 0.f;
            for (int i = m_scroll; i < last; ++i) used += rowHeight(i);
            const nxui::Rect card{contentR.x, contentR.y, contentR.width,
                                  std::min(contentR.height, used + 16.f)};
            ren.drawRoundedRect(card, {1.f, 1.f, 1.f, 0.06f * a}, 18.f);
            float ry = contentR.y + 10.f;
            for (int i = m_scroll; i < last; ++i) {
                const auto& row = rows[static_cast<std::size_t>(i)];
                std::string value = (row.value && !row.toggle) ? row.value() : std::string();
                if (row.onChange && !value.empty() && !row.slider)
                    value = "\u2039  " + value + "  \u203A";
                const float valueW = value.empty() ? 0.f : sf.measure(value).x;
                // Sliders keep one width for their value ("100%" the widest):
                // the bar no longer jumps left at 100 (OmniLaunch-Mod).
                const float vw = row.toggle ? 60.f
                               : row.slider ? std::max(valueW, sf.measure("100%").x) : valueW;
                const float textW = contentR.width - 28.f - vw - 36.f - (row.slider ? kSliderW + 16.f : 0.f);
                const std::vector<std::string> detail = row.progress || row.detail.empty()
                    ? std::vector<std::string>{} : chrome.wrap(sf, row.detail, textW, kMaxDetailLines);
                m_detailLines[static_cast<std::size_t>(i)] = std::max(1, static_cast<int>(detail.size()));
                const nxui::Rect r{contentR.x + 8.f, ry, contentR.width - 16.f, rowHeight(i) - 4.f};
                const bool focus = (m_focusInContent && i == m_row);
                if (focus) {
                    ren.drawRoundedRect(r, {1.f, 1.f, 1.f, 0.13f * a}, 12.f);
                    ren.drawRoundedRectOutline(r, CardsChrome::accent(0.75f * a), 12.f, 1.5f);
                } else if (i + 1 < last && !(m_focusInContent && i + 1 == m_row)) {
                    // Hairline under the row, from the text in (as on a phone).
                    ren.drawRect({r.x + 20.f, ry + rowHeight(i) - 2.5f, r.width - 20.f, 1.f},
                                 {1.f, 1.f, 1.f, 0.08f * a});
                }
                const nxui::Color ink = row.enabled ? white : dim.withAlpha(0.55f * a);
                const nxui::Color valInk = row.enabled ? soft : dim.withAlpha(0.5f * a);
                const bool twoLines = !row.detail.empty() || static_cast<bool>(row.progress);
                const float labelY = twoLines ? r.y + 18.f : r.y + r.height * 0.5f;
                if (row.toggle) drawToggle(ren, r.right() - 70.f, r.y + r.height * 0.5f, row.toggle(), a);
                if (row.slider) drawSlider(ren, r.right() - 14.f - vw - 16.f - kSliderW, r.y + r.height * 0.5f,
                                           row.slider(), focus, a);
                chrome.textMarquee(ren, lf, row.label, r.x + 20.f, labelY, textW, ink);
                if (!value.empty())
                    chrome.textMid(ren, sf, value, r.right() - 16.f - valueW, r.y + r.height * 0.5f, valInk);
                if (row.progress) {
                    const float f = std::clamp(row.progress(), 0.f, 1.f);
                    const nxui::Rect bar{r.x + 20.f, r.y + 40.f, std::min(300.f, r.width * 0.5f), 6.f};
                    ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.18f * a}, 3.f);
                    if (f > 0.f)
                        ren.drawRoundedRect({bar.x, bar.y, bar.width * f, bar.height},
                                            (f >= 1.f ? CardsChrome::kGreen : CardsChrome::accent(1.f)).withAlpha(a), 3.f);
                } else {
                    for (std::size_t l = 0; l < detail.size(); ++l)
                        chrome.textMid(ren, sf, detail[l], r.x + 20.f,
                                       r.y + 43.f + kDetailLineH * static_cast<float>(l), dim.withAlpha(0.75f * a));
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

        // Action hint capsules
        auto& i18n = nxui::I18n::instance();
        std::vector<ui::glyph::ActionHint> hints;
        hints.push_back({ui::glyph::button(nxui::Button::A), i18n.tr("hint.select", "Select")});
        if (m_focusInContent) {
            // The hint font is the Switch button font: it has no "‹ ›" (they
            // drew as two empty boxes). Its D-pad glyph is the direction pad.
            hints.push_back({ui::glyph::dpad(), i18n.tr("hint.change", "Change")});
        }
        hints.push_back({ui::glyph::button(nxui::Button::L) + " " + ui::glyph::button(nxui::Button::R),
                         i18n.tr("hint.section", "Section")});
        hints.push_back({ui::glyph::button(nxui::Button::B), i18n.tr("hint.back", "Back")});
        ui::glyph::drawHintBar(ren, chrome.iconFont(), chrome.smallFont(), hints, p.right() - 36.f, p.bottom() - 20.f, a);

    } else {
        // Single-column sheet
        chrome.textMarquee(ren, tf, m_title, p.x + 32.f, p.y + 40.f, kW - 64.f, white);

        float y = p.y + 78.f;
        const auto& rows = m_sections[static_cast<std::size_t>(m_section)].rows;
        if (!rows.empty()) {
            m_detailLines.resize(rows.size(), 1);
            const int last = lastVisibleFrom(m_scroll);
            const float rowsTop = y;
            for (int i = m_scroll; i < last; ++i) {
                const auto& row = rows[static_cast<std::size_t>(i)];
                std::string value = (row.value && !row.toggle) ? row.value() : std::string();
                if (row.onChange && !value.empty() && !row.slider)
                    value = "\u2039  " + value + "  \u203A";
                const float valueW = value.empty() ? 0.f : sf.measure(value).x;
                // Sliders keep one width for their value ("100%" the widest):
                // the bar no longer jumps left at 100 (OmniLaunch-Mod).
                const float vw = row.toggle ? 60.f
                               : row.slider ? std::max(valueW, sf.measure("100%").x) : valueW;
                const float textW = kW - 48.f - vw - 48.f - (row.slider ? kSliderW + 16.f : 0.f);
                const std::vector<std::string> detail = row.progress || row.detail.empty()
                    ? std::vector<std::string>{} : chrome.wrap(sf, row.detail, textW, kMaxDetailLines);
                m_detailLines[static_cast<std::size_t>(i)] = std::max(1, static_cast<int>(detail.size()));
                const nxui::Rect r{p.x + 24.f, y, kW - 48.f, rowHeight(i) - 6.f};
                const bool focus = i == m_row;
                if (focus) {
                    ren.drawRoundedRect(r, {1.f, 1.f, 1.f, 0.14f * a}, 16.f);
                    ren.drawRoundedRectOutline(r, CardsChrome::accent(0.9f * a), 16.f, 2.f);
                }
                const nxui::Color ink = row.enabled ? white : dim.withAlpha(0.5f * a);
                const bool twoLines = !row.detail.empty() || static_cast<bool>(row.progress);
                const float labelY = twoLines ? r.y + 18.f : r.y + r.height * 0.5f;
                if (row.toggle) drawToggle(ren, r.right() - 70.f, r.y + r.height * 0.5f, row.toggle(), a);
                if (row.slider) drawSlider(ren, r.right() - 16.f - vw - 16.f - kSliderW, r.y + r.height * 0.5f,
                                           row.slider(), focus, a);
                chrome.textMarquee(ren, lf, row.label, r.x + 16.f, labelY, textW, ink);
                if (!value.empty())
                    chrome.textMid(ren, sf, value, r.right() - 16.f - valueW, r.y + r.height * 0.5f, ink);
                if (row.progress) {
                    const float f = std::clamp(row.progress(), 0.f, 1.f);
                    const nxui::Rect bar{r.x + 16.f, r.y + 40.f, std::min(300.f, r.width * 0.5f), 6.f};
                    ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.18f * a}, 3.f);
                    if (f > 0.f)
                        ren.drawRoundedRect({bar.x, bar.y, bar.width * f, bar.height},
                                            (f >= 1.f ? CardsChrome::kGreen : CardsChrome::accent(1.f)).withAlpha(a), 3.f);
                } else {
                    for (std::size_t l = 0; l < detail.size(); ++l)
                        chrome.textMid(ren, sf, detail[l], r.x + 16.f,
                                       r.y + 43.f + kDetailLineH * static_cast<float>(l), dim);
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

        auto& i18n = nxui::I18n::instance();
        std::vector<ui::glyph::ActionHint> hints;
        hints.push_back({ui::glyph::button(nxui::Button::A), i18n.tr("hint.select", "Select")});
        hints.push_back({ui::glyph::button(nxui::Button::B), i18n.tr("hint.back", "Back")});
        ui::glyph::drawHintBar(ren, chrome.iconFont(), chrome.smallFont(), hints, p.right() - 24.f, p.bottom() - 14.f, a);
    }
}

} // namespace cards
