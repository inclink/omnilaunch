// "Receive files" (OmniLaunch-Mod): the screen behind the System page tile.
// While open, the console is visible in LocalSend (phone / PC) on the same
// Wi-Fi; each transfer is shown and must be accepted, then every file goes to
// its folder (music, homebrew, pictures, downloads). See localsend/.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsLayout.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "localsend/LocalSendServer.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/Animation.hpp>
#include <nxui/core/I18n.hpp>
#include <nxui/core/Input.hpp>
#include <nxui/core/Renderer.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace cards {

namespace {
std::string sizeText(std::uint64_t bytes) {
    char buf[32];
    if (bytes >= 1024ULL * 1024 * 1024)
        std::snprintf(buf, sizeof(buf), "%.1f GB", bytes / (1024.0 * 1024 * 1024));
    else if (bytes >= 1024ULL * 1024)
        std::snprintf(buf, sizeof(buf), "%.1f MB", bytes / (1024.0 * 1024));
    else
        std::snprintf(buf, sizeof(buf), "%.0f KB", bytes / 1024.0);
    return buf;
}

// The folder a destination path lands in, for display ("/music").
std::string folderOf(const std::string& dest) {
    std::string p = dest.rfind("sdmc:", 0) == 0 ? dest.substr(5) : dest;
    const std::size_t slash = p.find_last_of('/');
    return slash == std::string::npos || slash == 0 ? "/" : p.substr(0, slash);
}
} // namespace

void CardsHomeActivity::openReceive() {
    if (m_receiveOpen)
        return;
    if (!m_receiver)
        m_receiver = std::make_unique<localsend::Server>();
    m_receiveOpen = true;
    m_receiveIn = m_time;
    m_topZone = false;
    m_panelZone = false;
    m_receiveSerial = 0;
    m_receivePhase = -1;
    if (!m_receiver->running())
        m_receiver->start(nxui::I18n::instance().tr("cards.receive_alias", "Nintendo Switch"));
    m_audio.playSfx(Sfx::ModalShow);
    m_waitRelease = true;
}

void CardsHomeActivity::closeReceive() {
    if (!m_receiveOpen)
        return;
    m_receiveOpen = false;
    // In the background (setting) it keeps listening while you browse.
    if (m_receiver && !m_core.config().receiveInBackground)
        m_receiver->stop();
    m_audio.playSfx(Sfx::ModalHide);
    m_waitRelease = true;
}

void CardsHomeActivity::startBackgroundReceive() {
    auto& c = m_core.config();
    if (!c.receiveInBackground)
        return;
    if (c.receiveBgUntil > 0 && static_cast<std::int64_t>(std::time(nullptr)) >= c.receiveBgUntil) {
        c.receiveInBackground = false; // its time ran out while the HOME was closed
        c.receiveBgUntil = 0;
        saveConfig("cards receive bg expired");
        return;
    }
    if (!m_receiver)
        m_receiver = std::make_unique<localsend::Server>();
    if (!m_receiver->running())
        m_receiver->start(nxui::I18n::instance().tr("cards.receive_alias", "Nintendo Switch"));
}

void CardsHomeActivity::pollReceive() {
    if (!m_receiver || (!m_receiveOpen && !m_receiver->running()))
        return;
    // Background listening with a time limit switches itself off.
    {
        auto& c = m_core.config();
        if (c.receiveInBackground && c.receiveBgUntil > 0 &&
            static_cast<std::int64_t>(std::time(nullptr)) >= c.receiveBgUntil &&
            m_receiver->snapshot().phase == localsend::Status::Phase::Waiting) {
            c.receiveInBackground = false;
            c.receiveBgUntil = 0;
            saveConfig("cards receive bg expired");
            if (!m_receiveOpen)
                m_receiver->stop();
            showToast(nxui::I18n::instance().tr("cards.receive_bg_stopped", "No longer listening in the background"));
            return;
        }
    }
    m_receiver->abandonIfStalled(20.f); // a sender that vanished must not leave the bar stuck
    const auto st = m_receiver->snapshot();
    using P = localsend::Status::Phase;
    const int phase = static_cast<int>(st.phase);
    // The sender gave up (or it was answered elsewhere) while the question
    // was on screen: take the question away.
    if (m_receiveAsking && st.phase != P::Asking) {
        m_receiveAsking = false;
        if (m_userSelect && m_userSelect->isActive())
            m_userSelect->hide();
    }
    if (phase != m_receivePhase) {
        if (st.phase == P::Asking && m_core.config().receiveAutoAccept) {
            // Accept automatically (setting): no question, just a note.
            m_receiver->accept();
            m_audio.playSfx(Sfx::Activate);
            showToast(nxui::I18n::instance().tr("cards.receive_receiving", "Receiving from") + " " + st.sender);
        } else if (st.phase == P::Asking) {
            m_audio.playSfx(Sfx::ModalShow);
            if (!m_receiveOpen && m_userSelect) {
                // In the background: ask with a dialog over whatever is open.
                auto& t = nxui::I18n::instance();
                std::uint64_t total = 0;
                std::string list;
                for (std::size_t i = 0; i < st.files.size(); ++i) {
                    total += st.files[i].size;
                    if (i < 4) list += "\n" + st.files[i].name;
                }
                if (st.files.size() > 4) list += "\n+" + std::to_string(st.files.size() - 4);
                const std::string head = t.tr("cards.receive_incoming", "Incoming files");
                const std::string what = st.sender + " " + t.tr("cards.receive_wants", "wants to send you") + " " +
                    std::to_string(st.files.size()) + " " +
                    (st.files.size() == 1 ? t.tr("cards.receive_file", "file") : t.tr("cards.receive_files", "files")) +
                    "  (" + sizeText(total) + ")";
                m_receiveAsking = true;
                m_userSelect->show(head, what + "\n" + list,
                    {{t.tr("cards.receive_reject", "Decline"),
                      [this]() { m_receiveAsking = false; if (m_receiver) m_receiver->reject(); }, true},
                     {t.tr("cards.receive_accept", "Accept"),
                      [this]() {
                          m_receiveAsking = false;
                          if (m_receiver) m_receiver->accept();
                          m_audio.playSfx(Sfx::Activate);
                      }, true}},
                    1, [this]() { m_receiveAsking = false; if (m_receiver) m_receiver->reject(); });
                focusManager().setFocus(m_userSelect.get());
            }
        }
        m_receivePhase = phase;
    }
    // Status for the top bar capsule.
    m_status.receiveProgress = -1.f;
    if (st.phase == P::Receiving) {
        std::uint64_t total = 0, got = 0;
        for (const auto& f : st.files) { total += f.size; got += std::min(f.received, f.size); }
        m_status.receiveProgress = total > 0 ? static_cast<float>(static_cast<double>(got) / total) : 0.f;
    }
    if (st.finishedSerial != m_receiveSerial) {
        m_receiveSerial = st.finishedSerial;
        bool music = false, homebrew = false;
        for (const auto& f : st.files) {
            if (!f.done) continue;
            const std::string folder = folderOf(f.dest);
            music |= folder == "/music";
            homebrew |= f.dest.size() > 4 && f.dest.compare(f.dest.size() - 4, 4, ".nro") == 0;
        }
        // New songs show up in the player, new homebrew on its page, at once.
        if (music && m_audioStarted)
            m_core.audioServices().reloadMusicTracks(m_core.config(), {});
        if (homebrew)
            m_catalog.refreshPageFiles(m_core.threadPool());
        m_audio.playSfx(Sfx::ConfirmPositive);
        if (!m_receiveOpen) {
            int done = 0, failed = 0;
            for (const auto& f : st.files) { done += f.done ? 1 : 0; failed += f.failed ? 1 : 0; }
            auto& t = nxui::I18n::instance();
            std::string msg = t.tr("cards.receive_done", "Received") + ": " + std::to_string(done) + " " +
                              (done == 1 ? t.tr("cards.receive_file", "file") : t.tr("cards.receive_files", "files"));
            if (failed > 0 || !st.error.empty())
                msg = t.tr("cards.receive_interrupted", "The transfer was interrupted") +
                      (done > 0 ? " (" + std::to_string(done) + " " + t.tr("cards.receive_ok", "saved") + ")" : "");
            showToast(msg);
            m_receiver->acknowledge();
        }
    }
}

void CardsHomeActivity::handleReceiveInput() {
    auto& in = app().input();
    using B = nxui::Button;
    using P = localsend::Status::Phase;
    const auto phase = m_receiver ? m_receiver->snapshot().phase : P::Off;
    if (phase == P::Asking) {
        if (in.isDown(B::A)) {
            m_receiver->accept();
            m_audio.playSfx(Sfx::Activate);
        } else if (in.isDown(B::B)) {
            m_receiver->reject();
            m_audio.playSfx(Sfx::ModalHide);
        }
        return;
    }
    if (phase == P::Receiving) {
        // B stops the transfer (it used to have no way out).
        if (in.isDown(B::B)) {
            m_receiver->cancelTransfer();
            m_audio.playSfx(Sfx::ModalHide);
        }
        return;
    }
    if (phase == P::Finished || (phase == P::Error && m_receiver->running())) {
        if (in.isDown(B::A) || in.isDown(B::B)) {
            m_receiver->acknowledge();
            m_audio.playSfx(Sfx::Navigate);
        }
        return;
    }
    if (in.isDown(B::B))
        closeReceive();
}

void CardsHomeActivity::drawReceive(nxui::Renderer& ren) {
    if (!m_receiveOpen || !m_receiver)
        return;
    auto& tr = nxui::I18n::instance();
    using P = localsend::Status::Phase;
    const auto st = m_receiver->snapshot();
    const float in = nxui::Easing::outCubic(std::clamp((m_time - m_receiveIn) / 0.25f, 0.f, 1.f));
    const nxui::Color white = CardsChrome::kWhite.withAlpha(in);
    const nxui::Color dim{1.f, 1.f, 1.f, 0.66f * in};
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();

    // Nearly opaque so every line reads clearly over any art.
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.03f, 0.04f, 0.08f, 0.95f * in));
    ren.drawText(tr.tr("cards.tile_receive", "Receive files"), {60.f, 44.f - 10.f * (1.f - in)}, &tf, white);
    ren.drawRect({60.f, 112.f, 1160.f, 1.f}, nxui::Color(1.f, 1.f, 1.f, 0.14f * in));

    // Button hint (Switch glyph font + label), bottom right.
    auto hint = [&](nxui::Button b, const std::string& label, float right) {
        const std::string g = ui::glyph::button(b);
        const float gs = 1.0f;
        const float w = m_fontIcons.measure(g).x * gs + 8.f + sf.measure(label).x;
        float x = right - w;
        const nxui::Vec2 m = m_fontIcons.measure(g);
        ren.drawText(g, {x, 668.f - m.y * gs * 0.5f}, &m_fontIcons, white, gs);
        x += m.x * gs + 8.f;
        m_chrome.textMid(ren, sf, label, x, 668.f, dim);
        return w;
    };

    if (st.phase == P::Error && !m_receiver->running()) {
        const std::string why = st.error == "wifi"
            ? tr.tr("cards.receive_no_wifi", "Connect to a Wi-Fi network to receive files.")
            : tr.tr("cards.receive_failed", "Receiving could not start. Try again in a moment.");
        m_chrome.textMid(ren, lf, why, 640.f - lf.measure(why).x * 0.5f, 340.f, white);
        hint(nxui::Button::B, tr.tr("hint.back", "Back"), 1220.f);
        return;
    }

    // Waiting: how to send, and where things go.
    const float pulse = 0.5f + 0.5f * std::sin(m_time * 2.2f);
    const nxui::Vec2 c{230.f, 330.f};
    for (int i = 0; i < 3; ++i) {
        const float r = 46.f + i * 30.f + 8.f * pulse;
        ren.drawRoundedRectOutline({c.x - r, c.y - r, r * 2.f, r * 2.f},
                                   nxui::Color(1.f, 1.f, 1.f, (0.22f - i * 0.06f) * in), r, 2.f);
    }
    ren.drawCircle(c, 42.f, CardsChrome::accent(in), 48);
    m_chrome.icon(ren, "download", c.x, c.y, 40.f, white);

    float y = 170.f;
    const float x = 400.f;
    m_chrome.textMid(ren, lf, tr.tr("cards.receive_step1", "Open LocalSend on your phone or computer"), x, y, white);
    y += 38.f;
    const std::string pick = tr.tr("cards.receive_step2", "and choose") + "  \"" + st.alias + "\"";
    m_chrome.textMid(ren, lf, pick, x, y, white);
    y += 44.f;
    const std::string addr = tr.tr("cards.receive_address", "Not in the list? Send to this address:") + "  " +
                             st.ip;
    m_chrome.textMid(ren, sf, addr, x, y, dim);
    y += 30.f;
    m_chrome.textMid(ren, sf, tr.tr("cards.receive_same_wifi", "Both must be on the same Wi-Fi."), x, y, dim);
    y += 56.f;
    struct Row { const char* key; const char* fallback; const char* folder; };
    static const Row kRows[] = {
        {"cards.receive_music", "Music (MP3, OGG, WAV)", "/music"},
        {"cards.receive_homebrew", "Homebrew (.nro)", "/switch"},
        {"cards.receive_pictures", "Pictures", "/imagenes"},
        {"cards.receive_other", "Anything else", "/descargas"},
    };
    for (const auto& r : kRows) {
        m_chrome.textMid(ren, sf, tr.tr(r.key, r.fallback), x, y, white);
        m_chrome.textMid(ren, sf, r.folder, x + 330.f, y, dim);
        y += 30.f;
    }
    if (st.phase == P::Waiting || st.phase == P::Off) {
        hint(nxui::Button::B, tr.tr("hint.back", "Back"), 1220.f);
        return;
    }

    // A transfer: a centred card over the screen.
    std::uint64_t total = 0, got = 0;
    int done = 0, failed = 0;
    for (const auto& f : st.files) {
        total += f.size;
        got += std::min(f.received, f.size);
        done += f.done ? 1 : 0;
        failed += f.failed ? 1 : 0;
    }
    ren.drawRect({0.f, 0.f, 1280.f, 720.f}, nxui::Color(0.f, 0.f, 0.f, 0.5f * in));
    const nxui::Rect card{290.f, 150.f, 700.f, 420.f};
    ren.drawRoundedRect(card, nxui::Color(0.12f, 0.14f, 0.20f, 0.97f * in), 26.f);
    ren.drawRoundedRectOutline(card, nxui::Color(1.f, 1.f, 1.f, 0.10f * in), 26.f, 1.5f);
    float cy = card.y + 46.f;
    std::string headline;
    if (st.phase == P::Asking) {
        headline = st.sender + " " + tr.tr("cards.receive_wants", "wants to send you") + " " +
                   std::to_string(st.files.size()) + " " +
                   (st.files.size() == 1 ? tr.tr("cards.receive_file", "file") : tr.tr("cards.receive_files", "files"));
    } else if (st.phase == P::Receiving) {
        headline = tr.tr("cards.receive_receiving", "Receiving from") + " " + st.sender;
    } else if (st.phase == P::Error && st.error == "space") {
        headline = tr.tr("cards.receive_no_space", "Not enough free space on the SD card");
    } else if (st.error == "stalled") {
        headline = tr.tr("cards.receive_interrupted", "The transfer was interrupted");
    } else if (!st.error.empty()) {
        headline = tr.tr("cards.receive_cancelled", "The transfer was cancelled");
    } else {
        headline = tr.tr("cards.receive_done", "Received") + ": " + std::to_string(done) + " " +
                   (done == 1 ? tr.tr("cards.receive_file", "file") : tr.tr("cards.receive_files", "files"));
    }
    m_chrome.textMid(ren, lf, m_chrome.fit(lf, headline, card.width - 70.f), card.x + 36.f, cy, white);
    cy += 34.f;
    m_chrome.textMid(ren, sf, sizeText(total), card.x + 36.f, cy, dim);
    cy += 36.f;
    const int shown = std::min<int>(6, static_cast<int>(st.files.size()));
    for (int i = 0; i < shown; ++i) {
        const auto& f = st.files[static_cast<std::size_t>(i)];
        const std::string folder = f.dest.empty() ? std::string() : folderOf(f.dest);
        const std::string mark = f.done ? "✓ " : f.failed ? "✗ " : "";
        m_chrome.textMid(ren, sf, m_chrome.fit(sf, mark + f.name, 400.f), card.x + 36.f, cy, white);
        if (!folder.empty())
            m_chrome.textMid(ren, sf, m_chrome.fit(sf, folder, 200.f), card.x + 460.f, cy, dim);
        cy += 30.f;
    }
    if (static_cast<int>(st.files.size()) > shown)
        m_chrome.textMid(ren, sf, "+" + std::to_string(st.files.size() - shown), card.x + 36.f, cy, dim);

    // A button inside the card: glyph + label in a pill (filled = main one).
    auto cardButton = [&](nxui::Button b, const std::string& label, float x, float y, bool filled) {
        const std::string g = ui::glyph::button(b);
        const float gs = 0.9f;
        const nxui::Vec2 m = m_fontIcons.measure(g);
        const float w = m.x * gs + 10.f + lf.measure(label).x + 40.f;
        const nxui::Rect pill{x, y - 24.f, w, 48.f};
        const nxui::Color ink = filled ? nxui::Color(0.1f, 0.11f, 0.15f, in) : white;
        if (filled)
            ren.drawRoundedRect(pill, nxui::Color(1.f, 1.f, 1.f, 0.94f * in), 24.f);
        else
            ren.drawRoundedRectOutline(pill, nxui::Color(1.f, 1.f, 1.f, 0.55f * in), 24.f, 2.f);
        ren.drawText(g, {x + 20.f, y - m.y * gs * 0.5f}, &m_fontIcons, ink, gs);
        m_chrome.textMid(ren, lf, label, x + 20.f + m.x * gs + 10.f, y, ink);
        return w;
    };
    const float by = card.bottom() - 52.f;
    if (st.phase == P::Receiving) {
        const float p = total > 0 ? std::clamp(static_cast<float>(static_cast<double>(got) / total), 0.f, 1.f) : 0.f;
        const nxui::Rect bar{card.x + 36.f, card.bottom() - 104.f, card.width - 72.f, 8.f};
        ren.drawRoundedRect(bar, nxui::Color(1.f, 1.f, 1.f, 0.16f * in), 4.f);
        ren.drawRoundedRect({bar.x, bar.y, bar.width * p, bar.height}, CardsChrome::accent(in), 4.f);
        const std::string pct = std::to_string(static_cast<int>(p * 100.f)) + "%  ·  " + sizeText(got) + " / " +
                                sizeText(total);
        m_chrome.textMid(ren, sf, pct, bar.x, bar.y + 28.f, dim);
        const std::string stop = tr.tr("cards.receive_cancel", "Cancel");
        const float w = lf.measure(stop).x + m_fontIcons.measure(ui::glyph::button(nxui::Button::B)).x * 0.9f + 50.f;
        cardButton(nxui::Button::B, stop, card.right() - 36.f - w, by, false);
    } else if (st.phase == P::Asking) {
        // Accept and Decline side by side, both inside the card.
        const float aw = cardButton(nxui::Button::A, tr.tr("cards.receive_accept", "Accept"), card.x + 36.f, by, true);
        cardButton(nxui::Button::B, tr.tr("cards.receive_reject", "Decline"), card.x + 36.f + aw + 16.f, by, false);
    } else {
        cardButton(nxui::Button::A, tr.tr("button.ok", "OK"), card.x + 36.f, by, true);
    }
}

} // namespace cards
