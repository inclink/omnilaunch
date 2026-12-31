// CardsHomeActivity, deleting software.

#include "cards/CardsHomeActivity.hpp"
#include "cards/RetroSystems.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/ProgressDialog.hpp"
#ifdef SWITCHU_MENU
#include "core/NsService.hpp"
#include <switchu/sd_commit.hpp>
#include <switchu/title_footprint.hpp>
#endif
#include <algorithm>
#include <unordered_set>
#include <optional>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <ctime>
#include <sys/statvfs.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <switch.h>

namespace cards {

#ifdef SWITCHU_MENU
// ── Delete software (E4, C-UI-3) ────────────────────────────────────────────
// Same contract as Classic's confirmDeleteSoftware/startSoftwareDeletion: ns
// removes what it installed, then the SD footprint (ports, LayeredFS) is swept;
// both run on the Core pool behind a progress dialog so the frame never blocks.
bool CardsHomeActivity::deleteRunning() const {
    return m_sweep || (m_deleteFuture.valid() && m_deleteFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready);
}

void CardsHomeActivity::confirmDeleteSoftware() {
    const std::uint64_t titleId = m_deleteConfirmId;
    m_deleteConfirmId = 0;
    const int index = m_catalog.indexOf(titleId);
    if (!m_userSelect || index < 0 || deleteRunning())
        return;
    const CardEntry& entry = m_catalog.at(index);
    const AppEntry& app = entry.app;
    auto& i18n = nxui::I18n::instance();
    const std::string title = app.title;
    // One plain line (OmniLaunch-Mod): the saves stay.
    const std::string body =
        title + "\n\n" + i18n.tr("dialog.delete_keeps_saves", "Your saved games stay on the console.");
    if (entry.isRom) {
        // A ROM: its file (and the box art next to it) leave the SD card;
        // RetroArch keeps its saves in its own folder.
        const std::string rom = entry.romPath;
        m_audio.playSfx(Sfx::ModalShow);
        std::vector<OverlayDialog::ButtonDef> romOptions;
        romOptions.push_back({i18n.tr("button.cancel", "Cancel"), []() {}, true});
        romOptions.push_back({i18n.tr("button.delete", "Delete"), [this, rom, title]() {
             std::error_code ec;
             const bool ok = retro::deleteRom(rom);
             const std::filesystem::path p(rom);
             for (const char* ext : {".png", ".jpg"})
                 std::filesystem::remove(p.parent_path() / "covers" / (p.stem().string() + ext), ec);
             switchu::commitSdCard("cards rom delete");
             DebugLog::log("[cards] homebrew delete %s: %s", p.c_str(), ok ? "ok" : "failed");
             auto& t = nxui::I18n::instance();
             if (!ok) {
                 showToast(t.tr("cards.rom_delete_failed", "The ROM could not be deleted"));
                 return;
             }
             m_catalog.forgetRom(rom);
             m_catalog.setPage(m_page, m_core.config());
             m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
             m_scroll = static_cast<float>(m_selected);
             showToast(t.tr("cards.hb_deleted", "Deleted") + ": " + title);
         }, true});
        m_userSelect->show(i18n.tr("dialog.delete_game", "Delete game?"), body, std::move(romOptions), 0, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
    if (m_core.launcher().isAppSuspended(titleId) || switchu::titles::isProtectedTitleId(titleId))
        return;
    m_audio.playSfx(Sfx::ModalShow);
    // Cancel is the default button: an accidental A does not delete.
    std::vector<OverlayDialog::ButtonDef> deleteOptions;
    deleteOptions.push_back({i18n.tr("button.cancel", "Cancel"), []() {}, true});
    deleteOptions.push_back({i18n.tr("button.delete", "Delete"), [this, titleId, title]() {
         startDeleteSoftware(titleId, title, true);
     }, true});
    m_userSelect->show(
        i18n.tr("dialog.delete_game", "Delete game?"), body,
        std::move(deleteOptions),
        0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::showDeleteProgress(const std::string& title) {
    if (!m_deleteProgress) {
        m_deleteProgress = std::make_shared<ProgressDialog>();
        m_deleteProgress->setFont(&m_font);
        m_deleteProgress->setSmallFont(&m_fontSmall);
        m_deleteProgress->setTheme(&m_overlayTheme);
        m_deleteProgress->setRect({0, 0, 1280, 720});
    }
    m_deleteProgress->show(title, nxui::I18n::instance().tr("game.uninstall_progress", "Please wait. Do not turn off the console."), -1.f);
}

void CardsHomeActivity::startDeleteSoftware(std::uint64_t titleId, const std::string& title, bool removeSdFiles) {
    if (deleteRunning())
        return;
    auto& i18n = nxui::I18n::instance();
    m_deleteTitleId = titleId;
    m_deleteTitle = title;
    m_deleteRemoveSd = removeSdFiles;
    m_deleteResult = MAKERESULT(Module_Libnx, LibnxError_BadInput);
    m_deleteSdRemoved = 0;
    m_deleteSdFailure.clear();
    m_deleteDone.store(0);
    m_deleteTotal.store(removeSdFiles ? switchu::titles::countSdFootprint(titleId, title) : 1);
    const bool isPt = i18n.activeLanguageTag().rfind("pt", 0) == 0;
    const std::string progressTitle = removeSdFiles
        ? i18n.tr("game.uninstall_progress_title", "Deleting software")
        : (isPt ? "Removendo atalho" : "Removing shortcut");
    // Of several, the window stays from one to the next (4.5).
    if (!m_deleteProgress || !m_deleteProgress->isActive())
        showDeleteProgress(progressTitle);
    DebugLog::log("[cards] delete queued title=%016llX removeSd=%d", static_cast<unsigned long long>(titleId), removeSdFiles ? 1 : 0);
    m_deleteFuture = m_core.threadPool().submit([this, titleId, title, removeSdFiles]() {
        const Result nsRc = switchu::menu::ensureNsService("cards-delete");
        m_deleteResult = R_SUCCEEDED(nsRc) ? nsDeleteApplicationCompletely(titleId) : nsRc;
        if (removeSdFiles) {
            const auto report = switchu::titles::removeSdFootprint(titleId, &m_deleteDone, title);
            m_deleteSdRemoved = report.removed;
            m_deleteSdFailure = report.firstFailure;
        } else {
            switchu::titles::removeCacheOnly(titleId);
            m_deleteDone.store(1);
        }
    });
}

void CardsHomeActivity::pollDeleteSoftware() {
    if (!m_deleteFuture.valid())
        return;
    auto& i18n = nxui::I18n::instance();
    if (deleteRunning()) {
        const std::uint64_t total = m_deleteTotal.load();
        const std::uint64_t done = m_deleteDone.load();
        std::string message = i18n.tr("game.uninstall_progress", "Please wait. Do not turn off the console.") +
                              std::string("\n") + m_deleteTitle;
        if (m_deleteMany > 1)
            message += "\n" + std::to_string(m_deleteMany - static_cast<int>(m_deleteQueue.size())) + " / " + std::to_string(m_deleteMany);
        if (total > 0 && m_deleteMany <= 1) {
            char count[48];
            std::snprintf(count, sizeof(count), "\n%llu/%llu", static_cast<unsigned long long>(done),
                          static_cast<unsigned long long>(total));
            message += count;
            m_deleteProgress->updateState(message, std::min(1.f, static_cast<float>(done) / static_cast<float>(total)));
        } else {
            m_deleteProgress->updateState(message, -1.f);
        }
        return;
    }
    Result rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
    try {
        m_deleteFuture.get();
        rc = m_deleteResult;
    } catch (...) {
        DebugLog::log("[cards] delete worker exception");
    }
    const bool sweepFailed = !m_deleteSdFailure.empty();
    const bool went = !sweepFailed && (R_SUCCEEDED(rc) || m_deleteSdRemoved > 0);
    if (!went) // the ones that waited stay: better to stop than to go on failing
        m_deleteQueue.clear();
    if (m_deleteQueue.empty()) {
        m_deleteProgress->hide();
        m_overlayLatch = true;
    }
    DebugLog::log("[cards] delete ns rc=0x%08X sd-removed=%d sd-failure=%s", rc, m_deleteSdRemoved,
                  sweepFailed ? m_deleteSdFailure.c_str() : "none");
    // A port copied to the card has nothing registered with ns: the ns call
    // fails while the sweep succeeds (same rule as Classic).
    if (went) {
        const std::uint64_t id = m_deleteTitleId;
        m_storageGone.push_back(id);
        auto& config = m_core.config();
        switchu::control_cache::forget(id);
        // Its pictures went with it: if the game card is still in (or comes
        // back), they are fetched again by themselves.
        m_autoArtTried.erase(std::remove(m_autoArtTried.begin(), m_autoArtTried.end(), id), m_autoArtTried.end());
        bool dirty = pages::forgetTitle(config.cards, id);
        if (config.hasCustomTitle(id)) {
            config.setCustomTitle(id, "");
            dirty = true;
        }
        if (dirty)
            saveConfig("cards delete");
        // Keep the focus where the card was; the refresh lands on a neighbour.
        const int at = m_catalog.indexOf(id);
        if (at >= 0 && m_catalog.count() > 1) {
            const int next = at + 1 < m_catalog.count() ? at + 1 : at - 1;
            m_selected = next;
            m_scroll = static_cast<float>(m_selected);
        }
        m_refreshQueued = true;
        m_refreshDelayFrames = 3;
        if (!m_deleteQueue.empty()) {
            const QueuedMove next = m_deleteQueue.front();
            m_deleteQueue.erase(m_deleteQueue.begin());
            startDeleteSoftware(next.id, next.title, true);
            return;
        }
        m_audio.playSfx(Sfx::ConfirmPositive);
        std::string toastMsg = i18n.tr("dialog.delete_software_done", "The software was deleted.");
        if (m_deleteMany > 1) {
            toastMsg = i18n.tr("cards.sto_deleted_many", "{n} items deleted");
            if (const auto at = toastMsg.find("{n}"); at != std::string::npos) toastMsg.replace(at, 3, std::to_string(m_deleteMany));
        }
        m_deleteMany = 1;
        showToast(toastMsg);
        return;
    }
    m_deleteMany = 1;
    char code[96];
    std::snprintf(code, sizeof(code), "\nResult: 0x%08X (module %u, description %u)", rc, R_MODULE(rc),
                  R_DESCRIPTION(rc));
    const std::string details = sweepFailed
        ? i18n.tr("settings.storage.uninstall_failed_files", "Some files could not be removed from the SD card.") +
              std::string("\n") + m_deleteSdFailure
        : i18n.tr("settings.storage.uninstall_failed", "Failed to uninstall the selected title.") + std::string(code);
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(i18n.tr("game.uninstall_failed", "Uninstall failed"), m_deleteTitle + "\n\n" + details,
                       {{i18n.tr("button.ok", "OK"), []() {}, true}}, 0, {});
    focusManager().setFocus(m_userSelect.get());
    // ns may have removed part of it: reload so the card reflects the console.
    m_refreshQueued = true;
    m_refreshDelayFrames = 3;
}
#endif

} // namespace cards
