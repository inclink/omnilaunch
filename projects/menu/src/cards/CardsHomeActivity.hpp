#pragma once
// Cards HOME frontend (HomeNX D1a skeleton). A second nxui::Activity on top of
// HomeCore: it never initializes or finalizes a process service (C-SW-7).
//
// D1a scope: background, card row of installed applications with icons, the
// info panel (title, play time), launch/resume, HOME/daemon notifications and
// the menu-ready / first-frame / closing contract with the daemon. The top bar,
// sheets, toasts, sort, settings and the live switch follow in D1b+/D2.

#include "core/Friends.hpp"
#include "core/OnlineRooms.hpp"
#include "cards/CardsArt.hpp"
#include "cards/CardsArtSources.hpp"
#include "cards/CardsCatalog.hpp"
#include "cards/CardsChrome.hpp"
#include "cards/CardsMusicSheet.hpp"
#include "cards/SongLibrary.hpp"
#include "cards/CardsNewsSheet.hpp"
#include "cards/CardsTouch.hpp"
#include "cards/TouchScroll.hpp"
#include <nxui/core/EdgeSwipe.hpp>
#include "cards/CardsSheet.hpp"
#include "core/AudioManager.hpp"
#include "core/Config.hpp"
#include <array>
#include "core/LeaveFrameCache.hpp"
#include "core/SystemMessages.hpp"
#include "homebrew/HomebrewUpdateCatalog.hpp"
#include "home/AppFetch.hpp"
#include "home/HomeStyle.hpp"
#include "widgets/LockScreen.hpp"
#include "widgets/LockPin.hpp"
#include "widgets/BatteryIcon.hpp"
#include "widgets/ProfileCarouselScreen.hpp"
#include "settings/ControllerTestScreen.hpp"
#include "settings/SteamGridDbPickerScreen.hpp"
#include "settings/TextEntryScreen.hpp"
#include <nxui/Activity.hpp>
#include <nxui/Theme.hpp>
#include <nxui/core/Font.hpp>
#include <nxui/core/Texture.hpp>
#include <atomic>
#include <cstdint>
#include <future>
#include "core/HomeLed.hpp"
#include "core/Rumble.hpp"
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace home { class HomeCore; }
class OverlayDialog;
class ProgressDialog;

namespace localsend { class Server; struct SendJob; }
namespace switchu::video { class VideoPlayer; }

namespace cards {

class CardsHomeActivity : public nxui::Activity {
public:
    explicit CardsHomeActivity(home::HomeCore& core);
    ~CardsHomeActivity() override;

    bool onCreate() override;
    void onDestroy() override;
    void onUpdate(float dt) override;
    void onRender(nxui::Renderer& ren) override;
    bool presentInitialFrame(nxui::Renderer& ren) override;
    void onAfterPresent(nxui::Renderer& ren) override;
    nxui::Widget* focusRoot() override;

private:
    void handleInput();
    void routeInput(float dt);
    bool handleTouchInput();   // card row, top bar and panel by finger (C-IN-4)
    void resolveThemeMusic();
    void pollDaemonNotifications();
#ifdef SWITCHU_MENU
    void handleSystemAction(SysAction action);
#endif
    void moveSelection(int delta);
    void activateSelected();
    // Game library (OmniLaunch-Mod): full-screen grid of every game, opened
    // from the tile at the end of the recent games row.
    void openLibrary(bool quiet = false); ///< of the page shown, any of them
    void showLibraryCard(int index);      ///< selects it, its row on screen
    /// Index of a card of this page, opening the library when it is past the row.
    int findCard(std::uint64_t id);
    /// Back from something opened in a library: that library again, on it.
    void resumeLibrary(std::uint64_t id);
    /// A direction held down: `dir` on the press and then at `rate`, else 0.
    int heldStep(int dir, float delay, float rate);
    // OmniLaunch-Mod: where HOME was (library or row) when a game opened, so
    // the menu that comes back after the game reopens the same view.
    void saveReturnState();
    void loadReturnState();
    float wantedMusicVolume();
    void closeLibrary();
    void handleLibraryInput();
    void drawLibrary(nxui::Renderer& ren);
    bool libraryCellRect(int index, nxui::Rect& out) const;
    // Receive files (LocalSend), CardsReceive.cpp.
    void pollReceive();
    void makeReceiver();
    void startBackgroundReceive();
    // Charger connected (OmniLaunch-Mod): light from the USB-C port, around
    // the frame, and a battery pill; also over the lock screen.
    void drawChargeAnim(nxui::Renderer& ren);
    void handleUsbHost(int chargerType);
    void runPowerAction(int sel);
    // The row under the cards: 0 Play, 1 Options, then one place each for
    // Settings, Power and what the owner left there, and Close (4.9).
    void activatePanelSlot(int index);
    static const char* systemTileIcon(std::uint64_t id);
    std::map<std::uint64_t, std::unique_ptr<nxui::Texture>> m_pinIcons;
    // Shortcut icons from other pages decode on the pool (they were decoded
    // on the render thread, a hitch in the first frames after each return).
    struct PinJob { std::future<void> done; std::shared_ptr<IconStreamer::DecodedIcon> icon; };
    std::map<std::uint64_t, PinJob> m_pinJobs;
    std::uint64_t lockArtId() const;
    bool tileHasArt(std::uint64_t id) const;
    // Music wave along the bottom and the default background picture (OmniLaunch-Mod).
    float m_wave[AudioManager::kBands]{};
    float m_wavePeak[AudioManager::kBands]{}; // falling caps (block styles)
    float m_waveVis = 0.f;                     // whole wave fades in / out (no flicker in silence)
    // Music screen (OmniLaunch-Mod): idle with music, the menu steps aside.
    float m_lastInputAt = 0.f;
    bool m_musicIdle = false;
    float m_musicIdleT = 0.f;                  // 0..1 fade of the music screen
    void drawMusicScreen(nxui::Renderer& ren);
    int m_idlePrevPage = -1; // the page left for the music screen's games
    bool m_pageQuiet = false;
    std::vector<std::pair<std::uint64_t, int>> m_idleTex; // the pictures behind it (id, 0 cover / 1 tile), shuffled each time
    std::vector<float> m_idleFade; // how far each of them has faded in
    float m_idleDrawAt = 0.f;
    std::unique_ptr<nxui::Texture> m_defaultBgTex;
    void loadDefaultBackground();
    nxui::Color waveColor() const;
    mutable std::map<std::uint64_t, bool> m_tileArt;
    bool m_usbPrompted = false;
    bool m_hbCloseChecked = false;
    bool m_receiveBgChecked = false;
    void launchTitle(const CardEntry& entry);
    /// CardsVita.cpp (4.2): PS Vita games, opened or installed with Vista.
    void launchVita(const CardEntry& card);
    void askVitaInstall(const CardEntry& card);
    void openVista(std::uint64_t cardId, const std::string& game, bool library);
    void openVistaOverGame(bool library);
    void askVitaLeftover(std::uint64_t cardId);
    /// CardsVitaSetup.cpp (5.0): Vista and Xenosphere, looked at and put in.
    struct VitaSetup;
    std::shared_ptr<VitaSetup> m_vitaSetup; // a job that nobody has read yet
    std::future<void> m_vitaJob;
    bool m_vitaAsked = false;          // the owner is waiting for the answer
    bool m_vitaLooked = false;         // how the last trial ended: once in each HOME
    bool m_vitaReady = false;          // what it needs is there
    bool m_fetchVista = false;         // what is being downloaded is Vista
    bool m_vitaThenTry = false;        // and Xenosphere goes after it, with the restart
    std::uint64_t m_vitaFor = 0;       // the card that opens afterwards
    bool vitaSetupBusy() const;
    void runVitaSetup(int job);
    void stopVitaSetup();
    void askVitaSetup(std::uint64_t card);
    void pollVitaSetup();
    void sayVitaSetup(const std::string& title, const std::string& body, const std::string& go = {}, std::function<void()> what = {}, bool onIt = true);
    void askPrepareVita(std::uint64_t card, bool restart);
    void prepareVita(std::uint64_t card, bool restart);
    void tryXenosphere();
    bool vistaArrived(bool ok, std::uint64_t card);
    bool vistaThere() const;
    /// CardsHekate.cpp (5.5): the entries to start without Prisma HOME, and starting straight in.
    struct HekateJob;
    std::shared_ptr<HekateJob> m_hekate; // working, or not read yet
    int m_hekDirect = 0;                 // hekset::Direct::State
    std::string m_hekEntry;              // the entry it would start
    bool m_hekLooped = false; // Hekate was going round in our entries, and it was stopped: to be said
    bool m_hekLooked = false, m_hekOffer = false;
    bool m_hekBack = false;              // turned off here: it can go back as it was
    void runHekate(int what);
    bool startsDirect() const;
    void sayHekate(const std::string& title, const std::string& body, const std::string& go = {}, int what = 0);
    void askHekateDirect();
    void pollHekate();
    /// CardsTweaks.cpp (5.1): FPS, resolution and graphics of a Switch game.
    struct TweakSheet;
    std::shared_ptr<TweakSheet> m_tweaks; // of the game whose sheet is, or was, open
    std::future<void> m_tweakJob;         // looking for them
    std::future<void> m_tweakSave;
    std::shared_ptr<std::atomic<bool>> m_tweakSaved;
    bool m_tweakLearned = false;          // the open game's version, once in each HOME
    static bool canTweak(const CardEntry& card);
    void openTweaks(std::uint64_t titleId);
    void showTweaks(int row); // -1: the first one
    void showTweakChoices(std::size_t group, int row);
    void setTweak(std::size_t group, int option, std::function<void()> then);
    void saveTweaks();
    void pollTweaks();
    void finishTweaks(bool looking = true); // what is not written yet, now
    // 5.2: mods of a Switch game (CardsMods.cpp).
    struct ModSheet;
    std::shared_ptr<ModSheet> m_mods;
    std::future<void> m_modJob;           // looking for them, or copying one
    void openMods(std::uint64_t titleId, std::vector<std::string> names);
    void lookForMods();
    void showMods(int row);               // -1: the first one
    void setMod(std::size_t index, bool sure);
    void workMod(std::size_t index, std::vector<std::string> off);
    void pollMods();
    void finishMods(std::uint64_t opening = 0); // a copy half done is taken back
    /// Vista is no longer open: its icon is itself again.
    void restoreVista();
    void launchEntry(const AppEntry& entry);
    std::uint64_t m_vitaCard = 0;      // the card that Vista is being opened for
    mutable std::string m_vitaOpen;    // the game Vista was opened on, read once
    mutable bool m_vitaOpenRead = false;
    void startLaunch(std::uint64_t titleId, AccountUid uid);
    void startLaunchHomebrew(const std::string& path);
    void resumeSuspended();
#ifdef SWITCHU_MENU
    // Card of the suspended software: the homebrew card when a .nro runs in a
    // borrowed host game, else the game itself; 0 when nothing is suspended.
    std::uint64_t runningCardId() const;
    bool isRunningCard(std::uint64_t id) const { return id != 0 && id == runningCardId(); }
    void confirmCloseSuspended();
    /// `then` (OmniLaunch-Mod): what to open once the suspended software has
    /// closed, so "Close" goes straight on to what was chosen.
    void showSuspendedCloseDialog(std::function<void()> then = {}, const std::string& nextName = {});
    std::function<void()> m_afterClose;
    bool m_afterCloseReady = false;
    float m_afterCloseAt = 0.f;
    // E4: delete with confirmation, on the Core pool behind a progress dialog.
    void confirmDeleteSoftware();
    void startDeleteSoftware(std::uint64_t titleId, const std::string& title, bool removeSdFiles = true);
    void pollDeleteSoftware();
    // Game card install (OmniLaunch-Mod): the daemon copies it in the
    // background; the menu asks and shows the progress.
    struct CartInstall {
        std::uint64_t id = 0;
        long long done = 0, total = 0;
        int state = 0;          // 0 none, 1 copying, 2 done, 3 failed, 4 cancelled
        bool pending = false;   // asked, the daemon has not answered yet
        bool paused = false;    // waiting while a game is in front
        float pendingSince = 0.f;
        float polledAt = -1.f;
        std::string title;
        // "tousb", "check" or "moving"; "cardusb" and "cardcheck" from the game
        // card to a drive; empty installing on the console.
        std::string doing;
        CopyPlace from = CopyPlace::GameCard, to = CopyPlace::Console; // for the island
        bool fromCard() const { return doing.empty() || doing.compare(0, 4, "card") == 0; }
        float speed = 0.f;      // MB/s, 0 not known yet
        long long speedFrom = 0;
        float speedAt = -1.f;
    } m_cartInstall;
    // From the console to a USB drive, and letting go of it (CardsUsbGames.cpp).
    struct UsbDrive {
        int count = 0;          // drives a copy could go to; 0 with none, or an older module
        long long free = 0, size = 0;
        unsigned module = 0;    // 2: it also takes files and can be formatted
        bool exfat = false;     // the format of the one in use
        bool takesFiles() const { return count > 0 && module >= 2; }
        // A drive that should be formatted: FAT32, or one that cannot be read.
        bool needsFormat = false, unreadable = false;
        int formatIndex = 0;
        unsigned long long formatSize = 0;
        unsigned formatSerial = 0, formatGames = 0;
        std::string formatName;
    };
    static UsbDrive usbDrive();
    // What Settings needs from the card and the console (3.4.2): read by a
    // worker, so that opening it waits for nothing.
    struct SettingsFacts {
        UsbDrive drive;
        bool usb3 = false;
        std::string zone, utc;
        std::string all() const; // to know whether anything changed
    };
    static SettingsFacts readSettingsFacts();
    const SettingsFacts& settingsFacts(); ///< the last ones; read here only if there are none
    void refreshSettingsFacts();
    void pollSettingsFacts();
    struct FactsJob { SettingsFacts facts; std::atomic<bool> done{false}; };
    std::shared_ptr<FactsJob> m_factsJob;
    SettingsFacts m_facts;
    bool m_factsKnown = false;
    static constexpr std::uint64_t kUsbFilesId = 0xF11E5; // "a game" for a copy of captures
    bool usbBusy() const { return cartInstallActive() || m_formatAskedAt >= 0.f || transferActive(); }
    void copyShotsToUsb();
    void askRemoveFiles();
    void askFormatUsb();
    void confirmFormatUsb(const UsbDrive& drive);
    void pollFormatUsb();
    void watchUsbDrive();
    float m_formatAskedAt = -1.f, m_formatPolledAt = 0.f;
    float m_usbWatchedAt = 0.f;
    int m_usbCount = -1; // drives at the last look; -1: none yet, and what there is then is not news
    bool m_usbNoticed = false;       // already said that this drive cannot be read
    std::future<void> m_usbWatch;
    std::shared_ptr<UsbDrive> m_usbWatched;
    UsbDrive m_shareUsb;             // the first place in "Send to", when there is one
    // The USB module that comes with Prisma (CardsUsbModule.cpp): tried once in
    // a start of its own, and kept only if that start went well.
    struct UsbModule;
    std::shared_ptr<UsbModule> m_usbMod;
    std::future<void> m_usbModJob;
    bool m_usbModAsked = false;      // the owner opened it: answer even if there is nothing to do
    bool m_usbModSettled = false;    // already offered or tried: quiet until Settings asks
    float m_usbModLookedAt = 0.f;
    bool usbModuleBusy() const;
    void checkUsbModule();
    void pollUsbModule();
    void askUsbModule();             // from Settings: whatever comes next
    void askTryUsbModule();
    void askKeepUsbModule();
    void runUsbModule(bool keep);
    void sayUsbModule(const std::string& title, const std::string& body);
    std::string usbModuleText() const;
    static bool usb3Enabled();
    bool setUsb3(bool on);
    void askUsb3();
    // Ronda 80: Prisma's overlay (CardsOverlay.cpp).
    static bool overlayOn();      // in its place
    static bool overlayRunning(); // and the console has started with it
    static bool ensureOverlay();
    void syncOverlay();
    void askMoveToUsb(std::uint64_t titleId, const std::string& title);
    void askRemoveFromConsole(std::uint64_t titleId, const std::string& title);
    static constexpr int kInstallOnDrive = 100; // a place to install: not an ncm storage
    void restoreCopyRoute();
    void requestDaemonCopy(std::uint64_t titleId, const std::string& title, int storage, int what);
    void ejectUsb();
    void pollEjectUsb();
    float m_ejectAskedAt = -1.f, m_ejectPolledAt = 0.f;
    void askCartInstall(std::uint64_t titleId, const std::string& title, bool fromUsb = false, bool warned = false);
    // Prisma HOME updates from the mod's GitHub releases (OmniLaunch-Mod,
    // CardsSystemUpdate.cpp).
    enum class SysUpdateState { Idle, Checking, Checked, NeedsCode, Downloading, Ready, Failed };
    struct SysUpdate;
    std::shared_ptr<SysUpdate> m_sysUpd;
    std::future<void> m_sysUpdJob;
    SysUpdateState m_sysUpdSeen = SysUpdateState::Idle;
    bool m_sysUpdManual = false, m_sysUpdAutoDone = false;
    float m_sysUpdRebootAt = -1.f;
    bool m_codeAsked = false;              // the access code: the keyboard opens next
    bool sysUpdateWrongCode() const;       // NeedsCode: the one it has was refused
    void typeUpdateCode();
    void offerUpdateCode();
    void refreshReleaseNotes();            // CardsSettingsUpdates.cpp
    int m_localBuild = -1;
    int localBuild();
    // Ronda 82: what the owner sees instead of the build number.
    static std::string localVersion();     // "1.0", empty if the file is not there
    static std::string prismaName(const std::string& version); // "Prisma HOME 1.0"
    std::string sysUpdateVersion() const;  // of the latest one
    std::uint64_t sysUpdateSize() const;   // its download, in bytes (0 = not known)
    std::string sysUpdateError() const;
    SysUpdateState sysUpdateState() const;
    int sysUpdateLatest() const;
    float sysUpdateProgress() const;
    void checkSystemUpdate(bool manual);
    void startSystemUpdate();
    void askSystemUpdate();
    void pollSystemUpdate();
    void tickSystemUpdateReboot();
    void placeUpdateDaemon();
    void placeUpdateOverlay(); ///< Ronda 81, parte 3: in place before the update restart
    std::string installStatusText() const; // "Installing 45%" / "Paused 45%"
    std::string installDoingText() const;
    std::string installSpeedText() const;  // "  ·  32 MB/s"
    // The install window (OmniLaunch-Mod): the game's cover, one short line,
    // then where to put it (with the free space of each) or, with a default
    // place set in Settings, just Install / Cancel.
    struct InstallChoice {
        std::string label, detail;
        float used = -1.f;   // 0..1 of that storage already used, < 0 none
        int storage = 0;     // 5 micro SD, 4 system memory, -1 cancel
        const char* icon = nullptr;
    };
    bool m_installDlgOpen = false;
    float m_pageChangedAt = -100.f;
    float m_homeEmphasisAt = -100.f;
    std::uint64_t m_installDlgId = 0;
    std::string m_installDlgTitle;
    bool m_installDlgUsb = false; // from a USB drive, not the game card
    std::vector<InstallChoice> m_installDlgChoices;
    int m_installDlgSel = 0;
    float m_installDlgIn = 0.f;
    float m_installDlgAt = -100.f; // when it opened: its game card spins in
    std::vector<nxui::Rect> m_installDlgRects;
    bool handleInstallDialogInput(nxui::Input& in);
    void drawInstallDialog(nxui::Renderer& ren);
    void startCartInstall(std::uint64_t titleId, const std::string& title, int storage, bool fromUsb);
    void cancelCartInstall();
    void pollCartInstall();
    // To the module that sends to a console nearby and receives from it
    // (projects/share): one line of what the menu wants.
    static void shareCommand(const std::string& line);
    // Sending from the + menu, and receiving (Ronda 84, CardsSendGame.cpp).
    struct Transfer {
        std::string way, phase, name;       // "send" or "receive"; the module's words
        std::uint64_t title = 0;
        long long done = 0, total = 0, need[2] = {}, room[2] = {}; // micro SD, memory
        unsigned replaces = 0, serial = 0;
        long long partBytes[3] = {};        // of a game: base, update, DLC
        unsigned dlc = 0, partsHere = 0, partsCan = 0; // bits: 1 base, 2 update, 4 DLC
        std::string path;                   // of what arrives, its first file
        int page = -1;                      // and the tab its owner had it on there
        bool named = false;                 // its name was written by its owner
        bool files = false, partial = false, known = true;
        std::string with;                   // the other console
        std::vector<std::pair<std::string, std::string>> near; // to choose from: id, name
        bool net = true;                    // the module has a network
        bool cardShown = false;             // the game that arrives is in the row
        bool dropped = false;               // canceled while its files were being listed
        float missingAt = -1.f;             // its status file is not there, since when
        float shown = 0.f, shownAt = 0.f;   // the percentage as drawn on its card
        bool asked = false;                 // A was pressed, the module has not begun
        bool synced = false, asking = false, answered = false;
        float askedAt = -100.f, polledAt = 0.f;
        float speed = 0.f, speedAt = -1.f;  // MB/s
        long long speedFrom = 0;
        // Several at once (Ronda 91): which one goes, how many, and how it ended.
        int batchAt = 0, batch = 1, kind = 0;        // kind: 0 mixed, 1 games, 2 ROMs, 3 homebrew
        int ok = 0, had = 0, failed = 0;
        std::vector<std::pair<std::string, std::string>> missed; // why, name
        std::string fault;                           // the file, as the module says it
        unsigned long long beat = 0;                 // the module counts while it is alive
        float beatAt = -1.f, cancelAt = -1.f;        // when it last did; when it was told to stop
        bool several() const { return batch > 1; }
    };
    Transfer m_transfer;
    std::future<bool> m_transferList;       // what to send, being listed
    bool m_transferListening = false, m_transferSeen = false;
    float m_transferTouchedAt = -100.f;
    bool transferActive() const { return m_transfer.asked || !m_transfer.way.empty(); }
    bool canOfferSend(const CardEntry& card) const;
    void askSendToOther(std::uint64_t titleId);
    struct SendItem {
        std::uint64_t id = 0;
        std::string title, path;                     // path: empty for an installed game
        bool rom = false, named = false;
        int page = -1;
    };
    SendItem sendItem(const CardEntry& card);
    void startSend(std::vector<SendItem> items);
    std::string transferReason(const std::string& error, bool sent);
    std::string transferWhat() const;                // "un juego", "5 ROMs"
    std::string transferCount() const;               // "2 de 5", empty for one alone
    // Choosing several, on the library of the tab.
    void startPick(std::uint64_t id);
    void endPick(bool leave);
    bool handlePick(nxui::Input& in);
    void togglePick(int index);
    void sendPicked();
    bool m_pick = false, m_pickOwnLibrary = false;   // the library was opened for this
    std::uint64_t m_pickFrom = 0;
    std::vector<std::uint64_t> m_picked;
    // What arrived: HOME goes to its tab, with the focus on it (Ronda 89).
    struct Arrival {
        std::uint64_t id = 0; // 0: nothing
        std::string path, name; // path: empty for a game
        int page = -1, frames = 0;
        bool named = false, gift = true;
    };
    Arrival m_arrival;
    void pollArrival();
    // Several: they fall into the row together, as the games of a drive do.
    std::vector<Arrival> m_arrivals;
    float m_arrivalsAt = 0.f;
    void readArrivals();
    void pollArrivals();
    void settleArrival(const Arrival& came, std::uint64_t id, int romPage);
    bool rowInSight();
    void cancelTransfer();
    void askTransfer();
    // What is seen of it (CardsSendPanel.cpp).
    struct SendPanel {
        bool open = false;
        float in = 0.f, at = 0.f, pickedAt = 0.f;
        std::uint64_t id = 0;
        std::string title, picked, selId;
        std::vector<std::uint64_t> ids;              // several
        std::vector<std::string> names;
        std::string what;                            // "5 juegos"
        int sel = 0;
        // What of the game goes (the module's phase "parts"): the rows of the
        // ones it has, and "Continue".
        int part = -1;                  // the focus; -1: not shown yet
        unsigned mask = 0;
        bool partsSent = false;
        std::vector<nxui::Rect> partRows;
        std::vector<std::pair<std::string, float>> seen; // when each console came
        std::vector<nxui::Rect> rows;
        nxui::Rect cancel;
        TouchScroll finger;             // the consoles, when they do not all fit (4.8)
        float scroll = 0.f, most = 0.f;
        bool free = false;
    };
    SendPanel m_send;
    // The other side: what arrives, from whom and where it goes.
    struct ReceivePanel {
        bool open = false;
        float in = 0.f, at = 0.f;
        int sel = 0;
        std::unique_ptr<nxui::Texture> icon;
        std::vector<nxui::Rect> rows;
        nxui::Rect reject;
    };
    ReceivePanel m_recv;
    struct ReceivePlace { int storage; bool fits; }; // 5 micro SD, 4 memory, 0 where it was
    std::vector<ReceivePlace> receivePlaces() const;
    void openReceivePanel();
    void loadReceiveIcon();
    std::unique_ptr<nxui::Texture> readTransferIcon();
    void closeReceivePanel();
    void answerTransfer(const std::string& what);
    bool handleReceivePanelInput(nxui::Input& in);
    void drawReceivePanel(nxui::Renderer& ren);
    void transferSound(Sfx id);
    std::uint64_t m_incomingCard = 0;       // the card that came in, and when
    float m_incomingAt = -100.f;
    // What arrived has a ribbon until it is opened (CardsGift.cpp).
    bool hasGift(std::uint64_t id) const;
    void tieGift(std::uint64_t id);
    void forgetGift(std::uint64_t id);
    bool openGift(std::uint64_t id);        ///< true: A was for the ribbon
    nxui::Rect giftRect(std::uint64_t id, const nxui::Rect& card) const;
    void drawGift(nxui::Renderer& ren, std::uint64_t id, const nxui::Rect& card);
    std::uint64_t m_giftTied = 0, m_giftOpen = 0;
    float m_giftTiedAt = -100.f, m_giftOpenAt = -100.f;
    // Settings > Storage (CardsStorage.cpp).
    struct StorageItem;
    struct StorageView;
    std::shared_ptr<StorageView> m_storage;
    // Play activity (2.7, CardsActivity.cpp).
    struct ActivityView;
    bool m_playDaysAsked = false;
    std::shared_ptr<ActivityView> m_activity;
    bool activityOpen() const;
    void openActivity();
    void closeActivity(bool sound = true);
    void updateActivity();
    void handleActivityInput(nxui::Input& in);
    void drawActivity(nxui::Renderer& ren);
    bool storageShown() const; // it is the page of Settings on screen
    void updateStorage();
    void readStorage();
    bool handleStorageInput(nxui::Input& in);
    void drawStorage(nxui::Renderer& ren, const nxui::Rect& area, float a, bool inIt);
    void drawStorageCell(nxui::Renderer& ren, int i, const nxui::Rect& r, float a, float pulse, bool inIt);
    void storageMenu();
    void storageDelete();
    // Files (ROMs, homebrew, captures) being deleted on a worker, and the games
    // that wait: one at a time, for ns to delete or for the daemon to move (4.5).
    struct FileSweep;
    std::shared_ptr<FileSweep> m_sweep;
    void startFileSweep(const std::vector<StorageItem>& items);
    void pollFileSweep();
    void showDeleteProgress(const std::string& title);
    struct QueuedMove { std::uint64_t id; std::string title; int storage; };
    std::vector<QueuedMove> m_moveQueue, m_deleteQueue;
    int m_deleteMany = 1;                       // how many were asked for, for the notice at the end
    std::vector<std::uint64_t> m_storageGone;   // deleted: not in the list any more
    float m_incomingEndedAt = -1.f;         // it arrived: its card waits for the console's list
    void openSendPanel(std::uint64_t titleId, const std::string& title);
    void closeSendPanel(bool cancel);
    bool choosingParts() const;
    bool handleSendPanelInput(nxui::Input& in);
    void drawSendPanel(nxui::Renderer& ren);
    bool transferOnCard(std::uint64_t id) const;
    void drawTransferCard(nxui::Renderer& ren, const CardEntry& entry, const nxui::Rect& card, float chosen);
    void showIncomingCard();
    void dropIncomingCard();
    std::string transferStartError();
    void sayTransferEnd(const std::string& way, const std::string& error);
    std::string transferLabel() const;
    void pollTransfer();
    void readTransfer();
    bool transferStuck(unsigned long long beat);
    bool cartInstallActive() const { return m_cartInstall.pending || m_cartInstall.state == 1; }
    float cartInstallFraction() const {
        return m_cartInstall.total > 0 ? static_cast<float>(static_cast<double>(m_cartInstall.done) / m_cartInstall.total) : 0.f;
    }
    bool deleteRunning() const;
#endif
    void refreshCatalogue();
    void ensureVisibleIcons();
    void drawCard(nxui::Renderer& ren, int index, const nxui::Rect& r, float chosen);
    float iconFade(std::uint64_t id, bool hasIcon, bool* underlay = nullptr); // 0..1, a new icon fades in
    bool pageJustOpened() const;
    // A game whose card is out shows see-through, and gets its colour back
    // when the card goes in: from which look it goes, and since when.
    // All of it on m_calm.
    struct CardSeat { bool here; float from; float at; };
    std::unordered_map<std::uint64_t, CardSeat> m_cardSeats;
    float cardPresence(const AppEntry& app, float* waking);
    // Its icon going into the console from above (2.6): how far up it is
    // (0 = in its place, in tiles) and how much it shows.
    bool cardFlight(const AppEntry& app, float* up, float* ink) const;
    // The one pulled out (3.1): the game card itself springs out of its tile.
    // On its own, not part of the tile: what the console says of a game changes
    // the moment its card goes (one also installed is no longer "a card"), and
    // with it the tile stopped drawing it. With the tile out of sight, it comes
    // out of the bottom edge.
    struct { std::uint64_t id = 0; float at = -10.f; nxui::Rect tile{}; float tileAt = -10.f; } m_eject;
    void startEject(std::uint64_t id);
    void drawEject(nxui::Renderer& ren);
    // The same clock as m_time, but a slow frame counts as a short one: what
    // moves on it never skips part of its way (2.9).
    float m_calm = 0.f;
    float m_cartLandAt = -1.f; // the click of the one coming in
    struct IconSeen { float at; bool under; }; // when its icon arrived (-1 waiting); glass shown meanwhile
    std::unordered_map<std::uint64_t, IconSeen> m_iconShownAt;
    // The HOME coming back from the library, or going to it (2.9): 0..1.
    float homeShown() const;
    void libraryReturnRect(nxui::Rect& r) const;
    // What was in the row, on its way out when a tab or the library takes its place.
    struct RowGhost { std::uint64_t id; nxui::Rect rect; std::string title; bool system, whole; float chosen; };
    std::vector<RowGhost> m_rowGhosts;
    float m_rowGhostsAt = -10.f;
    int m_rowGhostsDir = 0; // the side they leave by; 0: they only fade
    void leaveRow(int dir);
    void drawRowGhosts(nxui::Renderer& ren);
    float pageSlideX() const;
    float m_tabX = -1.f, m_tabW = 0.f; // the line under the tab, sliding
    void drawLibraryTile(nxui::Renderer& ren, const nxui::Rect& card, const std::string& title);
    // Another order in the library: where each one was on screen.
    std::vector<std::pair<std::uint64_t, nxui::Rect>> m_libShown;
    std::unordered_map<std::uint64_t, nxui::Rect> m_sortFrom;
    std::vector<int> m_sortLeaving;
    float m_sortAt = -10.f;
    std::string m_sortWas; // the order before, its name fading out
    static constexpr float kSortTime = 0.62f;
    // "Close", beside Power, for the chosen one while it is open.
    float m_closeK = -1.f; // how much it shows; -1: as it should be, at once
    nxui::Rect m_closeHit;
    bool canCloseChosen() const;
    // Settings, made ready while nobody is touching anything.
    void warmSettings();
    int m_warmAt = -1;
    std::vector<std::pair<nxui::Font*, std::string>> m_warmTexts;
    struct WarmIcons { // read by a worker, which only knows this
        std::vector<std::pair<std::string, std::string>> files; // name, path
        std::vector<nxui::DecodedImage> images;
        std::atomic<bool> done{false};
    };
    std::shared_ptr<WarmIcons> m_warmIcons;
    std::size_t m_warmIconAt = 0;
    float m_libraryClosedAt = -10.f;
    // The background's layers, bottom to top (OmniLaunch-Mod, drawHomeBackground).
    struct BgLayer { std::uint64_t id; bool plain; float t; };
    std::vector<BgLayer> m_bgLayers;
    float m_bgLayerClock = 0.f;
    void drawHomeBackground(nxui::Renderer& ren);
    void drawOverSheet(nxui::Renderer& ren);
    void drawHomeFront(nxui::Renderer& ren);
    void drawTopmost(nxui::Renderer& ren);
    // A finger from an edge (4.8, CardsSwipe.cpp).
    struct Swipe {
        nxui::EdgeSwipe::Side side = nxui::EdgeSwipe::Side::None; // also while it goes back or leaves
        float travel = 0.f, along = 0.f, start = 0.f, readyK = 0.f;
        float awayAt = -1.f;  // since it was let go and done
        bool over = false;    // something is open: it gets smaller, with the HOME behind
        bool kept = false;    // its picture is taken
    };
    Swipe m_swipe;
    bool onBareHome() const;
    void updateSwipe(float dt);
    void finishSwipeHome();
    bool drawSwipeHome(nxui::Renderer& ren);
    void keepSwipePicture(nxui::Renderer& ren);
    void drawSwipeMark(nxui::Renderer& ren) const;
    float framedArtFrame(std::uint64_t id, float out[3]) const;
    void drawPanel(nxui::Renderer& ren);
    void updateStatus(float dt);
    void loadAvatar();
    void activateTop();
    void openCardOptions();
    void finishCardOptions();
    void showCardOptTab(int tab, int sel, int dir);
    void runCardOption(int item);
    void openLocalImagePicker(std::uint64_t titleId, SteamGridDbManager::ArtworkKind kind);
    void applyLocalPicture(std::uint64_t titleId, const std::string& file, SteamGridDbManager::ArtworkKind kind);
    void openLocalIconPicker(std::uint64_t titleId, const std::vector<std::string>& files); // System / Media tiles
    /// Where a card's pictures may come from, the same rule on every tab
    /// (OmniLaunch-Mod): games from the internet and the SD card; homebrew
    /// (apps on the Homebrew and Media tabs) from the SD card only.
    bool artOnline(const CardEntry& card) const;
    /// The tab a card belongs to on its own, and the one it is on now.
    int naturalPage(std::uint64_t titleId, const std::string& title, const std::string& englishTitle,
                    const std::string& nroPath) const;
    int homePage(std::uint64_t titleId, const std::string& title, const std::string& englishTitle,
                 const std::string& nroPath) const;
    /// Whether a homebrew stays suspended behind HOME (OmniLaunch-Mod): what
    /// was chosen on its card (+), else the rule of its tab: on a games tab
    /// (Games, a console, PS Vita, 3DS) it stays like a game; on Homebrew and
    /// Media it closes, unless it is a TV player. RetroArch always closes.
    bool homebrewStaysOpen(const std::string& nroPath) const;
    /// Icon, Cover, Background or Logo of a card: internet, SD card, remove.
    void openArtKindSheet(std::uint64_t titleId, SteamGridDbManager::ArtworkKind kind);
    /// A picture just chosen is shown, whatever "Images" said before.
    void showChosenArt(std::uint64_t titleId, SteamGridDbManager::ArtworkKind kind);
    void closeCardOptions();
    bool handleCardOptionsInput(nxui::Input& in);
    void drawCardOptions(nxui::Renderer& ren);
    void openSortSheet();
    void openSettingsSheet();
    void applySort(int mode);
    void updateDetails(float dt);
    void updateLock(float dt);
    void ensureClockFont();
    void updateFrontendSwitch(float dt);
    std::string lastPlayedText(std::uint64_t at) const;
    void showToast(const std::string& text, const char* icon = nullptr);
    void toggleReceive();
    // The welcome, on a console that never had Prisma HOME (4.0, CardsTour.cpp).
    struct Tour {
        enum Step { Hello, Internet, Trouble, Try, Games, Classics, Native, Ports, More, Panel, Ready };
        struct Fact { std::string icon, title, text; bool good = true; };
        bool open = false, checked = false, rehearsal = false, wifiSeen = false, again = false, restart = false;
        int step = 0, before = 0, dir = 1, focus = 0; // focus: 0 the main button
        float in = 0.f, at = 0.f, leftAt = -10.f, panelFrom = 0.f; // panelFrom: when the panels began to be shown
        std::vector<int> path; // the steps that this console needs
        // Trying the example HOME.
        int lesson = 0, moves = 0, pick = 0, tab = 0;
        bool options = false;
        float lessonAt = -10.f, lessonDone = -1.f, pickAt = 0.f, tabAt = 0.f, optionsIn = 0.f, tabChanged = -10.f;
        // The HOME coming together.
        bool buildWait = false;
        float buildFrom = 0.f, buildAt = -1.f;
        int buildCards = 1, landed = 0;
        // The console turning on (5.7, CardsStart.cpp): the wave comes in, and then that.
        bool intro = false, boot = false; // the wave alone; until the HOME is whole
        bool asked = false, sounded = false; // its sound: looked for, begun
        float introT = 0.f, introWait = 0.f, waveIn = 1.f, rush = 0.f;
        std::vector<Fact> facts; // what is wrong
    };
    static constexpr float kTourHello = 5.6f; // what its beginning lasts
    static constexpr float kTourPanelEach = 3.6f; // each of Prisma's panels (the notices, twice)
    static constexpr int kTourTiles = 6, kTourTabs = 4;
    static inline const nxui::Rect kTourWindow{230.f, 178.f, 820.f, 370.f}; // the example HOME
    static inline const nxui::Rect kTourNotices{700.f, 480.f, 470.f, 50.f};  // how notices come in
    Tour m_tour;
    bool tourNeeded() const;
    bool tourCovers() const;
    bool tourOnline() const;
    std::pair<std::string, std::string> tourButtons() const;
    std::pair<nxui::Rect, nxui::Rect> tourButtonRects() const;
    void pumpTour();
    void planTour();
    void goTour(int step, int dir);
    void nextTour(int dir);
    void backTour();
    void skipTour();
    void repeatTour(); ///< from the Guide, on a console that has done it
    void leaveTour(bool restart);
    void pressTour(bool main);
    void pumpLesson();
    void lessonMove(int by);
    void lessonTab(int by);
    void handleTourInput(nxui::Input& in);
    void drawTour(nxui::Renderer& ren);
    void drawTourGround(nxui::Renderer& ren);
    void drawTourStep(nxui::Renderer& ren, int step, float age, float a);
    void drawTourHello(nxui::Renderer& ren, float age, float a);
    void drawTourTry(nxui::Renderer& ren, float age, float a);
    void drawTourMenu(nxui::Renderer& ren, const std::string& game, int kind, float k, float a);
    void drawTourGames(nxui::Renderer& ren, float age, float a);
    void drawTourClassics(nxui::Renderer& ren, float age, float a);
    void drawTourNative(nxui::Renderer& ren, float age, float a);
    void drawTourPorts(nxui::Renderer& ren, float age, float a);
    void drawTourMore(nxui::Renderer& ren, float age, float a);
    void drawTourPanel(nxui::Renderer& ren, float age, float a);
    void drawTourButtons(nxui::Renderer& ren, float a);
    /// The HOME coming together after it.
    enum class BuildPart { Ground, Bar, Tab, Focus, Info, Shine };
    bool tourBuilding() const;
    void pumpBuild();
    void endBuild();
    float buildFocusAt() const;
    float buildK(BuildPart part, int which = 0) const;
    bool buildCard(int i, nxui::Rect& r, float& ink) const;
    void drawBuildShine(nxui::Renderer& ren);
    void startIntro();
    void pumpIntro();
    void pumpStartWave();
    void skipIntro();
    void drawIntro(nxui::Renderer& ren);
    void drawIntroOver(nxui::Renderer& ren);
    float m_bootSoundUntil = -1.f; // the menu's music waits for it
    // Its work, and the package for somebody else (CardsTourSystem.cpp).
    struct PackJob;
    std::shared_ptr<PackJob> m_packJob;
    bool tourRehearsal() const;
    std::vector<Tour::Fact> tourFacts();
    void showCheck(); ///< all of them, from Settings
    void tourNotices(bool fromTop);
    void askRehearsal();
    void startRehearsal();
    void endRehearsal();
    void startPack();
    void stopPack();
    void pollPack();
    void addShareRows(CardsSheet::Section& s);
    // What's new, once per version (3.2, CardsWhatsNew.cpp).
    struct WhatsNew {
        struct Item { int group = 0; std::string icon, title, text; std::vector<std::string> lines; }; // 0 new, 1 better, 2 fixed
        bool open = false, read = false, checked = false, byButtons = false;
        int id = 0, lines = 0;
        std::string version;
        std::vector<Item> items;
        float in = 0.f, at = 0.f, scroll = 0.f, scrollTo = 0.f, most = 0.f, content = 0.f;
        TouchScroll finger;
    };
    WhatsNew m_whatsNew;
    bool loadWhatsNew(const std::string& path);
    void pumpWhatsNew();
    void openWhatsNew();
    void closeWhatsNew();
    void handleWhatsNewInput(nxui::Input& in);
    void drawWhatsNew(nxui::Renderer& ren);
    // The Guide (4.1, CardsGuide.cpp).
    struct Guide {
        struct Page { std::string scene, title, text; std::vector<std::vector<std::string>> rows; };
        struct Topic { std::string id, scene, title; std::vector<Page> pages; };
        bool open = false, straight = false; // straight: opened on a topic, so B leaves
        int focus = 0, topic = -1, page = 0, dir = 1;
        float in = 0.f, at = 0.f, focusAt = 0.f;
        std::vector<Topic> topics;
        std::map<const Page*, std::vector<std::string>> lines; // the words of each page, laid out
        // The pages side by side, going with the finger (4.8): how far to the
        // right the one on screen is, on its way back to 0.
        TouchScroll finger;
        float slide = 0.f;
        bool slid = false; // turned with the finger: the page does not come in, it is there
    };
    Guide m_guide;
    bool loadGuide();
    void openGuide(const std::string& topic = {}, int page = 0);
    void closeGuide();
    void pressGuide(int i);
    void turnGuide(int by);
    void backGuide();
    void handleGuideInput(nxui::Input& in);
    void drawGuide(nxui::Renderer& ren);
    void drawGuideCovers(nxui::Renderer& ren, float a);
    void drawGuidePage(nxui::Renderer& ren, int index, float age, float a);
    // The cards of the first time (4.1, CardsFirstTime.cpp).
    enum TipKind { TipCart, TipDrive, TipReceive, TipDs, TipTv, TipMusic, TipGallery, TipClassic, TipDisc, Tip3ds, kTipCount };
    struct Tips {
        bool open = false, bad = false, receiving = false, knowsReceive = false, online = false;
        int kind = -1, shown = 0, focus = 0; // kind: what is in front now; shown: the card
        float in = 0.f, at = 0.f, since = 0.f, lookedAt = 0.f, closedAt = -100.f, driveAsked = -100.f;
        std::uint64_t asked = 0; // the game for which `online` was looked at
    };
    Tips m_tip;
    int tipNow();
    void pumpTips();
    void closeTip(bool more);
    void handleTipInput(nxui::Input& in);
    void drawTip(nxui::Renderer& ren);
    // Album gallery and capture sharing (OmniLaunch-Mod, CardsShare.cpp).
    struct ShareShot {
        std::string path, name, date;
        bool video = false, audio = false, received = false;
        std::uint64_t size = 0;
        std::uint64_t game = 0; // the title it was taken in (0 = not a capture)
        std::array<std::uint8_t, 0x18> albumId{}; // a video of the Album: how the console calls it
        bool inConsole = false;                   // albumId is good
    };
    struct AlbumScan {
        std::vector<ShareShot> shots;
        std::map<std::uint64_t, std::string> names; // of the games in `shots`
    };
    struct AlbumGame { std::uint64_t id = 0; std::string name; int count = 0; };
    struct GalleryDateHeader { std::string date; float y = 0.f; int first = 0, count = 0; };
    struct GalleryDeleteResult { std::vector<std::string> deleted; std::size_t failed = 0; };
    struct ShareThumb {
        std::unique_ptr<nxui::Texture> tex;
        std::shared_ptr<nxui::DecodedImage> img;
        std::future<void> job;
        float at = 0.f;
        bool failed = false;
    };
    enum class AlbumFilter { Captures, Videos, Received, All }; // the albums, as shown
    bool m_shareOpen = false;
    bool m_shareAlbumMode = false;
    bool m_shareMusicMode = false;
    float m_shareK = 0.f;
    int m_shareStage = 0; // 0 choose captures, 1 choose device, 2 sending
    int m_shareFocus = 0, m_sharePeerFocus = 0;
    int m_sharePreview = -1, m_sharePreviewDrawIndex = -1, m_sharePreviewJobIndex = -1;
    float m_shareScroll = 0.f, m_shareAnnounceAt = 0.f, m_sharePreviewK = 0.f;
    float m_shareZoom = 1.f, m_sharePanX = 0.f, m_sharePanY = 0.f;
    bool m_shareStartedServer = false;
    bool m_sharePreviewFailed = false;
    bool m_galleryDeleteConfirm = false;
    bool m_galleryDeleting = false;
    AlbumFilter m_albumFilter = AlbumFilter::Captures;
    std::uint64_t m_albumGame = 0; // only the captures of this game (0 = all)
    std::vector<AlbumGame> m_albumGames; // the games of the album on screen
    std::map<std::uint64_t, std::string> m_albumGameNames;
    bool m_gamePanel = false; // the list of games to filter by
    int m_gamePanelFocus = 0;
    float m_gamePanelScroll = 0.f;
    bool m_gamePanelFree = false; // a finger moves the list
    TouchScroll m_gameFinger;
    int m_shareOnly = -1; // send just this one, whatever is marked (-1 = the marked ones)
    std::vector<ShareShot> m_shots;
    std::vector<ShareShot> m_albumShots;
    // The grid (3.1, CardsGallery.cpp): where each one is, from the top of the
    // first; it follows the finger, or the focus when the buttons are used.
    std::vector<nxui::Rect> m_tileAt;
    TouchScroll m_shareFinger;
    bool m_shareFree = false;          // the finger has the scroll
    bool m_shareRing = true;           // the buttons are being used: the focus shows
    bool m_shareMarking = false;       // choosing several: a tap marks
    float m_shareMarkK = 0.f, m_shareMovedAt = -10.f, m_scrubK = 0.f, m_galleryTab = 0.f;
    int m_sharePress = -1;             // the one under the finger, since when, how pressed it looks
    float m_sharePressAt = 0.f, m_sharePressK = 0.f;
    int m_shareSweep = -1;             // a long press marks, and drags the mark along
    bool m_shareSweepOn = true, m_shareScrub = false, m_sharePinch = false;
    std::vector<char> m_shareSweepWas;
    float m_sharePinchFrom = 0.f, m_shareScrubOff = 0.f;
    std::vector<nxui::Rect> m_gridFrom; // on its way from another size: where each was on screen
    float m_gridAt = -10.f, m_gridSwapAt = -10.f;
    bool m_gridClosing = false;         // closing the gap of what was deleted: the dates stay
    int m_gridSwapDir = 0;             // another album: the side it comes in from
    std::map<std::string, std::string> m_dateNames;
    void resetGalleryTouch();
    void layoutGallery();
    float galleryMost() const;
    int galleryCols() const;
    void setGalleryCols(int cols);
    void galleryRange(int& first, int& last) const;
    int galleryHit(float x, float y) const;
    const std::string& galleryDate(const std::string& date);
    void markShot(int index, bool on);
    void endMarking();
    void setAlbum(AlbumFilter album);
    void updateGallery(float dt);
    void handleGalleryInput(nxui::Input& in);
    void drawGallery(nxui::Renderer& ren, float a);
    std::vector<GalleryDateHeader> m_albumDateHeaders;
    std::vector<std::string> m_galleryDeletePaths;
    // The windows over it (3.2, CardsGalleryWindows.cpp).
    std::vector<std::string> m_galleryDeleteShown; // what the question is about, also while it leaves
    float m_galleryDeleteK = 0.f, m_galleryDeleteAt = 0.f;
    struct Farewell { std::unique_ptr<nxui::Texture> tex; nxui::Rect from; float at = 0.f; bool big = false; };
    std::vector<Farewell> m_farewells;  // deleted, on their way out
    nxui::Rect m_viewRect{};            // where the one on the whole screen was drawn
    float m_viewHeldUntil = -10.f;      // the next one waits outside until the deleted one leaves
    bool m_viewAlone = false;           // and comes in with nothing beside it
    void startFarewells(const std::vector<std::string>& paths);
    void drawFarewells(nxui::Renderer& ren, float a);
    struct SendView {
        struct Row { std::string name, detail; bool phone = false, usb = false; float since = 0.f; };
        int stage = 0, last = 1;        // as m_shareStage; the last one goes on while it leaves
        std::vector<Row> rows;
        int focus = 0, count = 0;
        const char* icon = "copy";
        const nxui::Texture* pic = nullptr;
        std::string what, who, state;   // "3 files · 12 MB", the device, how it goes
        float part = 0.f;
        bool asking = false, phone = false, noWifi = false;
    };
    SendView m_sendView;
    float m_sendViewK = 0.f, m_sendLookK = 1.f, m_sendPart = 0.f;
    std::map<std::string, float> m_peerSince; // when each device was found
    bool m_sendPeerPhone = false;
    void drawSendWindow(nxui::Renderer& ren, float a);
    std::vector<char> m_shareSel;
    std::future<void> m_shotList;
    std::future<void> m_sharePreviewJob;
    std::future<void> m_galleryDeleteJob;
    std::shared_ptr<GalleryDeleteResult> m_galleryDeleteResult;
    std::shared_ptr<AlbumScan> m_shotsFound;
    std::shared_ptr<nxui::DecodedImage> m_sharePreviewImg;
    std::unique_ptr<nxui::Texture> m_sharePreviewTex;
    std::shared_ptr<switchu::video::VideoPlayer> m_galleryVideoPlayer;
    bool m_galleryPausedMusic = false; // the music was playing when the video opened
    void closeGalleryPlayer();         // the player only; the music stays as it is
    std::map<int, ShareThumb> m_shareThumbs;
    std::shared_ptr<localsend::SendJob> m_sendJob;
    std::future<void> m_sendFuture;
    std::string m_sendPeer;
    void openShare(bool albumMode = false, int pickBg = 0);
    int m_sharePickBg = 0; // the Gallery chooses a background (Ronda 75): 1 picture, 2 default; 3 the picture of the person (4.9)
    int m_pickReturnSection = 0, m_pickReturnRow = 0; // the Settings row it came from
    // `report`: the ZIP of CardsReport.cpp, with the same window.
    void openMusicShare(const std::vector<std::string>& paths, bool report = false);
    bool m_shareReport = false;
    // Settings › System › Save report (CardsReport.cpp).
    struct ReportJob;
    std::shared_ptr<ReportJob> m_report;
    void startReport();
    // The same report to whoever makes Prisma HOME (Ronda 141), always asked first.
    struct ReportSend;
    std::shared_ptr<ReportSend> m_reportSend;
    void askSendReport();
    void sendReport();
    void pollReportSend();
    void pollReport();
    void startShareDiscovery();
    // One photo or video, whole screen (CardsViewer.cpp).
    void openSharePreview(int index, int step = 0);
    void closeSharePreview();
    void settleViewer();
    void updateViewer(float dt);
    void handleViewerInput();
    void showViewerBar();
    bool viewerCovers() const; // nothing of the grid is seen
    void drawViewer(nxui::Renderer& ren, float a);
    void drawViewerItem(nxui::Renderer& ren, int i, float x, float k, float a);
    float m_viewX = 0.f;             // how far from its place, in screens
    float m_viewZoom = 1.f;          // the zoom drawn, on its way to m_shareZoom
    float m_viewBarK = 0.f, m_viewBarUntil = 0.f;
    float m_viewReadyAt = -1.f, m_viewOpenedAt = 0.f;
    // Under the fingers (3.1): the picture goes with them, and lets go with their speed.
    enum class Hold { None, Wait, Row, Drop, Pan, Pinch, Seek, Strip };
    Hold m_viewHold = Hold::None;
    float m_viewStartX = 0.f, m_viewStartY = 0.f, m_viewPanFromX = 0.f, m_viewPanFromY = 0.f;
    float m_viewPanX = 0.f, m_viewPanY = 0.f;        // the pan drawn, as m_viewZoom
    float m_viewPanVX = 0.f, m_viewPanVY = 0.f;      // it glides after letting go
    float m_viewDropX = 0.f, m_viewDropY = 0.f;      // pulled down to close it
    float m_viewPinchLen = 1.f, m_viewPinchZoom = 1.f, m_viewPinchX = 0.f, m_viewPinchY = 0.f;
    float m_viewTapAt = -10.f, m_viewTapX = 0.f, m_viewTapY = 0.f;
    float m_viewStrip = 0.f;                         // the small ones below, in pictures
    TouchScroll m_viewFingerX, m_viewFingerY;
    bool m_viewSettled = false;
    // The ones beside it, decoded before they are asked for.
    struct ViewNext { std::shared_ptr<nxui::DecodedImage> img; std::future<void> job; };
    std::map<std::string, ViewNext> m_viewNext;
    void prepareNeighbours();
    void resetViewerTouch();
    int m_viewPlayerIndex = -1;      // whose video m_galleryVideoPlayer plays
    int m_viewOldIndex = -1;         // the one sliding away
    std::unique_ptr<nxui::Texture> m_viewOldTex;
    nxui::Rect shareTileRect(int index, float scroll) const;
    void requestGalleryDelete();
    void startGalleryDelete();
    void stopGalleryVideo();
    void applyAlbumFilter(bool keepPlace = false);
    static bool inAlbum(const ShareShot& shot, AlbumFilter album);
    std::string albumGameName(std::uint64_t id) const;
    void openGamePanel();
    void pickAlbumGame(int row);
    void handleGamePanelInput();
    void drawGamePanel(nxui::Renderer& ren, float a);
    void drawGalleryDelete(nxui::Renderer& ren, float a);
    int shareNeighbor(int index, int rows) const;
    void beginShareSend(int only);
    void toggleGalleryVideo();
    void closeShare();
    void startShareSend(int peerIndex);
    int shareSelectedCount() const;
    void pollShare();
    void handleShareInput();
    void drawShare(nxui::Renderer& ren);
    void fillSendView();
    float m_noticeSoundAt = -10.f;   // the owner's notice sound: last time it played
    float m_noticeDuckUntil = -10.f; // the music stays low until then
    bool m_noticeSounding = false;
    void playNoticeSound(float until);
    void playCartSound(bool in); // a game card or the games of a drive, in or out
    void updateNoticeSound(float dt);
    float m_miniTouchedAt = 0.f; // the mini player closes after a while untouched
    void drawToast(nxui::Renderer& ren);
    float m_toastAt = -10.f, m_toastChangedAt = -10.f, m_toastFromW = 0.f, m_toastW = 0.f;
    std::string m_toastIcon;
    std::function<void(nxui::Renderer&, float cx, float cy, float a)> m_toastArt; // a drawing instead of the icon
    void persistLastFocus();
    void finishAudioLoad();
    void pollPlaytime();
    void scheduleLeaveCapture(std::function<void()> afterCapture,
                              std::uint64_t previewSuspendedTitleId = 0);
    bool saveLeaveFrame(nxui::Renderer& ren);
    void updateLeaveSplashHandoff(float dt);
    bool leaveSplashActive() const { return m_leaveSplashPhase != LeaveSplashPhase::None; }
    void drawLaunch(nxui::Renderer& ren);
    void initPerfLog(bool isSwitch, bool isColdBoot);
    void flushPerfLog();
    void perfLine(const std::string& line);
    float sinceStartMs() const;
    void samplePerfFrame();

    // HomeNX batch 1 (E1-E11): pages, move mode, sheets.
    void goToPage(int page, int dir);
    void drawMoveHint(nxui::Renderer& ren);
    void openSystemTile(std::uint64_t id, bool nintendo = false); ///< nintendo: its own screen, if there are two
    // Controllers (CardsPads.cpp): who plays as whom, finding new ones, order.
    struct Pads;
    std::shared_ptr<Pads> m_pads;
    // Ronda 75: a notice when a controller connects (outside Mandos).
    struct PadWatch;
    std::shared_ptr<PadWatch> m_padWatch;
    void watchPadArrivals();
    bool padsOpen() const;
    void openPads();   ///< Controllers alone, in a window
    CardsSheet::Section padsSection();
    // The buttons of the controllers, changed here (CardsRemap.cpp).
    struct Remap;
    std::shared_ptr<Remap> m_remap;
    CardsSheet::Section remapSection();
    bool remapShown() const;
    void updateRemap(float dt);
    bool handleRemapInput(nxui::Input& in);
    void drawRemap(nxui::Renderer& ren, const nxui::Rect& area, float a, bool inIt);
    void startPads();  ///< that section came on screen
    void endPads();    ///< and left it
    // Ronda 81, parte 2: "Buscar" in the overlay's HOME menu leaves
    // config/OmniLaunch/overlay_ask.txt and presses HOME for it. Parte 4:
    // also its tiles Recibir, Música and Ajustes.
    enum class OverlayAsk { None, Pads, ReceiveOn, ReceiveOff, Music, Settings };
    OverlayAsk takeOverlayAsk();
    void pumpOverlayAsk();
    OverlayAsk m_overlayAsk = OverlayAsk::None;
    /// Ronda 81, parte 4: "No molestar" from the overlay's HOME menu
    /// (config/OmniLaunch/quiet.txt): notices without sound, buzz or light.
    bool quietNow();
    bool m_quiet = false;
    float m_quietReadAt = -100.f;
    bool m_overlayAskChecked = false; ///< looked once, right after starting
    void updatePads(float dt);
    bool padsBusy() const;
    bool handlePadsInput(nxui::Input& in);
    void drawPads(nxui::Renderer& ren, const nxui::Rect& area, float a, bool inIt);
    void startPadSearch();
    void stopPadSearch();
    void openPadMenu(int slot);
    void runPadMenu(int item);
    void runPadButton(int button);
    bool swapPads(int a, int b);
    void compactPads();        ///< no gaps: P1, P2, P3...
    void finishPadOrder();
    // Screens of their own opened from Settings (Ronda 74, CardsSettingsScreens.cpp):
    // external storage, SteamGridDB and updates.
    // Ronda 76: LocalSend and NFC (Settings › Connections), and the screen
    // size on the TV (Settings › Screen), drawn over the whole screen.
    enum class SubScreenKind { Storage, SteamGridDb, LocalSend, Nfc, TvSize, Faces };
    struct SubScreen;
    struct ScreenItem;
    std::shared_ptr<SubScreen> m_screen;
    bool screenOpen() const;
    void openScreen(SubScreenKind kind, bool fromSettings);
    void closeScreen(bool back = false); ///< back: to Settings, if it came from there
    void updateScreen(float dt);
    void handleScreenInput(nxui::Input& in);
    void drawScreen(nxui::Renderer& ren);
    void screenItems(std::vector<ScreenItem>& out);
    void runScreenItem(int item, int dir);
    void testSgdbKey();
    void startNfcRead();
    void drawTvSize(nxui::Renderer& ren, float a);
    void handleTvSizeInput(nxui::Input& in);
    // Settings › Updates (CardsSettingsUpdates.cpp, version 1.1): Prisma HOME
    // and the homebrew in one place, inside the section.
    struct Updates;
    std::shared_ptr<Updates> m_updates;
    bool updatesShown() const;
    void updateUpdates(float dt);
    void loadReleaseNotes();
    void pressUpdatesItem(int item);
    void pressHomebrewEntry(int entry);
    int homebrewEntries() const;   ///< rows of the homebrew list
    bool handleUpdatesInput(nxui::Input& in);
    void drawUpdates(nxui::Renderer& ren, const nxui::Rect& area, float a, bool inIt);
    void openUpdates(bool homebrew); ///< Settings on Updates
    /// Settings on the section with that key, the controller already in it.
    void openSettingsSection(const char* key);
    // Wi-Fi (CardsWifi.cpp): networks around, password, connecting.
    struct Wifi;
    std::shared_ptr<Wifi> m_wifi;
    bool wifiOpen() const;
    void openWifi(bool fromSettings);
    void closeWifi(bool back = false); ///< back: to Settings, if it came from there
    void updateWifi(float dt);
    void handleWifiInput(nxui::Input& in);
    void drawWifi(nxui::Renderer& ren);
    void chooseWifi(int row);
    void showWifiOptions(int row);
    void runWifiButton(int button);
    void runWifiAsk(int item);
    void askWifiPassword();
    void startWifiConnect(const std::string& password);
    void endWifiConnect();
    void drawWifiList(nxui::Renderer& ren, float a, float rise);
    // The network in use and how a saved one is set (3.1, CardsWifiDetails.cpp).
    void openWifiDetails();
    void openWifiSettings();
    void saveWifiSettings();
    void leaveWifiPage();
    void buildWifiLines();
    float wifiPageMost() const;
    void updateWifiPage(float dt);
    void typeWifiSetting(int act);
    void runWifiLine(int index);
    void handleWifiPage(nxui::Input& in);
    void drawWifiPage(nxui::Renderer& ren, float a, float k, float rise);
    void startMove();
    void finishMove(bool keep);
    void handleMoveInput();
    void saveConfig(const char* why);
    void startConfigSave(const char* why);
    void pollConfigSave();
    void collectConfigSave();
    bool configSaveRunning() const;
    bool saveConfigNow(const char* why);
    void flushConfigSave(const char* why);
    void openDotsMenu();
    bool handleDotsInput(nxui::Input& in);
    void drawDots(nxui::Renderer& ren);
    void openPowerMenu();
    void closePowerMenu();
    bool handlePowerInput(nxui::Input& in);
    void drawPower(nxui::Renderer& ren);
    // OmniLaunch glass for the Cards popups: blurred screen copy (taken once per
    // open) under a translucent tint, like the sheets.
    void drawGlassCard(nxui::Renderer& ren, const nxui::Rect& card, float radius, float a);
    bool m_popupBackdropValid = false;
    void openUsersSheet();
    void openNotificationsSheet();
    void openAchievementsSheet(std::uint64_t titleId);
    void openMusicSheet();
    void openNewsSheet();
    void loadSgdbKeyFromSd();
    void saveSgdbKey(const std::string& entered);
    void requestText(const std::string& title, const std::string& guide, const std::string& initial,
                     std::function<void(const std::string&)> onAccept, int maxLength = 128);
    void renameSelected();
    void openArtSheet(std::uint64_t titleId);
    void openTitlePicker(std::uint64_t titleId, const std::string& title,
                         SteamGridDbManager::ArtworkKind kind, const std::string& query = "",
                         bool retroLibrary = false);
    void applyPickerCandidate(const SteamGridDbManager::BrowseResult& browse,
                              const SteamGridDbManager::Candidate& candidate);
    void downloadSingleTitleArt(std::uint64_t titleId, const std::string& title, bool quiet = false);
    bool singleArtRunningFor(std::uint64_t titleId) const;
    void startSaveAll(bool forceAll);
    bool saveAllRunning() const;
    void maybeShowTutorial();
    bool overlayActive(bool ignoreFetch = false) const;
    std::vector<CardsSheet::Section> settingsSections();
    // Settings by group (CardsSettings*.cpp): each adds its sections to `all`,
    // then arrangeSettings sorts the rows to where one would look for them.
    using SettingsMap = std::map<std::string, CardsSheet::Section>;
    void addTabsSettings(SettingsMap& all);
    void addHomeSettings(SettingsMap& all);
    void addLookSettings(SettingsMap& all);
    void addSoundSettings(SettingsMap& all);
    void addConsoleSettings(SettingsMap& all);
    void addAboutSettings(SettingsMap& all);
    void addInternetSettings(SettingsMap& all);
    void addBluetoothSettings(SettingsMap& all);
    void addBatterySettings(SettingsMap& all); // 2.8, CardsBattery.cpp
    void addImagesSettings(SettingsMap& all);
    void arrangeSettings(SettingsMap& all);
    void reopenSettings();
    // Settings rows shared with Classic Settings layout.
    void openSettingsAt(int section, int row);
    // Seven presses on the version in About (4.7, CardsEgg.cpp).
    void knockEgg();
    void handleEggInput(nxui::Input& in);
    void drawEgg(nxui::Renderer& ren);
    struct Egg { int knocks = 0; float knockedAt = -10.f, at = 0.f, in = 0.f; bool open = false; } m_egg;
    void leaveSheetHome(); ///< HOME pressed with a sheet open
    std::vector<CardsSheet::Category> settingsPlaces(); ///< the start screen of Settings
    CardsSheet::Profile settingsProfile(); // who and which console (Ronda 73)
    void openSubSheet(std::string title, std::vector<CardsSheet::Section> sections);
    // B on the sheet just opened goes to `run`, not out: one step back, always
    // (2.6). For sheets that are neither of Settings nor of the + menu.
    struct SheetBack { std::string title; std::function<void()> run; } m_sheetBack;
    void sheetBackTo(std::function<void()> run) { m_sheetBack = {m_sheet.title(), std::move(run)}; }
    void openMenuMusicSheet(); // the songs of the menu (Settings > Sound)
    // Ronda 75/78: the tags, length and small cover of the owner's songs,
    // read on the pool and kept while the menu runs (Settings lists and the
    // Music app share it).
    SongLibrary m_songs;
    void pumpSongInfo();
    // Ronda 75: Settings > Background picture / Default background open the
    // Gallery to choose (1 = background picture, 2 = default background).
    void openBackgroundGallery(int which);
    void pickBackground(int index); // a picture of m_shots, or -1 for none
    void leaveBackgroundGallery();
    std::string pickedBackground() const;
    bool pickable(const ShareShot& shot) const;
    // Settings › Bluetooth (CardsBluetooth.cpp): the switch, the search and the
    // devices, all in the page; its rows follow what the console says.
    std::vector<CardsSheet::Row> bluetoothRows();
    void pumpBluetoothPage();
    void bluetoothMenu(int index, bool paired);
    struct BluetoothPage {
        struct Device { std::array<std::uint8_t, 6> address{}; std::string name; bool connected = false; };
        bool ready = false, on = false, searching = false, searched = false, shown = false;
        std::vector<Device> paired, found;
        std::array<std::uint8_t, 6> joining{}; // asked to connect, not there yet
        float joinAt = -100.f, lookAt = -10.f;
        std::string said;                      // what the rows on screen were made from
    } m_bt;
    void readBluetooth();
    void openPadTest();
    void openTimezonePicker(const std::string& filter);
    void readZoneOffsets(); ///< Ronda 76: each zone's UTC difference, once, in the background
    void openDateTimeEditor();
    void startWallpaper();
    void pumpWallpaper();
    void waitWallpaper();

    home::HomeCore& m_core;
    AudioManager& m_audio;
    CardsCatalog m_catalog;
    SystemMessages m_sysMsg;

    nxui::Font m_font;
    nxui::Font m_fontSmall;
    nxui::Font m_fontTitle;
    CardsChrome m_chrome;
    CardsArt m_art;
    // Page snapshot (issue #4 on Cards): icons and covers of the last shown
    // cards of each page, read when the page opens, written once it settles.
    CardsSnapshotCache m_snapCache;
    std::vector<SnapItem> m_snapItems; // read, waiting for the catalogue
    std::vector<SnapItem> m_snapKept;  // every image read for m_snapPage, written back until re-decoded
    bool m_listSeen = false; // the first list of games is in, or the owner has already moved
    std::uint64_t m_deferredPageFocus = 0; // HOME focus waiting on asynchronous NRO metadata
    int m_snapPage = -1;               // page m_snapItems / the read belong to
    void requestPageSnapshot(int page);
    void pumpPageSnapshot(int first, int last, int landFirst, int landLast);
    int landingIndex() const;
    // Network state read on a worker (pollNetState); the frame never waits on nifm.
    void pollNetState();
    bool m_netOnline = false;
    float m_netStateNext = 0.f;
    std::future<void> m_netStateFuture;
    std::shared_ptr<std::atomic<bool>> m_netStateResult;
    StatusSnapshot m_status;
    std::unique_ptr<nxui::Texture> m_avatar;
    // The person, big, at the start of Settings > Home (4.9, CardsProfile.cpp): who
    // it is, what has been played, and the picture, which can be changed for one of
    // the Gallery or one of those of the console.
    struct ProfileFacts { std::string name, console, total, week, games, top, topTime; };
    struct FaceJob { std::atomic<bool> done{false}; std::vector<std::uint8_t> pixels; bool saved = false; };
    CardsSheet::Profile m_who; // as it was last asked
    float m_whoAt = -10.f;
    std::unique_ptr<nxui::Texture> m_face;      // m_avatar, 256 on a side
    std::vector<std::uint8_t> m_faceData;       // the file it comes from, for that
    std::string m_facePath;
    std::shared_ptr<FaceJob> m_faceLoad, m_faceMake;
    bool m_faceStale = true;
    float m_faceAt = -10.f;
    CardsSheet::Row profileRow();
    void drawProfile(nxui::Renderer& ren, const nxui::Rect& r, float a, bool focus, const ProfileFacts& facts);
    const nxui::Texture* bigFace();
    void askFace();
    void useAccountFace();
    void makeFace(std::function<std::vector<std::uint8_t>()> picture);
    void pumpFace();
    struct FaceView;
    std::shared_ptr<FaceView> m_faces;
    void openFaces();
    void stopFaces();
    void updateFaces();
    void handleFacesInput(nxui::Input& in);
    void drawFaces(nxui::Renderer& ren, float a);
    float m_statusTimer = 0.f;
    static constexpr int kKeepAllCoversUpTo = 48;
    // Focus zone: the card row, the top bar (UP from the row) or the panel
    // (DOWN from the row: 0 = Play/Resume pill, 1 = "..." options circle).
    touch::Gesture m_touch;
    std::vector<std::uint64_t> m_touchPageIds;
    std::vector<std::uint64_t> m_lastRenderedTouchPageIds;
    bool m_touchWasVirtual = false;
    bool m_topZone = false;
    int m_topIndex = static_cast<int>(TopButton::User);
    bool m_panelZone = false;
    int m_panelIndex = 0;
    bool m_closeConfirmQueued = false;  // card options -> Close software
    bool m_hekateQueued = false;        // power dialog -> Restart to Hekate (E5)
    // E4 delete. The worker writes only the atomics and the result fields,
    // which are read after the future is ready.
    std::uint64_t m_deleteConfirmId = 0;  // card options -> Delete software
    std::shared_ptr<ProgressDialog> m_deleteProgress;
    std::future<void> m_deleteFuture;
    std::atomic<std::uint64_t> m_deleteDone{0};
    std::atomic<std::uint64_t> m_deleteTotal{0};
    std::uint32_t m_deleteResult = 0;
    int m_deleteSdRemoved = 0;
    std::string m_deleteSdFailure;
    std::uint64_t m_deleteTitleId = 0;
    std::string m_deleteTitle;
    bool m_deleteRemoveSd = true;
    // Live frontend switch (D2): queued by the style sheet, then a short fade
    // to black before home::switchFrontend.
    bool m_switchQueued = false;
    float m_inputDt = 1.f / 60.f; ///< this frame's time, for held-button timing
    void drawHintChips(nxui::Renderer& ren, const std::string& pageLabel);
    home::HomeStyle m_switchTarget = home::HomeStyle::Classic;
    float m_switchFade = -1.f;  // < 0: not fading
    // Arrived by a switch: ignore buttons until everything has been released,
    // so the press that confirmed the switch does nothing here.
    bool m_waitRelease = false;
    float m_fadeIn = 1.f;  // 1 -> 0 over the first frames after a switch
    int m_logImmediateFrames = 3; // unbuffered log for the first frames
    // Settings saves run on the pool, one at a time; a change made while one
    // is writing is saved (latest values) when it finishes.
    // Synchronous saves bump the generation; a queued snapshot whose
    // generation is no longer current skips its write.
    struct ConfigWriter {
        std::mutex mutex;
        std::uint64_t generation = 0;
    };
    std::shared_ptr<ConfigWriter> m_configWriter = std::make_shared<ConfigWriter>();
    std::future<void> m_configSaveFuture;
    bool m_configSaveDirty = false;
    const char* m_configSaveWhy = "cards settings";
    // Background cross-fade.
    std::uint64_t m_bgId = 0;
    std::uint64_t m_bgPrevId = 0;
    float m_bgChangedAt = 0.f;
    // Short message under the top bar.
    std::string m_toast;
    float m_toastUntil = 0.f;
    float m_detailChangedAt = 0.f;
    // The logo under the row: the one shown, and the one on its way out.
    std::uint64_t m_logoId = 0, m_logoPrevId = 0;
    float m_logoA = 0.f, m_logoPrevA = 0.f;
    float m_logoLeftAt = -10.f;
    float m_titleWaitedAt = -10.f; // last time the title kept out of its logo's way
    std::shared_ptr<OverlayDialog> m_userSelect;
    // SteamGridDB key sent from a phone (QR pairing), shown in m_userSelect.

    // Pages (E1): the shown page and the focus kept per page.
    int m_page = 0;
    float m_pageIn = 1.f;   // 0 -> 1 page slide
    int m_pageDir = 1;
    // Move mode (E2).
    bool m_moving = false;
    // 4.5: ZL + ZR lift the tab one is in; ZL / ZR, the stick or the D-pad carry
    // it, and both again (or A, or B) put it down (CardsTabMove.cpp). One alone waits a moment for the other.
    struct TabMove {
        bool on = false, changed = false;
        float k = 0.f, v = 0.f;              // how far the screen has gone down
        int ask = 0;                         // -1 ZL, 1 ZR, pressed and not done yet
        float askAt = 0.f;
        int from = -1, stepped = 0;          // the last tab change or step, to take it back
        float doneAt = -10.f;
        float up = 0.f, upV = 0.f;           // how far the name itself is up: livelier than the screen
        float width = 0.f;                   // its name's
        float gap = -1.f, gapV = 0.f;        // the width of its place in the row; -1: its name's
        float shakeAt = -10.f;               // it cannot go there
        int page = -1;                       // the lifted one
        struct Seat { int page; float x, v, to; };
        std::vector<Seat> seats;             // where each tab is in the row (without its scroll)
        float dt = 1.f / 60.f;
    } m_tabMove;
    bool handleTabButtons();                 // true: the frame's input was for the tabs
    void dropTab();
    void updateTabMove(float dt);
    float tabSeat(int page, float to);
    float tabRoom(float width, bool eased);
    float tabShake() const;
    void drawTabMove(nxui::Renderer& ren, float x0, float x1, float scroll, float y, float gap);
    // 4.9: what the owner leaves in the row under the cards (CardsDock.cpp). Y, or
    // a finger that stays, lifts an icon; a place opens below for it.
    struct Dock {
        enum class Phase { Rest, Held, Landing, Back, Gone } phase = Phase::Rest;
        AppConfig::CardsPrefs::DockItem item;   // the lifted one
        int was = -1;                           // its place among `units`; -1: it comes from the row above
        std::vector<std::uint64_t> units;       // the others in their order; 0: Settings and Power
        int at = 0;                             // before which of them it would go
        bool finger = false, travelled = false; // a finger has it, and has taken it somewhere
        bool out = false;                       // let go here it leaves the row
        nxui::Rect home;                        // where it was lifted from
        float x = 0.f, y = 0.f, side = 0.f, vx = 0.f, vy = 0.f, vs = 0.f;
        float k = 0.f, kv = 0.f;                // how much of all this shows
        float phaseAt = -10.f, landAt = -10.f, shakeAt = -10.f, fullAt = -10.f;
        std::uint64_t landId = 0;
        float pressAt = -1.f;                   // a finger is still on an icon since then
        int pressCard = -1, pressPlace = -1;
        struct Seat { std::uint64_t key; float x, v, to; };
        std::vector<Seat> seats;                // while they make room; empty: each in its place
    } m_dock;
    bool dockHeld() const { return m_dock.phase == Dock::Phase::Held; }
    int pinCount() const;
    int pinAtPlace(int place) const;            // which one of them is there; -1: Settings or Power
    bool liftCard(int index, bool finger = false);
    bool liftPin(int pin, bool finger = false);
    void liftDock(AppConfig::CardsPrefs::DockItem item, const nxui::Rect& from, int was, bool finger);
    void dropDock();
    void cancelDock();
    void removeDock();
    void handleDockInput();
    bool watchDockFinger(const nxui::Input& in, int card, int place, bool still);
    void updateDock(float dt);
    std::vector<std::uint64_t> dockUnits() const;
    std::vector<std::pair<std::uint64_t, float>> dockPlaces(float* gap, float* end) const;
    float dockSeat(std::uint64_t key, float to) const;
    float dockCloseX() const;
    float dockShake() const;
    void drawDock(nxui::Renderer& ren);
    void drawDockIcon(nxui::Renderer& ren, const AppConfig::CardsPrefs::DockItem& item, const nxui::Rect& r, float a);
    void drawDockLift(nxui::Renderer& ren);
    AppConfig::CardsPrefs::DockItem dockItemOf(const CardEntry& card) const;
    const nxui::Texture* dockIcon(const AppConfig::CardsPrefs::DockItem& item);
    // The rest of the dock: opening one, its small menu and its line in the + menu.
    void activateDock(int pin);
    void openDockMenu(int pin);
    void addDockOption();
    // "Adjust background" (OmniLaunch-Mod): pan and zoom the title's art.
    bool m_framing = false;
    float m_frameShown = 0.f; // over a background for everything: how much it is there
    void drawArtBeingPlaced(nxui::Renderer& ren, float dt);
    std::uint64_t m_frameId = 0;
    float m_frame[3] = {0.f, 0.f, 1.f};
    void startFraming(std::uint64_t titleId);
    void handleFramingInput(float dt);
    void drawFramingHint(nxui::Renderer& ren);
    bool m_libraryOpen = false;
    int m_libraryPage = AppConfig::CardsPrefs::kGames;
    bool m_receiveAsking = false;
    std::shared_ptr<std::atomic<int>> m_netBarsResult; // Wi-Fi signal read with the net state
    float m_tabScroll = -1.f;        // page tab row scroll (many pages)
    int m_lastChargerType = -1;
    bool m_usbPromptPending = false;  // the "connected to a computer?" question waits for a settled HOME
    float m_usbWaitSince = -1.f;
    void pollUsbPrompt();
    void openLiveTv();
    void launchRom(const CardEntry& card, const online::Start* online = nullptr);
    bool sayBadName(const CardEntry& card);
    // The date of the console is wrong (version 2.5, CardsSystemUpdate.cpp).
    static bool clockWrong();
    void pollClock();
    void fixClock();
    bool m_clockAsked = false;
    std::shared_ptr<std::atomic<int>> m_clockFix; // 0 asked for, 1 done, -1 failed
    // Play with others (versions 2.4 and 2.5, CardsOnlinePlay.cpp).
    struct OnlinePlay {
        enum State { Looking, Ready, Offline, Failed };
        struct Answer {
            State state = Failed;            // of the public list
            std::vector<online::Room> rooms; // all of them, the nearby ones first
        };
        std::uint64_t id = 0;        // the ROM its sheet, or the join, is about
        std::string path;
        std::vector<online::Room> rooms; // of that ROM
        State state = Looking;
        float wait = 0.f;            // until the list is looked at again
        float watchAt = 15.f;        // and until friends are looked for (m_time)
        bool useCode = true;
        std::future<Answer> look;
        std::future<bool> check;     // is the emulator new enough?
        online::Start start;         // what waits for that answer
        std::set<std::string> said;  // friends' rooms already told
        bool saidRead = false;
        std::string newFriend;       // a code just typed: its name is next
    } m_online;
    std::string onlineCore(const CardEntry& card) const;
    void tellPlace(); // which place's music sounds (CardsPlaces.cpp)
    void openOnlinePlay(std::uint64_t titleId);
    void showOnlineSheet(int row);
    bool onlineSheetOpen() const;
    void pollOnlinePlay(float dt);
    void takeOnlineAnswer(OnlinePlay::Answer a);
    void lookForRooms();
    void waitOnlinePlay();
    void askHost(bool nearby);
    void askJoin(const online::Room& room, const online::Friend* who);
    void beginOnline(const online::Start& start);
    bool launchOnlineRom(std::uint64_t id, const std::string& path, const online::Start& start);
    void onlineNotice(const char* title, const char* titleText, const char* body, const char* bodyText);
    // Friends (version 2.5, CardsFriends.cpp).
    const std::string& myFriendCode();
    std::vector<online::Friend> friends() const;
    void openFriendsSheet(bool fromSettings, int row = 0);
    void addFriend();
    void nameFriend(const std::string& code);
    void askForgetFriend(const std::string& code);
    void askNewCode();
    void pollFriends();
    void tellFriendRooms(const std::vector<online::Room>& rooms, bool listed);
    std::string m_leaveRomPath;
    mutable bool m_runningRomRead = false;      // running_rom.txt read (once per menu)
    mutable std::uint64_t m_runningRomId = 0; // the ROM handed to the core being launched
    void confirmPowerAction(int sel);
    void doPowerAction(int sel);
    // Turning off or restarting, without a dry cut (CardsHomePower.cpp): the
    // open game closes, the external storage is ejected, the screen fades to
    // black and only then `go` runs. `canceled`: the owner stayed instead.
    void startPowerOut(bool restart, std::function<void()> go, std::function<void()> canceled = {});
    void tickPowerOut();
    void drawPowerOut(nxui::Renderer& ren);
    void endPowerOut();
    bool poweringOut() const { return m_powerOut.step != PowerOut::Step::None; }
    struct PowerOut {
        enum class Step { None, Game, Drive, Ask, Fade, Go, Gone };
        Step step = Step::None;
        bool restart = false;
        bool drive = false;   // there is one: the second line says so
        float startedAt = 0.f, stepAt = 0.f, polledAt = 0.f, canceledAt = 0.f;
        float in = 0.f, black = 0.f;
        int blackFrames = 0;
        std::function<void()> go, canceled;
    } m_powerOut;
    bool atLastGame() const;
    void noteUse(std::uint64_t id);
    void goToLastGame();
    void focusInsertedGameCard();
    void trackGameCards(bool firstLoad);
    std::vector<std::uint64_t> m_insertedCards; // game cards in the slot at the last look
    std::uint64_t m_gameCardFocus = 0;           // a card just inserted, to focus
    bool m_gameCardsSeen = false;      // last cable type seen (USB prompt)
    homeled::Controller m_homeLed;
    float m_touchedAt = 0.f, m_unseenOf = 0.f; // the last press, and the notice already looked at
    bool m_unseen = false; // it came with nobody there
    rumble::Notifier m_rumble;        // soft taps on the controller for notices
    void notifyBuzz();    // HOME button light while Receive files listens
    float m_receiveDoneAt = -100.f;   // files just arrived (the light flashes)
    void updateHomeLed();  // sys-clk answered when the quick settings opened   // the background "accept?" question is on screen
    bool m_returnToLibrary = false; // set by loadReturnState, used at the first catalog load
    // Where the last launch started (OmniLaunch-Mod): the page, the focused
    // card and the bottom-bar shortcut, so the return lands there again.
    struct ReturnOrigin {
        bool valid = false;
        int page = 0;
        std::uint64_t focusId = 0;
        int panel = -1; // bottom-bar index when launched from there
    } m_returnOrigin;
    // Mini player (OmniLaunch-Mod): L / R drop a small player from the top.
    // While it is open the controller drives only it.
    void openMiniPlayer();
    void closeMiniPlayer();
    void handleMiniPlayerInput();
    void drawMiniPlayer(nxui::Renderer& ren);
    bool m_mini = false;
    float m_miniK = 0.f, m_miniV = 0.f, m_miniLastT = 0.f, m_miniOpenAt = 0.f;
    float m_miniPressAt = -10.f;
    int m_miniPressed = -1; // 1 previous, 2 play / pause, 3 next, 6 heart: a short press flash
    int m_miniFocus = 2;    // the focused control (same numbers)
    float m_miniHeartAt = -10.f;     // the heart grows a little when it fills (Ronda 79)
    nxui::Rect m_miniBox{};          // where it was drawn, for the finger
    float m_miniBtnX[4] = {};        // heart, previous, play / pause, next (centres)
    bool handleMiniPlayerTouch();
    void miniPress(int which); // 1 previous, 2 play / pause, 3 next, 6 heart (others as before)
    std::unique_ptr<nxui::Texture> m_miniCover;
    std::shared_ptr<nxui::DecodedImage> m_miniCoverImg;
    std::future<void> m_miniCoverJob;
    std::string m_miniCoverFor;
    float m_miniCoverAt = 0.f;
    // Row reflow (OmniLaunch-Mod): when the list changes (a game card in or
    // out), cards glide from where they were and new ones rise in.
    void beginReflow(const std::vector<std::uint64_t>& before);
    std::map<std::uint64_t, float> m_reflowOff; // index offset at the start
    std::vector<std::uint64_t> m_reflowNew;
    float m_reflowAt = -10.f;
    float m_reflowShift = 0.f;          // how far the row itself jumped with the change, in cards
    std::uint64_t m_reflowGrow = 0;     // a card that takes the focus with the change: it grows into it
    // Games on a USB drive (CardsUsbGames.cpp): they drop in from the top like
    // cartridges when the drive goes in, one after another, and leave the same
    // way when it comes out.
    void trackUsbGames(bool firstLoad, const std::vector<std::uint64_t>& rowBefore, float scrollBefore);
    void startUsbArrival();
    bool usbCardRect(std::uint64_t id, nxui::Rect& r) const; // false = not in yet
    void drawUsbLeaving(nxui::Renderer& ren);
    struct UsbDrop { std::uint64_t id; float at; };
    struct UsbGhost { std::uint64_t id; nxui::Rect rect; float at; };
    std::vector<std::uint64_t> m_titlesSeen;  // every title at the last look
    std::vector<std::uint64_t> m_usbGames;    // the ones on a drive
    std::vector<std::uint64_t> m_usbWaiting;  // arrived, not shown yet
    int m_dropPage = AppConfig::CardsPrefs::kGames; // where they fall
    bool m_dropHeld = false;                  // not all of them are listed yet
    std::vector<UsbDrop> m_usbDrop;           // falling into place
    std::vector<UsbGhost> m_usbGhosts;        // on their way out
    std::vector<std::uint64_t> m_usbRowBefore; // the row as it was on screen when they arrived
    float m_usbScrollBefore = 0.f, m_usbRowAt = -1.f;
    float m_usbHoldUntil = -1.f;              // waiting for the icons of the ones about to fall
    float m_usbBusyUntil = -1.f;              // no reload of the list while they move
    float m_usbLandsAt = -1.f;                // when the last one lands (the sound)
    float m_usbLeftSoundAt = -10.f;           // one sound for all that leave together
    float m_cartInstalledAt = -100.f;         // a copy from the card just ended: not "taken out"
    bool m_returnFileCleared = false; // return_view.txt is removed once this menu has really run
    // B in a sheet or picker opened from the + menu comes back to the + menu
    // (OmniLaunch-Mod), on the option it was opened from.
    struct CardOptReturn {
        bool valid = false;
        int tab = 0, sel = 0;
        std::uint64_t id = 0;
    } m_cardOptReturn;
    bool m_pickerWasActive = false;
    bool m_pickerRetro = false; // it shows the libretro library, not SteamGridDB
    std::uint64_t m_pickerFromArtSheet = 0; // the picker was opened from the Images sheet
    void openMoveToTabSheet(std::uint64_t titleId);
    void reopenCardOptions();
    ReturnOrigin m_launchOrigin; // set by a bottom-bar shortcut just before it launches
    float m_launchOriginAt = -10.f;
    bool m_batteryKnown = false;
    float m_chargeAnimAt = -100.f;
    float m_unlockEnterAt = -100.f; // the HOME row rises in after an unlock
    unsigned m_receiveSerial = 0;
    int m_receivePhase = -1;
    std::unique_ptr<localsend::Server> m_receiver;
    float m_libraryIn = 0.f;     // open animation 0..1
    TouchScroll m_rowFinger;     // the row under a finger (3.1), and gliding after it
    float m_rowV = 0.f;          // cards per second
    bool m_rowGlide = false;
    float m_libraryScroll = 0.f; // first visible column (smoothed)
    float m_libraryOutAt = -1.f; // since when it is going away
    TouchScroll m_libraryFinger; // a finger on its columns
    bool m_libraryFree = false;  // and it has the scroll
    void leaveLibrary();
    void updateLibraryOut();
    bool m_playtimeSortDeferred = false;
    int m_moveFrom = -1;
    std::vector<std::uint64_t> m_moveBackup;
    // Sheets (E3-E7, E11), quick settings (E6), text entry (E9 part), picker (G2).
    CardsSheet m_sheet;
    CardsMusicSheet m_musicSheet;
    CardsNewsSheet m_newsSheet;
    std::shared_ptr<TextEntryScreen> m_text;
    std::shared_ptr<ProfileCarouselScreen> m_profiles; // HomeNX account picker (same as Classic)
    std::shared_ptr<SteamGridDbPickerScreen> m_picker;
    std::shared_ptr<ControllerTestScreen> m_padTest; // Settings > controller test (Classic's screen)
    // A sub-sheet opened from Settings: B on it returns to this Settings spot.
    std::string m_subSheetTitle;
    int m_settingsReturnSection = 0;
    int m_settingsReturnRow = 0;
    // Wallpaper (one picture behind everything). Decoded on the pool, uploaded
    // here on the main thread; m_wallPath is what is shown.
    std::string m_wallPath;
    std::unique_ptr<nxui::Texture> m_wallTex;
    // The one choice of background (3.3; it was two, that looked the same).
    enum class Bg { Covers, Waves, Picture };
    Bg background() const;
    void chooseBackground(Bg which);
    bool wavesSeen() const;              // the wave shows somewhere: its form and colour can be chosen
    bool drawFixedBackground(nxui::Renderer& ren, float a); // the waves always behind; false: not them
    bool previewBackground(nxui::Renderer& ren, float a);   // behind Settings while it is being chosen
    std::shared_ptr<nxui::DecodedImage> m_wallImage;
    std::shared_ptr<std::string> m_wallPending; // path the running job decodes
    std::future<void> m_wallJob;
    nxui::Theme m_overlayTheme = nxui::Theme::dark();
    nxui::Font m_fontIcons;
    // Welcome tutorial (E9, C-UI-1): 0 = hidden, else card 1..4.
    int m_tutorialCard = 0;
    float m_tutorialIn = 0.f;
    // Achievements newly earned while away, said once on arrival (E11).
    // An overlay was open this frame: its press must not reach the row.
    bool m_overlayLatch = false;
    // "..." popover (CardsNX layout): row 0 = page chips, rows 1.. = 4-wide tiles.
    struct DotsTile {
        std::string label;
        const char* icon;
        nxui::Color color;
        std::function<void()> run;
    };
    std::vector<DotsTile> m_dotsTiles;
    // Media apps fetched on first use (TikTok, BrowseNX): one at a time, with a
    // progress dialog (what it does, percentage, Cancel). The card id of the
    // fetch is opened when it arrives and nothing else has taken the screen.
    home::AppFetch m_fetch;
    std::shared_ptr<ProgressDialog> m_fetchProgress;
    std::uint64_t m_fetchCardId = 0;
    std::shared_ptr<std::atomic<bool>> m_achievementsCancel;
    void startAppFetch(const CardEntry& card);
    bool beginFetch(std::uint64_t cardId, const std::string& name, const std::string& url, const std::string& dest, const std::string& sha256 = {},
                    const home::AppFetch::Release& release = {});
    std::string m_fetchCore, m_fetchSystem; ///< what is being downloaded is this emulator
    void offerEmulator(std::uint64_t rom, const std::string& system, const std::string& core);
    bool emulatorArrived(bool ok, std::uint64_t rom);
    void pollBrowserDownload();
    void stopBrowserDownload(); ///< cancel and wait (onDestroy, quiesce)
    bool m_dotsOpen = false;
    float m_dotsIn = 0.f;
    int m_dotsRow = 1;
    int m_dotsCol = 0;
    bool m_powerOpen = false;
    float m_powerIn = 0.f;
    int m_powerSel = 0;
    // Dedicated card options modal (+)
    struct CardOptionItem {
        std::string label;
        std::string about;      // what it does, under its name
        const char* icon = nullptr;
        std::function<void()> run;
        bool danger = false;
        bool primary = false;
        bool half = false;      // shares its line with the next one, if that one does too
        bool opens = false;     // a sheet with more to choose
        bool stays = false;     // a setting: the menu stays open
        int picture = 0;        // a tile with the picture itself: 1 icon, 2 cover, 3 background, 4 logo
        int group = 0;          // 0 main, 1 organise, 2 pictures, 3 more, 9 delete (OmniLaunch-Mod)
        int tab() const { return group == 1 || group == 2 ? group : 0; }
    };
    int m_optGroup = 0;
    bool m_cardOptSwitching = false; // the same window, its list made again
    int m_cardOptTab = 0;            // 0 actions, 1 organise, 2 pictures, 3 information
    int m_cardOptDir = 0;            // the side its content comes from
    float m_cardOptTabX = -1.f; // the light of the chosen tab, on its way
    TouchScroll m_cardOptFinger; // the list goes with it, and glides after it (4.8)
    bool m_cardOptFree = false;  // and stays where it was left
    std::vector<int> m_cardOptTabs;  // the ones it has
    std::vector<nxui::Rect> m_cardOptTabRects;
    /// Where each item goes, from the top of the list; the height of all.
    float layoutCardOptions(std::vector<nxui::Rect>& out);
    float m_cardOptListIn = 1.f;     // the soft entrance of a tab
    float m_cardOptScroll = 0.f; // px
    void addReceiveOptions(std::vector<CardOptionItem>& items);
    bool m_cardOptOpen = false;
    float m_cardOptIn = 0.f;
    int m_cardOptSel = 0;
    std::vector<CardOptionItem> m_cardOptItems;
    int m_cardOptIndex = -1;
    std::uint64_t m_cardOptTitleId = 0;
    std::string m_cardOptTitle;
    std::string m_cardOptVersion;
    std::string m_cardOptAuthor;
    bool m_cardOptIsHomebrew = false;
    bool m_cardOptSystem = false;
    // This activation was a fast return: no automatic welcome tour.
    bool m_tutorialBlocked = false;

    int m_selected = 0;
    float m_scroll = 0.f;
    float m_time = 0.f;
    float m_repeatTimer = 0.f;
    int m_repeatDir = 0;
    bool m_launching = false;
    // Seconds since a launch/resume command was sent. The launcher closes the
    // menu on success; if it did not (enqueue failure), input comes back.
    float m_launchElapsed = 0.f;
    // Launch animations (HomeNX D4, C-UI-17 partial).
    bool m_leaving = false;
    bool m_leaveIsResume = false;
    float m_leaveT = 0.f;
    float m_leaveDur = 0.45f;
    float m_leaveHold = 0.f;    // seconds more with the art, for the tab's sound
    bool m_leaveSound = false;  // that sound plays
    int m_startSoundPage = -1;  // the tab whose sound is loaded
    void playStartSound();
    void watchStartSound();
    int m_leaveIndex = -1;
    std::uint64_t m_leaveTitleId = 0;
    std::uint64_t m_leaveAppId = 0; // what really opens, when it is not the card itself (Vista); 0 = the card
    AccountUid m_leaveUid = {};
    std::string m_leaveHomebrewPath;
    bool m_refreshQueued = false;
    bool m_audioStarted = false;
    bool m_playtimeQueued = true;
    int m_refreshDelayFrames = 0;

    // Wake lock screen: Classic's widget (three presses of one button), raised
    // on sleep and wake. Replaces the D1a wake guard.
    LockScreen m_lock;
    nxui::Theme m_lockTheme = nxui::Theme::dark();
    nxui::Font m_fontClock;
    nxui::Font m_fontLockText; // lock screen date / hint (rounded face)
    bool m_lockLowPowerPrimed = false;
    float m_sleepPlanTimer = 0.f;

    // Panel details of the selected title, read off the main thread: version
    // from the control cache, last played from pdm.
    struct Details {
        std::array<std::uint64_t, 2> profile{};
        std::uint64_t titleId = 0;
        std::string version;
        std::optional<std::uint64_t> lastPlayed;
        // OmniLaunch-Mod: everything it takes on the console (game, update
        // and DLC together), and whether it has an update / DLC.
        long long sizeBytes = -1;
        bool hasUpdate = false;
        bool hasDlc = false;
    };
    std::shared_ptr<Details> m_detailsPending;
    std::future<void> m_detailsFuture;
    // G1: Internet settings "Check connection" (NetService), polled in onUpdate.
    std::future<std::string> m_netCheck;
    void startNetCheck();
    void pollNetCheck();

    // G4: connection test (C-NET-7) against the project server: ping,
    // download, upload. The worker writes the atomics; the sheet reads them.
    struct SpeedTest {
        std::atomic<int> stage{0};     ///< 0 idle, 1 ping, 2 down, 3 up, 4 done
        std::atomic<int> pingMs{-1};
        std::atomic<int> downKbps{-1};
        std::atomic<int> upKbps{-1};
        std::atomic<int> signal{-1};   ///< Wi-Fi bars 0-3, 4 wired, -1 unknown
        std::atomic<bool> online{false};
        std::atomic<bool> failed{false};
        std::atomic<bool> stop{false};
    };
    std::shared_ptr<SpeedTest> m_speed;
    std::future<void> m_speedJob;
    void openSpeedTest();
    void startSpeedTest();
    void stopSpeedTest(); ///< cancel and wait (onDestroy, quiesce)

    // G5: homebrew updates (C-NET-6, C-UI-13). One job at a time (check or
    // install), on the Core pool; results land in pollHomebrewUpdates().
public:
    struct HbPending {
        hbupdate::Installed app;
        hbupdate::Offer offer;
    };
private:
    struct HbJob;
    std::vector<HbPending> m_hbPending; ///< from the last job (main thread)
    std::shared_ptr<HbJob> m_hbJob;
    std::future<void> m_hbFuture;
    std::shared_ptr<const hbupdate::State> m_hbState; ///< last loaded or checked state (main thread)
    bool m_hbCheckedThisRun = false;
    bool m_hbAsked = false; ///< the owner asked for this check: no notice about it
    bool m_hbReturnActivation = false; ///< this activation is a return from a game/applet
    /// What the homebrew job is doing, for Settings › Updates.
    struct HbStatus {
        enum class Phase { Idle, Checking, Installing } phase = Phase::Idle;
        int done = 0, total = 0;
        float progress = 0.f;  ///< installing, 0..1 of everything
        bool known = false;    ///< there is a list (checked before)
    };
    HbStatus homebrewStatus() const;
    void checkHomebrewUpdates(bool force, bool asked);
    void installHomebrewUpdates(std::vector<std::string> paths);
    void pollHomebrewUpdates();
    void stopHomebrewUpdates(); ///< cancel and wait (onDestroy, quiesce)
    int homebrewUpdateCount() const;

    bool homebrewHasUpdate(const std::string& path, const std::string& version) const;

    // G2: Art sources (GameTDB, nlib, SteamGridDB picker and Save All).
    std::future<SteamGridDbManager::BrowseResult> m_browseFuture;
    std::future<ArtError> m_applyFuture;
    SteamGridDbManager::ArtworkKind m_applyKind = SteamGridDbManager::ArtworkKind::None;
    std::future<int> m_saveAllFuture;
    std::future<CardsArtSources::SingleTitleResult> m_singleArtFuture;
    std::uint64_t m_singleArtId = 0;
    std::uint64_t m_applyTitleId = 0;   // the card a chosen picture is for
    // Game cards with no pictures yet, fetched one after another (OmniLaunch-Mod).
    std::vector<std::uint64_t> m_autoArtQueue;
    std::vector<std::uint64_t> m_autoArtTried; // this menu run
    void queueAutoArt(std::uint64_t id);
    void pumpAutoArt();   // the card being downloaded (bar under it)
    bool m_singleArtQuiet = false;     // automatic: no "failed" toast
    float m_singleArtStart = 0.f;
    std::atomic<int> m_saveAllDone{0};
    std::atomic<int> m_saveAllTotal{0};
    std::atomic<int> m_saveAllSaved{0};
    std::atomic<bool> m_saveAllStop{false};
    // Cancels browse/apply/single-title art requests (quiesce, onDestroy)
    // before they are joined; see artCancelToken().
    std::shared_ptr<std::atomic<bool>> m_artCancel;
    std::shared_ptr<std::atomic<bool>> artCancelToken();
    void cancelArtJobs();
    void pollArtJobs();
    Details m_details;
    float m_detailsAt = -100.f; // when m_details arrived (fades its part of the info line)
    std::uint64_t m_detailsWanted = 0;
    float m_detailsDelay = 0.f;

    // Leave-frame splash on fast return (C-SW-6).
    enum class LeaveSplashPhase {
        None,
        Hold,
        Fade,
    };
    static constexpr float kLeaveSplashHoldDur = 0.18f;
    static constexpr float kLeaveSplashFadeDur = 0.16f;

    nxui::Texture m_leaveSplashTex;
    LeaveFrameSession m_leaveSession{};
    LeaveSplashPhase m_leaveSplashPhase = LeaveSplashPhase::None;
    float m_leaveSplashHoldRemaining = 0.f;
    float m_leaveSplashFade = 0.f;
    bool m_leaveSplashDrawn = false;
    bool m_fastReturn = false;
    uint64_t m_fastReturnStartupTick = 0;
    int m_deferredBluetoothInitFrames = 0;

    bool m_leaveCapturePending = false;
    // The picture shown on the next return (2.2) is the HOME as it will be
    // then, not as it was when the game was chosen: once the launch covers the
    // screen the row is put in its new order under it (settleReturnView), and
    // the last frame keeps what is under the black (m_leaveKeep).
    bool m_returnSettled = false;
    int m_leaveKeep = -1;            ///< the offscreen target it is in
    void settleReturnView();
    // The background drifts and the glows breathe on a clock that goes on from
    // where the picture stopped, and waits for it: nothing jumps.
    float driftTime() const { return m_driftBase + (m_leaveSplashPhase == LeaveSplashPhase::Hold ? 0.f : std::max(0.f, m_time - m_driftFrom)); }
    float m_driftBase = 0.f, m_driftFrom = 0.f;
    bool rowReady() const;           ///< every card in sight has its icon
    // Return-to-HOME animation progress (0..1) and its one-shot sound.
    float m_returnAnimT = 1.f;
    bool m_returnAnimStarted = true;
    int m_returnFrames = 0;
    float m_returnWait = 0.f;
    std::uint64_t m_splashBgId = 0;
    float m_bgPrevStart = 1.f;   // alpha the previous art had when focus moved
    float m_lastBgAlpha = 0.f;   // last frame: current art alpha
    float m_lastPrevAlpha = 0.f; // last frame: previous art alpha (as seen)
    bool m_resumeOnUnlock = false; // opened by a wake with a title running (WakeLock)
    bool m_resumeFromLock = false; // that resume is under way
    bool m_audioLate = false;      // unlocked before the mixer was loaded
    std::uint64_t m_wakeTick = 0;  // WakeUp notice, until the lock is drawn (log)
    void applyPin();
    bool m_sleepAsked = false;     // this dark lock already asked for sleep
    bool idleSleepAllowed();
    void noticeUsbDrive();
    bool m_homeUnlocking = false;  // HOME is the press being handled
    bool m_returnSfxPending = false;
    std::function<void()> m_leaveCaptureAfter;
    std::uint64_t m_leavePreviewSuspendedTitleId = 0;

    // Performance log (HomeNX D5, C-PF-6).
    uint64_t m_perfCreateTick = 0;
    uint64_t m_perfLastFrameTick = 0;
    std::string m_perfOut;
    std::mutex m_perfMutex;
    std::future<void> m_perfWrite;
    float m_perfWindow = 0.f;
    int m_perfFrames = 0;
    int m_perfSlow = 0;
    int m_perfVerySlow = 0;
    float m_perfWorst = 0.f;
    bool m_perfFirstFrameLogged = false;
};

} // namespace cards
