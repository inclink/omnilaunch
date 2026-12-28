// "Receive files" (OmniLaunch-Mod): on or off, with no screen of its own
// (version 1.1). While on, the console is visible in LocalSend (phone / PC) on
// the same Wi-Fi and the light of the HOME button says it; each transfer is
// asked for over whatever is on screen, then every file goes to its folder
// (music, homebrew, ROMs, pictures, downloads). See localsend/.

#include "core/PrismaFolder.hpp"
#include "cards/CardsHomeActivity.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include "localsend/LocalSendServer.hpp"
#include "cards/RetroSystems.hpp"
#include "cards/RomPlace.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/Application.hpp>
#include <nxui/core/I18n.hpp>
#include <algorithm>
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
} // namespace

void CardsHomeActivity::makeReceiver() {
    m_receiver = std::make_unique<localsend::Server>();
    // 3.8: the ROMs to their system's folder, before saying that they arrived.
    m_receiver->settle = [](std::vector<std::string>& files) {
        for (const auto& m : romplace::place(files))
            for (auto& f : files)
                if (f == m.from) f = m.to;
    };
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
        makeReceiver();
    if (!m_receiver->running())
        m_receiver->start(nxui::I18n::instance().tr("cards.receive_alias", "Nintendo Switch"));
}

// The HOME button light (OmniLaunch-Mod): breathing softly while Receive
// files listens (on its screen or in the background), quick pulses while a
// transfer is asked for or comes in, three flashes when it arrives; off as
// soon as the service stops.
void CardsHomeActivity::updateHomeLed() {
    // Started only to find devices for sending captures (OmniLaunch-Mod):
    // not "Receive on", so no badge in the top bar and no light (the badge
    // came and went and pushed the song's text around).
    const bool onlyForShare = m_shareStartedServer;
    m_status.receiveListening = m_receiver && m_receiver->running() && !onlyForShare;
    // For the overlay's panel (its tile Recibir): a file while it is on.
    static int s_said = -1;
    if (const int now = m_status.receiveListening ? 1 : 0; now != s_said) {
        s_said = now;
        constexpr const char* kReceiving = "sdmc:/config/OmniLaunch/receiving.txt";
        if (now) {
            if (std::FILE* f = std::fopen(kReceiving, "w")) {
                std::fputs("Prisma: Recibir\n", f);
                std::fclose(f);
            }
        } else {
            std::remove(kReceiving);
        }
    }
    using M = homeled::Mode;
    M want = M::Off;
    if (m_core.config().receiveLed && m_receiver && m_receiver->running() && !onlyForShare && !m_leaving &&
        !m_launching) {
        using P = localsend::Status::Phase;
        const auto phase = m_receiver->snapshot().phase;
        want = (phase == P::Asking || phase == P::Receiving) ? M::Busy
             : m_time - m_receiveDoneAt < 2.2f ? M::Done : M::Breathing;
    }
    // A notice lights it too (Ronda 75): in time with its island. It springs
    // up as the island opens (and again when it changes), stays
    // lit while it is there and fades as it goes back up.
    if (m_core.config().cards.noticeLed && !m_toast.empty() && want != M::Busy && !m_leaving && !m_launching &&
        !quietNow()) {
        const float sprang = std::max(m_toastAt, m_toastChangedAt);
        if (m_time < m_toastUntil)
            want = m_time - sprang < homeled::kNoticeInTime ? M::NoticeIn : M::NoticeHold;
        else if (m_time < m_toastUntil + homeled::kNoticeOutTime)
            want = M::NoticeOut;
    }
    // As a phone (2.6): it goes on flashing if nobody touched anything since
    // before the notice came; the first press puts it out.
    if (home::anyInputHeld(app().input())) {
        m_touchedAt = m_time;
        m_unseen = false;
    } else if (!m_toast.empty() && m_time >= m_toastUntil && m_toastAt > m_unseenOf) {
        m_unseenOf = m_toastAt;
        m_unseen = m_toastAt - m_touchedAt > 15.f;
    }
    if (m_unseen && want == M::Off && m_core.config().cards.noticeLed && !m_leaving && !m_launching && !quietNow())
        want = M::Unseen;
    if (want == M::Off)
        m_homeLed.off();
    else
        m_homeLed.update(want, m_time);
    m_status.receiveGlow = want == M::Breathing ? m_homeLed.level(m_time) : -1.f; // its icon breathes with it
}

void CardsHomeActivity::pollReceive() {
    updateHomeLed();
    if (!m_receiver || !m_receiver->running())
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
            notifyBuzz();
            showToast(nxui::I18n::instance().tr("cards.receive_receiving", "Receiving from") + " " + st.sender);
        } else if (st.phase == P::Asking) {
            m_audio.playSfx(Sfx::ModalShow);
            notifyBuzz(); // someone wants to send something
            if (m_userSelect) {
                // Ask with a dialog over whatever is open.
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
        if (std::any_of(st.files.begin(), st.files.end(), [](const localsend::IncomingFile& f) { return f.done; })) {
            m_receiveDoneAt = m_time;
            notifyBuzz(); // it arrived
        }
        bool music = false, homebrew = false;
        std::vector<int> systems; // ROMs: the pages they went to
        for (const auto& f : st.files) {
            if (!f.done) continue;
            music |= f.dest.rfind(std::string(prisma::kMusic) + "/", 0) == 0;
            homebrew |= f.dest.size() > 4 && f.dest.compare(f.dest.size() - 4, 4, ".nro") == 0;
            const int page = f.dest.rfind("sdmc:/roms/", 0) == 0 ? retro::pageOfRomPath(f.dest)
                             : f.dest.rfind(std::string(romplace::kVistaInstall) + "/", 0) == 0 ? romplace::kVitaPage : -1;
            if (page >= 0 && std::find(systems.begin(), systems.end(), page) == systems.end()) systems.push_back(page);
        }
        // New songs show up in the player, new homebrew on its page, at once.
        if (music && m_audioStarted)
            m_core.audioServices().reloadMusicTracks(m_core.config(), {});
        if (homebrew || !systems.empty())
            m_catalog.refreshPageFiles(m_core.threadPool(), m_core.config());
        m_audio.playSfx(Sfx::ConfirmPositive);
        {
            int done = 0, failed = 0;
            for (const auto& f : st.files) { done += f.done ? 1 : 0; failed += f.failed ? 1 : 0; }
            auto& t = nxui::I18n::instance();
            std::string msg = t.tr("cards.receive_done", "Received") + ": " + std::to_string(done) + " " +
                              (done == 1 ? t.tr("cards.receive_file", "file") : t.tr("cards.receive_files", "files"));
            for (std::size_t i = 0; i < systems.size() && i < 2; ++i)
                msg += (i == 0 ? " \xC2\xB7 " : ", ") + retro::pageName(systems[i]); // "Recibidos: 1 archivo · Nintendo DS"
            if (systems.size() > 2) msg += "...";
            if (failed > 0 || !st.error.empty())
                msg = t.tr("cards.receive_interrupted", "The transfer was interrupted") +
                      (done > 0 ? " (" + std::to_string(done) + " " + t.tr("cards.receive_ok", "saved") + ")" : "");
            showToast(msg);
            m_receiver->acknowledge();
        }
    }
}

} // namespace cards
