// The windows over the Gallery (3.2): the question before deleting and how what
// was deleted goes away, and sending with LocalSend: looking for devices, the
// ones there are, and the transfer. What they answer is in CardsShare.cpp.
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsGalleryWindows.hpp"
#include "cards/CardsMotion.hpp"
#include "cards/CardsSceneMesh.hpp"
#include "core/ButtonGlyph.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>
#include <map>

namespace cards {

using namespace gallerywin;

namespace {
constexpr float kLeaveBig = 0.80f, kLeaveSmall = 0.62f; // seconds for a deleted one to go
constexpr float kLeaveLift = 0.40f;                     // of them, what it takes to be shown before it goes
const nxui::Color kRed{0.90f, 0.22f, 0.26f, 1.f};

float smooth(float k) { k = std::clamp(k, 0.f, 1.f); return k * k * (3.f - 2.f * k); }

// Part of a ring, from `from` to `to` turns (0 is up), with soft edges.
void arc(scene::Mesh& m, nxui::Vec2 c, float r, float half, float from, float to, const nxui::Color& ink) {
    const int n = std::max(1, static_cast<int>(std::ceil((to - from) * 80.f)));
    const auto at = [&](float rad, float turn) { const float a = turn * 2.f * scene::kPi; return nxui::Vec2{c.x + std::sin(a) * rad, c.y - std::cos(a) * rad}; };
    const nxui::Color out = ink.withAlpha(0.f);
    for (int i = 0; i < n; ++i) {
        const float a0 = from + (to - from) * static_cast<float>(i) / static_cast<float>(n), a1 = from + (to - from) * static_cast<float>(i + 1) / static_cast<float>(n);
        m.quad(at(r - half, a0), at(r + half, a0), at(r + half, a1), at(r - half, a1), ink, ink, ink, ink);
        m.quad(at(r + half, a0), at(r + half + 1.3f, a0), at(r + half + 1.3f, a1), at(r + half, a1), ink, out, out, ink);
        m.quad(at(r - half, a0), at(r - half - 1.3f, a0), at(r - half - 1.3f, a1), at(r - half, a1), ink, out, out, ink);
    }
}

// A phone or a computer, as a small line drawing.
void device(nxui::Renderer& ren, bool phone, float cx, float cy, float s, const nxui::Color& k) {
    if (phone) {
        ren.drawRoundedRectOutline({cx - s * 0.29f, cy - s * 0.5f, s * 0.58f, s}, k, s * 0.13f, std::max(1.6f, s * 0.075f));
        ren.drawRoundedRect({cx - s * 0.10f, cy + s * 0.32f, s * 0.20f, std::max(1.5f, s * 0.06f)}, k, 1.f);
    } else {
        ren.drawRoundedRectOutline({cx - s * 0.60f, cy - s * 0.46f, s * 1.20f, s * 0.72f}, k, s * 0.09f, std::max(1.6f, s * 0.075f));
        ren.drawRoundedRect({cx - s * 0.30f, cy + s * 0.40f, s * 0.60f, std::max(1.8f, s * 0.08f)}, k, 1.f);
    }
}
} // namespace

// ── What was deleted goes away ──

// Before the lists change: the picture of each one that is seen, and where it is.
void CardsHomeActivity::startFarewells(const std::vector<std::string>& paths) {
    m_farewells.clear();
    if (m_sharePreview >= 0 && m_sharePreview < static_cast<int>(m_shots.size())) { // the one on the whole screen
        Farewell f;
        f.big = true;
        f.at = m_time;
        f.from = m_viewRect;
        f.tex = std::move(m_sharePreviewTex);
        if (const auto it = m_shareThumbs.find(m_sharePreview); (!f.tex || !f.tex->valid()) && it != m_shareThumbs.end())
            f.tex = std::move(it->second.tex);
        if (f.from.width > 1.f)
            m_farewells.push_back(std::move(f));
        return;
    }
    int first = 0, last = -1;
    galleryRange(first, last);
    const int n = static_cast<int>(m_shots.size());
    for (int i = first; i <= last && i < n; ++i) {
        if (std::find(paths.begin(), paths.end(), m_shots[static_cast<std::size_t>(i)].path) == paths.end())
            continue;
        const nxui::Rect r = shareTileRect(i, m_shareScroll);
        if (r.bottom() < 92.f || r.y > 720.f)
            continue;
        Farewell f;
        f.at = m_time;
        f.from = r;
        if (const auto it = m_shareThumbs.find(i); it != m_shareThumbs.end())
            f.tex = std::move(it->second.tex);
        m_farewells.push_back(std::move(f));
    }
}

// It is lifted from its place with a red veil and the bin on it, and then falls
// away, smaller and fainter. The rest waits for that to close the gap.
void CardsHomeActivity::drawFarewells(nxui::Renderer& ren, float a) {
    std::erase_if(m_farewells, [this](const Farewell& f) { return m_time - f.at > (f.big ? kLeaveBig : kLeaveSmall); });
    for (const Farewell& f : m_farewells) {
        const float t = std::clamp((m_time - f.at) / (f.big ? kLeaveBig : kLeaveSmall), 0.f, 1.f);
        const float lift = smooth(t / (kLeaveLift * 0.7f)), go = std::clamp((t - kLeaveLift) / (1.f - kLeaveLift), 0.f, 1.f), fall = go * go;
        const float size = (f.big ? 1.f - 0.46f * lift : 1.f + 0.07f * lift) * (1.f - 0.55f * fall);
        const float al = a * (1.f - smooth(go));
        const float cx = f.from.x + f.from.width * 0.5f, cy = f.from.y + f.from.height * 0.5f + (f.big ? 210.f : 90.f) * fall;
        const nxui::Rect r{cx - f.from.width * size * 0.5f, cy - f.from.height * size * 0.5f, f.from.width * size, f.from.height * size};
        const float radius = f.big ? 26.f * lift : 10.f;
        ren.drawRoundedRect({r.x - 5.f, r.y + 10.f, r.width + 10.f, r.height + 6.f}, {0.f, 0.f, 0.f, 0.40f * lift * al}, radius + 5.f);
        if (f.tex && f.tex->valid()) CardsChrome::drawCover(ren, f.tex.get(), r, radius, CardsChrome::kWhite.withAlpha(al));
        else ren.drawRoundedRect(r, {0.13f, 0.145f, 0.185f, al}, radius);
        ren.drawRoundedRect(r, {0.55f, 0.03f, 0.08f, 0.46f * lift * al}, radius);
        ren.drawRoundedRectOutline(r, kRed.withAlpha(0.95f * lift * al), radius, f.big ? 4.f : 3.f);
        // The bin comes with a small bounce.
        const float pop = std::clamp((t - 0.06f) / 0.22f, 0.f, 1.f), back = 1.f + 2.2f * std::pow(pop - 1.f, 3.f) + 1.2f * (pop - 1.f) * (pop - 1.f);
        const float bin = (f.big ? 46.f : std::min(26.f, f.from.width * 0.12f)) * std::max(0.f, back) * (1.f - 0.35f * fall);
        if (bin > 1.f) {
            ren.drawCircle({cx, cy}, bin, kRed.withAlpha(al), 40);
            m_chrome.icon(ren, "trash", cx, cy, bin * 1.05f, CardsChrome::kWhite.withAlpha(al));
        }
    }
}

// ── The question ──

void CardsHomeActivity::drawGalleryDelete(nxui::Renderer& ren, float shown) {
    const float a = motion::step(m_galleryDeleteK, m_galleryDeleteConfirm) * shown;
    auto& t = nxui::I18n::instance();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const auto centred = [&](nxui::Font& f, const std::string& s, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, s, cx - f.measure(s).x * 0.5f, cy, c);
    };
    // It is nearly always done at once: only when it takes its time is it said.
    if (m_galleryDeleting && m_time - m_galleryDeleteAt > 0.6f) {
        const float k = std::min(1.f, (m_time - m_galleryDeleteAt - 0.6f) / 0.2f) * shown;
        const std::string s = t.tr("cards.gallery_deleting", "Deleting items...");
        const float w = lf.measure(s).x + 60.f;
        ren.drawRoundedRect({640.f - w * 0.5f, 332.f, w, 56.f}, {0.06f, 0.07f, 0.10f, 0.92f * k}, 28.f);
        ren.drawRoundedRectOutline({640.f - w * 0.5f, 332.f, w, 56.f}, {1.f, 1.f, 1.f, 0.16f * k}, 28.f, 1.5f);
        centred(lf, s, 640.f, 360.f, CardsChrome::kWhite.withAlpha(k));
    }
    if (a <= 0.f)
        return;
    const float dy = motion::rise(m_galleryDeleteK, 18.f);
    const auto moved = [dy](nxui::Rect r) { r.y += dy; return r; };
    const nxui::Rect card = moved(kDelete);
    drawGlassCard(ren, card, 26.f, a);
    const nxui::Color white = CardsChrome::kWhite.withAlpha(a);
    // What goes: its picture; of several, up to three, one behind another.
    std::vector<int> which;
    bool video = false;
    for (std::size_t i = 0; i < m_shots.size() && which.size() < 3; ++i)
        if (std::find(m_galleryDeleteShown.begin(), m_galleryDeleteShown.end(), m_shots[i].path) != m_galleryDeleteShown.end()) {
            which.push_back(static_cast<int>(i));
            video = m_shots[i].video;
        }
    const int count = static_cast<int>(m_galleryDeleteShown.size()), pics = static_cast<int>(which.size());
    for (int k = pics - 1; k >= 0; --k) {
        const float w = 212.f - 26.f * static_cast<float>(k), h = w * 9.f / 16.f;
        const nxui::Rect r{640.f - w * 0.5f, card.y + 34.f - 9.f * static_cast<float>(k), w, h};
        ren.drawRoundedRect({r.x - 3.f, r.y + 5.f, r.width + 6.f, r.height + 4.f}, {0.f, 0.f, 0.f, 0.34f * a}, 14.f);
        ren.drawRoundedRect(r, {0.13f, 0.145f, 0.185f, a}, 12.f);
        const auto it = m_shareThumbs.find(which[static_cast<std::size_t>(k)]);
        if (it != m_shareThumbs.end() && it->second.tex && it->second.tex->valid())
            CardsChrome::drawCover(ren, it->second.tex.get(), r, 12.f, white);
        if (k > 0) ren.drawRoundedRect(r, {0.f, 0.f, 0.f, 0.22f * static_cast<float>(k) * a}, 12.f);
    }
    std::string ask = count > 1 ? t.tr("cards.gallery_delete_many", "Delete {n} items?")
                    : video ? t.tr("cards.gallery_delete_video", "Delete this video?") : t.tr("cards.gallery_delete_one", "Delete this capture?");
    if (const auto at = ask.find("{n}"); at != std::string::npos) ask.replace(at, 3, std::to_string(count));
    centred(lf, m_chrome.fit(lf, ask, card.width - 30.f), 640.f, card.y + 176.f, white);
    centred(sf, m_chrome.fit(sf, t.tr("cards.gallery_delete_forever", "It cannot be undone."), card.width - 30.f), 640.f, card.y + 201.f, {1.f, 1.f, 1.f, 0.58f * a});
    const nxui::Rect yes = moved(kDeleteYes), no = moved(kDeleteNo);
    ren.drawRoundedRect(yes, kRed.withAlpha(0.92f * a), yes.height * 0.5f);
    ren.drawRoundedRect(no, {1.f, 1.f, 1.f, 0.14f * a}, no.height * 0.5f);
    const auto key = [this](const char* k) { return m_shareRing ? std::string(k) + ": " : std::string(); };
    centred(sf, key("A") + t.tr("cards.gallery_delete", "Delete"), yes.x + yes.width * 0.5f, yes.y + yes.height * 0.5f, white);
    centred(sf, key("B") + t.tr("cards.gallery_cancel", "Cancel"), no.x + no.width * 0.5f, no.y + no.height * 0.5f, white);
}

// ── Sending ──

void CardsHomeActivity::drawSendWindow(nxui::Renderer& ren, float shown) {
    auto& v = m_sendView;
    const float a = motion::step(m_sendViewK, v.stage != 0) * shown;
    if (a <= 0.f) {
        m_sendLookK = 1.f;
        return;
    }
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const auto white = [a](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    const auto centred = [&](nxui::Font& f, const std::string& s, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, s, cx - f.measure(s).x * 0.5f, cy, c);
    };
    nxui::Rect card = kSend;
    const float dy = motion::rise(m_sendViewK, 22.f);
    card.y += dy;
    drawGlassCard(ren, card, 30.f, a);
    const bool sending = (v.stage == 0 ? v.last : v.stage) == 2;
    if (v.stage != 0) v.last = v.stage;

    // The top: what is sent.
    float tx = card.x + 28.f;
    if (v.pic && v.pic->valid()) {
        const nxui::Rect p{tx, card.y + 22.f, 92.f, 52.f};
        if (v.count > 1) ren.drawRoundedRect({p.x + 6.f, p.y - 5.f, p.width - 12.f, p.height}, {1.f, 1.f, 1.f, 0.22f * a}, 9.f);
        CardsChrome::drawCover(ren, v.pic, p, 9.f, white(1.f));
        tx = p.right() + 18.f;
    } else {
        ren.drawRoundedRect({tx, card.y + 22.f, 52.f, 52.f}, {1.f, 1.f, 1.f, 0.12f * a}, 14.f);
        m_chrome.icon(ren, v.icon, tx + 26.f, card.y + 48.f, 26.f, white(1.f));
        tx += 70.f;
    }
    m_chrome.textMid(ren, lf, sending ? t.tr("cards.share_sending", "Sending") : t.tr("cards.share_title_short", "Send"), tx, card.y + 37.f, white(1.f));
    m_chrome.textMid(ren, sf, v.what, tx, card.y + 62.f, white(0.60f));

    const nxui::Vec2 mid{card.x + card.width * 0.5f, card.y + 206.f};
    if (sending) {
        // A ring that fills up; while the other one has not answered, a piece of it goes round.
        {
            scene::Mesh m(ren, 1.f);
            arc(m, mid, 78.f, 5.f, 0.f, 1.f, white(0.14f));
            if (v.asking) {
                const float from = m_time * 0.55f - std::floor(m_time * 0.55f);
                arc(m, mid, 78.f, 5.f, from, from + 0.22f + 0.08f * std::sin(m_time * 2.4f), CardsChrome::accent(a));
            } else if (m_sendPart > 0.002f) {
                arc(m, mid, 78.f, 5.f, 0.f, std::min(1.f, m_sendPart), CardsChrome::accent(a));
            }
        }
        m_sendPart += (v.part - m_sendPart) * 0.18f;
        if (v.asking) device(ren, v.phone, mid.x, mid.y, 50.f + 2.f * std::sin(m_time * 2.4f), white(0.95f));
        else centred(tf, std::to_string(static_cast<int>(std::clamp(m_sendPart, 0.f, 1.f) * 100.f + 0.5f)) + " %", mid.x, mid.y, white(1.f));
        const std::string who = m_chrome.fit(lf, v.who, card.width - 80.f);
        centred(lf, who, mid.x, card.y + 324.f, white(1.f));
        centred(sf, m_chrome.fit(sf, v.state, card.width - 60.f), mid.x, card.y + 354.f, white(0.62f));
        nxui::Rect stop = kSendStop;
        stop.y += dy;
        ren.drawRoundedRect(stop, {1.f, 1.f, 1.f, 0.14f * a}, stop.height * 0.5f);
        centred(sf, (m_shareRing ? "B: " : "") + t.tr("cards.share_stop_short", "Stop"), stop.x + stop.width * 0.5f, stop.y + stop.height * 0.5f, white(1.f));
        return;
    }
    m_sendPart = 0.f;

    // Looking for them: from the console, rings of light that reach a phone and
    // a computer. With one found, it steps aside for the list.
    const bool none = v.rows.empty();
    m_sendLookK += ((none ? 1.f : 0.f) - m_sendLookK) * 0.16f;
    if (std::abs(m_sendLookK - (none ? 1.f : 0.f)) < 0.004f) m_sendLookK = none ? 1.f : 0.f;
    const auto rings = [&](nxui::Vec2 c, float most, float from, float al) {
        scene::Mesh m(ren, 1.f);
        for (int i = 0; i < 3; ++i) {
            const float k = std::fmod(m_time * 0.42f + static_cast<float>(i) / 3.f, 1.f), r = from + (most - from) * (1.f - (1.f - k) * (1.f - k));
            arc(m, c, r, most * 0.010f + 0.4f, 0.f, 1.f, CardsChrome::accent(0.62f * al * (1.f - k) * std::min(1.f, k * 6.f)));
        }
    };
    if (m_sendLookK > 0.f) {
        const float k = m_sendLookK * a;
        const nxui::Vec2 c{mid.x, card.y + 212.f};
        if (v.noWifi) {
            m_chrome.icon(ren, "wifi_off", c.x, c.y, 74.f, CardsChrome::kWhite.withAlpha(0.75f * k));
        } else {
            rings(c, 122.f, 36.f, k);
            ren.drawCircle(c, 40.f, CardsChrome::accent(0.20f * k), 40);
            ren.drawCircle(c, 33.f, CardsChrome::accent(0.90f * k), 40);
            m_chrome.icon(ren, "console", c.x, c.y, 26.f, CardsChrome::kWhite.withAlpha(k));
            // Each one lights up as a ring passes by.
            for (int i = 0; i < 2; ++i) {
                const float side = i == 0 ? -1.f : 1.f, turn = std::fmod(m_time * 0.42f * 3.f - 0.55f + 0.06f * static_cast<float>(i), 1.f);
                const float hit = std::exp(-3.2f * (turn < 0.f ? turn + 1.f : turn));
                const float bob = 4.f * std::sin(m_time * 1.3f + static_cast<float>(i) * 2.f);
                device(ren, i == 0, c.x + side * 168.f, c.y + bob, 46.f, CardsChrome::kWhite.withAlpha((0.34f + 0.56f * hit) * k));
            }
        }
        const std::string what = v.noWifi ? t.tr("cards.share_no_wifi", "No Wi-Fi") : t.tr("cards.share_looking", "Looking for devices");
        centred(lf, what, mid.x, card.y + 358.f, CardsChrome::kWhite.withAlpha(k));
        if (!v.noWifi) // and it goes on: three dots at the end
            for (int d = 0; d < 3; ++d) {
                const float ph = 0.5f + 0.5f * std::sin(m_time * 4.f - static_cast<float>(d) * 0.8f);
                ren.drawCircle({mid.x + lf.measure(what).x * 0.5f + 10.f + 9.f * static_cast<float>(d), card.y + 364.f}, 2.2f, CardsChrome::kWhite.withAlpha((0.25f + 0.75f * ph) * k), 12);
            }
        float y = card.y + 392.f;
        for (const auto& line : m_chrome.wrap(sf, v.noWifi ? t.tr("cards.share_connect", "Connect to a Wi-Fi network to send.")
                                                           : t.tr("cards.share_open", "Open LocalSend on your phone or computer, on the same Wi-Fi."), card.width - 110.f, 2)) {
            centred(sf, line, mid.x, y, CardsChrome::kWhite.withAlpha(0.62f * k));
            y += 25.f;
        }
    }
    const float ring = 0.75f + 0.25f * std::sin(m_time * 4.f);
    for (int i = 0; i < static_cast<int>(v.rows.size()) && i < kSendRows; ++i) {
        const auto& row = v.rows[static_cast<std::size_t>(i)];
        const float in = smooth((m_time - row.since) / 0.30f), k = in * a; // it slides in when it is found
        nxui::Rect r = sendRow(i);
        r.x += 26.f * (1.f - in);
        r.y += dy;
        const bool focus = m_shareRing && i == v.focus;
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (focus ? 0.17f : 0.08f) * k}, 18.f);
        if (focus) ren.drawRoundedRectOutline(r, CardsChrome::accent(ring * k), 18.f, 2.5f);
        ren.drawCircle({r.x + 34.f, r.y + 30.f}, 20.f, CardsChrome::accent(0.24f * k), 32);
        const nxui::Color ink = CardsChrome::kWhite.withAlpha(k);
        if (row.usb) m_chrome.icon(ren, "usb", r.x + 34.f, r.y + 30.f, 22.f, ink);
        else device(ren, row.phone, r.x + 34.f, r.y + 30.f, 22.f, ink);
        m_chrome.textMarquee(ren, lf, row.name, r.x + 68.f, r.y + 21.f, r.width - 104.f, ink);
        m_chrome.textMarquee(ren, sf, row.detail, r.x + 68.f, r.y + 43.f, r.width - 104.f, CardsChrome::kWhite.withAlpha(0.60f * k));
        const float ax = r.right() - 24.f, ay = r.y + 30.f;
        ren.drawLine({ax - 4.f, ay - 7.f}, {ax + 3.f, ay}, CardsChrome::kWhite.withAlpha(0.45f * k), 2.4f);
        ren.drawLine({ax + 3.f, ay}, {ax - 4.f, ay + 7.f}, CardsChrome::kWhite.withAlpha(0.45f * k), 2.4f);
    }
    const float foot = card.bottom() - 28.f;
    if (!none && !v.noWifi && m_sendLookK < 1.f) { // it goes on looking
        const float k = (1.f - m_sendLookK) * a;
        rings({card.x + 42.f, foot}, 13.f, 3.f, k);
        ren.drawCircle({card.x + 42.f, foot}, 3.5f, CardsChrome::accent(k), 16);
        m_chrome.textMid(ren, sf, t.tr("cards.share_looking_more", "Looking for more devices"), card.x + 64.f, foot, CardsChrome::kWhite.withAlpha(0.55f * k));
    }
    std::vector<ui::glyph::ActionHint> hints;
    if (!none) hints.push_back({ui::glyph::button(nxui::Button::A), t.tr("cards.share_send", "Send")});
    hints.push_back({ui::glyph::button(nxui::Button::B), t.tr("hint.back", "Back")});
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, card.right() - 24.f, foot + 18.f, a);
}

} // namespace cards
