// OmniLaunch-Mod: install the game in the card slot on the console, in the
// background. The daemon does the copy (cart_install.cpp there); this side
// asks for it, shows the progress (a bar under the card, an island at the
// top) and tells how it ended.

#include "cards/CardsHomeActivity.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>
#ifdef SWITCHU_MENU
#include <switch.h>
#endif

namespace cards {

namespace {
constexpr const char* kDir = "sdmc:/config/OmniLaunch/cart_install";
constexpr const char* kRequest = "sdmc:/config/OmniLaunch/cart_install/request.txt";
constexpr const char* kCancel = "sdmc:/config/OmniLaunch/cart_install/cancel";
constexpr const char* kProgress = "sdmc:/config/OmniLaunch/cart_install/progress.txt";

std::string gigabytes(long long bytes) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    return buf;
}
} // namespace

void CardsHomeActivity::askCartInstall(std::uint64_t titleId, const std::string& title) {
    auto& i18n = nxui::I18n::instance();
    if (cartInstallActive()) {
        showToast(i18n.tr("cards.install_busy", "A game is already being installed"));
        return;
    }
    if (!m_userSelect)
        return;
    std::string sd = i18n.tr("cards.install_sd", "micro SD card");
    std::string nand = i18n.tr("cards.install_nand", "System memory");
#ifdef SWITCHU_MENU
    s64 freeSd = 0, freeNand = 0;
    if (R_SUCCEEDED(nsGetFreeSpaceSize(NcmStorageId_SdCard, &freeSd)))
        sd += " (" + gigabytes(freeSd) + " " + i18n.tr("cards.install_free", "free") + ")";
    if (R_SUCCEEDED(nsGetFreeSpaceSize(NcmStorageId_BuiltInUser, &freeNand)))
        nand += " (" + gigabytes(freeNand) + " " + i18n.tr("cards.install_free", "free") + ")";
#endif
    const std::string body =
        title + "\n\n" +
        i18n.tr("cards.install_body",
                "Where should it go? It is copied in the background: you can keep using the console. "
                "Leave the game card in until it ends.") +
        "\n\n" +
        i18n.tr("cards.install_note", "This copy is only for this console: do not share it or use it online.");
    std::vector<OverlayDialog::ButtonDef> buttons;
    buttons.push_back({sd, [this, titleId, title]() { startCartInstall(titleId, title, 5); }, true});
    buttons.push_back({nand, [this, titleId, title]() { startCartInstall(titleId, title, 4); }, true});
    buttons.push_back({i18n.tr("button.cancel", "Cancel"), []() {}, true});
    m_audio.playSfx(Sfx::ModalShow);
    m_userSelect->show(i18n.tr("cards.install_title", "Install on the console"), body, std::move(buttons), 0, {});
    focusManager().setFocus(m_userSelect.get());
}

void CardsHomeActivity::startCartInstall(std::uint64_t titleId, const std::string& title, int storage) {
    std::error_code ec;
    std::filesystem::create_directories(kDir, ec);
    std::filesystem::remove(kCancel, ec);
    std::filesystem::remove(kProgress, ec);
    FILE* f = std::fopen(kRequest, "w");
    if (!f) {
        showToast(nxui::I18n::instance().tr("cards.install_failed", "The game could not be installed"));
        return;
    }
    std::fprintf(f, "%016llx %d\n", static_cast<unsigned long long>(titleId), storage);
    std::fclose(f);
    DebugLog::log("[cart-install] asked %016llX storage %d", static_cast<unsigned long long>(titleId), storage);
    m_cartInstall = {};
    m_cartInstall.id = titleId;
    m_cartInstall.title = title;
    m_cartInstall.pending = true;
    m_cartInstall.pendingSince = m_time;
    m_audio.playSfx(Sfx::ConfirmPositive);
    showToast(nxui::I18n::instance().tr("cards.install_started", "Installing from the game card..."));
}

void CardsHomeActivity::cancelCartInstall() {
    if (FILE* f = std::fopen(kCancel, "w"))
        std::fclose(f);
    std::error_code ec;
    std::filesystem::remove(kRequest, ec); // not picked up yet: nothing to stop
    m_audio.playSfx(Sfx::ToggleOff);
}

void CardsHomeActivity::pollCartInstall() {
    // Twice a second while a copy runs; at start, once, to pick one up that
    // was already running when the menu opened.
    const bool watching = cartInstallActive() || m_cartInstall.polledAt < 0.f;
    if (!watching || m_time - m_cartInstall.polledAt < 0.5f) {
        m_status.installProgress = cartInstallActive() ? cartInstallFraction() : -1.f;
        return;
    }
    const bool first = m_cartInstall.polledAt < 0.f;
    m_cartInstall.polledAt = m_time;
    FILE* f = std::fopen(kProgress, "r");
    if (f) {
        unsigned long long id = 0;
        long long done = 0, total = 0;
        int state = 0;
        char reason[32] = {};
        const int n = std::fscanf(f, "%llx %lld %lld %d %31s", &id, &done, &total, &state, reason);
        std::fclose(f);
        if (n >= 4 && (id == m_cartInstall.id || first || m_cartInstall.id == 0)) {
            const bool wasActive = m_cartInstall.state == 1 || m_cartInstall.pending;
            m_cartInstall.id = id;
            m_cartInstall.done = done;
            m_cartInstall.total = total;
            m_cartInstall.state = state;
            m_cartInstall.pending = false;
            if (m_cartInstall.title.empty()) {
                const int at = m_catalog.indexOf(id);
                if (at >= 0) m_cartInstall.title = m_catalog.at(at).app.title;
            }
            if (state != 1) {
                auto& i18n = nxui::I18n::instance();
                std::error_code ec;
                std::filesystem::remove(kProgress, ec);
                if (wasActive || !first) {
                    const std::string r = reason;
                    if (state == 2) {
                        m_audio.playSfx(Sfx::ConfirmPositive);
                        showToast(i18n.tr("cards.install_done", "Installed") + ": " + m_cartInstall.title);
                        m_refreshQueued = true;
                        m_refreshDelayFrames = 3;
                    } else if (state == 4) {
                        showToast(i18n.tr("cards.install_cancelled", "Install cancelled"));
                    } else {
                        const std::string why =
                            r == "space" ? i18n.tr("cards.install_no_space", "There is not enough free space")
                          : r == "card" ? i18n.tr("cards.install_card_out", "The game card could not be read. Leave it in until it ends.")
                                        : i18n.tr("cards.install_failed", "The game could not be installed");
                        showToast(why);
                    }
                }
                m_cartInstall.state = 0;
                m_cartInstall.id = 0;
                m_cartInstall.title.clear();
            }
        }
    } else if (m_cartInstall.pending && m_time - m_cartInstall.pendingSince > 20.f) {
        // The daemon never answered (an old one still installed?).
        m_cartInstall.pending = false;
        std::error_code ec;
        std::filesystem::remove(kRequest, ec);
        showToast(nxui::I18n::instance().tr("cards.install_no_daemon",
                                            "The install did not start. Restart the console and try again."));
    }
    m_status.installProgress = cartInstallActive() ? cartInstallFraction() : -1.f;
    m_status.installLabel = nxui::I18n::instance().tr("cards.installing", "Installing");
}

} // namespace cards
