// Sending to another Switch, what is seen (Ronda 86): the window with the
// consoles that have Receive on, and the card of the game that goes out or
// comes in, with its percentage. What is done is in CardsSendGame.cpp.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "cards/CardsPages.hpp"
#include "home/HomeCore.hpp"
#include "core/ButtonGlyph.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace cards {

#ifdef SWITCHU_MENU

namespace {
float smooth(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
} // namespace

void CardsHomeActivity::openSendPanel(std::uint64_t titleId, const std::string& title) {
    m_send = {};
    m_send.open = true;
    m_send.id = titleId;
    m_send.title = title;
    m_send.at = m_time;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::closeSendPanel(bool cancel) {
    if (!m_send.open)
        return;
    m_send.open = false;
    m_waitRelease = true;
    if (cancel) {
        m_audio.playSfx(Sfx::ModalHide);
        cancelTransfer();
    }
}

bool CardsHomeActivity::handleSendPanelInput(nxui::Input& in) {
    using B = nxui::Button;
    if (m_waitRelease) { // the press that opened it
        if (!in.isHeld(B::A) && !in.isTouching())
            m_waitRelease = false;
        return true;
    }
    auto& s = m_send;
    if (choosingParts()) {
        // Rows of what the game has, then "Continue".
        const unsigned here = m_transfer.partsHere, can = m_transfer.partsCan;
        std::vector<unsigned> parts;
        for (const unsigned p : {1u, 2u, 4u})
            if (here & p) parts.push_back(p);
        const int last = static_cast<int>(parts.size());
        if (s.part < 0) {
            s.mask = can; // all of it, as before
            s.part = last;
        }
        const auto press = [&](int i) {
            if (i < last) {
                const unsigned p = parts[static_cast<std::size_t>(i)];
                if (!(can & p)) {
                    m_audio.playSfx(Sfx::ToggleOff);
                    return;
                }
                s.mask ^= p;
                m_audio.playSfx((s.mask & p) ? Sfx::Activate : Sfx::ToggleOff);
            } else if (s.mask != 0) {
                s.partsSent = true;
                otherSwitchCommand("parts " + std::to_string(s.mask));
                m_audio.playSfx(Sfx::ConfirmPositive);
            } else {
                m_audio.playSfx(Sfx::ToggleOff);
            }
        };
        if (in.touchUp())
            for (int i = 0; i <= last && i < static_cast<int>(s.partRows.size()); ++i)
                if (s.partRows[static_cast<std::size_t>(i)].contains(in.touchX(), in.touchY())) {
                    s.part = i;
                    press(i);
                    return true;
                }
        const int to = s.part + (in.isStep(B::DUp) || in.isStep(B::LStickU) ? -1
                                : in.isStep(B::DDown) || in.isStep(B::LStickD) ? 1 : 0);
        if (to != s.part && to >= 0 && to <= last) {
            s.part = to;
            m_audio.playSfx(Sfx::Navigate);
        }
        if (in.isDown(B::A))
            press(s.part);
        else if (in.isDown(B::B) || (in.touchUp() && s.cancel.contains(in.touchX(), in.touchY())))
            closeSendPanel(true);
        return true;
    }
    const auto& near = m_transfer.near;
    const int n = s.picked.empty() ? static_cast<int>(near.size()) : 0;
    auto pick = [&](int i) {
        s.picked = near[static_cast<std::size_t>(i)].second;
        s.pickedAt = m_time;
        otherSwitchCommand("to " + near[static_cast<std::size_t>(i)].first);
        m_audio.playSfx(Sfx::ConfirmPositive);
    };
    // Kept on the same console while others come and go.
    if (n > 0) {
        const auto it = std::find_if(near.begin(), near.end(), [&](const auto& c) { return c.first == s.selId; });
        s.sel = it != near.end() ? static_cast<int>(it - near.begin()) : std::clamp(s.sel, 0, n - 1);
        if (in.touchUp())
            for (int i = 0; i < n && i < static_cast<int>(s.rows.size()); ++i)
                if (s.rows[static_cast<std::size_t>(i)].contains(in.touchX(), in.touchY())) {
                    s.sel = i;
                    s.selId = near[static_cast<std::size_t>(i)].first;
                    pick(i);
                    return true;
                }
        const int to = s.sel + (in.isStep(B::DUp) || in.isStep(B::LStickU) ? -1
                              : in.isStep(B::DDown) || in.isStep(B::LStickD) ? 1 : 0);
        if (to != s.sel && to >= 0 && to < n) {
            s.sel = to;
            m_audio.playSfx(Sfx::Navigate);
        }
        s.selId = near[static_cast<std::size_t>(s.sel)].first;
        if (in.isDown(B::A)) {
            pick(s.sel);
            return true;
        }
    }
    if (in.isDown(B::B) || (in.touchUp() && s.cancel.contains(in.touchX(), in.touchY())))
        closeSendPanel(true);
    return true;
}

bool CardsHomeActivity::choosingParts() const {
    return !m_transfer.asked && m_transfer.phase == "parts" && !m_send.partsSent;
}

void CardsHomeActivity::drawSendPanel(nxui::Renderer& ren) {
    auto& s = m_send;
    const float a = motion::step(s.in, s.open);
    if (a <= 0.f)
        return;
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const auto white = [&](float k) { return CardsChrome::kWhite.withAlpha(k * a); };
    const auto centred = [&](nxui::Font& f, const std::string& text, float cx, float cy, float maxW, float k) {
        const std::string fits = m_chrome.fit(f, text, maxW);
        m_chrome.textMid(ren, f, fits, cx - f.measure(fits).x * 0.5f, cy, white(k));
    };

    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, {0.f, 0.f, 0.f, 0.50f * a});
    const nxui::Rect card{190.f, 95.f + motion::rise(s.in, 24.f), 900.f, 530.f};
    drawGlassCard(ren, card, 32.f, a);

    // The game, on the left.
    const nxui::Rect art{card.x + 44.f, card.y + 96.f, 240.f, 240.f};
    ren.drawRoundedRect({art.x - 3.f, art.y + 8.f, art.width + 6.f, art.height + 6.f}, {0.f, 0.f, 0.f, 0.32f * a}, 27.f);
    const int at = m_catalog.indexOf(s.id);
    if (at >= 0 && m_catalog.at(at).icon && m_catalog.at(at).icon->valid())
        ren.drawTextureRounded(m_catalog.at(at).icon.get(), art, 24.f, white(1.f));
    else
        ren.drawRoundedRect(art, {0.28f, 0.31f, 0.40f, 0.88f * a}, 24.f);
    float ty = art.bottom() + 34.f;
    for (const auto& line : m_chrome.wrap(lf, s.title, art.width + 20.f, 2)) {
        centred(lf, line, art.x + art.width * 0.5f, ty, art.width + 20.f, 1.f);
        ty += 30.f;
    }
    m_chrome.textMid(ren, tf, t.tr("cards.send_opt", "Send to another Switch"), card.x + 44.f, card.y + 50.f, white(1.f));

    // The consoles, on the right.
    const float x = art.right() + 48.f, w = card.right() - 44.f - x, mid = x + w * 0.5f;
    const auto& near = m_transfer.near;
    s.rows.clear();
    if (choosingParts()) {
        const auto size = [](long long b) {
            char text[32];
            if (b >= 1ll << 30) std::snprintf(text, sizeof(text), "%.1f GB", static_cast<double>(b) / (1ll << 30));
            else std::snprintf(text, sizeof(text), "%.0f MB", std::max(1.0, static_cast<double>(b) / (1ll << 20)));
            return std::string(text);
        };
        m_chrome.textMid(ren, sf, t.tr("cards.send_what", "Choose what to send"), x + 4.f, art.y - 6.f, white(0.65f));
        s.partRows.clear();
        float y = art.y + 14.f;
        long long sum = 0;
        for (int k = 0; k < 3; ++k) {
            const unsigned p = 1u << k;
            if (!(m_transfer.partsHere & p)) continue;
            const bool can = (m_transfer.partsCan & p) != 0, on = can && (s.part < 0 || (s.mask & p));
            const nxui::Rect r{x, y, w, 64.f};
            const bool chosen = static_cast<int>(s.partRows.size()) == s.part;
            s.partRows.push_back(r);
            if (on) sum += m_transfer.partBytes[k];
            ren.drawRoundedRect(r, white(chosen ? 0.20f : 0.08f), 18.f);
            if (chosen) ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent(a), 21.f, 2.5f);
            // The mark: a circle, filled with a tick when it goes.
            const nxui::Vec2 c{r.x + 36.f, r.y + 32.f};
            if (on) {
                ren.drawCircle(c, 14.f, CardsChrome::accent(a), 32);
                for (int i = 0; i <= 12; ++i) { // two strokes
                    const float f = static_cast<float>(i) / 12.f;
                    ren.drawCircle({c.x - 6.f + 4.5f * f, c.y + 0.5f + 4.5f * f}, 1.5f, white(1.f), 10);
                    ren.drawCircle({c.x - 1.5f + 8.f * f, c.y + 5.f - 9.5f * f}, 1.5f, white(1.f), 10);
                }
            } else {
                ren.drawRoundedRectOutline({c.x - 14.f, c.y - 14.f, 28.f, 28.f}, white(can ? 0.55f : 0.2f), 14.f, 2.f);
            }
            std::string name = k == 0 ? t.tr("cards.send_part_base", "Base game") : k == 1 ? t.tr("cards.send_part_update", "Update") : std::string("DLC");
            if (k == 2 && m_transfer.dlc > 1) name += " (" + std::to_string(m_transfer.dlc) + ")";
            const std::string right = can ? size(m_transfer.partBytes[k]) : t.tr("cards.send_part_no", "Cannot be sent");
            m_chrome.textMid(ren, lf, name, r.x + 66.f, r.y + 32.f, white(can ? 1.f : 0.45f));
            m_chrome.textMid(ren, sf, right, r.right() - 20.f - sf.measure(right).x, r.y + 32.f, white(can ? 0.65f : 0.45f));
            y += r.height + 10.f;
        }
        const nxui::Rect go{x, y + 8.f, w, 54.f};
        const bool chosen = static_cast<int>(s.partRows.size()) == s.part;
        s.partRows.push_back(go);
        ren.drawRoundedRect(go, sum > 0 ? CardsChrome::accent((chosen ? 0.95f : 0.55f) * a) : white(0.08f), 27.f);
        if (chosen) ren.drawRoundedRectOutline(go.expanded(3.f), white(0.9f), 30.f, 2.5f);
        centred(lf, t.tr("cards.receive_go_on", "Continue") + (sum > 0 ? "  \u00B7  " + size(sum) : std::string()), mid, go.y + 27.f, w, sum > 0 ? 1.f : 0.4f);
    } else if (!s.picked.empty()) {
        // This one and the chosen one, well apart, with something on its way.
        const float in = smooth((m_time - s.pickedAt) / 0.35f), y = art.y + 92.f;
        const float ax = mid - 150.f, bx = mid + 150.f;
        for (int i = 0; i < 9; ++i) {
            const float k = (static_cast<float>(i) + 0.5f) / 9.f;
            const float wave = std::max(0.f, std::sin((k - std::fmod(m_time * 0.55f, 1.f)) * 6.28318f));
            ren.drawCircle({ax + 66.f + (bx - ax - 132.f) * k, y}, 2.6f + 2.2f * wave * wave,
                           CardsChrome::kInstallInk.withAlpha((0.22f + 0.75f * wave * wave) * a * in), 18);
        }
        CardsChrome::drawConsoleIcon(ren, ax, y, 46.f, 1.f, a);
        CardsChrome::drawConsoleIcon(ren, bx, y, 46.f, 0.f, a * in);
        centred(sf, t.tr("cards.send_this", "This console"), ax, y + 50.f, 230.f, 0.65f);
        centred(sf, s.picked, bx, y + 50.f, 230.f, 0.95f * in);
        centred(lf, m_transfer.phase == "waiting" ? t.tr("cards.send_waiting", "Waiting for an answer")
                                                  : t.tr("cards.send_connecting", "Connecting"),
                mid, y + 122.f, w, 1.f);
        centred(sf, t.tr("cards.send_accept_there", "Accept on the other console"), mid, y + 156.f, w, 0.65f);
    } else if (near.empty() || !m_transfer.net) {
        // Nobody yet: rings that go out from this console.
        const nxui::Vec2 c{mid, art.y + 88.f};
        if (m_transfer.net)
            for (int i = 0; i < 3; ++i) {
                const float k = std::fmod((m_time - s.at) / 2.7f + static_cast<float>(i) / 3.f, 1.f), r = 34.f + 70.f * k;
                ren.drawRoundedRectOutline({c.x - r, c.y - r, r * 2.f, r * 2.f},
                                           CardsChrome::kInstallInk.withAlpha(0.55f * std::sin(k * 3.14159f) * a), r, 2.5f);
            }
        CardsChrome::drawConsoleIcon(ren, c.x, c.y, 38.f, 0.f, a);
        const bool starting = m_transfer.asked || m_transfer.phase == "preparing" || m_transfer.phase == "parts";
        centred(lf, !m_transfer.net ? t.tr("cards.other_nonet", "No Wi-Fi")
                    : starting      ? t.tr("cards.other_starting", "Starting...")
                                    : t.tr("cards.send_searching", "Searching for consoles"),
                mid, art.y + 214.f, w, 1.f);
        centred(sf, !m_transfer.net ? t.tr("cards.other_no_wifi", "Connect to a Wi-Fi network")
                                    : t.tr("cards.send_turn_on", "Turn on Receive on the other console"),
                mid, art.y + 248.f, w, 0.65f);
    } else {
        m_chrome.textMid(ren, sf, t.tr("cards.send_which", "Choose the console"), x + 4.f, art.y - 6.f, white(0.65f));
        float y = art.y + 14.f;
        for (std::size_t i = 0; i < near.size(); ++i) {
            const auto it = std::find_if(s.seen.begin(), s.seen.end(), [&](const auto& c) { return c.first == near[i].first; });
            const float since = it == s.seen.end() ? m_time : it->second;
            if (it == s.seen.end()) {
                s.seen.emplace_back(near[i].first, m_time);
                m_audio.playSfx(Sfx::Navigate);
            }
            const float in = smooth((m_time - since) / 0.3f);
            const nxui::Rect r{x, y + 14.f * (1.f - in), w, 64.f};
            s.rows.push_back(r);
            const bool chosen = static_cast<int>(i) == s.sel;
            ren.drawRoundedRect(r, white((chosen ? 0.20f : 0.08f) * in), 18.f);
            if (chosen)
                ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent(a * in), 21.f, 2.5f);
            CardsChrome::drawConsoleIcon(ren, r.x + 50.f, r.y + r.height * 0.5f, 26.f, 0.f, a * in);
            m_chrome.textMarquee(ren, lf, near[i].second, r.x + 98.f, r.y + r.height * 0.5f, r.width - 116.f, white(in));
            y += r.height + 10.f;
        }
    }

    // Cancel.
    const std::string cancel = t.tr("button.cancel", "Cancel");
    s.cancel = {mid - 110.f, card.bottom() - 74.f, 220.f, 46.f};
    ren.drawRoundedRect(s.cancel, white(0.10f), 23.f);
    const std::string b = ui::glyph::button(nxui::Button::B);
    const float bw = m_fontIcons.measure(b).x, tw = lf.measure(cancel).x, x0 = mid - (bw + 10.f + tw) * 0.5f;
    ren.drawText(b, {x0, s.cancel.y + 23.f - m_fontIcons.measure(b).y * 0.5f}, &m_fontIcons, white(0.9f), 1.f);
    m_chrome.textMid(ren, lf, cancel, x0 + bw + 10.f, s.cancel.y + 23.f, white(1.f));
}

// ── The card ────────────────────────────────────────────────────────────────
bool CardsHomeActivity::transferOnCard(std::uint64_t id) const {
    const auto& tr = m_transfer;
    return !tr.asked && id != 0 && tr.title == id &&
           (tr.phase == "copying" || tr.phase == "paused" || tr.phase == "lost" || tr.phase == "finishing");
}

// Coming in: the game dark, filling up with its colour from below. Going out:
// its picture whole, an arrow that leaves and a light around it. Both with the
// percentage on it and, below, a bar and with whom.
void CardsHomeActivity::drawTransferCard(nxui::Renderer& ren, const CardEntry& entry, const nxui::Rect& card, float chosen) {
    auto& tr = m_transfer;
    const bool in = tr.way == "receive";
    const bool still = tr.phase != "copying";
    const float real = tr.total > 0 ? std::clamp(static_cast<float>(static_cast<double>(tr.done) / tr.total), 0.f, 1.f) : 0.f;
    // The module says it twice a second: it moves evenly in between.
    const float dt = std::clamp(m_time - tr.shownAt, 0.f, 0.1f);
    tr.shownAt = m_time;
    tr.shown = real < tr.shown ? real : tr.shown + (real - tr.shown) * std::min(1.f, dt * 3.f);
    const float p = tr.phase == "finishing" ? 1.f : tr.shown;
    const nxui::Color ink = CardsChrome::kInstallInk;
    const float rad = layout::kCardRadius;
    const bool icon = entry.icon && entry.icon->valid();

    if (in) {
        ren.drawRoundedRect(card, {0.02f, 0.03f, 0.06f, 0.68f}, rad);
        const float edge = card.bottom() - card.height * p;
        if (p > 0.f) {
            ren.pushClipRect({card.x, edge, card.width, card.bottom() - edge});
            if (icon) ren.drawTextureRounded(entry.icon.get(), card, rad, CardsChrome::kWhite);
            else ren.drawRoundedRect(card, ink.withAlpha(0.45f), rad);
            ren.popClipRect();
            if (p < 1.f && !still) {
                const float glow = 0.75f + 0.25f * std::sin(m_time * 3.f);
                const float top = std::max(card.y, edge - 16.f);
                ren.drawGradientRect({card.x, top, card.width, edge - top}, ink.withAlpha(0.f), ink.withAlpha(0.35f * glow));
                ren.drawRect({card.x, edge - 1.f, card.width, 2.f}, ink.withAlpha(0.95f * glow));
            }
        }
    } else if (!still) {
        for (int i = 0; i < 2; ++i) {
            const float k = std::fmod(m_time / 2.4f + 0.5f * static_cast<float>(i), 1.f), grow = 4.f + 18.f * k;
            ren.drawRoundedRectOutline(card.expanded(grow), ink.withAlpha(0.60f * (1.f - k)), rad + grow, 3.f);
        }
    }
    ren.drawRoundedRectOutline(card.expanded(1.f), ink.withAlpha(still ? 0.45f : 0.9f), rad + 1.f, 2.5f);

    // The percentage, on a dark capsule so it reads over any picture.
    auto& f = chosen > 0.5f ? m_chrome.titleFont() : m_chrome.labelFont();
    const std::string pct = std::to_string(static_cast<int>(p * 100.f)) + " %";
    const float tw = f.measure(pct).x, h = chosen > 0.5f ? 46.f : 36.f, arrow = 24.f, w = tw + arrow + 34.f;
    const nxui::Rect pill{card.x + (card.width - w) * 0.5f, card.y + (card.height - h) * 0.5f, w, h};
    ren.drawRoundedRect(pill, {0.f, 0.f, 0.f, 0.72f}, h * 0.5f);
    const nxui::Vec2 c{pill.x + 14.f + arrow * 0.5f, pill.y + h * 0.5f};
    if (still) {
        for (int i = -1; i <= 1; i += 2)
            ren.drawRoundedRect({c.x + static_cast<float>(i) * 4.f - 2.f, c.y - 7.f, 4.f, 14.f}, CardsChrome::kWhite.withAlpha(0.85f), 2.f);
    } else {
        // Up going out, down coming in; it runs through its place.
        const float k = std::fmod(m_time * 0.9f, 1.f), dir = in ? 1.f : -1.f;
        const float y = c.y + dir * (k - 0.5f) * 12.f, aa = std::sin(k * 3.14159f);
        ren.drawRect({c.x - 1.5f, y - 7.f + (in ? 0.f : 4.f), 3.f, 10.f}, ink.withAlpha(aa));
        ren.drawTriangle({c.x - 6.f, y + dir * 1.f}, {c.x + 6.f, y + dir * 1.f}, {c.x, y + dir * 8.f}, ink.withAlpha(aa));
    }
    m_chrome.textWords(ren, f, pct, pill.x + 14.f + arrow + 6.f, pill.y + h * 0.5f, CardsChrome::kWhite);

    const float bh = 6.f;
    const nxui::Rect bar{card.x + 8.f, card.bottom() + 10.f + 6.f * chosen, card.width - 16.f, bh};
    ren.drawRoundedRect(bar, {1.f, 1.f, 1.f, 0.22f}, bh * 0.5f);
    if (p > 0.f)
        ren.drawRoundedRect({bar.x, bar.y, std::max(bh, bar.width * p), bh}, ink, bh * 0.5f);
    if (chosen < 0.5f || isRunningCard(entry.app.titleId))
        return; // one text at a time
    auto& t = nxui::I18n::instance();
    const std::string text = still ? transferLabel()
                                   : (in ? t.tr("cards.receive_receiving", "Receiving from")
                                         : t.tr("cards.send_sending_to", "Sending to")) + " " + tr.with;
    auto& sf = m_chrome.smallFont();
    const std::string fits = m_chrome.fit(sf, text, card.width + 60.f);
    m_chrome.textMid(ren, sf, fits, card.x + (card.width - sf.measure(fits).x) * 0.5f, bar.bottom() + 16.f,
                     CardsChrome::kWhite.withAlpha(0.9f));
}

// The game that arrives takes its place in the row as soon as it is accepted.
void CardsHomeActivity::showIncomingCard() {
    auto& tr = m_transfer;
    if (tr.cardShown || tr.way != "receive" || tr.files || !transferOnCard(tr.title))
        return;
    if (!rowInSight())
        return;
    tr.cardShown = true;
    const auto& all = m_catalog.all();
    if (const auto own = std::find_if(all.begin(), all.end(), [&tr](const AppEntry& e) { return e.titleId == tr.title; }); own != all.end()) {
        // It is here already (an update or DLC): its own card, brought to the
        // front of its tab.
        auto& config = m_core.config();
        config.noteOpened(tr.title, config.nextLastOpenedAt());
        m_configSaveDirty = true;
        const int page = homePage(tr.title, own->title, own->englishTitle, {});
        const auto shown = pages::shown(config.cards);
        if (std::find(shown.begin(), shown.end(), page) == shown.end())
            return;
        const auto before = m_catalog.pageIds();
        if (page != m_page) {
            goToPage(page, 0);
        } else {
            m_catalog.rebuild(config);
            beginReflow(before);
        }
        m_selected = std::max(0, m_catalog.indexOf(tr.title));
        m_scroll = static_cast<float>(m_selected);
        m_detailChangedAt = m_time;
        m_topZone = m_panelZone = false;
        return;
    }
    m_catalog.setIncoming(tr.title, tr.name, "sdmc:/config/OmniLaunch/share/icon.jpg");
    if (m_page != AppConfig::CardsPrefs::kGames)
        goToPage(AppConfig::CardsPrefs::kGames, -1);
    const auto before = m_catalog.pageIds();
    m_catalog.rebuild(m_core.config());
    const int at = m_catalog.indexOf(tr.title);
    m_selected = at >= 0 ? at : std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
    m_scroll = static_cast<float>(m_selected);
    m_detailChangedAt = m_time;
    m_topZone = m_panelZone = false;
    beginReflow(before);
}

void CardsHomeActivity::dropIncomingCard() {
    if (!m_catalog.incoming())
        return;
    m_catalog.setIncoming(0, {}, {});
    if (m_page != AppConfig::CardsPrefs::kGames || m_libraryOpen || m_moving)
        return; // it is not in the next list
    const std::uint64_t focus = m_selected >= 0 && m_selected < m_catalog.count() ? m_catalog.at(m_selected).app.titleId : 0;
    const auto before = m_catalog.pageIds();
    m_catalog.rebuild(m_core.config());
    m_selected = std::clamp(m_catalog.indexOf(focus), 0, std::max(0, m_catalog.count() - 1));
    m_scroll = static_cast<float>(m_selected);
    beginReflow(before);
}

#endif

} // namespace cards
