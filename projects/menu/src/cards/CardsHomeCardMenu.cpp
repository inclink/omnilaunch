// CardsHomeActivity, the + menu of a card.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsSolid.hpp"
#include "cards/CardsMotion.hpp"
#include "localsend/LocalSendServer.hpp"
#include "cards/CardsPages.hpp"
#include "core/DebugLog.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/PlayTime.hpp"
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
namespace {
const nxui::Rect kOptCard{200.f, 84.f, 880.f, 552.f}; // a little narrower (OmniLaunch-Mod)

} // namespace

void CardsHomeActivity::reopenCardOptions() {
    const CardOptReturn r = m_cardOptReturn;
    m_cardOptReturn.valid = false;
    if (!r.valid || m_selected < 0 || m_selected >= m_catalog.count() || m_catalog.at(m_selected).app.titleId != r.id)
        return;
    openCardOptions(r.full);
    m_cardOptFromQuick = r.fromQuick;
    m_cardOptSel = std::clamp(r.sel, 0, std::max(0, static_cast<int>(m_cardOptItems.size()) - 1));
}

void CardsHomeActivity::closeCardOptions() {
    m_cardOptOpen = false;
    m_waitRelease = true;
    if (!m_cardOptSwitching)
        m_audio.playSfx(Sfx::ModalHide);
}

void CardsHomeActivity::openHomebrewOptions() {
    openCardOptions();
}

void CardsHomeActivity::openCardOptions(bool full) {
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
    m_cardOptFull = full;
    m_cardOptFromQuick = false;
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

    // HomeNX: each kind of card has its own menu. An applet (Nintendo page
    // tile) only moves, renames and goes on the panel button.
    auto panelPin = [&]() {
        const auto& pins = m_core.config().cards.panelPins;
        const bool isPinned = std::find(pins.begin(), pins.end(), titleId) != pins.end();
        const int idx = m_selected;
        add(isPinned ? i18n.tr("cards.panel_unpin2", "Remove from the shortcuts")
                     : i18n.tr("cards.panel_pin2", "Add next to Play"), "copy", [this, idx]() {
            closeCardOptions();
            if (idx >= 0 && idx < m_catalog.count())
                togglePin(m_catalog.at(idx));
        });
    };
    if (card.system) {
        m_optGroup = 1;
        add(i18n.tr("cards.opt_move", "Move"), "arrows", [this]() {
            closeCardOptions();
            startMove();
        });
        add(i18n.tr("dialog.details_rename", "Rename"), "tag", [this]() {
            closeCardOptions();
            renameSelected();
        });
        (void)panelPin; // shortcuts next to Play are gone (OmniLaunch-Mod)
        m_optGroup = 3;
        if (titleId == pages::systemId(pages::SystemTile::Receive))
            addReceiveOptions(m_cardOptItems);
        m_optGroup = 2;
        // Your own picture as this tile's icon (OmniLaunch-Mod), like a game.
        if (titleId != pages::libraryId())
            add(i18n.tr("cards.icon_from_sd", "Icon from the SD card"), "copy", [this, titleId]() {
                closeCardOptions();
                openLocalImagePicker(titleId, SteamGridDbManager::ArtworkKind::Icon);
            });
        // A picture of your own as this tile's background (OmniLaunch-Mod).
        add(i18n.tr("cards.bg_from_sd", "Background from the SD card"), "sun", [this, titleId]() {
            closeCardOptions();
            openLocalImagePicker(titleId, SteamGridDbManager::ArtworkKind::Hero);
        });
        finishCardOptions(full, playLabel);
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
    if (suspended) {
        add(i18n.tr("cards.close_software", "Close software"), "power", [this]() {
            closeCardOptions();
            m_closeConfirmQueued = true;
        }, true);
    }
#endif

#ifdef SWITCHU_MENU
    // Game card: install it on the console (OmniLaunch-Mod), or stop that.
    // From a USB drive (USB Loader NX) the same, from the drive.
    const bool fromUsb = card.app.usbLoader && !card.app.isGameCard();
    const UsbDrive drive = usbDrive();
    const bool toUsb = drive.count > 0 && !suspended && !fromUsb && !card.app.isUsbGame() && !card.app.isGameCard() &&
                       !card.isHomebrew && !card.isRom && !card.needsDownload && (titleId >> 56) == 0x01;
    const bool copying = cartInstallActive() && m_cartInstall.id == titleId;
    if (toUsb && !copying) {
        add(i18n.tr("cards.usb_move_opt", "Move to the external storage"), "usb", [this, titleId, title = card.app.title]() {
            m_cardOptReturn.valid = false;
            closeCardOptions();
            askMoveToUsb(titleId, title);
        });
        m_cardOptItems.back().essential = true;
    }
    if (fromUsb && !suspended && drive.count > 0) {
        add(i18n.tr("cards.usb_eject", "Eject external storage"), "usb", [this]() {
            m_cardOptReturn.valid = false;
            closeCardOptions();
            ejectUsb();
        });
        m_cardOptItems.back().essential = true;
    }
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
        m_cardOptItems.back().essential = true;
    }
#endif

#ifdef SWITCHU_MENU
    // To the owner's other console (Ronda 84), or stop that.
    if (transferActive() && m_transfer.title == titleId) {
        add(i18n.tr("cards.send_stop", "Stop sending"), "power", [this]() {
            m_cardOptReturn.valid = false;
            closeCardOptions();
            cancelTransfer();
        }, true);
        m_cardOptItems.back().essential = true;
    } else if (canOfferSend(card)) {
        add(i18n.tr("cards.send_opt", "Send to another Switch"), "wifi", [this, titleId]() {
            m_cardOptReturn.valid = false;
            closeCardOptions();
            askSendToOther(titleId);
        });
        m_cardOptItems.back().essential = true;
        add(i18n.tr("cards.pick_opt", "Send several"), "copy", [this, titleId]() {
            m_cardOptReturn.valid = false;
            closeCardOptions();
            startPick(titleId);
        });
        m_cardOptItems.back().essential = true;
    }
#endif

    // HomeNX order. Homebrew: Move, Rename, Panel button, Move to Games,
    // Move to Media, New pictures, Card image, Background image, Show as
    // card image, Delete. Games: Move, Rename, Move to Games/Homebrew (or
    // Media), New pictures, Card image, Title image, Background, Achievements.
    // HomeNX order, grouped (OmniLaunch-Mod): organise, then pictures, then
    // the rest, Delete last.
    m_optGroup = 1;
    add(i18n.tr("cards.opt_move", "Move"), "arrows", [this]() {
        closeCardOptions();
        startMove();
    });
    if (!card.isRom && !card.needsDownload)
        add(i18n.tr("cards.opt_move_tab", "Move to tab"), "dots", [this, titleId]() {
            closeCardOptions();
            openMoveToTabSheet(titleId);
        });
    add(i18n.tr("dialog.details_rename", "Rename"), "tag", [this]() {
        closeCardOptions();
        renameSelected();
    });
    if (card.isHomebrew)
        (void)panelPin; // shortcuts next to Play are gone (OmniLaunch-Mod)

    // Pictures: the same list for every game, whatever its tab
    // (OmniLaunch-Mod). Only where they come from changes (artOnline).
    m_optGroup = 2;
    if (artOnline(card))
        add(i18n.tr("cards.opt_new_pictures", "Download new pictures"), "restart", [this, titleId, title]() {
            closeCardOptions();
            downloadSingleTitleArt(titleId, title);
        });
    using Art = SteamGridDbManager::ArtworkKind;
    auto picture = [&](const char* key, const char* fallback, const char* icon, Art kind) {
        add(i18n.tr(key, fallback), icon, [this, titleId, kind]() {
            closeCardOptions();
            openArtKindSheet(titleId, kind);
        });
    };
    picture("cards.art_kind_icon", "Icon", "copy", Art::Icon);
    picture("cards.art_kind_cover", "Cover", "copy", Art::Cover);
    picture("cards.art_kind_hero", "Background", "sun", Art::Hero);
    picture("cards.art_kind_logo", "Title logo", "tag", Art::Logo);
    add(i18n.tr("cards.bg_adjust", "Adjust background"), "arrows", [this, titleId]() {
        m_cardOptReturn.valid = false;
        closeCardOptions();
        startFraming(titleId);
    });
    add(i18n.tr("cards.art_choices", "Images"), "copy", [this, titleId]() {
        closeCardOptions();
        openArtSheet(titleId);
    });

    m_optGroup = 3;
    if (card.isHomebrew && m_core.config().closeHomebrewOnHome && !path.empty()) {
        // OmniLaunch-Mod: this homebrew stays open behind HOME (a player, a
        // download...) or closes like the rest.
        const bool keep = homebrewStaysOpen(path); // its own choice, else its tab
        add(i18n.tr("cards.hb_keep_open", "On HOME") + ": " +
                (keep ? i18n.tr("cards.hb_keep", "keep open") : i18n.tr("cards.hb_close", "close")),
            "home", [this, path, keep]() {
                auto& rules = m_core.config().homebrewOpenRules;
                rules.erase(std::remove_if(rules.begin(), rules.end(),
                                           [&path](const std::string& r) { return r.size() > 1 && r.substr(1) == path; }),
                            rules.end());
                rules.push_back((keep ? "-" : "+") + path);
                m_audio.playSfx(keep ? Sfx::ToggleOff : Sfx::ThemeToggle);
                saveConfig("homebrew open rule");
                closeCardOptions();
                showToast(nxui::I18n::instance().tr(keep ? "cards.hb_will_close" : "cards.hb_will_stay",
                                                    keep ? "It will close when you go back to HOME"
                                                         : "It will stay open when you go back to HOME"));
            });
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
                          if (m_core.config().cards.panelTitleId == titleId)
                              m_core.config().cards.panelTitleId = 0;
                          {
                              auto& c = m_core.config().cards;
                              c.panelPinIcons.resize(c.panelPins.size());
                              for (std::size_t k = 0; k < c.panelPins.size(); ++k)
                                  if (c.panelPins[k] == titleId) {
                                      c.panelPins.erase(c.panelPins.begin() + static_cast<std::ptrdiff_t>(k));
                                      c.panelPinIcons.erase(c.panelPinIcons.begin() + static_cast<std::ptrdiff_t>(k));
                                      break;
                                  }
                          }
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
        // from the console; the cartridge itself is not touched.
        if (!suspended) {
            add(i18n.tr("game.delete_software", "Delete"), "trash", [this, titleId]() {
                closeCardOptions();
                m_deleteConfirmId = titleId;
            }, true);
        }
    }
#endif

    finishCardOptions(full, playLabel);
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
        item.essential = true;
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

// Last step of the card menu: the quick view keeps only the main actions
// (and anything marked essential), then "More options". (OmniLaunch-Mod)
void CardsHomeActivity::finishCardOptions(bool full, const std::string& playLabel) {
    auto& i18n = nxui::I18n::instance();
    // In order of use: the main actions, organise, pictures, the rest, and
    // Delete always last (OmniLaunch-Mod).
    std::stable_sort(m_cardOptItems.begin(), m_cardOptItems.end(),
                     [](const CardOptionItem& a, const CardOptionItem& b) { return a.group < b.group; });
    if (!full) {
        const std::string keep[] = {
            playLabel,
            i18n.tr("cards.opt_move", "Move"),
            i18n.tr("cards.close_software", "Close software"),
            i18n.tr("cards.hb_update_one", "Update"),
        };
        std::vector<CardOptionItem> quick, del;
        for (auto& item : m_cardOptItems) {
            if (item.group == 9)
                del.push_back(std::move(item));
            else if (item.essential || std::find(std::begin(keep), std::end(keep), item.label) != std::end(keep))
                quick.push_back(std::move(item));
        }
        CardOptionItem more;
        more.label = i18n.tr("cards.opt_more", "More options");
        more.icon = "dots";
        more.group = 3;
        more.run = [this]() {
            m_cardOptReturn.valid = false;
            m_cardOptSwitching = true; // same window: only the list changes
            openCardOptions(true);
            m_cardOptFromQuick = true; // B comes back to the short menu
        };
        quick.push_back(std::move(more));
        for (auto& d : del)
            quick.push_back(std::move(d));
        m_cardOptItems = std::move(quick);
    }
    m_cardOptSel = 0;
    m_cardOptScroll = 0.f;
    m_cardOptListIn = 0.f;
    if (m_cardOptSwitching) {
        // Short menu <-> all options (OmniLaunch-Mod): the window stays put
        // (no new backdrop, no fade); only the list slides in softly.
        m_cardOptSwitching = false;
        m_cardOptOpen = true;
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    m_cardOptIn = 0.f;
    m_boxLean[0] = -1.25f; // it comes in from its side
    m_boxLean[1] = 0.f;
    m_boxPush[0] = m_boxPush[1] = 0.f;
    m_popupBackdropValid = false;
    m_cardOptOpen = true;
    m_audio.playSfx(Sfx::ModalShow);
}

bool CardsHomeActivity::handleCardOptionsInput(nxui::Input& in) {
    if (!m_cardOptOpen) return false;
    using B = nxui::Button;
    const int n = static_cast<int>(m_cardOptItems.size());
    // The game's box turns with the right stick (2.1).
    m_boxPush[0] = std::fabs(in.rightStickX()) > 0.12f ? in.rightStickX() : 0.f;
    m_boxPush[1] = std::fabs(in.rightStickY()) > 0.12f ? in.rightStickY() : 0.f;
    if (in.touchDown() || in.touchUp()) {
        const float x = in.touchX(), y = in.touchY();
        if (!kOptCard.contains(x, y)) {
            closeCardOptions();
            return true;
        }
        if (in.touchUp()) {
            for (std::size_t i = 0; i < m_cardOptItems.size(); ++i) {
                const nxui::Rect r = i < m_cardOptQuickRects.size() ? m_cardOptQuickRects[i] : nxui::Rect();
                if (r.contains(x, y)) {
                    m_cardOptSel = static_cast<int>(i);
                    auto run = m_cardOptItems[i].run;
                    m_cardOptReturn = {true, m_cardOptFull, static_cast<int>(i),
                                       m_selected >= 0 && m_selected < m_catalog.count()
                                           ? m_catalog.at(m_selected).app.titleId : 0, m_cardOptFromQuick};
                    closeCardOptions();
                    if (run) run();
                    return true;
                }
            }
        }
        return true;
    }
    const bool up = in.isStep(B::DUp) || in.isStep(B::LStickU);
    const bool down = in.isStep(B::DDown) || in.isStep(B::LStickD);
    const bool left = in.isStep(B::DLeft) || in.isStep(B::LStickL);
    const bool right = in.isStep(B::DRight) || in.isStep(B::LStickR);
    int s = m_cardOptSel;
    // One list, top to bottom (OmniLaunch-Mod); it wraps around with a new
    // press, and a held direction stops at the end.
    const bool wraps = !in.isRepeating();
    if ((up || left) && n > 0) s = s > 0 ? s - 1 : wraps ? n - 1 : s;
    else if ((down || right) && n > 0) s = s + 1 < n ? s + 1 : wraps ? 0 : s;
    if (s != m_cardOptSel) {
        m_cardOptSel = s;
        m_audio.playSfx(Sfx::Navigate);
    }
    if (in.isDown(B::B) && m_cardOptFull && m_cardOptFromQuick) {
        // All options came from the short menu: one step back to it, on
        // "More options".
        m_cardOptFromQuick = false;
        m_cardOptSwitching = true;
        openCardOptions(false);
        for (std::size_t i = 0; i < m_cardOptItems.size(); i++)
            if (m_cardOptItems[i].group == 3 && std::string(m_cardOptItems[i].icon ? m_cardOptItems[i].icon : "") == "dots")
                m_cardOptSel = static_cast<int>(i);
        return true;
    }
    if (in.isDown(B::B) || in.isDown(B::Plus)) {
        m_cardOptReturn.valid = false; // closed on purpose: nothing to come back to
        m_cardOptFromQuick = false;
        closeCardOptions();
        return true;
    }
    if (in.isDown(B::A) && m_cardOptSel >= 0 && m_cardOptSel < n) {
        auto run = m_cardOptItems[static_cast<std::size_t>(m_cardOptSel)].run;
        m_cardOptReturn = {true, m_cardOptFull, m_cardOptSel,
                           m_selected >= 0 && m_selected < m_catalog.count() ? m_catalog.at(m_selected).app.titleId : 0, m_cardOptFromQuick};
        closeCardOptions();
        if (run) run();
        return true;
    }
    return true;
}

void CardsHomeActivity::drawCardOptions(nxui::Renderer& ren) {
    const float a = motion::step(m_cardOptIn, m_cardOptOpen);
    if (a <= 0.f) return;

    const nxui::Rect card = kOptCard;
    drawGlassCard(ren, card, 32.f, a);
    const std::uint64_t id = m_cardOptTitleId;

    // Left: the cover with the facts under it. Right: the title and one list
    // of actions, grouped, Delete last (OmniLaunch-Mod).
    // Left column: the cover, then the facts under it, one per line.
    constexpr float kLeftW = 270.f;
    // Games show their box art; apps, homebrew, system tiles and everything
    // off the Games page show their square tile, as in the row (OmniLaunch-Mod).
    const bool squareTile = m_cardOptSystem || m_page != AppConfig::CardsPrefs::kGames || !m_art.cover(id);
    const nxui::Rect art = squareTile
        ? nxui::Rect{card.x + 40.f + (kLeftW - 200.f) * 0.5f, card.y + 40.f, 200.f, 200.f}
        : nxui::Rect{card.x + 40.f + (kLeftW - 180.f) * 0.5f, card.y + 40.f, 180.f, 252.f};
    if (squareTile)
        ren.drawRoundedRect({art.x - 3.f, art.y + 8.f, art.width + 6.f, art.height + 6.f},
                            {0.f, 0.f, 0.f, 0.32f * a}, 27.f);
    if (!squareTile) {
        // Its box, with volume: it sways a little and leans with the right stick.
        const float to[2] = {-0.30f + 0.07f * std::sin(m_time * 0.9f) + m_boxPush[0] * 0.85f,
                             0.05f + 0.03f * std::sin(m_time * 0.7f) - m_boxPush[1] * 0.45f};
        for (int i = 0; i < 2; ++i)
            m_boxLean[i] += (to[i] - m_boxLean[i]) * 0.13f;
        ren.drawRoundedRect({art.x + 6.f, art.bottom() + 4.f, art.width - 12.f, 12.f}, {0.f, 0.f, 0.f, 0.30f * a}, 6.f);
        solid::drawCase(m_chrome, ren, m_art.cover(id), art, {m_boxLean[0], m_boxLean[1]}, a);
    } else if (m_cardOptIndex >= 0 && m_cardOptIndex < m_catalog.count()) {
        // The tile of the row, drawn with the window's own fade from the
        // first frame to the last, as the cover on the Games page (it used
        // to switch to the row's tile, with its dimming, once the window
        // was in, and back as it left: a blink).
        const auto& e = m_catalog.at(m_cardOptIndex);
        const nxui::Color w = CardsChrome::kWhite.withAlpha(a);
        const bool hasIcon = e.icon && e.icon->valid();
        if (hasIcon && (!e.system || e.customIcon) && !e.needsDownload) {
            ren.drawTextureRounded(e.icon.get(), art, 24.f, w);
        } else {
            ren.drawRoundedRect(art, {0.20f, 0.23f, 0.31f, 0.88f * a}, 24.f);
            ren.drawRoundedRectOutline(art, {1.f, 1.f, 1.f, 0.12f * a}, 24.f, 1.f);
            if (hasIcon) {
                const float side = art.width * (e.needsDownload ? 0.46f : 0.58f);
                const float top = e.needsDownload ? art.y + art.height * 0.14f : art.y + (art.height - side) * 0.5f;
                ren.drawTextureRounded(e.icon.get(), {art.x + (art.width - side) * 0.5f, top, side, side}, 14.f, w);
            }
            if (!hasIcon || e.needsDownload) {
                auto& f = m_chrome.smallFont();
                const std::string name = m_chrome.fit(f, e.app.title, art.width - 16.f);
                m_chrome.textMid(ren, f, name, art.x + (art.width - f.measure(name).x) * 0.5f,
                                 hasIcon ? art.bottom() - 20.f : art.y + art.height * 0.5f, w);
            }
        }
    } else {
        ren.drawRoundedRect(art, {0.28f, 0.31f, 0.40f, 0.88f * a}, 24.f);
    }

    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    auto& i18n = nxui::I18n::instance();

    // Facts under the cover.
    {
        const float colX = card.x + 40.f, colW = kLeftW;
        float y = art.bottom() + 30.f;
        int line = 0;
        auto fact = [&](const std::string& label, const std::string& value) {
            if (value.empty() || y > card.bottom() - 46.f) return;
            // Every other line on a faint band: easy to follow across.
            if (line++ % 2 == 0)
                ren.drawRoundedRect({colX - 8.f, y - 13.f, colW + 16.f, 26.f}, {1.f, 1.f, 1.f, 0.05f * a}, 8.f);
            // Still when it fits (it scrolled whenever the name passed 45 %
            // of the line); only what really does not fit scrolls. Name
            // bright, value softer (OmniLaunch-Mod).
            const float labelW = sf.measure(label).x, valueW = sf.measure(value).x;
            const nxui::Color nameInk = CardsChrome::kWhite.withAlpha(a);
            const nxui::Color valueInk = CardsChrome::kWhite.withAlpha(0.62f * a);
            if (labelW + valueW + 14.f <= colW) {
                m_chrome.textMid(ren, sf, label, colX, y, nameInk);
                m_chrome.textMid(ren, sf, value, colX + colW - valueW, y, valueInk);
            } else {
                const float lw = std::min(labelW, std::max(colW * 0.45f, colW - valueW - 14.f));
                m_chrome.textMarquee(ren, sf, label, colX, y, lw, nameInk);
                m_chrome.textMarquee(ren, sf, value, colX + lw + 14.f, y, colW - lw - 14.f, valueInk, true);
            }
            y += 28.f;
        };
        if (m_cardOptSystem) {
            fact(i18n.tr("cards.info_kind", "Kind"), i18n.tr("cards.system_app", "System Application"));
        } else if (m_cardOptIsHomebrew) {
            fact(i18n.tr("cards.info_kind", "Kind"), i18n.tr("cards.homebrew", "Homebrew"));
            fact(i18n.tr("cards.info_author", "Author"), m_cardOptAuthor);
            fact(i18n.tr("cards.info_version", "Version"), m_cardOptVersion);
        } else {
            const std::uint64_t played = m_core.config().playtimeOf(id);
            fact(i18n.tr("cards.info_played", "Time played"),
                 played > 0 ? switchu::menu::playtime::format(played) : i18n.tr("cards.not_played", "Not played yet"));
            if (m_details.titleId == id && m_details.lastPlayed && *m_details.lastPlayed > 0)
                fact(i18n.tr("cards.info_last", "Last played"), lastPlayedText(*m_details.lastPlayed));
            fact(i18n.tr("cards.info_version", "Version"),
                 !m_cardOptVersion.empty() ? m_cardOptVersion : (m_details.titleId == id ? m_details.version : ""));
            if (m_details.titleId == id && m_details.sizeBytes > 0) {
                // Everything it takes: game, update and DLC together.
                char sz[32];
                const double b = static_cast<double>(m_details.sizeBytes);
                if (b >= 1024.0 * 1024.0 * 1024.0)
                    std::snprintf(sz, sizeof(sz), "%.1f GB", b / (1024.0 * 1024.0 * 1024.0));
                else
                    std::snprintf(sz, sizeof(sz), "%.0f MB", b / (1024.0 * 1024.0));
                fact(i18n.tr("cards.info_size", "Size"), sz);
            }
            if (m_details.titleId == id) {
                std::string extra;
                if (m_details.hasUpdate) extra = i18n.tr("cards.info_update", "Update");
                if (m_details.hasDlc) extra += (extra.empty() ? "" : " + ") + i18n.tr("cards.info_dlc", "DLC");
                fact(i18n.tr("cards.info_extras", "Extras"), extra.empty() ? i18n.tr("cards.info_none", "None") : extra);
            }
            if (m_cardOptIndex >= 0 && m_cardOptIndex < m_catalog.count())
                fact(i18n.tr("cards.info_kind", "Kind"),
                     m_catalog.at(m_cardOptIndex).app.isGameCard() ? i18n.tr("cards.info_cart", "Game card")
                     : m_catalog.at(m_cardOptIndex).app.isUsbGame() ? i18n.tr("cards.info_usb", "External storage")
                                                                   : i18n.tr("cards.info_installed", "Installed"));
        }
    }

    const float tx = card.x + 40.f + kLeftW + 40.f;
    const float colW = card.right() - 36.f - tx;
    m_chrome.textMarquee(ren, tf, m_cardOptTitle, tx, card.y + 58.f, colW, CardsChrome::kWhite.withAlpha(a));
    if (m_cardOptFull)
        m_chrome.textMid(ren, sf, i18n.tr("cards.opt_all", "All options"), tx, card.y + 92.f,
                         CardsChrome::kWhite.withAlpha(0.6f * a));

    // The list: rows, a small heading where a group starts (all options),
    // a thin line before Delete.
    const float listTop = card.y + (m_cardOptFull ? 116.f : 100.f);
    const float listBottom = card.bottom() - 52.f;
    const float rowH = m_cardOptFull ? 46.f : 50.f, gap = 8.f, headH = 32.f;
    auto heading = [&](int g) -> std::string {
        switch (g) {
        case 1: return i18n.tr("cards.opt_group_organise", "Organise");
        case 2: return i18n.tr("cards.opt_group_pictures", "Pictures");
        case 3: return i18n.tr("cards.opt_group_more", "More");
        default: return std::string();
        }
    };
    struct Placed { float y; bool head; bool line; };
    std::vector<Placed> placed;
    placed.reserve(m_cardOptItems.size());
    float y = 0.f;
    int lastGroup = -1;
    for (std::size_t i = 0; i < m_cardOptItems.size(); ++i) {
        const int g = m_cardOptItems[i].group;
        bool head = false, line = false;
        if (g != lastGroup && i > 0) {
            if (g == 9) {
                line = true;
                y += 12.f;
            } else if (m_cardOptFull && !heading(g).empty()) {
                head = true;
                y += headH;
            } else {
                y += 4.f;
            }
        }
        lastGroup = g;
        placed.push_back({y, head, line});
        y += rowH + gap;
    }
    const float contentH = std::max(0.f, y - gap);
    const float viewH = listBottom - listTop;
    // Keep the chosen row in view, with a little of what comes next.
    float target = m_cardOptScroll;
    if (m_cardOptSel >= 0 && m_cardOptSel < static_cast<int>(placed.size())) {
        const float top = placed[static_cast<std::size_t>(m_cardOptSel)].y - (placed[static_cast<std::size_t>(m_cardOptSel)].head ? headH : 0.f);
        const float bottom = placed[static_cast<std::size_t>(m_cardOptSel)].y + rowH;
        if (top - target < 0.f) target = top - 8.f;
        if (bottom - target > viewH) target = bottom - viewH + 24.f;
    }
    target = std::clamp(target, 0.f, std::max(0.f, contentH - viewH));
    m_cardOptScroll += (target - m_cardOptScroll) * 0.3f;
    if (std::fabs(target - m_cardOptScroll) < 0.5f) m_cardOptScroll = target;

    // Every button the same width: as wide as the longest label needs, no
    // wider (OmniLaunch-Mod).
    float longest = 0.f;
    for (const auto& item : m_cardOptItems) {
        const auto colon = item.label.find(": ");
        const float w = colon == std::string::npos
            ? lf.measure(item.label).x
            : lf.measure(item.label.substr(0, colon)).x + 14.f + sf.measure(item.label.substr(colon + 2)).x;
        longest = std::max(longest, w);
    }
    const float btnW = std::clamp(longest + (rowH - 14.f) + 22.f + 30.f, 240.f, std::min(colW, 380.f));
    m_cardOptQuickRects.assign(m_cardOptItems.size(), nxui::Rect());
    m_cardOptListIn = std::min(1.f, m_cardOptListIn + 1.f / 12.f);
    const float listK = 1.f - (1.f - m_cardOptListIn) * (1.f - m_cardOptListIn);
    const float listDy = (1.f - listK) * 18.f;
    ren.pushClipRect({tx - 8.f, listTop - 6.f, colW + 16.f, viewH + 12.f});
    const float aBase = a;
    for (std::size_t i = 0; i < m_cardOptItems.size(); ++i) {
        const float a = aBase * listK; // the list fades in with its slide
        const auto& item = m_cardOptItems[i];
        const float ry = listTop + placed[i].y - m_cardOptScroll + listDy;
        if (placed[i].head)
            m_chrome.textMid(ren, sf, heading(item.group), tx + 6.f, ry - headH * 0.5f + 2.f,
                             CardsChrome::kWhite.withAlpha(0.55f * a));
        if (placed[i].line)
            ren.drawRect({tx + 6.f, ry - 10.f, btnW - 12.f, 1.f}, {1.f, 1.f, 1.f, 0.16f * a});
        if (ry + rowH < listTop - 6.f || ry > listBottom + 6.f)
            continue;
        const nxui::Rect r{tx, ry, btnW, rowH};
        m_cardOptQuickRects[i] = r;
        const bool chosen = static_cast<int>(i) == m_cardOptSel;
        if (item.primary)
            ren.drawRoundedRect(r, CardsChrome::kWhite.withAlpha((chosen ? 1.f : 0.9f) * a), rowH * 0.5f);
        else if (item.danger)
            ren.drawRoundedRect(r, {0.95f, 0.28f, 0.25f, (chosen ? 0.30f : 0.14f) * a}, rowH * 0.5f);
        else
            ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (chosen ? 0.20f : 0.08f) * a}, rowH * 0.5f);
        if (chosen)
            ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent(a), rowH * 0.5f + 3.f, 2.5f);
        const float d = rowH - 14.f;
        const nxui::Color disc = item.primary ? nxui::Color(0.f, 0.f, 0.f, 0.85f * a)
                               : item.danger ? nxui::Color(0.95f, 0.28f, 0.25f, 0.9f * a)
                               : nxui::Color(0.25f, 0.28f, 0.35f, 0.75f * a);
        const float cy = r.y + rowH * 0.5f;
        ren.drawCircle({r.x + 8.f + d * 0.5f, cy}, d * 0.5f, disc, 32);
        if (item.icon)
            m_chrome.icon(ren, item.icon, r.x + 8.f + d * 0.5f, cy, d * 0.55f, CardsChrome::kWhite.withAlpha(a));
        const nxui::Color ink = item.primary ? nxui::Color(0.f, 0.f, 0.f, a)
                              : item.danger ? nxui::Color(1.f, 0.62f, 0.58f, a) : CardsChrome::kWhite.withAlpha(a);
        // "Name: value" settings show the value on the right, dimmer.
        std::string label = item.label, value;
        if (const auto colon = label.find(": "); colon != std::string::npos) {
            value = label.substr(colon + 2);
            label = label.substr(0, colon);
        }
        float room = btnW - d - 40.f;
        if (!value.empty()) {
            const float vw = std::min(sf.measure(value).x, room * 0.4f);
            m_chrome.textMarquee(ren, sf, value, r.right() - 20.f - vw, cy, vw,
                                 (item.primary ? nxui::Color(0.f, 0.f, 0.f, 0.6f * a) : CardsChrome::kWhite.withAlpha(0.6f * a)));
            room -= vw + 14.f;
        }
        const float full = lf.measure(label).x;
        if (chosen && full > room) {
            // Too long: the chosen one glides so it can be read whole.
            const float over = full - room + 12.f;
            const float cycle = 2.f + over / 40.f;
            const float ph = std::fmod(m_time, cycle * 2.f);
            const float k = std::clamp((ph < cycle ? ph : cycle * 2.f - ph) / cycle * 1.4f - 0.2f, 0.f, 1.f);
            ren.pushClipRect({r.x + d + 22.f, r.y, room, rowH});
            m_chrome.textMid(ren, lf, item.label, r.x + d + 22.f - over * k, cy, ink);
            ren.popClipRect();
        } else {
            m_chrome.textMarquee(ren, lf, item.label, r.x + d + 22.f, cy, room, ink);
        }
    }
    ren.popClipRect();
    // More below / above: a soft fade at the edge.
    if (m_cardOptScroll < contentH - viewH - 1.f)
        ren.drawGradientRect({tx - 8.f, listBottom - 26.f, colW + 16.f, 32.f}, {0.08f, 0.09f, 0.12f, 0.f},
                             {0.08f, 0.09f, 0.12f, 0.55f * a});

    std::vector<ui::glyph::ActionHint> hints = {
        {ui::glyph::button(nxui::Button::A), i18n.tr("hint.select", "Select")},
        {ui::glyph::button(nxui::Button::B), i18n.tr("hint.back", "Back")},
    };
    if (!squareTile)
        hints.insert(hints.begin(), {ui::glyph::button(nxui::Button::RStick), i18n.tr("cards.box_turn", "Turn")});
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, card.right() - 24.f, card.bottom() - 12.f, a);
}

} // namespace cards
