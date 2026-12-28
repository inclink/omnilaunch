// CardsHomeActivity, PS Vita games (4.2): the ones of Vista's folders have a card
// of their own. A opens the game in Vista or, if it is not installed yet, Vista on
// its list of what there is to install. core/VitaGames says how Vista is told.

#include "cards/CardsHomeActivity.hpp"
#include "core/DebugLog.hpp"
#include "widgets/OverlayDialog.hpp"
#include "switchu/fs_remove.hpp"
#include "home/HomeCore.hpp"
#include "switchu/sd_commit.hpp"
#include <nxui/core/I18n.hpp>
#include <sys/statvfs.h>
#include <algorithm>
#include <filesystem>

namespace cards {

#ifdef SWITCHU_MENU
namespace {
std::uint64_t freeOnCard() {
    struct statvfs s{};
    return ::statvfs("sdmc:/", &s) == 0 ? static_cast<std::uint64_t>(s.f_bavail) * s.f_frsize : 0;
}
} // namespace

void CardsHomeActivity::launchVita(const CardEntry& card) {
    const std::uint64_t id = card.app.titleId;
    auto& t = nxui::I18n::instance();
    if (isRunningCard(id)) {
        resumeSuspended();
        return;
    }
    if (m_catalog.vistaIcon() == 0) {
        if (!m_userSelect)
            return;
        std::error_code ec;
        const bool copied = std::filesystem::exists("sdmc:/switch/vista/vista.nro", ec);
        m_audio.playSfx(Sfx::ModalShow);
        m_userSelect->show(t.tr("cards.vita_no_vista", "Vista is not on the HOME menu"),
                           copied ? t.tr("cards.vita_no_icon", "PS Vita games open with Vista. Install its icon with sphaira: Homebrew, Vista, Install Forwarder.")
                                  : t.tr("cards.vita_no_nro", "PS Vita games open with Vista, a separate program that also needs Xenosphere. Its guide is at aks796.github.io/vista"),
                           {{t.tr("button.ok", "OK"), []() {}, true}}, 0, {});
        focusManager().setFocus(m_userSelect.get());
        return;
    }
    if (m_core.launcher().suspendedTitleId() != 0) {
        showSuspendedCloseDialog(
            [this, id]() {
                const int i = m_catalog.indexOf(id);
                if (i < 0) return;
                m_selected = i;
                launchTitle(m_catalog.at(i));
            },
            card.app.title);
        return;
    }
    if (!card.vita.installed)
        askVitaInstall(card);
    else
        openVista(id, card.vita.titleId, false);
}

void CardsHomeActivity::askVitaInstall(const CardEntry& card) {
    if (!m_userSelect)
        return;
    auto& t = nxui::I18n::instance();
    const vita::Game g = card.vita;
    const std::uint64_t id = card.app.titleId, room = freeOnCard();
    std::string body = card.app.title;
    // What would make it fail, said before and not after.
    const bool noRoom = g.bytes > 0 && room > 0 && room < g.bytes + g.bytes / 10;
    if (!g.licence)
        body += "\n\n" + t.tr("cards.vita_no_licence", "Its licence (work.bin) is missing: without it, the game cannot be installed. Copy it next to the .pkg file.");
    else if (noRoom)
        body += "\n\n" + t.tr("cards.vita_no_room", "Not enough space on the micro SD card.") + "\n" + vita::sizeText(room) + " / " + vita::sizeText(g.bytes);
    else
        body += "\n\n" + t.tr("cards.vita_install_how", "Vista opens on its list. Select the game and Install. When it ends, return to HOME: this icon will start the game.");
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({t.tr("button.cancel", "Cancel"), []() {}, true});
    buttons.push_back({t.tr("cards.vita_open", "Open Vista"), [this, id]() { openVista(id, {}, true); }, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("cards.vita_install_title", "Install with Vista"), body, std::move(buttons), g.licence && !noRoom ? 1 : 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::openVista(std::uint64_t cardId, const std::string& game, bool library) {
    const std::uint64_t icon = m_catalog.vistaIcon();
    const auto& all = m_catalog.all();
    const auto at = std::find_if(all.begin(), all.end(), [icon](const AppEntry& a) { return icon != 0 && a.titleId == icon; });
    if (at == all.end()) {
        if (const int i = m_catalog.indexOf(cardId); i >= 0)
            launchVita(m_catalog.at(i)); // says why
        return;
    }
    if (m_core.launcher().suspendedTitleId() != 0) {
        showSuspendedCloseDialog([this, cardId, game, library]() { openVista(cardId, game, library); }, "Vista");
        return;
    }
    if (!vita::aim(icon, game, library)) {
        showToast(nxui::I18n::instance().tr("launcher.launch_failed_title", "Could not open the software"));
        return;
    }
    switchu::commitSdCard("vista");
    DebugLog::log("[vita] Vista %016llX on '%s' library=%d", static_cast<unsigned long long>(icon), game.c_str(), library ? 1 : 0);
    m_vitaCard = cardId;
    launchEntry(AppEntry(*at));
}

void CardsHomeActivity::restoreVista() {
    const std::uint64_t icon = m_catalog.vistaIcon();
    m_vitaCard = 0;
    if (icon == 0 || vita::aimedAt().empty())
        return;
    const bool ok = vita::aim(icon, {});
    switchu::commitSdCard("vista");
    DebugLog::log("[vita] Vista opens its own menu again: %d", ok ? 1 : 0);
}

// Installed, and its package is still there: only now it can go.
void CardsHomeActivity::askVitaLeftover(std::uint64_t cardId) {
    const int i = m_catalog.indexOf(cardId);
    if (i < 0 || !m_userSelect || !m_catalog.at(i).isVita)
        return;
    const vita::Game g = m_catalog.at(i).vita;
    if (!g.installed || g.file.empty())
        return;
    auto& t = nxui::I18n::instance();
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(t.tr("cards.vita_leftover_title", "Delete the original file?"),
                       std::filesystem::path(g.file).filename().string() + (g.bytes > 0 ? "  \u00B7  " + vita::sizeText(g.bytes) : std::string()) +
                           "\n\n" + t.tr("cards.vita_leftover_body", "The game stays installed in Vista. The file cannot be recovered."),
                       {{t.tr("button.cancel", "Cancel"), []() {}, true},
                        {t.tr("button.delete", "Delete"), [this, g]() {
                             std::error_code ec, still;
                             // Looked at again: the game has to be whole at this moment.
                             const bool there = std::filesystem::exists(std::string(vita::kRoot) + "/vita/ux0/app/" + g.titleId + "/eboot.bin", still);
                             bool ok = false;
                             if (there)
                                 ok = std::filesystem::is_directory(g.file, still) ? switchu::removeRecursive(g.file) : std::filesystem::remove(g.file, ec) && !ec;
                             switchu::commitSdCard("vita package");
                             auto& tt = nxui::I18n::instance();
                             DebugLog::log("[vita] package of %s deleted: %d", g.titleId.c_str(), ok ? 1 : 0);
                             if (!ok) {
                                 showToast(tt.tr("cards.vita_leftover_failed", "The file could not be deleted"));
                                 return;
                             }
                             m_catalog.forgetVitaFile(g.file);
                             m_catalog.rebuild(m_core.config());
                             showToast(tt.tr("cards.hb_deleted", "Deleted") + ": " + std::filesystem::path(g.file).filename().string());
                         }, true}},
                       0, {});
    focusManager().setFocus(m_userSelect.get());
}
#endif

} // namespace cards
