// CardsHomeActivity: homebrew updates (HomeNX G5, requirements C-NET-6,
// C-UI-13): the check, the badge on homebrew cards and the installer; the
// list is in Settings › Updates (CardsSettingsUpdates.cpp). Same class and thread rules as the other
// CardsHomeActivity files; the work itself runs on the HomeCore pool.
// Behaviour follows upstream/homenx @ 0448cd4 projects/cards/src/
// CardsActivity.cpp (checkHomebrewUpdates, updateNro, openHomebrewUpdates).

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "homebrew/HomebrewUpdater.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <chrono>

namespace cards {

struct CardsHomeActivity::HbJob {
    enum class Kind { Check, Install } kind = Kind::Check;
    std::atomic<bool> stop{false};
    std::atomic<bool> finished{false};
    hbupdate::CheckProgress check;
    hbupdate::InstallProgress install;
    // Written by the worker before `finished`, read on the main thread after.
    hbupdate::State state;
    hbupdate::InstallResult result;
    std::vector<HbPending> pending; ///< what the sheet lists, from the SD at the end
};

namespace {
// The installed apps that still have an offer (worker: reads .nro headers).
std::vector<CardsHomeActivity::HbPending> pendingFor(const hbupdate::State& state) {
    std::vector<CardsHomeActivity::HbPending> out;
    for (const hbupdate::Installed& app : hbupdate::installedApps())
        if (const hbupdate::Offer* o = hbupdate::pendingOffer(state, app))
            out.push_back({app, *o});
    return out;
}
} // namespace

namespace {
std::string replaceAll(std::string s, const std::string& tag, const std::string& value) {
    for (std::size_t p = s.find(tag); p != std::string::npos; p = s.find(tag, p + value.size()))
        s.replace(p, tag.size(), value);
    return s;
}
} // namespace

bool CardsHomeActivity::homebrewHasUpdate(const std::string& path, const std::string& version) const {
    if (!m_hbState || path.empty() || m_hbJob)
        return false;
    return hbupdate::pendingOffer(*m_hbState, hbupdate::Installed{path, std::string(), version}) != nullptr;
}

int CardsHomeActivity::homebrewUpdateCount() const {
    return static_cast<int>(m_hbPending.size());
}

void CardsHomeActivity::checkHomebrewUpdates(bool force, bool asked) {
    // Back from a game the saved list is enough; the sources are asked on a
    // console start, a frontend switch or "Check again".
    const bool mayFetch = force || asked || !m_hbReturnActivation;
    if (m_hbFuture.valid()) {
        auto& tr = nxui::I18n::instance();
        if (asked)
            showToast(tr.tr("cards.hb_busy", "Homebrew updates are still working..."));
        return;
    }
    if (!m_core.threadPool().acceptingTasks())
        return;
    auto job = std::make_shared<HbJob>();
    job->kind = HbJob::Kind::Check;
    m_hbJob = job;
    m_hbAsked = asked;
    net::NetService* service = &m_core.net();
    try {
        m_hbFuture = m_core.threadPool().submit([job, service, force, mayFetch]() {
            try {
                job->state = hbupdate::check(*service, force, job->check, job->stop, mayFetch);
                if (!job->stop.load())
                    job->pending = pendingFor(job->state);
            } catch (const std::exception& e) {
                DebugLog::log("[hbupdate] check failed: %s", e.what());
            } catch (...) {
                DebugLog::log("[hbupdate] check failed");
            }
            job->finished.store(true, std::memory_order_release);
        });
    } catch (...) {
        m_hbJob.reset();
        return;
    }
}

void CardsHomeActivity::installHomebrewUpdates(std::vector<std::string> paths) {
    auto& tr = nxui::I18n::instance();
    if (paths.empty() || !m_hbState)
        return;
    if (m_hbFuture.valid()) {
        showToast(tr.tr("cards.hb_busy", "Homebrew updates are still working..."));
        return;
    }
    if (!m_core.threadPool().acceptingTasks())
        return;
    auto job = std::make_shared<HbJob>();
    job->kind = HbJob::Kind::Install;
    job->state = *m_hbState;
    job->install.count = static_cast<int>(paths.size());
    m_hbJob = job;
    m_hbAsked = true;
    net::NetService* service = &m_core.net();
    std::string skip;
#ifdef SWITCHU_MENU
    skip = m_core.launcher().runningHomebrew(); // never replace the .nro that is open
#endif
    try {
        m_hbFuture = m_core.threadPool().submit([job, service, paths, skip]() {
            try {
                job->result = hbupdate::install(*service, job->state, paths, skip, job->install, job->stop);
                if (!job->stop.load())
                    job->pending = pendingFor(job->state);
            } catch (const std::exception& e) {
                job->result.failed.push_back(e.what());
            } catch (...) {
                job->result.failed.push_back("error");
            }
            job->finished.store(true, std::memory_order_release);
        });
    } catch (...) {
        m_hbJob.reset();
        return;
    }
}

void CardsHomeActivity::pollHomebrewUpdates() {
    // First visit of a run: load the saved list (and ask the sources when it
    // is old), so the badges and the toast appear without opening anything.
    if (!m_hbCheckedThisRun && !m_hbFuture.valid() && !m_catalog.loading() && m_time > 6.f) {
        m_hbCheckedThisRun = true;
        checkHomebrewUpdates(false, false);
    }
    if (!m_hbFuture.valid() || m_hbFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    try { m_hbFuture.get(); } catch (...) {}
    if (!m_hbJob || !m_hbJob->finished.load(std::memory_order_acquire)) {
        m_hbJob.reset(); // the worker never ran its body (pool stopped): allow a retry
        return;
    }
    std::shared_ptr<HbJob> job = std::move(m_hbJob);
    auto& tr = nxui::I18n::instance();
    if (job->stop.load())
        return; // cancelled (frontend leaving): nothing to show
    const int before = static_cast<int>(m_hbPending.size());
    m_hbState = std::make_shared<const hbupdate::State>(std::move(job->state));
    m_hbPending = std::move(job->pending);

    if (job->kind == HbJob::Kind::Install) {
        const auto& r = job->result;
        std::string text;
        if (!r.updated.empty())
            text = replaceAll(tr.tr("cards.hb_updated", "{n} homebrew updated"), "{n}", std::to_string(r.updated.size()));
        if (!r.failed.empty())
            text += (text.empty() ? "" : ". ") + tr.tr("cards.hb_failed", "Update failed: ") + r.failed.front();
        if (!text.empty())
            showToast(text);
        if (!r.updated.empty())
            m_catalog.refreshPageFiles(m_core.threadPool(), m_core.config()); // rescan off the render thread
    } else if (!m_hbAsked && !updatesShown() && !m_hbPending.empty() && static_cast<int>(m_hbPending.size()) != before) {
        // HomeNX's toast: once per change, not on every visit.
        showToast(replaceAll(tr.tr("cards.hb_available", "{n} homebrew apps have an update (Menu > Updates)."),
                             "{n}", std::to_string(m_hbPending.size())));
        notifyBuzz(); // a soft tap on the controller (OmniLaunch-Mod)
    }
    m_hbAsked = false;
}

void CardsHomeActivity::stopHomebrewUpdates() {
    if (m_hbJob)
        m_hbJob->stop = true;
    if (m_hbFuture.valid()) {
        m_hbFuture.wait();
        try { m_hbFuture.get(); } catch (...) {}
    }
    m_hbJob.reset();
}

CardsHomeActivity::HbStatus CardsHomeActivity::homebrewStatus() const {
    HbStatus st;
    st.known = m_hbState && m_hbState->checkedAt > 0;
    if (!m_hbJob)
        return st;
    if (m_hbJob->kind == HbJob::Kind::Install) {
        st.phase = HbStatus::Phase::Installing;
        st.total = std::max(1, m_hbJob->install.count.load());
        st.done = std::min(m_hbJob->install.index.load() + 1, st.total);
        st.progress = std::clamp((static_cast<float>(m_hbJob->install.index.load()) + m_hbJob->install.fraction.load()) /
                                     static_cast<float>(st.total), 0.f, 1.f);
    } else {
        st.phase = HbStatus::Phase::Checking;
        st.done = m_hbJob->check.done.load();
        st.total = m_hbJob->check.total.load();
    }
    return st;
}

} // namespace cards
