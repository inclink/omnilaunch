// Opening things: games, homebrew in its host title and system applets.
#include "daemon_state.hpp"
#include "homebrew_hosts.hpp"

namespace switchu::daemon::core {

// OmniLaunch-Mod: a homebrew running in its host application closes on HOME
// (orderly), unless the menu marked it "keep open" at launch
// (sdmc:/config/OmniLaunch/hbl_keep_open.txt). A homebrew left suspended keeps
// the console busy and makes the menu slow, or keeps it from starting at all.
bool homebrewClosesOnHome() {
    if (!homebrewHostRunning())
        return false;
    FILE* f = std::fopen("sdmc:/config/OmniLaunch/hbl_running.txt", "r");
    if (!f)
        return false;
    char buf[768] = {};
    const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    std::string p(buf, n);
    while (!p.empty() && (p.back() == '\n' || p.back() == '\r' || p.back() == ' '))
        p.pop_back();
    if (p.empty())
        return false;
    for (auto& c : p)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    // RetroArch always closes: suspended, it starves the menu (and it saves
    // its state on the way out).
    if (p.find("/retroarch/cores/") != std::string::npos)
        return true;
    if (FILE* k = std::fopen("sdmc:/config/OmniLaunch/hbl_keep_open.txt", "r")) {
        std::fclose(k);
        return false;
    }
    return true;
}

static void pumpForegroundAppletMessages() {
    handleGeneralChannel();
    handleAppletMessages();
}

static bool consumeForegroundAppletHomeRequest() {
    if (!g_pendingForegroundAppletHome)
        return false;
    g_pendingForegroundAppletHome = false;
    return true;
}

static Result launchLibraryApplet(AppletId id, const char* name,
                                  const void* inData = nullptr, size_t inDataSize = 0,
                                  u32 libAppletVersion = 0) {
    switchu::FileLog::log("[applet] launching %s id=0x%X version=0x%X in=%zu",
                          name, (u32)id, libAppletVersion, inDataSize);
    Result fgRc = appletRequestToGetForeground();
    switchu::FileLog::log("[applet] %s RequestToGetForeground rc=0x%X", name, fgRc);

    g_foregroundAppletActive = true;
    g_pendingForegroundAppletHome = false;
    daemon::LibraryAppletInput input{inData, inDataSize};
    const daemon::LibraryAppletRequest request{
        .id = id,
        .name = name,
        .version = libAppletVersion,
        .pushCommonArgs = libAppletVersion != 0,
        .playStartupSound = true,
        .inputs = inData && inDataSize ? &input : nullptr,
        .inputCount = inData && inDataSize ? 1U : 0U,
    };
    const Result rc = daemon::runLibraryApplet(
        request, pumpForegroundAppletMessages,
        consumeForegroundAppletHomeRequest);
    g_foregroundAppletActive = false;
    return rc;
}

static u32 controllerAppletVersion() {
    if (hosversionAtLeast(11, 0, 0)) return 0x8;
    if (hosversionAtLeast(8, 0, 0)) return 0x7;
    if (hosversionAtLeast(6, 0, 0)) return 0x5;
    if (hosversionAtLeast(3, 0, 0)) return 0x4;
    return 0x3;
}

static Result setupControllerPrivateArg(HidLaControllerSupportArgPrivate& privateArg,
                                        HidLaControllerSupportMode mode,
                                        size_t publicArgSize,
                                        bool homeMenuStyle) {
    privateArg.private_size = sizeof(privateArg);
    privateArg.arg_size = publicArgSize;
    privateArg.flag0 = homeMenuStyle ? 1 : 0;
    privateArg.flag1 = 1;
    privateArg.mode = mode;
    if (hosversionAtLeast(3, 0, 0)) {
        // Both of these are answers to what this process itself configured, so
        // if setupNpad() was called they reflect that; if hid is unavailable or
        // neither has been set yet, fall back to the standard home menu set.
        u32 style = HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadSystemExt;
        hidGetSupportedNpadStyleSet(&style);
        privateArg.npad_style_set = style;

        HidNpadJoyHoldType holdType = HidNpadJoyHoldType_Horizontal;
        hidGetNpadJoyHoldType(&holdType);
        privateArg.npad_joy_hold_type = holdType;
        return 0;
    } else {
        privateArg.npad_style_set = 0;
        privateArg.npad_joy_hold_type = HidNpadJoyHoldType_Horizontal;
    }
    return 0;
}

static Result runControllerApplet(const char* name,
                                  HidLaControllerSupportArgPrivate& privateArg,
                                  const void* publicArg,
                                  size_t publicArgSize) {
    HidLaControllerSupportResultInfoInternal output{};
    const daemon::LibraryAppletInput inputs[] = {
        {&privateArg, sizeof(privateArg)},
        {publicArg, publicArgSize},
    };
    daemon::LibraryAppletRequest request{
        .id = AppletId_LibraryAppletController,
        .name = name,
        .version = controllerAppletVersion(),
        .playStartupSound = true,
        .inputs = inputs,
        .inputCount = 2,
        .output = &output,
        .outputSize = sizeof(output),
    };

    appletRequestToGetForeground();
    g_foregroundAppletActive = true;
    g_pendingForegroundAppletHome = false;
    Result rc = daemon::runLibraryApplet(
        request, pumpForegroundAppletMessages,
        consumeForegroundAppletHomeRequest);
    g_foregroundAppletActive = false;
    switchu::FileLog::log(
        "[applet] %s output res=0x%X players=%d selected=%u runner=0x%X",
        name, output.res, output.info.player_count, output.info.selected_id, rc);
    if (R_SUCCEEDED(rc) && output.res == 1) {
        switchu::FileLog::log("[applet] %s completed outcome=cancelled", name);
    } else if (R_SUCCEEDED(rc) && output.res != 0) {
         rc = MAKERESULT(Module_Libnx, LibnxError_LibAppletBadExit);
    }
    return rc;
}

static Result launchControllerPairing() {
    switchu::FileLog::log("[applet] launching Controller pairing");
    HidLaControllerSupportArg arg;
    hidLaCreateControllerSupportArg(&arg);
    arg.hdr.player_count_max = 8;
    arg.hdr.enable_single_mode = false;
    // Change Grip/Order exists to redo the player order, so it has to start
    // from nothing: taking the current connections over leaves player 1 pinned
    // to whichever controller opened the applet, and it can never be replaced.
    arg.hdr.enable_take_over_connection = 0;

    HidLaControllerSupportArgV3 legacyArg{};
    const void* publicArg = &arg;
    size_t publicArgSize = sizeof(arg);
    if (hosversionBefore(8, 0, 0)) {
        legacyArg.hdr = arg.hdr;
        std::memcpy(legacyArg.identification_color, arg.identification_color,
                    sizeof(legacyArg.identification_color));
        legacyArg.enable_explain_text = arg.enable_explain_text;
        std::memcpy(legacyArg.explain_text, arg.explain_text,
                    sizeof(legacyArg.explain_text));
        legacyArg.hdr.player_count_min = std::min<s8>(legacyArg.hdr.player_count_min, 4);
        legacyArg.hdr.player_count_max = std::min<s8>(legacyArg.hdr.player_count_max, 4);
        publicArg = &legacyArg;
        publicArgSize = sizeof(legacyArg);
    }

    HidLaControllerSupportArgPrivate privateArg{};
    Result rc = setupControllerPrivateArg(
        privateArg, HidLaControllerSupportMode_ShowControllerSupport,
        publicArgSize, true);
    if (R_SUCCEEDED(rc))
        rc = runControllerApplet("Controllers", privateArg, publicArg, publicArgSize);
    if (R_FAILED(rc))
        switchu::FileLog::log("[applet] Controller FAIL: 0x%X", rc);
    else
        switchu::FileLog::log("[applet] Controller pairing done");
    return rc;
}

static Result launchControllerRemapping() {
    if (hosversionBefore(11, 0, 0))
        return MAKERESULT(Module_Libnx, LibnxError_IncompatSysVer);
    switchu::FileLog::log("[applet] launching controller remapping");
    HidLaControllerKeyRemappingArg arg{};
    hidLaCreateControllerKeyRemappingArg(&arg);
    const Result rc = hidLaShowControllerKeyRemappingForSystem(
        &arg, HidLaControllerSupportCaller_System);
    switchu::FileLog::log("[applet] controller remapping rc=0x%X", rc);
    return rc;
}

static void recoverMenuAfterApplicationHandoffFailure(
    const char* operation, uint64_t titleId, Result failureRc) {
    const uint64_t recoveryTick = armGetSystemTick();
    switchu::FileLog::log(
        "[recovery] %s failed title=0x%016lX rc=0x%X; relaunching menu",
        operation, titleId, failureRc);
    const Result menuRc = daemon::menu_la::launch(
        smi::MenuStartMode::MainMenu,
        buildSystemStatus(smi::MenuTransitionReason::LaunchFailure,
                          recoveryTick));
    switchu::FileLog::log(
        "[recovery] %s menu relaunch rc=0x%X running=%d suspended=0x%016lX",
        operation, menuRc,
        daemon::app::isRunning() ? 1 : 0,
        daemon::app::suspendedTitleId());
}

static uint64_t g_homebrewHostTitleId = 0;
static uint64_t g_homebrewHostStartMs = 0;
static AccountUid g_homebrewHostUid = {};
static int g_homebrewHostRetries = 0;
bool homebrewHostRunning() { return g_homebrewHostTitleId != 0; }

static constexpr const char* kHostsFile = "sdmc:/config/OmniLaunch/hbl_hosts.txt";

static hosts::Memory readHosts() {
    std::string text;
    if (FILE* f = std::fopen(kHostsFile, "r")) {
        char buf[1024];
        const size_t n = std::fread(buf, 1, sizeof(buf), f);
        text.assign(buf, n);
        std::fclose(f);
    }
    return hosts::parse(text);
}

// The homebrew ended: did it ever open? The loader removes
// hbl_next.txt as the first thing it does, so if the file is still there hbl
// died before reaching it. Then the same launch is queued again and goes to
// another game; everything the menu left for the loader is still in place.
bool retryHomebrewHost(bool byItself) {
    if (g_homebrewHostTitleId == 0)
        return false;
    const uint64_t host = g_homebrewHostTitleId;
    std::error_code ec;
    const bool waiting = std::filesystem::exists("sdmc:/config/OmniLaunch/hbl_next.txt", ec);
    // Closed by the daemon before it opened: that says nothing of the game.
    if (ec || (waiting && !byItself))
        return false;
    hosts::Memory memory = readHosts();
    if (hosts::learn(memory, host, !waiting)) {
        const std::string text = hosts::text(memory);
        if (FILE* f = std::fopen(kHostsFile, "w")) {
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
            fsdevCommitDevice("sdmc");
        }
    }
    if (!waiting)
        return false;
    switchu::FileLog::log("[action] homebrew host 0x%016llX never reached the loader (retry %d of %d)",
                          (unsigned long long)host, g_homebrewHostRetries + 1, hosts::kRetries);
    if (g_homebrewHostRetries >= hosts::kRetries || !g_actionQueue.empty() || g_powerSequenceStarted.load())
        return false;
    ++g_homebrewHostRetries;
    Action again{};
    again.type = ActionType::LaunchHomebrewApp;
    again.uid = g_homebrewHostUid;
    again.homebrewRetry = true;
    g_actionQueue.push_back(again);
    return true;
}

void releaseHomebrewHost() {
    if (g_homebrewHostTitleId != 0) {
        // A homebrew that ends within seconds of its start almost never ran:
        // hbl or the loader failed inside the borrowed game. Say so, with the
        // host, so a "port did not open" report can be told from a port exit.
        const uint64_t ranMs = g_homebrewHostStartMs ? guardNowMs() - g_homebrewHostStartMs : 0;
        if (g_homebrewHostStartMs && ranMs < 5000)
            switchu::FileLog::log("[action] homebrew host 0x%016llX ended %llu ms after start (did not open?)",
                                  (unsigned long long)g_homebrewHostTitleId, (unsigned long long)ranMs);
        g_homebrewHostStartMs = 0;
        switchu::daemon::unregisterExternalContent(g_homebrewHostTitleId);
        switchu::FileLog::log("[action] released homebrew host 0x%016llX",
                              (unsigned long long)g_homebrewHostTitleId);
        g_homebrewHostTitleId = 0;
    }
}

static std::vector<uint64_t> homebrewHostCandidates(uint64_t preferred) {
    std::vector<uint64_t> out;
    if (preferred != 0 && (preferred >> 56) != 0x05 &&
        preferred != 0x0100000000001000ULL && preferred != 0x010000000000100DULL &&
        preferred != daemon::app::suspendedTitleId()) {
        out.push_back(preferred);
    }
    std::vector<switchu::ns::ExtApplicationRecord> records;
    std::vector<switchu::ns::ExtApplicationView> views;
    if (listApplicationRecords(records, "hbl-candidates") && queryApplicationViews(records, views, "hbl-candidates")) {
        for (size_t i = 0; i < records.size() && i < views.size(); ++i) {
            const uint64_t tid = records[i].id;
            if (tid == 0 || tid == 0x0100000000001000ULL || tid == 0x010000000000100DULL ||
                tid == daemon::app::suspendedTitleId() || (tid >> 56) == 0x05)
                continue;
            const uint32_t flags = views[i].flags;
            // Only a game that can start now can carry hbl. An archived game,
            // one still downloading or one needing an update was tried first
            // when it had the lowest id, and the homebrew never opened.
            // View bit 9 is not "needs update": it is set on every installed
            // game of the test console, including one launched a minute
            // earlier, and as a filter it left no host at all. The launch
            // version check is what refuses a game that needs its update.
            if (!switchu::ns::viewHasFlag(flags, switchu::ns::AppViewFlag_CanLaunch) ||
                !switchu::ns::viewHasFlag(flags, switchu::ns::AppViewFlag_HasMainContents) ||
                switchu::ns::viewHasFlag(flags, switchu::ns::AppViewFlag_IsDownloading) ||
                switchu::ns::viewHasFlag(flags, switchu::ns::AppViewFlag_IsGameCard) ||
                switchu::ns::viewHasFlag(flags, switchu::ns::AppViewFlag_NeedsVerify) ||
                switchu::ns::applicationNeedsUpdate(tid)) {
                switchu::FileLog::log("[action] homebrew host 0x%016llX skipped (flags=0x%X)",
                                      (unsigned long long)tid, flags);
                continue;
            }
            if (std::find(out.begin(), out.end(), tid) == out.end())
                out.push_back(tid);
        }
    }
    hosts::order(readHosts(), out);
    return out;
}

static bool handleAction(Action& action) {
    if (daemon::menu_la::hasHolder() || g_foregroundAppletActive ||
        daemon::app::isTerminating())
        return false;

    switchu::FileLog::log("[action] handling type=%u", (u32)action.type);
    switch (action.type) {
        case ActionType::LaunchApplication: {
            const uint64_t holderFinishedTick = daemon::menu_la::lastFinishedTick();
            daemon::app::LaunchTiming timing{};
            Result rc = daemon::app::launch(action.title_id, action.uid, &timing
#ifdef SWITCHU_PREFLIGHT_EDGE_TEST
                                            , action.injectLaunchFailure
#endif
            );
            logApplicationLaunchTrace(action, timing, holderFinishedTick);
            if (R_FAILED(rc)) {
                switchu::FileLog::log("[action] launch 0x%016lX FAIL: 0x%X", action.title_id, rc);
                recoverMenuAfterApplicationHandoffFailure("launch", action.title_id, rc);
            }
            return true;
        }

        case ActionType::ResumeApplication: {
            // A delayed recovery command must never resume a different title.
            if (action.title_id != 0 &&
                action.title_id != daemon::app::suspendedTitleId()) {
                switchu::FileLog::log("[action] stale resume ignored: expected=0x%016lX current=0x%016lX",
                                      action.title_id, daemon::app::suspendedTitleId());
                return true;
            }
            const uint64_t holderFinishedTick = daemon::menu_la::lastFinishedTick();
            daemon::app::ResumeTiming timing{};
            Result rc = daemon::app::resume(&timing
#ifdef SWITCHU_RESUME_FAILURE_TEST
                                            , action.injectResumeForegroundFailure
#endif
            );
            logApplicationResumeTrace(action, timing, holderFinishedTick);
            if (R_FAILED(rc)) {
                switchu::FileLog::log("[action] resume FAIL: 0x%X", rc);
                recoverMenuAfterApplicationHandoffFailure(
                    "resume", action.title_id, rc);
            }
            return true;
        }

        case ActionType::OpenAlbum: {
            const u8 albumArg = AlbumLaArg_ShowAllAlbumFilesForHomeMenu;
            Result rc = launchLibraryApplet(AppletId_LibraryAppletPhotoViewer,
                                            "Album",
                                            &albumArg,
                                            sizeof(albumArg),
                                            0x10000);
            if (R_FAILED(rc))
                switchu::FileLog::log("[action] album FAIL: 0x%X", rc);
            switchu::FileLog::log("[action] relaunching menu after album");
            daemon::menu_la::launch(
                smi::MenuStartMode::MainMenu,
                buildSystemStatus(smi::MenuTransitionReason::LibraryAppletReturn,
                                  armGetSystemTick()));
            return true;
        }

        case ActionType::OpenMiiEditor: {
            const auto miiVer = hosversionAtLeast(10, 2, 0) ? 0x4 : 0x3;
            const MiiLaAppletInput in = {
                .version = miiVer,
                .mode = MiiLaAppletMode_ShowMiiEdit,
                .special_key_code = MiiSpecialKeyCode_Normal,
            };
            Result rc = launchLibraryApplet(AppletId_LibraryAppletMiiEdit,
                                            "MiiEditor", &in, sizeof(in));
            if (R_FAILED(rc))
                switchu::FileLog::log("[action] Mii Editor FAIL: 0x%X", rc);
            switchu::FileLog::log("[action] relaunching menu after Mii Editor");
            daemon::menu_la::launch(
                smi::MenuStartMode::MainMenu,
                buildSystemStatus(smi::MenuTransitionReason::LibraryAppletReturn,
                                  armGetSystemTick()));
            return true;
        }

        case ActionType::OpenControllers: {
            Result rc = launchControllerPairing();
            if (R_FAILED(rc))
                switchu::FileLog::log("[action] Controllers FAIL: 0x%X", rc);
            switchu::FileLog::log("[action] relaunching menu after Controllers");
            daemon::menu_la::launch(
                smi::MenuStartMode::MainMenu,
                buildSystemStatus(smi::MenuTransitionReason::LibraryAppletReturn,
                                  armGetSystemTick()));
            return true;
        }

        case ActionType::OpenControllerRemapping: {
            const Result rc = launchControllerRemapping();
            if (R_FAILED(rc))
                switchu::FileLog::log(
                    "[action] controller remapping FAIL: 0x%X", rc);
            daemon::menu_la::launch(
                smi::MenuStartMode::MainMenu,
                buildSystemStatus(smi::MenuTransitionReason::LibraryAppletReturn,
                                  armGetSystemTick()));
            return true;
        }

        case ActionType::OpenNetConnect: {
            const u32 netType = 1;
            Result rc = launchLibraryApplet(AppletId_LibraryAppletNetConnect,
                                            "NetConnect", &netType,
                                            sizeof(netType), 1);
            if (R_FAILED(rc))
                switchu::FileLog::log("[action] NetConnect FAIL: 0x%X", rc);
            switchu::FileLog::log("[action] relaunching menu after NetConnect");
            daemon::menu_la::launch(
                smi::MenuStartMode::MainMenu,
                buildSystemStatus(smi::MenuTransitionReason::LibraryAppletReturn,
                                  armGetSystemTick()));
            return true;
        }

        case ActionType::OpenUserCreator: {
            // libnx wraps the whole libapplet handshake for this one, so there
            // is no input struct to build as there is for the Mii editor.
            Result rc = pselShowUserCreator();
            if (R_FAILED(rc))
                switchu::FileLog::log("[action] user creator FAIL: 0x%X", rc);
            switchu::FileLog::log("[action] relaunching menu after user creator");
            daemon::menu_la::launch(
                smi::MenuStartMode::MainMenu,
                buildSystemStatus(smi::MenuTransitionReason::LibraryAppletReturn,
                                  armGetSystemTick()));
            return true;
        }

        case ActionType::LaunchHomebrewApp: {
            if (daemon::app::isRunning() || daemon::app::suspendedTitleId() != 0) {
                switchu::FileLog::log("[action] homebrew launch refused: an application is running/suspended (0x%016llX)",
                                      (unsigned long long)daemon::app::suspendedTitleId());
                recoverMenuAfterApplicationHandoffFailure("launch-homebrew-refused", action.title_id,
                                                          MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized));
                return true;
            }
            if (!action.homebrewRetry)
                g_homebrewHostRetries = 0;
            g_homebrewHostUid = action.uid;
            Result rc = MAKERESULT(Module_Libnx, LibnxError_NotFound);
            for (const uint64_t host : homebrewHostCandidates(action.title_id)) {
                rc = switchu::daemon::registerExternalContent(host, "/switch/OmniLaunch/bin/hbl");
                if (R_SUCCEEDED(rc)) {
                    g_homebrewHostTitleId = host;
                    daemon::app::LaunchTiming timing{};
                    rc = daemon::app::launch(host, action.uid, &timing);
                }
                if (R_SUCCEEDED(rc)) {
                    action.title_id = host;
                    g_homebrewHostStartMs = guardNowMs();
                    switchu::FileLog::log("[action] homebrew host 0x%016llX launch OK", (unsigned long long)host);
                    break;
                }
                switchu::FileLog::log("[action] homebrew host 0x%016llX FAIL: 0x%X", (unsigned long long)host, rc);
                releaseHomebrewHost();
            }
            if (R_FAILED(rc)) {
                switchu::FileLog::log("[action] homebrew app FAIL: 0x%X (no game could be borrowed)", rc);
                recoverMenuAfterApplicationHandoffFailure("launch-homebrew", action.title_id, rc);
            }
            return true;
        }

        case ActionType::OpenUserPage: {
            Result rc = friendsLaShowMyProfileForHomeMenu(action.uid);
            if (R_FAILED(rc))
                switchu::FileLog::log("[action] User Page FAIL: 0x%X", rc);
            switchu::FileLog::log("[action] relaunching menu after User Page");
            daemon::menu_la::launch(
                smi::MenuStartMode::MainMenu,
                buildSystemStatus(smi::MenuTransitionReason::LibraryAppletReturn,
                                  armGetSystemTick()));
            return true;
        }
    }

    return false;
}

bool consumeOneAction() {
    if (g_actionQueue.empty())
        return false;

    for (size_t i = 0; i < g_actionQueue.size(); ++i) {
        if (handleAction(g_actionQueue[i])) {
            g_actionQueue.erase(g_actionQueue.begin() + i);
            return true;
        }
    }

    return false;
}

} // namespace switchu::daemon::core
