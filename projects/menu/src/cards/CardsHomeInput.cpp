// CardsHomeActivity: buttons and touch on the HOME, and who gets them each frame.
#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsHomeShared.hpp"
#include "localsend/LocalSendServer.hpp"
#include "usb/Mtp.hpp"
#include "core/SysClk.hpp"
#include "core/NsService.hpp"
#include "bluetooth/BluetoothManager.hpp"
#include "cards/CardsPages.hpp"
#include "video/VideoPlayer.hpp"
#include "core/DebugLog.hpp"
#include "core/FrameProbe.hpp"
#include "core/PlayTime.hpp"
#include "home/HomeCore.hpp"
#include "cards/CardsLayout.hpp"
#include "widgets/BatteryIcon.hpp"
#include "home/HomeFrontend.hpp"
#include "themeshop/ThemeHttp.hpp"
#include "widgets/OverlayDialog.hpp"
#include "widgets/ProgressDialog.hpp"
#include "launcher/HekateReboot.hpp"
#ifdef SWITCHU_MENU
#include "smi_commands.hpp"
#endif
#include <sys/stat.h>
#include <cstring>
#include <nxui/Application.hpp>
#include <algorithm>
#include <cmath>
#include <switch.h>
#include <sys/statvfs.h>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace cards {

namespace {
constexpr float kRepeatDelay = 0.35f;
constexpr float kRepeatRate = 0.09f;
} // namespace

// Which part of the menu has the controller and the finger in this frame.
void CardsHomeActivity::routeInput(float dt) {
    // D2/D4: input is held off during the switch fade, leaving launch animation,
    // and, after arriving by a switch, until the confirming press is released.
    bool rowInput = false; // reached the card row: only then does a finger count
    auto& gin = app().input();
    const bool lrCombo = (gin.isDown(nxui::Button::L) && gin.isHeld(nxui::Button::R)) ||
                         (gin.isDown(nxui::Button::R) && gin.isHeld(nxui::Button::L));
    // Music screen (OmniLaunch-Mod): after 30 s untouched with the
    // owner's music playing on the plain row, the menu steps aside for
    // the wave; any button or touch brings it back (and does nothing else).
    bool wokeMusic = false;
    {
        const bool anyIn = home::anyInputHeld(gin) || gin.isTouching() || gin.edges().holding();
        if (anyIn) m_lastInputAt = m_time;
        const bool playerSong = m_status.musicPlaying &&
                                m_core.audioServices().queue != home::HomeAudio::Queue::Home;
        const bool calm = !m_framing && !m_mini && !m_powerOpen && !m_dotsOpen && !m_installDlgOpen &&
                          !m_cardOptOpen && !m_sheet.isOpen() && !m_musicSheet.isOpen() &&
                          !m_newsSheet.isOpen() && !m_shareOpen && !m_moving && !m_tabMove.on && !dockHeld() && !m_libraryOpen &&
                          !overlayActive() && !m_launching && !m_leaving && m_switchFade < 0.f;
        if (m_musicIdle) {
            if (anyIn || !playerSong || !calm) {
                m_musicIdle = false;
                m_lastInputAt = m_time;
                if (m_idlePrevPage >= 0) { // back to the page it was on
                    const int back = m_idlePrevPage;
                    m_idlePrevPage = -1;
                    m_pageQuiet = true;
                    goToPage(back, 0);
                    m_pageQuiet = false;
                    m_pageIn = 1.f;
                    m_rowGhosts.clear();
                    // Its art straight back (no pass through the plain background).
                    if (m_selected >= 0 && m_selected < m_catalog.count())
                        m_bgId = m_catalog.at(m_selected).app.titleId;
                }
                if (anyIn) { wokeMusic = true; m_waitRelease = true; }
            }
        } else if (m_core.config().cards.musicScreen > 0 && playerSong && calm &&
                   m_time - m_lastInputAt > 30.f) {
            m_musicIdle = true;
            m_idleTex.clear(); // a new random set each time
            // Behind it go the games: from a page of apps, homebrew or
            // media the Games page is taken (quietly) and given back after.
            if (m_page != AppConfig::CardsPrefs::kGames && !retro::isRetroPage(m_page)) {
                m_idlePrevPage = m_page;
                m_pageQuiet = true;
                goToPage(AppConfig::CardsPrefs::kGames, 0);
                m_pageQuiet = false;
                m_pageIn = 1.f;
                m_rowGhosts.clear();
            }
        }
    }
    if (m_switchFade >= 0.f || m_leaving || m_musicIdle || wokeMusic || poweringOut()) {
        // no input
    } else if (m_framing) {
        if (m_waitRelease) {
            if (!home::anyInputHeld(gin))
                m_waitRelease = false;
        } else {
            handleFramingInput(dt);
        }
    } else if (m_mini) {
        handleMiniPlayerInput(); // the mini player has the controller, wherever it opened
    } else if (lrCombo && !m_launching && !m_waitRelease && !overlayActive() && !m_overlayLatch) {
        openMiniPlayer(); // L + R from anywhere (OmniLaunch-Mod)
    } else if (m_powerOpen) {
        handlePowerInput(app().input());
    } else if (m_dotsOpen) {
        handleDotsInput(app().input());
    } else if (wifiOpen()) {
        handleWifiInput(app().input());
    } else if (screenOpen()) {
        handleScreenInput(app().input());
    } else if (tourCovers() || tourBuilding()) {
        handleTourInput(app().input());
    } else if (m_guide.open) {
        handleGuideInput(app().input());
    } else if (m_tip.open) {
        handleTipInput(app().input());
    } else if (m_egg.open) {
        handleEggInput(app().input());
    } else if (m_whatsNew.open) {
        handleWhatsNewInput(app().input());
#ifdef SWITCHU_MENU
    } else if (activityOpen()) {
        handleActivityInput(app().input());
    } else if (m_send.open) {
        handleSendPanelInput(app().input());
    } else if (m_recv.open) {
        handleReceivePanelInput(app().input());
#endif
    } else if (m_installDlgOpen) {
        handleInstallDialogInput(app().input());
    } else if (m_cardOptOpen) {
        handleCardOptionsInput(app().input());
    } else if (m_waitRelease) {
        if (!home::anyInputHeld(app().input()))
            m_waitRelease = false;
    } else if (m_overlayLatch || overlayActive()) {
        // An overlay that was open when this frame's input was dispatched
        // (and may have closed on it) owns the press: wait for release.
        if (!home::anyInputHeld(app().input()))
            m_overlayLatch = false;
    } else if (!m_launching) {
        if (m_tutorialCard > 0) {
            auto& in = app().input();
            if (in.isDown(nxui::Button::A)) {
                m_audio.playSfx(Sfx::Navigate);
                if (++m_tutorialCard > 4)
                    m_tutorialCard = 0;
            } else if (in.isDown(nxui::Button::B)) {
                m_tutorialCard = 0;
            }
            if (m_tutorialCard == 0) {
                m_core.config().cards.tutorialDone = true;
                saveConfig("cards tutorial");
            }
        } else if (m_sheet.isOpen()) {
            const bool back = app().input().isDown(nxui::Button::B);
            m_sheet.handleInput(app().input(), dt);
            // A sheet opened from the + menu: B goes back to that menu.
            const bool left = !m_sheet.isOpen() || m_sheet.isClosing();
            if (back && left && m_cardOptReturn.valid)
                reopenCardOptions();
            else if (!m_sheet.isOpen() && !(m_picker && m_picker->isActive()))
                m_cardOptReturn.valid = false; // left for good (not to a picker)
            if (!m_sheet.isOpen())
                m_sheetBack = {};
        } else if (m_shareOpen) {
            handleShareInput();
        } else if (m_musicSheet.isOpen()) {
            m_musicSheet.handleInput(app().input(), m_core.audioServices(), m_core.config());
        } else if (m_newsSheet.isOpen()) {
            m_newsSheet.handleInput(app().input(), dt, m_chrome, m_audio);
        } else if (m_moving) {
            handleMoveInput(); // also inside the Game library
        } else if (m_libraryOpen) {
            handleLibraryInput();
        } else {
            rowInput = !m_tabMove.on && !dockHeld();
            if (dockHeld())
                handleDockInput();
            else if (m_tabMove.on || !handleTouchInput())
                handleInput();
        }
    }
    if (!rowInput)
        m_touch.cancel(); // an overlay took the frame: drop a half-made gesture
}

int CardsHomeActivity::heldStep(int dir, float delay, float rate) {
    if (dir == 0 || dir != m_repeatDir) {
        m_repeatDir = dir;
        m_repeatTimer = delay;
        return dir;
    }
    m_repeatTimer -= 1.f / 60.f;
    if (m_repeatTimer > 0.f)
        return 0;
    m_repeatTimer = rate;
    return dir;
}

void CardsHomeActivity::moveSelection(int delta) {
    if (m_catalog.count() == 0)
        return;
    const int next = std::clamp(m_selected + delta, 0, m_catalog.count() - 1);
    if (next == m_selected)
        return;
    m_selected = next;
    m_listSeen = true; // from here on, it is where the owner put it
    m_audio.playSfx(Sfx::Navigate);
}

// Touch on the row, top bar and panel (C-IN-4). The decision logic is the pure
// cards::touch::Gesture; this only adapts input and runs the same actions the
// controller reaches. A finger moves the focus out of the top/panel zones, as
// a button press would.
bool CardsHomeActivity::handleTouchInput() {
    static_assert(static_cast<int>(TopButton::Settings) == static_cast<int>(touch::kSettings) &&
                      static_cast<int>(TopButton::User) == static_cast<int>(touch::kUser) &&
                      static_cast<int>(TopButton::Bell) == static_cast<int>(touch::kBell),
                  "touch::TopSlot must follow cards::TopButton");
    auto& in = app().input();
    if (m_mini) {
        // The mini player takes the finger; nothing behind reacts (Ronda 79:
        // its buttons answer, and only a tap outside it closes it).
        return handleMiniPlayerTouch();
    }
    touch::Pointer p;
    p.down = in.touchDown();
    p.up = in.touchUp();
    p.touching = in.isTouching();
    p.x = in.touchX();
    p.y = in.touchY();
    p.startX = in.touchStartX();
    p.startY = in.touchStartY();
    using B = nxui::Button;
    const bool controllerDown = (in.isDown(B::A) && !in.pointerConsumesButton(B::A)) ||
        in.isDown(B::Minus) || in.isDown(B::Plus) ||
        in.isDown(B::DLeft) || in.isDown(B::DRight) || in.isDown(B::DUp) || in.isDown(B::DDown) ||
        in.isDown(B::LStickL) || in.isDown(B::LStickR) || in.isDown(B::LStickU) || in.isDown(B::LStickD) ||
        in.isDown(B::RStickL) || in.isDown(B::RStickR) || in.isDown(B::RStickU) || in.isDown(B::RStickD) ||
        in.isDown(B::B) || in.isDown(B::X) || in.isDown(B::Y) || in.isDown(B::L) || in.isDown(B::R) ||
        in.isDown(B::ZL) || in.isDown(B::ZR) || in.isDown(B::LStick) || in.isDown(B::RStick);
    if (controllerDown || (m_touchWasVirtual && !in.virtualPointerEnabled())) {
        m_touch.cancel();
        m_rowFinger.stop();
        m_rowGlide = false;
        m_touchPageIds.clear();
        m_touchWasVirtual = false;
        return false; // deliver this controller edge to handleInput()
    }
    if (p.down) {
        m_touchWasVirtual = in.virtualPointerEnabled();
        m_touchPageIds = m_catalog.pageIds();
        if (m_touchPageIds != m_lastRenderedTouchPageIds) {
            m_touch.cancel();
            m_touchPageIds.clear();
            return true;
        }
    } else if ((p.touching || p.up) && m_touchPageIds != m_catalog.pageIds()) {
        // Never activate a different title if a catalogue refresh reordered it.
        m_touch.cancel();
        m_touchPageIds.clear();
        return true;
    }
    touch::Context c;
    c.count = m_catalog.count();
    c.selected = m_selected;
    c.scroll = m_scroll;
    c.dock = pinCount();
    c.interactive = m_pageIn >= 0.7f; // it is all but there
    if (canCloseChosen())
        c.closeHit = m_closeHit;
    c.musicHit = m_chrome.musicHit();
    c.playersHit = m_chrome.playersHit();
    const touch::Result r = m_touch.update(p, c);
    { // a finger that stays on an icon lifts it (4.9); not the pointer, whose A is a finger that stays
        touch::Result on;
        if (p.down && c.interactive && !in.virtualPointerEnabled()) on = touch::hitTest(p.x, p.y, c);
        const bool card = on.act == touch::Act::SelectCard || on.act == touch::Act::ActivateCard;
        if (watchDockFinger(in, card ? on.index : -1, on.act == touch::Act::PanelButton ? on.index - 2 : -1, !m_touch.dragging())) {
            m_touch.cancel();
            m_rowFinger.stop();
            m_rowGlide = false;
            return true;
        }
    }
    // The row goes with the finger, point by point, and glides to a stop on a
    // card (3.1); it went one card at a time.
    if (m_core.config().cards.motion && c.count > 0) {
        const float at = layout::isList() ? p.y : p.x, pitch = layout::pitch(), most = static_cast<float>(c.count - 1) * pitch;
        if (p.down && c.interactive && layout::onRow(p.startX, p.startY)) {
            m_rowFinger.down(at, m_time);
            m_rowV = 0.f;
            m_rowGlide = false;
        }
        const auto choose = [this](int i) {
            if (i == m_selected) return;
            m_selected = i;
            m_topZone = m_panelZone = false;
            m_audio.playSfx(Sfx::Navigate);
        };
        if (p.touching && !p.up && m_rowFinger.held()) {
            float px = m_scroll * pitch;
            if (m_rowFinger.drag(at, m_time, px, most)) {
                m_scroll = px / pitch;
                choose(std::clamp(static_cast<int>(std::lround(m_scroll)), 0, c.count - 1));
                return true;
            }
        } else if (p.up && m_rowFinger.held()) {
            const bool moved = m_rowFinger.moved();
            m_rowFinger.up(m_time);
            if (moved) {
                const float v = std::clamp(m_rowFinger.speed() / pitch, -34.f, 34.f); // cards per second
                m_rowFinger.stop();
                m_rowV = v;
                m_rowGlide = true;
                choose(std::clamp(static_cast<int>(std::lround(m_scroll + v * 0.24f)), 0, c.count - 1));
                return true;
            }
        } else if (!p.touching) {
            m_rowFinger.stop();
        }
        if (r.act == touch::Act::DragSelect)
            return true;
    }
    switch (r.act) {
    case touch::Act::None:
        return p.touching || p.up; // a finger on the screen owns the frame
    case touch::Act::DragSelect:
    case touch::Act::SelectCard:
        m_topZone = m_panelZone = false;
        if (r.index != m_selected) {
            m_selected = r.index;
            m_audio.playSfx(Sfx::Navigate);
        }
        return true;
    case touch::Act::ActivateCard:
    case touch::Act::PanelPlay:
        m_topZone = m_panelZone = false;
        activateSelected();
        return true;
    case touch::Act::PanelDots:
        m_topZone = false;
        m_panelZone = true;
        m_panelIndex = 1;
        openCardOptions();
        return true;
    case touch::Act::PanelButton:
        m_topZone = false;
        m_panelZone = true;
        m_panelIndex = r.index;
        activatePanelSlot(r.index);
        return true;
    case touch::Act::TopButton:
        m_topZone = true;
        m_panelZone = false;
        m_topIndex = r.index;
        activateTop();
        return true;
    }
    return false;
}

void CardsHomeActivity::handleInput() {
    auto& in = app().input();
    using B = nxui::Button;
    m_cardOptReturn.valid = false; // back on the row: no + menu to return to
    // The owner moved: a card still coming back from a launch no longer takes focus.
    if (in.isDown(B::DLeft) || in.isDown(B::DRight) || in.isDown(B::LStickL) || in.isDown(B::LStickR) ||
        in.isDown(B::ZL) || in.isDown(B::ZR)) {
        m_deferredPageFocus = 0;
        m_returnToLibrary = false;
    }
    // Mini player (OmniLaunch-Mod): L / R drop it; while open it has the controller.
    if (m_mini) {
        handleMiniPlayerInput();
        return;
    }
    if ((in.isDown(B::L) && in.isHeld(B::R)) || (in.isDown(B::R) && in.isHeld(B::L))) {
        openMiniPlayer(); // L + R together
        return;
    }
    // Global shortcuts are available from every focus zone.
    if (handleTabButtons())
        return;
    // OmniLaunch-Mod: the HOME row is always "recent"; sorting lives in the
    // Game library (Y there), which opens from its own tile at the end of the row.
    // Y lifts an icon, to leave it in the row below (4.9).
    const int pin = m_panelZone ? pinAtPlace(m_panelIndex - 2) : -1;
    if (in.isDown(B::Plus)) {
        if (pin >= 0) openDockMenu(pin);
        else openCardOptions();
        return;
    }
    if (in.isDown(B::Y) && !m_topZone) {
        if (pin >= 0) liftPin(pin);
        else if (!m_panelZone || m_panelIndex < 2) liftCard(m_selected);
        return;
    }
    if (m_topZone) {
        constexpr int kTopCount = static_cast<int>(TopButton::Count);
        const bool l = in.isDown(B::DLeft) || (in.isDown(B::LStickL) || in.isDown(B::RStickL));
        const bool r = in.isDown(B::DRight) || (in.isDown(B::LStickR) || in.isDown(B::RStickR));
        // Only User, Power and Settings are shown (OmniLaunch-Mod).
        const bool miniPlayer = !m_status.localSong.empty() && !m_status.localPaused; // it leaves while paused
        auto hidden = [miniPlayer](int i) {
            const auto b = static_cast<TopButton>(i);
            return b == TopButton::Menu || b == TopButton::Sort || b == TopButton::Bell ||
                   b == TopButton::Power || b == TopButton::Settings || // next to Play now
                   b == TopButton::User ||                               // decorative now
                   (b == TopButton::Music && !miniPlayer);
        };
        if (hidden(m_topIndex)) {
            if (!miniPlayer) { m_topZone = false; return; } // nothing up there to choose
            m_topIndex = static_cast<int>(TopButton::Music);
        }
        // Left / right follow what is on screen, left to right: the song
        // island, your user, power, settings (OmniLaunch-Mod).
        static const TopButton kScreenOrder[] = {TopButton::Music, TopButton::User, TopButton::Power,
                                                 TopButton::Settings};
        constexpr int kOrderN = static_cast<int>(sizeof(kScreenOrder) / sizeof(kScreenOrder[0]));
        int pos = 0;
        for (int k = 0; k < kOrderN; ++k)
            if (static_cast<int>(kScreenOrder[k]) == m_topIndex) pos = k;
        if (l || r) {
            int k = pos + (l ? -1 : 1);
            while (k >= 0 && k < kOrderN && hidden(static_cast<int>(kScreenOrder[k]))) k += l ? -1 : 1;
            if (k >= 0 && k < kOrderN) {
                m_topIndex = static_cast<int>(kScreenOrder[k]);
                m_audio.playSfx(Sfx::Navigate);
            }
        }
        (void)kTopCount;
        if (in.isDown(B::DDown) || (in.isDown(B::LStickD) || in.isDown(B::RStickD)) || in.isDown(B::B)) {
            m_topZone = false;
            m_audio.playSfx(Sfx::Navigate);
        } else if (in.isDown(B::A)) {
            activateTop();
        }
        return;
    }
    if (m_panelZone) {
        // Play, Options, Settings and Power with what is next to them and, with it open, Close.
        const bool empty = m_catalog.count() == 0;
        const int last = pinCount() + (canCloseChosen() ? 4 : 3);
        if (m_panelIndex > last)
            m_panelIndex = 0; // it closed
        if (empty && m_panelIndex < 2)
            m_panelIndex = 2; // no card: only what is after them
        const bool l = in.isDown(B::DLeft) || (in.isDown(B::LStickL) || in.isDown(B::RStickL));
        const bool r = in.isDown(B::DRight) || (in.isDown(B::LStickR) || in.isDown(B::RStickR));
        if (l && m_panelIndex > (empty ? 2 : 0)) { --m_panelIndex; m_audio.playSfx(Sfx::Navigate); }
        if (r && m_panelIndex < last) {
            ++m_panelIndex;
            m_audio.playSfx(Sfx::Navigate);
        } else if (r && layout::isList() && !empty) { // the list is at their right
            m_panelZone = false;
            m_audio.playSfx(Sfx::Navigate);
            return;
        }
        if (in.isDown(B::DUp) || (in.isDown(B::LStickU) || in.isDown(B::RStickU)) || in.isDown(B::B)) {
            m_panelZone = false;
            m_audio.playSfx(Sfx::Navigate);
        } else if (in.isDown(B::A)) {
            if (m_panelIndex == 0) {
                activateSelected();
                return;
            }
            if (m_panelIndex >= 2)
                activatePanelSlot(m_panelIndex);
            else
                openCardOptions();
        }
#ifdef SWITCHU_MENU
        else if (!empty && in.isDown(B::X) && isRunningCard(m_catalog.at(m_selected).app.titleId)) {
            confirmCloseSuspended();
        }
#endif
        return;
    }
    const bool list = layout::isList(); // it goes up and down, and the buttons are at its left
    if (list ? in.isDown(B::DLeft) || in.isDown(B::LStickL) || in.isDown(B::RStickL)
             : in.isDown(B::DDown) || in.isDown(B::LStickD) || in.isDown(B::RStickD)) {
        m_panelZone = true;
        m_panelIndex = m_catalog.count() > 0 ? 0 : 2;
        m_audio.playSfx(Sfx::Navigate);
        return;
    }
    if (!list && (in.isDown(B::DUp) || in.isDown(B::LStickU) || in.isDown(B::RStickU))) {
        // Up never leaves the row (OmniLaunch-Mod): the top bar is reached by
        // touch only (the song island), so a stick nudged up while scrolling
        // no longer jumps there. L + R opens the player.
        return;
    }
    const auto held = [&in](B a, B b, B c) { return in.isHeld(a) || in.isHeld(b) || in.isHeld(c); };
    const bool left = list ? held(B::DUp, B::LStickU, B::RStickU) : held(B::DLeft, B::LStickL, B::RStickL);
    const bool right = list ? held(B::DDown, B::LStickD, B::RStickD) : held(B::DRight, B::LStickR, B::RStickR);
    const int dir = left == right ? 0 : (left ? -1 : 1);
    if (const int step = heldStep(dir, kRepeatDelay, kRepeatRate))
        moveSelection(step);

    if (in.isDown(B::A)) {
        activateSelected();
        return; // nothing else on the frame a launch/resume starts
    }
#ifdef SWITCHU_MENU
    // X on the suspended game's card asks to close it (as Classic does).
    if (in.isDown(B::X) && m_selected >= 0 && m_selected < m_catalog.count() &&
        isRunningCard(m_catalog.at(m_selected).app.titleId))
        confirmCloseSuspended();
#endif
}

} // namespace cards
