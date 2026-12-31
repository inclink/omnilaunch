// CardsHomeActivity, the + menu of a card: what is in it. How it looks and
// moves: CardsCardMenuView.cpp.

#include "cards/CardsHomeActivity.hpp"
#include "localsend/LocalSendServer.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "widgets/OverlayDialog.hpp"
#ifdef SWITCHU_MENU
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

// ── Card options (HomeNX build 185 parity modal, C-UI-3) ───────────────────
void CardsHomeActivity::reopenCardOptions() {
    const CardOptReturn r = m_cardOptReturn;
    m_cardOptReturn.valid = false;
    if (!r.valid || m_selected < 0 || m_selected >= m_catalog.count() || m_catalog.at(m_selected).app.titleId != r.id)
        return;
    openCardOptions();
    showCardOptTab(r.tab, r.sel, 0);
}

void CardsHomeActivity::closeCardOptions() {
    m_cardOptOpen = false;
    m_waitRelease = true;
    if (!m_cardOptSwitching)
        m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::openCardOptions() {
    if (m_selected < 0 || m_selected >= m_catalog.count())
        return;
#ifdef SWITCHU_MENU
    if (m_catalog.incoming() != 0 && m_catalog.at(m_selected).app.titleId == m_catalog.incoming()) {
        // It is not a game of this console yet: only stopping it.
        if (transferActive() && m_userSelect) {
            auto& t = nxui::I18n::instance();
            m_audio.playSfx(Sfx::ModalShow);
            m_userSelect->show(m_transfer.name, t.tr("cards.receive_receiving", "Receiving from") + " " + m_transfer.with,
                               {{t.tr("cards.receive_go_on", "Continue"), []() {}, true},
                                {t.tr("cards.send_stop_any", "Stop the transfer"), [this]() { cancelTransfer(); }, true}}, 0, {});
            focusManager().setFocus(m_userSelect.get());
        }
        return;
    }
#endif
    auto& i18n = nxui::I18n::instance();
    const CardEntry& card = m_catalog.at(m_selected);
    const std::uint64_t titleId = card.app.titleId;
    const std::string title = card.app.steamGridDbTitle(m_core.config().steamGridDbLanguage);
    const std::string path = card.homebrewPath;
    m_cardOptIndex = m_selected;
    m_cardOptTitleId = titleId;
    m_cardOptTitle = title;
    m_cardOptVersion = card.version;
    m_cardOptAuthor = card.author;
    m_cardOptIsHomebrew = card.isHomebrew;
    m_cardOptSystem = card.system;
    m_cardOptItems.clear();

    m_optGroup = 0;
    auto add = [this](std::string label, const char* icon, std::function<void()> fn, bool danger = false, bool primary = false) {
        CardOptionItem item;
        item.label = std::move(label);
        item.icon = icon;
        item.run = std::move(fn);
        item.danger = danger;
        item.primary = primary;
        item.group = m_optGroup;
        m_cardOptItems.push_back(std::move(item));
    };

#ifdef SWITCHU_MENU
    const bool suspended = isRunningCard(titleId);
#else
    const bool suspended = false;
#endif

    // Primary: Play / Resume / Open
    const std::string playLabel = suspended ? i18n.tr("cards.resume", "Resume")
                                : ((card.isHomebrew || card.system) ? i18n.tr("cards.open", "Open")
                                                                     : i18n.tr("cards.play", "Play"));
    add(playLabel, "play", [this]() {
        closeCardOptions();
        activateSelected();
    }, false, true);
#ifdef SWITCHU_MENU
    if (suspended && !card.system) {
        m_cardOptItems.back().half = true;
        add(i18n.tr("cards.close_software", "Close software"), "power", [this]() {
            closeCardOptions();
            m_closeConfirmQueued = true;
        }, true);
        m_cardOptItems.back().half = true;
    }
#endif

    // Four tabs (2.2): what is done with it (group 0, then 3, and Delete, 9),
    // its place (1), its pictures (2) and what is known about it (none).
    if (card.system) {
        m_optGroup = 1;
        add(i18n.tr("cards.opt_move", "Move"), "arrows", [this]() {
            closeCardOptions();
            startMove();
        });
        m_cardOptItems.back().about = i18n.tr("cards.opt_move_desc", "Changes its place in the row");
        add(i18n.tr("dialog.details_rename", "Rename"), "tag", [this]() {
            closeCardOptions();
            renameSelected();
        });
        m_cardOptItems.back().about = i18n.tr("cards.opt_rename_desc", "Changes the name that is shown");
        if (titleId != pages::libraryId())
            addDockOption();
        m_optGroup = 3;
        if (titleId == pages::systemId(pages::SystemTile::Receive))
            addReceiveOptions(m_cardOptItems);
        m_optGroup = 2;
        // Your own picture as this tile's icon (OmniLaunch-Mod), like a game.
        if (titleId != pages::libraryId()) {
            add(i18n.tr("cards.art_kind_icon", "Icon"), "copy", [this, titleId]() {
                closeCardOptions();
                openLocalImagePicker(titleId, SteamGridDbManager::ArtworkKind::Icon);
            });
            m_cardOptItems.back().picture = 1;
        }
        // A picture of your own as this tile's background (OmniLaunch-Mod).
        add(i18n.tr("cards.art_kind_hero", "Background"), "sun", [this, titleId]() {
            closeCardOptions();
            openLocalImagePicker(titleId, SteamGridDbManager::ArtworkKind::Hero);
        });
        m_cardOptItems.back().picture = 3;
        finishCardOptions();
        return;
    }

    // Update (homebrew with known update)
    if (card.isHomebrew && homebrewHasUpdate(path, card.version)) {
        add(i18n.tr("cards.hb_update_one", "Update"), "restart", [this, path]() {
            closeCardOptions();
            installHomebrewUpdates({path});
        });
    }

#ifdef SWITCHU_MENU
    // Game card: install it on the console (OmniLaunch-Mod), or stop that.
    // From a USB drive (USB Loader NX) the same, from the drive.
    const bool fromUsb = card.app.usbLoader && !card.app.isGameCard();
    const UsbDrive drive = usbDrive();
    const bool toUsb = drive.count > 0 && !suspended && !fromUsb && !card.app.isUsbGame() && !card.app.isGameCard() &&
                       !card.isHomebrew && !card.isRom && !card.needsDownload && (titleId >> 56) == 0x01;
    const bool copying = cartInstallActive() && m_cartInstall.id == titleId;
    if ((card.app.isGameCardInserted() || (fromUsb && !suspended) || (copying && m_cartInstall.doing != "moving")) && !card.isRom) {
        if (copying) {
            add(m_cartInstall.fromCard() ? i18n.tr("cards.install_cancel", "Stop installing")
                                            : i18n.tr("cards.usb_move_cancel", "Stop copy"), "power", [this]() {
                closeCardOptions();
                cancelCartInstall();
            }, true);
        } else {
            add(fromUsb ? i18n.tr("cards.usb_copy_opt", "Copy to the console")
                        : i18n.tr("cards.install_opt", "Install"), "download", [this, titleId, fromUsb]() {
                m_cardOptReturn.valid = false;
                closeCardOptions();
                const int at = m_catalog.indexOf(titleId);
                askCartInstall(titleId, at >= 0 ? m_catalog.at(at).app.title : std::string(), fromUsb);
            });
        }
    }
#endif

#ifdef SWITCHU_MENU
    if (!suspended && !onlineCore(card).empty()) {
        add(i18n.tr("cards.online_title", "Play with friends"), "friends", [this, titleId]() { openOnlinePlay(titleId); });
        m_cardOptItems.back().opens = true;
    }
    // To the owner's other console (Ronda 84), or stop that.
    if (transferActive() && m_transfer.title == titleId) {
        add(i18n.tr("cards.send_stop", "Stop sending"), "power", [this]() {
            m_cardOptReturn.valid = false;
            closeCardOptions();
            cancelTransfer();
        }, true);
    } else if (canOfferSend(card)) {
        add(i18n.tr("cards.send_go", "Send"), "send", [this, titleId]() {
            m_cardOptReturn.valid = false;
            closeCardOptions();
            askSendToOther(titleId);
        });
        m_cardOptItems.back().half = true;
        add(i18n.tr("cards.pick_opt", "Send several"), "copy", [this, titleId]() {
            m_cardOptReturn.valid = false;
            closeCardOptions();
            startPick(titleId);
        });
        m_cardOptItems.back().half = true;
    }
#endif

#ifdef SWITCHU_MENU
    if (toUsb && !copying) {
        add(i18n.tr("cards.usb_move_opt", "Move to the external storage"), "usb", [this, titleId, title = card.app.title]() {
            m_cardOptReturn.valid = false;
            closeCardOptions();
            askMoveToUsb(titleId, title);
        });
    }
    if (fromUsb && !suspended && drive.count > 0) {
        add(i18n.tr("cards.usb_eject", "Eject external storage"), "usb", [this]() {
            m_cardOptReturn.valid = false;
            closeCardOptions();
            ejectUsb();
        });
    }
#endif

#ifdef SWITCHU_MENU
    if (canTweak(card)) {
        add(i18n.tr("cards.tweaks", "Graphics tweaks"), "monitor", [this, titleId]() {
            closeCardOptions();
            openTweaks(titleId);
        });
        m_cardOptItems.back().about = i18n.tr("cards.tweaks_desc", "FPS, resolution and graphics");
        m_cardOptItems.back().opens = true;
        add(i18n.tr("cards.mods", "Mods"), "puzzle", [this, titleId, names = std::vector<std::string>{card.app.title, card.app.englishTitle}]() {
            closeCardOptions();
            openMods(titleId, names);
        });
        m_cardOptItems.back().about = i18n.tr("cards.mods_desc", "Turn them on and off");
        m_cardOptItems.back().opens = true;
    }
    if (card.isVita && !suspended) {
        add(i18n.tr("cards.vita_open", "Open Vista"), "pad", [this, titleId]() {
            m_cardOptReturn.valid = false;
            closeCardOptions();
            openVista(titleId, {}, false);
        });
        if (card.vita.installed && !card.vita.file.empty())
            add(i18n.tr("cards.vita_leftover", "Delete the original file"), "trash", [this, titleId]() {
                closeCardOptions();
                askVitaLeftover(titleId);
            });
    }
#endif
    m_optGroup = 1;
    add(i18n.tr("cards.opt_move", "Move"), "arrows", [this]() {
        closeCardOptions();
        startMove();
    });
    m_cardOptItems.back().about = i18n.tr("cards.opt_move_desc", "Changes its place in the row");
    if (!card.isRom && !card.isVita && !card.needsDownload) {
        add(i18n.tr("cards.opt_move_tab", "Move to tab"), "dots", [this, titleId]() {
            closeCardOptions();
            openMoveToTabSheet(titleId);
        });
        m_cardOptItems.back().about = i18n.tr("cards.opt_move_tab_desc", "Takes it to another tab of the HOME");
        m_cardOptItems.back().opens = true;
    }
    add(i18n.tr("dialog.details_rename", "Rename"), "tag", [this]() {
        closeCardOptions();
        renameSelected();
    });
    m_cardOptItems.back().about = i18n.tr("cards.opt_rename_desc", "Changes the name that is shown");
    addDockOption();

    // Pictures: the same list for every game, whatever its tab
    // (OmniLaunch-Mod). Only where they come from changes (artOnline).
    m_optGroup = 2;
    using Art = SteamGridDbManager::ArtworkKind;
    auto picture = [&](const char* key, const char* fallback, const char* icon, Art kind) {
        add(i18n.tr(key, fallback), icon, [this, titleId, kind]() {
            closeCardOptions();
            openArtKindSheet(titleId, kind);
        });
        m_cardOptItems.back().picture = kind == Art::Icon ? 1 : kind == Art::Cover ? 2 : kind == Art::Hero ? 3 : 4;
    };
    picture("cards.art_kind_icon", "Icon", "copy", Art::Icon);
    picture("cards.art_kind_cover", "Cover", "copy", Art::Cover);
    picture("cards.art_kind_hero", "Background", "sun", Art::Hero);
    picture("cards.art_kind_logo_short", "Logo", "tag", Art::Logo);
    if (artOnline(card))
        add(i18n.tr("cards.opt_new_pictures", "Download new pictures"), "restart", [this, titleId, title]() {
            closeCardOptions();
            downloadSingleTitleArt(titleId, title);
        });
    add(i18n.tr("cards.bg_adjust", "Adjust background"), "arrows", [this, titleId]() {
        m_cardOptReturn.valid = false;
        closeCardOptions();
        startFraming(titleId);
    });
    add(i18n.tr("cards.art_shown", "What is shown"), "grid", [this, titleId]() {
        closeCardOptions();
        openArtSheet(titleId);
    });
    m_cardOptItems.back().opens = true;

    m_optGroup = 3;
    if (card.isHomebrew && m_core.config().closeHomebrewOnHome && !path.empty()) {
        // OmniLaunch-Mod: this homebrew stays open behind HOME (a player, a
        // download...) or closes like the rest.
        const bool keep = homebrewStaysOpen(path); // its own choice, else its tab
        add(i18n.tr("cards.hb_keep_open", "On HOME") + ": " +
                (keep ? i18n.tr("cards.hb_keep", "keep open") : i18n.tr("cards.hb_close", "close")),
            "windows", [this, path, keep]() {
                auto& rules = m_core.config().homebrewOpenRules;
                rules.erase(std::remove_if(rules.begin(), rules.end(),
                                           [&path](const std::string& r) { return r.size() > 1 && r.substr(1) == path; }),
                            rules.end());
                rules.push_back((keep ? "-" : "+") + path);
                m_audio.playSfx(keep ? Sfx::ToggleOff : Sfx::ThemeToggle);
                saveConfig("homebrew open rule");
            });
        m_cardOptItems.back().stays = true;
    }

    // Delete
    m_optGroup = 9;
#ifdef SWITCHU_MENU
    if (card.isHomebrew) {
        if (!suspended) {
            add(i18n.tr("cards.hb_delete", "Delete"), "trash", [this, path, title, titleId]() {
                closeCardOptions();
                if (!m_userSelect) return;
                auto& t = nxui::I18n::instance();
                m_audio.playSfx(Sfx::ModalShow);
                m_userSelect->show(
                    t.tr("cards.hb_delete_title", "Delete homebrew?"),
                    title,
                    {{t.tr("button.cancel", "Cancel"), []() {}, true},
                     {t.tr("cards.hb_delete_confirm", "Delete"), [this, path, title, titleId]() {
                          if (m_hbFuture.valid() &&
                              m_hbFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                              showToast(nxui::I18n::instance().tr("cards.hb_delete_busy",
                                                                  "A homebrew update is in progress"));
                              return;
                          }
                          std::error_code ec;
                          std::filesystem::path p(path);
                          std::string parent = p.parent_path().string();
                          std::string grandparent = p.parent_path().parent_path().string();
                          bool ok = false;
                          if (grandparent == "sdmc:/switch" && !switchu::titles::isProtectedSwitchDir(p.parent_path().filename().string())) {
                              ok = switchu::removeRecursive(parent);
                          } else {
                              ok = std::filesystem::remove(path, ec) && !ec;
                          }
                          switchu::commitSdCard("cards homebrew delete");
                          DebugLog::log("[cards] homebrew delete %s: %s", path.c_str(), ok ? "ok" : "failed");
                          auto& tt = nxui::I18n::instance();
                          if (!ok) {
                              showToast(tt.tr("cards.hb_delete_failed", "The homebrew could not be deleted"));
                              return;
                          }
                          pages::forgetDock(m_core.config().cards, titleId);
                          m_catalog.setPage(m_page, m_core.config());
                          m_selected = std::clamp(m_selected, 0, std::max(0, m_catalog.count() - 1));
                          m_scroll = static_cast<float>(m_selected);
                          showToast(tt.tr("cards.hb_deleted", "Deleted") + ": " + title);
                     }, true}},
                    0, {});
                focusManager().setFocus(m_userSelect.get());
            }, true);
        }
    } else {
        // Game cards too (OmniLaunch-Mod): removes its icon, updates and DLC
        // from the console; the cartridge itself is not touched. A PS Vita game
        // is deleted in Vista, which knows its updates and its saves.
        if (!suspended && !card.isVita) {
            add(i18n.tr("game.delete_software", "Delete"), "trash", [this, titleId]() {
                closeCardOptions();
                m_deleteConfirmId = titleId;
            }, true);
        }
    }
#endif

    finishCardOptions();
}

// Receive on / off (OmniLaunch-Mod): the tile and its menu. On, the
// console listens for LocalSend in the background; the island and the HOME
// button light show it, and a request asks wherever you are.
void CardsHomeActivity::toggleReceive() {
    auto& cfg = m_core.config();
    auto& t = nxui::I18n::instance();
    cfg.receiveInBackground = !cfg.receiveInBackground;
    cfg.receiveBgUntil = cfg.receiveInBackground && cfg.receiveBgMinutes > 0
        ? static_cast<std::int64_t>(std::time(nullptr)) + cfg.receiveBgMinutes * 60 : 0;
    saveConfig("cards receive");
    if (cfg.receiveInBackground) {
        startBackgroundReceive();
        if (!m_receiver || !m_receiver->running()) {
            // It has no screen to say why: here, and it stays off.
            const bool noWifi = m_receiver && m_receiver->snapshot().error == "wifi";
            cfg.receiveInBackground = false;
            cfg.receiveBgUntil = 0;
            saveConfig("cards receive failed");
            m_audio.playSfx(Sfx::ToggleOff);
            showToast(noWifi ? t.tr("cards.receive_no_wifi", "Connect to Wi-Fi to receive files")
                             : t.tr("cards.receive_failed", "Receive could not be turned on"), "download");
            return;
        }
        m_audio.playSfx(Sfx::ThemeToggle);
        showToast(t.tr("cards.receive_on", "Receive is on"), "download");
    } else {
        if (m_receiver) {
            m_receiver->reject();
            m_receiver->stop();
        }
        m_status.receiveProgress = -1.f;
        m_audio.playSfx(Sfx::ToggleOff);
        showToast(t.tr("cards.receive_off", "Receive off"), "download");
    }
}

// Receive files options (OmniLaunch-Mod), added to its tile's menu.
void CardsHomeActivity::addReceiveOptions(std::vector<CardOptionItem>& items) {
    auto& i18n = nxui::I18n::instance();
    auto& c = m_core.config();
    auto add = [&items](std::string label, const char* icon, std::function<void()> fn) {
        CardOptionItem item;
        item.label = std::move(label);
        item.icon = icon;
        item.run = std::move(fn);
        item.stays = true;
        item.group = 3;
        items.push_back(std::move(item));
    };
    // Receive (OmniLaunch-Mod): on or off; while on, the console shows up
    // in LocalSend and files arrive whatever is on screen.
    add(i18n.tr("cards.receive_title", "Receive") + ": " +
            (c.receiveInBackground ? i18n.tr("cards.on", "On") : i18n.tr("cards.off", "Off")),
        "download", [this]() { toggleReceive(); });
    // And how long it stays on: always, or 5 / 15 / 30 minutes.
    add(i18n.tr("cards.receive_for", "Stays on") + ": " +
            (c.receiveBgMinutes <= 0 ? i18n.tr("cards.receive_always", "Always")
                                     : std::to_string(c.receiveBgMinutes) + " min"),
        "moon", [this]() {
            auto& cfg = m_core.config();
            static const int kSteps[] = {0, 5, 15, 30}; // 0 always
            int cur = 0;
            for (int i = 0; i < 4; ++i) if (cfg.receiveBgMinutes == kSteps[i]) cur = i;
            cfg.receiveBgMinutes = kSteps[(cur + 1) % 4];
            if (cfg.receiveInBackground)
                cfg.receiveBgUntil = cfg.receiveBgMinutes > 0
                    ? static_cast<std::int64_t>(std::time(nullptr)) + cfg.receiveBgMinutes * 60 : 0;
            m_audio.playSfx(Sfx::Navigate);
            saveConfig("cards receive time");
        });
    // Send captures to a phone or a computer (OmniLaunch-Mod).
    add(i18n.tr("cards.share_title", "Send captures"), "copy", [this]() { openShare(); });
    items.back().stays = false;
    add(i18n.tr("cards.receive_led", "HOME button light") + ": " +
            (c.receiveLed ? i18n.tr("cards.on", "On") : i18n.tr("cards.off", "Off")),
        "sun", [this]() {
            auto& cfg = m_core.config();
            cfg.receiveLed = !cfg.receiveLed;
            m_audio.playSfx(cfg.receiveLed ? Sfx::ThemeToggle : Sfx::ToggleOff);
            saveConfig("cards receive led");
        });
    add(i18n.tr("cards.receive_auto", "Accept automatically") + ": " +
            (c.receiveAutoAccept ? i18n.tr("cards.on", "On") : i18n.tr("cards.off", "Off")),
        "copy", [this]() {
            auto& cfg = m_core.config();
            cfg.receiveAutoAccept = !cfg.receiveAutoAccept;
            m_audio.playSfx(cfg.receiveAutoAccept ? Sfx::ThemeToggle : Sfx::ToggleOff);
            saveConfig("cards receive auto");
        });
}

} // namespace cards
