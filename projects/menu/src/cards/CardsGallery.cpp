// CardsHomeActivity, the Gallery's grid (3.1): where each picture is, the
// finger, the buttons and its drawing. What it holds and what is done with it
// (listing, sending, deleting) is in CardsShare.cpp; one photo or video on the
// whole screen, in CardsViewer.cpp.
//
// With the finger: it follows, goes on after a flick and stretches at the
// ends; a tap opens; holding one down marks it, and dragging then marks what
// it passes; two fingers change how many there are in a row; the bar at the
// right goes anywhere at once. With the buttons the focus shows, and the hints.

#include "cards/CardsSilkWaves.hpp"
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "core/ButtonGlyph.hpp"
#include "home/HomeCore.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace cards {

namespace {
using B = nxui::Button;
constexpr float kSideGap = 24.f, kGap = 6.f, kTop = 92.f, kBottom = 720.f, kFoot = 92.f;
constexpr float kDateTall = 44.f;           // the date above its pictures
constexpr float kHoldFor = 0.36f;           // a press this long marks
constexpr float kGlide = 0.30f, kSwap = 0.24f;
constexpr float kTile = 10.f;               // corners
constexpr float kScrubX = 1267.f, kScrubTall = 66.f;

const nxui::Rect kTabs{356.f, 28.f, 520.f, 44.f};
const nxui::Rect kSelect{1280.f - kSideGap - 138.f, 28.f, 138.f, 44.f};
const nxui::Rect kGame{kSelect.x - 10.f - 220.f, 28.f, 220.f, 44.f};
const nxui::Rect kNoPicture{1280.f - kSideGap - 244.f, 28.f, 244.f, 44.f}; // choosing a background: none,
const nxui::Rect kWavesPick{kNoPicture.x - 6.f - 118.f, 28.f, 118.f, 44.f};  // or the drawn waves (3.2)
const nxui::Rect kBar{640.f - 330.f, 628.f, 660.f, 64.f};
const nxui::Rect kBarSend{kBar.right() - 8.f - 122.f, kBar.y + 8.f, 122.f, 48.f};
const nxui::Rect kBarDelete{kBarSend.x - 8.f - 122.f, kBar.y + 8.f, 122.f, 48.f};
const nxui::Rect kBarAll{kBarDelete.x - 8.f - 122.f, kBar.y + 8.f, 122.f, 48.f};
const nxui::Rect kBarClose{kBar.x + 8.f, kBar.y + 8.f, 48.f, 48.f};

nxui::Rect tab(int i) {
    const float w = kTabs.width / 4.f;
    return {kTabs.x + w * static_cast<float>(i), kTabs.y, w, kTabs.height};
}

nxui::Rect mixed(const nxui::Rect& a, const nxui::Rect& b, float k) {
    const auto m = [k](float x, float y) { return x + (y - x) * k; };
    return {m(a.x, b.x), m(a.y, b.y), m(a.width, b.width), m(a.height, b.height)};
}

float ease(float k) { k = std::clamp(k, 0.f, 1.f); return 1.f - (1.f - k) * (1.f - k) * (1.f - k); }

/// The n-th of "a,b,c".
std::string nth(const std::string& list, int n) {
    std::size_t at = 0;
    for (; n > 0; --n) {
        at = list.find(',', at);
        if (at == std::string::npos) return {};
        ++at;
    }
    return list.substr(at, list.find(',', at) - at);
}
} // namespace

int CardsHomeActivity::galleryCols() const { return std::clamp(m_core.config().cards.galleryCols, 3, 6); }

// Where each one goes: a date, its pictures in rows, the next date.
void CardsHomeActivity::layoutGallery() {
    const int cols = galleryCols(), n = static_cast<int>(m_shots.size());
    const float w = (1280.f - kSideGap * 2.f - kGap * static_cast<float>(cols - 1)) / static_cast<float>(cols), h = w * 9.f / 16.f;
    m_tileAt.assign(m_shots.size(), {});
    m_albumDateHeaders.clear();
    float y = 0.f;
    for (int begin = 0; begin < n;) {
        int end = begin + 1;
        const std::string& date = m_shots[static_cast<std::size_t>(begin)].date;
        while (end < n && m_shots[static_cast<std::size_t>(end)].date == date) ++end;
        m_albumDateHeaders.push_back({date, y, begin, end - begin});
        y += kDateTall;
        for (int i = begin; i < end; ++i)
            m_tileAt[static_cast<std::size_t>(i)] = {kSideGap + static_cast<float>((i - begin) % cols) * (w + kGap),
                                                     y + static_cast<float>((i - begin) / cols) * (h + kGap), w, h};
        y += static_cast<float>((end - begin + cols - 1) / cols) * (h + kGap) + 10.f;
        begin = end;
    }
}

nxui::Rect CardsHomeActivity::shareTileRect(int index, float scroll) const {
    if (index < 0 || index >= static_cast<int>(m_tileAt.size()))
        return {640.f, 360.f, 0.f, 0.f};
    nxui::Rect r = m_tileAt[static_cast<std::size_t>(index)];
    r.y += kTop - scroll;
    // (m_gridAt may be a little ahead: after deleting, they wait where they were.)
    if (const float k = (m_time - m_gridAt) / kGlide; k < 1.f && index < static_cast<int>(m_gridFrom.size()))
        return mixed(m_gridFrom[static_cast<std::size_t>(index)], r, ease(k));
    return r;
}

float CardsHomeActivity::galleryMost() const {
    return m_tileAt.empty() ? 0.f : std::max(0.f, m_tileAt.back().bottom() + kFoot - (kBottom - kTop));
}

// Another size: what is in the middle (or has the focus) stays where it is.
void CardsHomeActivity::setGalleryCols(int cols) {
    cols = std::clamp(cols, 3, 6);
    if (cols == galleryCols() || m_tileAt.empty())
        return;
    int keep = m_shareFocus;
    if (m_shareFree) {
        float best = 1e9f;
        for (int i = 0; i < static_cast<int>(m_tileAt.size()); ++i) {
            const nxui::Rect r = shareTileRect(i, m_shareScroll);
            const float d = std::abs(r.y + r.height * 0.5f - 400.f) + std::abs(r.x + r.width * 0.5f - 640.f) * 0.3f;
            if (d < best) { best = d; keep = i; }
        }
    }
    std::vector<nxui::Rect> from(m_tileAt.size());
    for (int i = 0; i < static_cast<int>(from.size()); ++i) from[static_cast<std::size_t>(i)] = shareTileRect(i, m_shareScroll);
    m_core.config().cards.galleryCols = cols;
    m_configSaveDirty = true;
    layoutGallery();
    m_gridFrom = std::move(from);
    m_gridAt = m_time;
    m_gridClosing = false;
    m_shareFinger.stop();
    const auto k = static_cast<std::size_t>(std::clamp(keep, 0, static_cast<int>(m_tileAt.size()) - 1));
    const float middle = m_gridFrom[k].y + m_gridFrom[k].height * 0.5f;
    m_shareScroll = std::clamp(kTop + m_tileAt[k].y + m_tileAt[k].height * 0.5f - middle, 0.f, galleryMost());
    m_audio.playSfx(Sfx::Navigate);
}

// The ones on screen and a couple of rows more, for their small pictures.
void CardsHomeActivity::galleryRange(int& first, int& last) const {
    first = 0;
    last = -1;
    const int n = static_cast<int>(m_tileAt.size());
    if (n == 0 || n != static_cast<int>(m_shots.size()))
        return;
    const float tall = m_tileAt.front().height, from = m_shareScroll - tall * 1.2f, to = m_shareScroll + kBottom - kTop + tall * 2.2f;
    const auto a = std::partition_point(m_tileAt.begin(), m_tileAt.end(), [from](const nxui::Rect& r) { return r.y < from; });
    const auto b = std::partition_point(a, m_tileAt.end(), [to](const nxui::Rect& r) { return r.y < to; });
    first = static_cast<int>(a - m_tileAt.begin());
    last = static_cast<int>(b - m_tileAt.begin()) - 1;
}

int CardsHomeActivity::galleryHit(float x, float y) const {
    if (y < kTop - 6.f)
        return -1;
    for (int i = 0; i < static_cast<int>(m_tileAt.size()); ++i) {
        const nxui::Rect r = shareTileRect(i, m_shareScroll);
        if (r.y > kBottom) break;
        if (r.expanded(kGap * 0.5f).contains(x, y)) return i;
    }
    return -1;
}

// The one above (rows < 0) or below, by where they really are.
int CardsHomeActivity::shareNeighbor(int index, int rows) const {
    const int n = static_cast<int>(m_tileAt.size());
    if (index < 0 || index >= n)
        return std::clamp(index, 0, std::max(0, n - 1));
    const auto at = [this](int i) -> const nxui::Rect& { return m_tileAt[static_cast<std::size_t>(i)]; };
    int i = index;
    if (rows > 0) {
        while (i < n && at(i).y == at(index).y) ++i; // the first of the next row
        if (i >= n) return index;
        while (i + 1 < n && at(i + 1).y == at(i).y && at(i).x < at(index).x - 1.f) ++i;
    } else {
        while (i >= 0 && at(i).y == at(index).y) --i; // the last of the row before
        if (i < 0) return index;
        while (at(i).x > at(index).x + 1.f) --i;
    }
    return i;
}

// "Hoy", "Ayer", "Martes 23 de diciembre", with the year when it is not this one.
const std::string& CardsHomeActivity::galleryDate(const std::string& date) {
    if (const auto it = m_dateNames.find(date); it != m_dateNames.end())
        return it->second;
    auto& t = nxui::I18n::instance();
    std::string name = date;
    int y = 0, m = 0, d = 0;
    if (date.empty()) {
        name = t.tr("cards.gallery_no_date", "No date");
    } else if (std::sscanf(date.c_str(), "%d-%d-%d", &y, &m, &d) == 3 && m >= 1 && m <= 12) {
        std::tm day{};
        day.tm_year = y - 1900;
        day.tm_mon = m - 1;
        day.tm_mday = d;
        day.tm_hour = 12;
        day.tm_isdst = -1;
        const std::time_t then = std::mktime(&day), now = std::time(nullptr);
        std::tm today{};
        localtime_r(&now, &today);
        const int year = today.tm_year + 1900;
        today.tm_hour = 12;
        today.tm_min = today.tm_sec = 0;
        today.tm_isdst = -1;
        const long ago = std::lround(std::difftime(std::mktime(&today), then) / 86400.0);
        if (ago == 0) {
            name = t.tr("cards.gallery_today", "Today");
        } else if (ago == 1) {
            name = t.tr("cards.gallery_yesterday", "Yesterday");
        } else {
            name = t.tr("cards.gallery_date", "{w}, {m} {d}");
            const auto put = [&name](const char* key, const std::string& v) { if (const auto p = name.find(key); p != std::string::npos) name.replace(p, 3, v); };
            put("{w}", nth(t.tr("cards.gallery_days", "Sunday,Monday,Tuesday,Wednesday,Thursday,Friday,Saturday"), day.tm_wday));
            put("{m}", nth(t.tr("cards.gallery_months", "January,February,March,April,May,June,July,August,September,October,November,December"), m - 1));
            put("{d}", std::to_string(d));
            if (y != year) name += t.tr("cards.gallery_year", ", ") + std::to_string(y);
        }
    }
    return m_dateNames.emplace(date, std::move(name)).first->second;
}

void CardsHomeActivity::markShot(int index, bool on) {
    if (index < 0 || index >= static_cast<int>(m_shareSel.size()) || static_cast<bool>(m_shareSel[static_cast<std::size_t>(index)]) == on)
        return;
    m_shareSel[static_cast<std::size_t>(index)] = on ? 1 : 0;
    m_audio.playSfx(on ? Sfx::ThemeToggle : Sfx::ToggleOff);
}

void CardsHomeActivity::endMarking() {
    m_shareMarking = false;
    m_shareSweep = -1;
    std::fill(m_shareSel.begin(), m_shareSel.end(), char{0});
    m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::setAlbum(AlbumFilter album) {
    if (album == m_albumFilter)
        return;
    m_gridSwapDir = static_cast<int>(album) > static_cast<int>(m_albumFilter) ? 1 : -1;
    m_gridSwapAt = m_time;
    m_albumFilter = album;
    applyAlbumFilter();
    m_audio.playSfx(Sfx::Navigate);
}

// What moves on its own: the flick, the long press, the bar at the right.
void CardsHomeActivity::updateGallery(float dt) {
    const int n = static_cast<int>(m_tileAt.size());
    const float most = galleryMost();
    const bool grid = m_shareStage == 0 && m_sharePreviewDrawIndex < 0 && !m_gamePanel && !m_galleryDeleteConfirm;
    m_galleryTab += (static_cast<float>(static_cast<int>(m_albumFilter)) - m_galleryTab) * (1.f - std::exp(-dt * 16.f));
    m_shareMarkK = std::clamp(m_shareMarkK + (m_shareMarking && !m_sharePickBg && m_shareStage == 0 ? dt / 0.20f : -dt / 0.16f), 0.f, 1.f);
    if (!m_shareRing && grid && m_sharePress >= 0 && !m_shareFinger.moved()) m_sharePressK = std::min(1.f, m_sharePressK + dt / 0.10f);
    else m_sharePressK = std::max(0.f, m_sharePressK - dt / 0.14f);
    auto& in = app().input();
    // Held still on one: it is marked, and the finger can go on marking.
    if (grid && m_sharePress >= 0 && m_shareSweep < 0 && !m_sharePickBg && in.isTouching() && !in.twoFingers() && !m_shareFinger.moved() &&
        m_sharePress < n && m_time - m_sharePressAt > kHoldFor) {
        m_shareFinger.stop();
        m_shareSweep = m_shareFocus = m_sharePress;
        m_shareSweepWas = m_shareSel;
        m_shareSweepOn = !m_shareSel[static_cast<std::size_t>(m_sharePress)];
        m_shareMarking = true;
        m_sharePress = -1;
        markShot(m_shareSweep, m_shareSweepOn);
    }
    if (m_shareSweep >= 0 && in.isTouching()) {
        // Near an edge it goes on by itself, so more can be marked.
        const float y = in.touchY();
        const float push = y < kTop + 50.f ? -(kTop + 50.f - y) : y > 610.f ? y - 610.f : 0.f;
        if (push != 0.f) {
            m_shareScroll = std::clamp(m_shareScroll + std::clamp(push * 9.f, -1100.f, 1100.f) * dt, 0.f, most);
            m_shareMovedAt = m_time;
        }
        const int to = galleryHit(in.touchX(), y);
        if (to >= 0 && to != m_shareFocus) {
            const int a = std::min(m_shareSweep, to), b = std::max(m_shareSweep, to);
            for (int i = 0; i < n; ++i)
                m_shareSel[static_cast<std::size_t>(i)] = i >= a && i <= b ? (m_shareSweepOn ? 1 : 0) : m_shareSweepWas[static_cast<std::size_t>(i)];
            m_shareFocus = to;
            m_audio.playSfx(Sfx::Navigate);
        }
        return;
    }
    if (m_shareScrub || m_shareFinger.held()) {
        if (m_shareScrub || m_shareFinger.moved()) m_shareMovedAt = m_time;
    } else if (m_shareFree) {
        if (m_shareFinger.glide(dt, m_shareScroll, most)) m_shareMovedAt = m_time;
    } else if (n > 0) {
        // The focus in view, with its date.
        const nxui::Rect& r = m_tileAt[static_cast<std::size_t>(std::clamp(m_shareFocus, 0, n - 1))];
        float want = m_shareScroll;
        if (r.y - kDateTall - 4.f < want) want = r.y - kDateTall - 4.f;
        if (r.bottom() + kFoot - want > kBottom - kTop) want = r.bottom() + kFoot - (kBottom - kTop);
        want = std::clamp(want, 0.f, most);
        if (std::abs(want - m_shareScroll) > 1.f) m_shareMovedAt = m_time;
        m_shareScroll += (want - m_shareScroll) * (1.f - std::exp(-dt * 15.f));
    }
    m_scrubK = std::clamp(m_scrubK + (most > 200.f && m_time - m_shareMovedAt < 0.9f ? dt / 0.12f : -dt / 0.35f), 0.f, 1.f);
}

void CardsHomeActivity::handleGalleryInput(nxui::Input& in) {
    const int n = static_cast<int>(m_shots.size());
    const float x = in.touchX(), y = in.touchY(), most = galleryMost();
    const float thumbY = kTop + 14.f + (kBottom - kTop - 28.f - kScrubTall) * (most > 0.f ? std::clamp(m_shareScroll / most, 0.f, 1.f) : 0.f);
    const auto askDelete = [this]() {
        requestGalleryDelete();
        if (m_galleryDeleteConfirm)
            m_audio.playSfx(Sfx::ModalShow);
    };
    const auto send = [this, n]() { if (n > 0) beginShareSend(shareSelectedCount() > 0 ? -1 : m_shareFocus); };
    const auto all = [this, n]() {
        const bool on = shareSelectedCount() < n;
        std::fill(m_shareSel.begin(), m_shareSel.end(), on ? char{1} : char{0});
        m_audio.playSfx(on ? Sfx::ThemeToggle : Sfx::ToggleOff);
    };

    // ── The finger ──
    if (in.touchDown()) {
        m_shareRing = false;
        m_shareFree = true;
        m_sharePinch = false;
        m_shareSweep = -1;
        m_shareScrub = m_scrubK > 0.3f && x > 1226.f && y > thumbY - 24.f && y < thumbY + kScrubTall + 24.f;
        m_shareScrubOff = y - thumbY;
        const bool bar = m_shareMarkK > 0.5f && kBar.contains(x, y);
        const bool moving = std::abs(m_shareFinger.speed()) > 40.f; // that touch only stops it
        if (!m_shareScrub && y >= kTop && !bar) m_shareFinger.down(y, m_time);
        else m_shareFinger.stop();
        m_sharePress = m_shareScrub || bar || moving ? -1 : galleryHit(x, y);
        m_sharePressAt = m_time;
    }
    if (in.isTouching()) {
        if (m_shareScrub) {
            m_shareScroll = most * std::clamp((y - m_shareScrubOff - kTop - 14.f) / (kBottom - kTop - 28.f - kScrubTall), 0.f, 1.f);
            return;
        }
        if (in.twoFingers() && m_shareSweep < 0) { // closer together: smaller, and more in a row
            const float len = std::max(40.f, std::hypot(in.touch2X() - x, in.touch2Y() - y));
            m_shareFinger.stop();
            m_sharePress = -1;
            if (!m_sharePinch) {
                m_sharePinch = true;
                m_sharePinchFrom = len;
            } else if (len > m_sharePinchFrom * 1.28f) {
                setGalleryCols(galleryCols() - 1);
                m_sharePinchFrom = len;
            } else if (len < m_sharePinchFrom * 0.78f) {
                setGalleryCols(galleryCols() + 1);
                m_sharePinchFrom = len;
            }
            return;
        }
        if (!m_sharePinch && m_shareSweep < 0 && m_shareFinger.drag(y, m_time, m_shareScroll, most))
            m_sharePress = -1;
        return;
    }
    if (in.touchUp()) {
        const bool scrub = m_shareScrub, sweep = m_shareSweep >= 0, pinch = m_sharePinch;
        m_shareScrub = m_sharePinch = false;
        m_shareSweep = -1;
        const int pressed = m_sharePress;
        m_sharePress = -1;
        if (m_shareFinger.up(m_time) || scrub || pinch)
            return;
        if (sweep) {
            if (shareSelectedCount() == 0) m_shareMarking = false;
            return;
        }
        if (m_shareMarkK > 0.5f && kBar.contains(x, y)) {
            if (kBarClose.expanded(6.f).contains(x, y)) endMarking();
            else if (kBarSend.contains(x, y) && shareSelectedCount() > 0) send();
            else if (kBarDelete.contains(x, y) && m_shareAlbumMode && shareSelectedCount() > 0) askDelete();
            else if (kBarAll.contains(x, y)) all();
            return;
        }
        if (y < kTop - 4.f) {
            if (x < 330.f) { // the title, with its arrow
                if (m_sharePickBg) leaveBackgroundGallery();
                else closeShare();
                return;
            }
            if (m_shareAlbumMode && kTabs.contains(x, y)) {
                const int i = std::clamp(static_cast<int>((x - kTabs.x) / (kTabs.width / 4.f)), 0, 3);
                if (!(m_sharePickBg && static_cast<AlbumFilter>(i) == AlbumFilter::Videos)) // no videos as a background
                    setAlbum(static_cast<AlbumFilter>(i));
                return;
            }
            if (m_sharePickBg) {
                if (kNoPicture.contains(x, y)) pickBackground(-1);
                else if (kWavesPick.contains(x, y)) pickBackground(kPickWaves);
                return;
            }
            if (kSelect.contains(x, y) && n > 0) {
                if (m_shareMarking) {
                    endMarking();
                } else {
                    m_shareMarking = true;
                    m_audio.playSfx(Sfx::Activate);
                }
                return;
            }
            if (m_shareAlbumMode && !m_albumGames.empty() && kGame.contains(x, y)) openGamePanel();
            return;
        }
        if (m_shareMarking) // a date marks all its day
            for (const auto& h : m_albumDateHeaders) {
                const float hy = kTop + h.y - m_shareScroll;
                if (y < hy || y > hy + kDateTall - 2.f) continue;
                bool on = false;
                for (int i = h.first; i < h.first + h.count; ++i) on = on || !m_shareSel[static_cast<std::size_t>(i)];
                for (int i = h.first; i < h.first + h.count; ++i) m_shareSel[static_cast<std::size_t>(i)] = on ? 1 : 0;
                m_audio.playSfx(on ? Sfx::ThemeToggle : Sfx::ToggleOff);
                return;
            }
        const int hit = galleryHit(x, y);
        if (hit < 0 || hit != pressed)
            return;
        m_shareFocus = hit;
        if (m_sharePickBg) pickBackground(hit);
        else if (m_shareMarking || m_shots[static_cast<std::size_t>(hit)].audio) markShot(hit, !m_shareSel[static_cast<std::size_t>(hit)]);
        else openSharePreview(hit);
        return;
    }

    // ── The buttons ──
    const bool up = in.isStep(B::DUp) || in.isStep(B::LStickU), down = in.isStep(B::DDown) || in.isStep(B::LStickD);
    const bool left = in.isStep(B::DLeft) || in.isStep(B::LStickL), right = in.isStep(B::DRight) || in.isStep(B::LStickR);
    const bool act = in.isDown(B::A) || in.isDown(B::Y) || in.isDown(B::X) || in.isDown(B::Minus) || in.isDown(B::Plus);
    if (up || down || left || right || act) {
        const bool byFinger = m_shareFree && !m_shareRing;
        m_shareRing = true;
        m_shareFree = false;
        m_shareFinger.stop();
        if (byFinger && n > 0 && (up || down || left || right)) {
            // The focus was left behind: it comes to what is on screen, and that is all this press does.
            const nxui::Rect r = shareTileRect(m_shareFocus, m_shareScroll);
            if (r.y < kTop || r.bottom() > 640.f) {
                for (int i = 0; i < n; ++i)
                    if (shareTileRect(i, m_shareScroll).y >= kTop + 2.f) { m_shareFocus = i; break; }
                m_audio.playSfx(Sfx::Navigate);
                return;
            }
        }
    }
    if (in.isDown(B::B)) {
        if (m_shareMarking && !m_sharePickBg) endMarking();
        else if (m_sharePickBg) leaveBackgroundGallery();
        else closeShare();
        return;
    }
    if (m_shareAlbumMode && (in.isDown(B::L) || in.isDown(B::R))) {
        const int step = in.isDown(B::L) ? 3 : 1;
        int album = (static_cast<int>(m_albumFilter) + step) % 4;
        if (m_sharePickBg && static_cast<AlbumFilter>(album) == AlbumFilter::Videos)
            album = (album + step) % 4;
        setAlbum(static_cast<AlbumFilter>(album));
        return;
    }
    if (m_shareAlbumMode && (in.isDown(B::ZL) || in.isDown(B::ZR))) {
        openGamePanel();
        return;
    }
    if (m_sharePickBg && in.isDown(B::X)) { pickBackground(-1); return; }
    if (m_sharePickBg && in.isDown(B::Plus)) { pickBackground(kPickWaves); return; }
    if (n == 0) return;
    if (in.isDown(B::RStickU) || in.isDown(B::RStickD)) {
        setGalleryCols(galleryCols() + (in.isDown(B::RStickU) ? -1 : 1));
        return;
    }
    int f = std::clamp(m_shareFocus + (right ? 1 : 0) - (left ? 1 : 0), 0, n - 1);
    if (up) f = shareNeighbor(f, -1);
    if (down) f = shareNeighbor(f, 1);
    if (f != m_shareFocus) { m_shareFocus = f; m_audio.playSfx(Sfx::Navigate); }
    if (m_sharePickBg) { // A sets it, Y shows it big
        if (in.isDown(B::A)) pickBackground(m_shareFocus);
        else if (in.isDown(B::Y)) openSharePreview(m_shareFocus);
        return;
    }
    const auto toggle = [this]() { markShot(m_shareFocus, !m_shareSel[static_cast<std::size_t>(m_shareFocus)]); };
    if (in.isDown(B::A)) {
        if (m_shareMarking || m_shots[static_cast<std::size_t>(m_shareFocus)].audio) toggle();
        else openSharePreview(m_shareFocus);
    } else if (in.isDown(B::Y)) {
        toggle();
        m_shareMarking = shareSelectedCount() > 0;
    } else if (m_shareAlbumMode && in.isDown(B::Minus)) {
        askDelete();
    } else if (in.isDown(B::X) || in.isDown(B::Plus)) {
        send(); // none marked: the focused one
    }
}

void CardsHomeActivity::drawGallery(nxui::Renderer& ren, float a) {
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    const nxui::Color dim{1.f, 1.f, 1.f, 0.60f * a};
    const auto centred = [&](nxui::Font& f, const std::string& s, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, s, cx - f.measure(s).x * 0.5f, cy, c);
    };
    const int n = static_cast<int>(m_shots.size()), sel = shareSelectedCount();
    const float ring = 0.75f + 0.25f * std::sin(m_time * 4.f);
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.035f, 0.040f, 0.055f, 0.985f * a});

    // ── The pictures ──
    const float swap = std::clamp((m_time - m_gridSwapAt) / kSwap, 0.f, 1.f), in = ease(swap);
    const float slide = (1.f - in) * 60.f * static_cast<float>(m_gridSwapDir), ga = a * in;
    const bool gliding = m_time - m_gridAt < kGlide;
    ren.pushClipRect({0.f, kTop - 10.f, 1280.f, kBottom - kTop + 10.f});
    for (const auto& h : m_albumDateHeaders) {
        const float y = kTop + h.y - m_shareScroll;
        if (y > kBottom) break;
        if (y < kTop - kDateTall - 10.f || (gliding && m_farewells.empty() && !m_gridClosing) || (m_shareMusicMode && h.date.empty())) continue;
        const std::string& name = galleryDate(h.date);
        float x = kSideGap + 4.f + slide;
        if (m_shareMarkK > 0.f) { // the whole day
            bool on = h.count > 0;
            for (int i = h.first; on && i < h.first + h.count; ++i) on = m_shareSel[static_cast<std::size_t>(i)] != 0;
            const nxui::Vec2 c{x + 10.f, y + 23.f};
            if (on) ren.drawCircle(c, 9.f, CardsChrome::accent(ga * m_shareMarkK), 24);
            ren.drawCircle(c, on ? 3.5f : 9.f, {1.f, 1.f, 1.f, (on ? 1.f : 0.20f) * ga * m_shareMarkK}, 24);
            x += 30.f * m_shareMarkK;
        }
        m_chrome.textMid(ren, lf, name, x, y + 23.f, CardsChrome::kWhite.withAlpha(0.95f * ga));
        m_chrome.textMid(ren, sf, std::to_string(h.count), x + lf.measure(name).x + 12.f, y + 24.f, {1.f, 1.f, 1.f, 0.42f * ga});
    }
    const auto draw = [&](int i) {
        nxui::Rect r = shareTileRect(i, m_shareScroll);
        r.x += slide;
        if (r.bottom() < kTop - 12.f || r.y > kBottom + 4.f) return;
        const auto& s = m_shots[static_cast<std::size_t>(i)];
        if (m_sharePreviewK > 0.f && i == m_sharePreviewDrawIndex) return; // it is on the screen now: its place waits
        const bool chosen = m_sharePickBg ? s.path == pickedBackground()
                          : i < static_cast<int>(m_shareSel.size()) && m_shareSel[static_cast<std::size_t>(i)];
        const bool focus = m_shareRing && i == m_shareFocus && m_shareStage == 0;
        if (chosen && !m_sharePickBg) { // marked: a little smaller, inside its colour
            ren.drawRoundedRect(r, CardsChrome::accent(0.34f * ga), kTile);
            r = r.expanded(-r.width * 0.045f);
        }
        if (i == m_sharePress && m_sharePressK > 0.f) r = r.expanded(-r.width * 0.018f * m_sharePressK);
        ren.drawRoundedRect(r, {0.13f, 0.145f, 0.185f, ga}, kTile);
        const auto it = m_shareThumbs.find(i);
        if (s.audio) {
            m_chrome.icon(ren, m_shareReport ? "copy" : "music", r.x + r.width * 0.5f, r.y + r.height * 0.42f, 38.f, CardsChrome::kWhite.withAlpha(ga * 0.9f));
            centred(sf, m_chrome.fit(sf, s.name, r.width - 24.f), r.x + r.width * 0.5f, r.bottom() - 20.f, CardsChrome::kWhite.withAlpha(ga));
        } else if (it != m_shareThumbs.end() && it->second.tex) {
            const float came = std::clamp((m_time - it->second.at) / 0.22f, 0.f, 1.f);
            CardsChrome::drawCover(ren, it->second.tex.get(), r, kTile, CardsChrome::kWhite.withAlpha(ga * came));
        } else if (s.video && !s.inConsole) { // no picture of it: its name
            centred(sf, m_chrome.fit(sf, s.name, r.width - 24.f), r.x + r.width * 0.5f, r.y + r.height * 0.5f, {1.f, 1.f, 1.f, 0.5f * ga});
        } else if (it != m_shareThumbs.end() && it->second.failed) {
            centred(sf, m_chrome.fit(sf, t.tr("cards.share_thumb_failed", "Preview unavailable"), r.width - 20.f), r.x + r.width * 0.5f, r.y + r.height * 0.5f, {1.f, 1.f, 1.f, 0.45f * ga});
        }
        if (s.video) { // a small mark in its corner
            const nxui::Vec2 c{r.x + 21.f, r.bottom() - 21.f};
            ren.drawCircle(c, 13.f, {0.f, 0.f, 0.f, 0.58f * ga}, 28);
            ren.drawTriangle({c.x - 4.f, c.y - 6.5f}, {c.x - 4.f, c.y + 6.5f}, {c.x + 7.f, c.y}, CardsChrome::kWhite.withAlpha(ga));
        }
        if (i == m_sharePress && m_sharePressK > 0.f) ren.drawRoundedRect(r, {1.f, 1.f, 1.f, 0.10f * m_sharePressK * ga}, kTile);
        const float mark = m_sharePickBg ? (chosen ? 1.f : 0.f) : std::max(m_shareMarkK, chosen ? 1.f : 0.f);
        if (mark > 0.f) {
            const nxui::Vec2 c{r.right() - 20.f, r.y + 20.f};
            if (chosen) {
                ren.drawCircle(c, 13.f, CardsChrome::kWhite.withAlpha(ga), 28);
                ren.drawCircle(c, 11.f, CardsChrome::accent(ga), 28);
                ren.drawLine({c.x - 5.f, c.y + 0.5f}, {c.x - 1.5f, c.y + 4.f}, CardsChrome::kWhite.withAlpha(ga), 2.4f); // a tick
                ren.drawLine({c.x - 1.5f, c.y + 4.f}, {c.x + 5.5f, c.y - 4.f}, CardsChrome::kWhite.withAlpha(ga), 2.4f);
            } else {
                ren.drawCircle(c, 12.f, {0.f, 0.f, 0.f, 0.30f * mark * ga}, 28);
                ren.drawRoundedRectOutline({c.x - 11.f, c.y - 11.f, 22.f, 22.f}, {1.f, 1.f, 1.f, 0.85f * mark * ga}, 11.f, 1.6f);
            }
        }
        if (focus) ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::kWhite.withAlpha(ring * ga), kTile + 3.f, 3.f);
    };
    int first = 0, last = n - 1;
    if (!gliding) galleryRange(first, last);
    for (int i = first; i <= last && i < n; ++i)
        if (!(m_shareRing && i == m_shareFocus)) draw(i);
    if (m_shareRing && m_shareFocus >= 0 && m_shareFocus < static_cast<int>(m_tileAt.size()) && m_shareFocus < n) draw(m_shareFocus);
    ren.popClipRect();
    ren.drawGradientRect({0.f, kTop - 10.f, 1280.f, 14.f}, {0.035f, 0.040f, 0.055f, a}, {0.035f, 0.040f, 0.055f, 0.f});

    const bool loading = !m_shareMusicMode && m_shotList.valid();
    if (n == 0 && !m_shareMusicMode) {
        if (loading) {
            for (int k = 0; k < 3; ++k) {
                const float ph = std::sin(m_time * 4.f - static_cast<float>(k) * 0.8f) * 0.5f + 0.5f;
                ren.drawCircle({620.f + 20.f * static_cast<float>(k), 380.f}, 5.f + 2.f * ph, CardsChrome::kWhite.withAlpha((0.3f + 0.6f * ph) * a), 16);
            }
        } else {
            const bool none = m_albumShots.empty() || (m_sharePickBg && std::none_of(m_albumShots.begin(), m_albumShots.end(), [this](const ShareShot& s) { return pickable(s); }));
            m_chrome.icon(ren, "copy", 640.f, 330.f, 60.f, CardsChrome::kWhite.withAlpha(0.35f * a));
            centred(lf, m_sharePickBg && none ? t.tr("cards.wall_none", "No pictures yet") : none ? t.tr("cards.share_empty", "No captures in the Album yet")
                                              : t.tr("cards.gallery_empty_filter", "No items in this filter"), 640.f, 392.f, white);
            if (m_sharePickBg && none)
                centred(sf, t.tr("cards.wall_none_desc", "Copy JPG or PNG files to Prisma HOME/Imagenes"), 640.f, 424.f, dim);
        }
    }

    // ── The top ──
    const std::string title = m_sharePickBg == 1 ? t.tr("cards.set_wallpaper", "Background picture")
                            : m_sharePickBg == 2 ? t.tr("cards.set_default_bg", "Default background")
                            : m_shareReport ? t.tr("cards.report", "Save report")
                            : m_shareMusicMode ? t.tr("cards.music_share_title", "Share songs")
                            : m_shareAlbumMode ? t.tr("cards.tile_album", "Album") : t.tr("cards.share_title", "Send captures");
    float tx = kSideGap + 4.f;
    if (!m_shareMusicMode) {
        const nxui::Vec2 c{tx + 16.f, 50.f};
        if (!m_shareRing) { // for the finger: back
            ren.drawCircle(c, 20.f, {1.f, 1.f, 1.f, 0.10f * a}, 32);
            ren.drawLine({c.x + 3.f, c.y - 7.f}, {c.x - 4.f, c.y}, white, 2.6f);
            ren.drawLine({c.x - 4.f, c.y}, {c.x + 3.f, c.y + 7.f}, white, 2.6f);
            tx += 48.f;
        }
    }
    const std::string shown = m_chrome.fit(tf, title, kTabs.x - tx - 66.f);
    m_chrome.textMid(ren, tf, shown, tx, 50.f, white);
    const std::string note = m_cartInstall.id == kUsbFilesId && cartInstallActive()
                               ? t.tr("cards.usb_files_header", "External storage") + ": " + installStatusText()
                               : n > 0 && !m_shareMusicMode ? std::to_string(n) : std::string();
    if (!note.empty())
        m_chrome.textMid(ren, sf, m_chrome.fit(sf, note, 200.f), tx + tf.measure(shown).x + 14.f, 53.f, {1.f, 1.f, 1.f, 0.45f * a});
    const auto pill = [&](const nxui::Rect& r, bool lit) {
        ren.drawRoundedRect(r, lit ? CardsChrome::accent(0.85f * a) : nxui::Color{1.f, 1.f, 1.f, 0.10f * a}, r.height * 0.5f);
    };
    if (m_shareAlbumMode) {
        ren.drawRoundedRect(kTabs, {1.f, 1.f, 1.f, 0.08f * a}, kTabs.height * 0.5f);
        nxui::Rect lit = tab(0);
        lit.x += lit.width * m_galleryTab;
        ren.drawRoundedRect(lit.expanded(-4.f), {1.f, 1.f, 1.f, 0.20f * a}, (lit.height - 8.f) * 0.5f);
        const char* keys[] = {"cards.gallery_filter_captures", "cards.gallery_filter_videos", "cards.gallery_filter_received", "cards.gallery_filter_all"};
        const char* fallbacks[] = {"Captures", "Videos", "Received", "All"};
        for (int i = 0; i < 4; ++i) {
            const bool off = m_sharePickBg && static_cast<AlbumFilter>(i) == AlbumFilter::Videos;
            const std::string name = m_sharePickBg && static_cast<AlbumFilter>(i) == AlbumFilter::Received
                ? t.tr("cards.gallery_filter_pictures", "Pictures") : t.tr(keys[i], fallbacks[i]);
            const nxui::Rect r = tab(i);
            const float near = std::clamp(1.f - std::abs(m_galleryTab - static_cast<float>(i)), 0.f, 1.f);
            centred(sf, m_chrome.fit(sf, name, r.width - 14.f), r.x + r.width * 0.5f, r.y + r.height * 0.5f, CardsChrome::kWhite.withAlpha((off ? 0.25f : 0.62f + 0.38f * near) * a));
        }
    }
    if (m_sharePickBg) { // no picture
        const nxui::Rect b = kNoPicture;
        pill(b, pickedBackground().empty());
        const std::string what = m_sharePickBg == 1 ? t.tr("cards.wall_game_art", "Each game's art") : t.tr("cards.default_bg_blue", "Deep blue (drawn)");
        centred(sf, m_chrome.fit(sf, (m_shareRing ? "X: " : "") + what, b.width - 24.f), b.x + b.width * 0.5f, b.y + b.height * 0.5f, white);
        const nxui::Rect w = kWavesPick;
        pill(w, pickedBackground() == scene::kSilkWaves);
        centred(sf, m_chrome.fit(sf, (m_shareRing ? "+: " : "") + t.tr("cards.bg_waves", "Waves"), w.width - 20.f), w.x + w.width * 0.5f, w.y + w.height * 0.5f, white);
    } else if (!m_shareMusicMode) {
        if (m_shareAlbumMode && !m_albumGames.empty()) {
            pill(kGame, m_albumGame != 0);
            m_chrome.textMarquee(ren, sf, albumGameName(m_albumGame), kGame.x + 18.f, kGame.y + kGame.height * 0.5f, kGame.width - 56.f, white, true);
            const float cx = kGame.right() - 22.f, cy = kGame.y + kGame.height * 0.5f;
            ren.drawLine({cx - 6.f, cy - 3.f}, {cx, cy + 3.f}, dim, 2.2f);
            ren.drawLine({cx, cy + 3.f}, {cx + 6.f, cy - 3.f}, dim, 2.2f);
        }
        pill(kSelect, false);
        centred(sf, m_chrome.fit(sf, m_shareMarking ? t.tr("button.cancel", "Cancel") : t.tr("cards.gallery_select", "Select"), kSelect.width - 16.f),
                kSelect.x + kSelect.width * 0.5f, kSelect.y + kSelect.height * 0.5f, CardsChrome::kWhite.withAlpha((n > 0 ? 1.f : 0.4f) * a));
    }

    // ── How far down, with the date it is at ──
    if (m_scrubK > 0.f) {
        const float most = std::max(1.f, galleryMost()), k = m_scrubK * a;
        const float y = kTop + 14.f + (kBottom - kTop - 28.f - kScrubTall) * std::clamp(m_shareScroll / most, 0.f, 1.f);
        const float w = m_shareScrub ? 8.f : 5.f;
        ren.drawRoundedRect({kScrubX - w * 0.5f, y, w, kScrubTall}, {1.f, 1.f, 1.f, (m_shareScrub ? 0.95f : 0.50f) * k}, w * 0.5f);
        if (m_shareScrub && !m_albumDateHeaders.empty()) {
            std::string at = m_albumDateHeaders.front().date;
            for (const auto& h : m_albumDateHeaders)
                if (h.y <= m_shareScroll + 60.f) at = h.date;
            const std::string& name = galleryDate(at);
            const float bw = lf.measure(name).x + 44.f;
            const nxui::Rect b{kScrubX - 34.f - bw, y + kScrubTall * 0.5f - 25.f, bw, 50.f};
            ren.drawRoundedRect(b, {0.14f, 0.15f, 0.20f, 0.97f * k}, 25.f);
            ren.drawRoundedRectOutline(b, {1.f, 1.f, 1.f, 0.16f * k}, 25.f, 1.f);
            m_chrome.textMid(ren, lf, name, b.x + 22.f, b.y + 25.f, CardsChrome::kWhite.withAlpha(k));
        }
    }

    // ── What to do with the marked ones ──
    const float bar = ease(m_shareMarkK) * a;
    if (bar > 0.f) {
        const float dy = (1.f - ease(m_shareMarkK)) * 90.f;
        const auto low = [dy](nxui::Rect r) { r.y += dy; return r; };
        const nxui::Rect b = low(kBar), x = low(kBarClose);
        ren.drawRoundedRect({b.x - 2.f, b.y + 5.f, b.width + 4.f, b.height + 4.f}, {0.f, 0.f, 0.f, 0.35f * bar}, 34.f);
        ren.drawRoundedRect(b, {0.13f, 0.14f, 0.19f, 0.98f * bar}, 32.f);
        ren.drawRoundedRectOutline(b, {1.f, 1.f, 1.f, 0.14f * bar}, 32.f, 1.f);
        ren.drawCircle({x.x + 24.f, x.y + 24.f}, 24.f, {1.f, 1.f, 1.f, 0.10f * bar}, 36);
        const nxui::Vec2 c{x.x + 24.f, x.y + 24.f};
        ren.drawLine({c.x - 6.f, c.y - 6.f}, {c.x + 6.f, c.y + 6.f}, CardsChrome::kWhite.withAlpha(bar), 2.4f);
        ren.drawLine({c.x - 6.f, c.y + 6.f}, {c.x + 6.f, c.y - 6.f}, CardsChrome::kWhite.withAlpha(bar), 2.4f);
        m_chrome.textMarquee(ren, sf, std::to_string(sel) + " " + t.tr("cards.share_chosen", "chosen"), b.x + 72.f, b.y + 32.f, kBarAll.x - kBar.x - 84.f, CardsChrome::kWhite.withAlpha(bar));
        const auto button = [&](nxui::Rect r, const std::string& label, const nxui::Color& back, bool on) {
            r = low(r);
            ren.drawRoundedRect(r, back.withAlpha(back.a * bar * (on ? 1.f : 0.35f)), r.height * 0.5f);
            centred(sf, m_chrome.fit(sf, label, r.width - 16.f), r.x + r.width * 0.5f, r.y + r.height * 0.5f, CardsChrome::kWhite.withAlpha(bar * (on ? 1.f : 0.45f)));
        };
        button(kBarAll, sel == n ? t.tr("cards.gallery_none", "None") : t.tr("cards.gallery_all", "All"), {1.f, 1.f, 1.f, 0.10f}, true);
        if (m_shareAlbumMode) button(kBarDelete, t.tr("cards.gallery_delete", "Delete"), {0.80f, 0.20f, 0.24f, 0.92f}, sel > 0);
        button(kBarSend, t.tr("cards.share_send", "Send"), CardsChrome::accent(0.95f), sel > 0);
    } else if (m_shareRing && m_shareStage == 0 && !m_shareMusicMode && n > 0) {
        // The buttons, while they are the ones being used.
        ren.drawGradientRect({0.f, 628.f, 1280.f, 92.f}, {0.02f, 0.025f, 0.035f, 0.f}, {0.02f, 0.025f, 0.035f, 0.85f * a});
        std::vector<ui::glyph::ActionHint> hints;
        const auto hint = [&hints](B b, const std::string& s) { hints.push_back({ui::glyph::button(b), s}); };
        if (m_shareAlbumMode) hint(B::ZR, t.tr("cards.gallery_hint_game", "Game"));
        hint(B::RStick, t.tr("cards.gallery_hint_size", "Size"));
        if (m_sharePickBg) {
            hint(B::Y, t.tr("cards.gallery_hint_view", "View"));
            hint(B::A, t.tr("cards.gallery_set", "Set"));
        } else {
            if (m_shareAlbumMode) hint(B::Minus, t.tr("cards.gallery_delete", "Delete"));
            hint(B::X, t.tr("cards.share_send", "Send"));
            hint(B::Y, t.tr("cards.gallery_select", "Select"));
            hint(B::A, t.tr("cards.gallery_hint_view", "View"));
        }
        hint(B::B, t.tr("hint.back", "Back"));
        ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, 1280.f - kSideGap, 706.f, a);
    }
}

} // namespace cards
