// CardsHomeActivity and Hekate (5.5). Two things, once in each HOME, in the background:
// the entries "CFW sin Prisma HOME" and "Volver a Prisma HOME" are kept in Hekate's
// More Configs (projects/rescue is what they open), for an update that goes wrong;
// and, on a console that waits in Hekate at every start, whether it should go
// straight into Prisma HOME is asked once. Also in Settings, System.
// What is written, and what is never touched: core/HekateSetup.
#include "cards/CardsHomeActivity.hpp"
#include "core/DebugLog.hpp"
#include "core/HekateSetup.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <atomic>
#include <string>
#include <utility>
#ifdef SWITCHU_MENU
#include <switch.h>
#endif

namespace cards {

#ifdef SWITCHU_MENU
struct CardsHomeActivity::HekateJob {
    enum class What { Look, On, Off } what = What::Look;
    std::string error, entries;
    bool looped = false; // it was going round in Hekate, and it was stopped (5.5.2)
    hekset::Direct direct;
    std::atomic<bool> done{false};
};

void CardsHomeActivity::runHekate(int what) {
    if (m_hekate || !m_core.threadPool().acceptingTasks())
        return;
    using What = HekateJob::What;
    u64 emummc = 0;
    if (R_FAILED(splGetConfig(static_cast<SplConfigItem>(65007), &emummc))) // EmummcType
        return;
    auto job = std::make_shared<HekateJob>();
    job->what = static_cast<What>(what);
    m_hekate = job;
    const bool spanish = nxui::I18n::instance().tr("cards.hek_lang", "en") == "es";
    try {
        (void)m_core.threadPool().submit([job, spanish, emu = emummc != 0]() {
            const std::string root = "sdmc:/";
            try {
                if (job->what == What::Look) {
                    job->looped = hekset::stopLoop(root); // first: the rest may fail
                    job->entries = hekset::placeEntries(root, spanish);
                }
                else job->error = hekset::setDirect(root, emu, job->what == What::On);
                job->direct = hekset::look(root, emu);
            } catch (...) {
                job->error = "write";
            }
            DebugLog::log("[hekate] job %d: %s entries=%s looped=%d direct=%d entry=%s", static_cast<int>(job->what), job->error.empty() ? "ok" : job->error.c_str(),
                          job->entries.empty() ? "ok" : job->entries.c_str(), job->looped ? 1 : 0, static_cast<int>(job->direct.state), job->direct.entry.c_str());
            job->done.store(true);
        });
    } catch (...) {
        m_hekate.reset();
    }
}

bool CardsHomeActivity::startsDirect() const { return m_hekDirect == static_cast<int>(hekset::Direct::State::On); }

void CardsHomeActivity::sayHekate(const std::string& title, const std::string& body, const std::string& go, int what) {
    if (!m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({go.empty() ? t.tr("button.ok", "OK") : t.tr("cards.hek_as_is", "Leave as is"), []() {}, true});
    if (!go.empty()) buttons.push_back({go, [this, what]() { runHekate(what); }, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(title, body, std::move(buttons), go.empty() ? 0 : 1, {});
    focusManager().setFocus(m_userSelect.get());
}

/// From the row in Settings, or by itself the first time.
void CardsHomeActivity::askHekateDirect() {
    auto& t = nxui::I18n::instance();
    using State = hekset::Direct::State;
    const State state = static_cast<State>(m_hekDirect);
    const std::string title = t.tr("cards.hek_ask", "Start straight in Prisma HOME?");
    const std::string vol = t.tr("cards.hek_vol", "To open Hekate, hold Volume - while turning the console on.");
    const std::string fixed = std::exchange(m_hekLooped, false)
        ? t.tr("cards.hek_looped", "Hekate was opening the same Prisma HOME entry over and over. It has been fixed.") + "\n\n" : std::string();
    if (!m_hekLooked) { // Settings opened as soon as HOME started
        m_hekLooked = true;
        runHekate(static_cast<int>(HekateJob::What::Look));
    }
    if (m_hekate) {
        showToast(t.tr("cards.hek_wait", "Checking Hekate..."));
    } else if (state == State::On) {
        sayHekate(t.tr("cards.hek_off_ask", "Wait in Hekate?"), t.tr("cards.hek_off_body", "Each time it is turned on, the console will stay in Hekate's menu until an entry is chosen."),
                  t.tr("cards.hek_off_go", "Wait in Hekate"), static_cast<int>(HekateJob::What::Off));
    } else if (state == State::Waiting && (!m_hekEntry.empty() || m_hekBack)) {
        std::string body = fixed + t.tr("cards.hek_on_body", "This console stays in Hekate's menu each time it is turned on or updated. It can go straight in.");
        if (!m_hekEntry.empty()) body += "\n\n" + t.tr("cards.hek_entry", "Hekate entry:") + " " + m_hekEntry;
        sayHekate(title, body + "\n\n" + vol, t.tr("cards.hek_on_go", "Start straight in"), static_cast<int>(HekateJob::What::On));
    } else {
        sayHekate(t.tr("cards.hek_manual", "The console waits in Hekate"),
                  fixed + t.tr("cards.hek_manual_body", "It is not certain how this console starts from Hekate, so it will keep waiting in its menu. In Options › Auto Boot, do not choose \"CFW without Prisma HOME\" or \"Back to Prisma HOME\": they do not start the console.") + "\n\n" + vol);
    }
}

void CardsHomeActivity::pollHekate() {
    using What = HekateJob::What;
    using State = hekset::Direct::State;
    if (!m_hekate) {
        if (m_hekLooked || m_time < 8.f || !onBareHome() || m_lock.isLocked() || m_launching || m_leaving) {
            // What was found waits here for a moment to be asked.
        } else {
            m_hekLooked = true;
            runHekate(static_cast<int>(What::Look));
            return;
        }
        if (!m_hekOffer || m_core.config().safeMode() || !m_core.config().cards.tutorialDone || tourRehearsal() || !onBareHome() || m_lock.isLocked() || m_launching ||
            m_leaving || tourCovers() || tourBuilding() || m_tip.open || m_tutorialCard > 0 || (m_userSelect && m_userSelect->isActive()))
            return;
        m_hekOffer = false;
        m_core.config().cards.hekateSaid = true;
        saveConfig("cards hekate");
        askHekateDirect();
        return;
    }
    if (!m_hekate->done.load())
        return;
    const auto job = std::exchange(m_hekate, nullptr);
    m_hekDirect = static_cast<int>(job->direct.state);
    m_hekEntry = job->direct.entry;
    m_hekBack = job->direct.back;
    auto& t = nxui::I18n::instance();
    if (job->what == What::Look) {
        m_hekLooped = job->looped;
        m_hekOffer = job->direct.state == State::Waiting && (m_hekLooped || !m_core.config().cards.hekateSaid);
        return;
    }
    if (job->error.empty()) {
        m_audio.playSfx(Sfx::ConfirmPositive);
        showToast(job->what == What::On ? t.tr("cards.hek_on_done", "The console will start straight in Prisma HOME")
                                        : t.tr("cards.hek_off_done", "The console will wait in Hekate"));
    } else if (job->error == "hekate") {
        m_hekEntry.clear();
        m_hekBack = false;
        askHekateDirect(); // says how to do it by hand
    } else {
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(t.tr("cards.usbmod_why_other", "The micro SD card could not be written."), "warning");
    }
}
#endif

} // namespace cards
