// OmniLaunch Loader shim (HomeNX F0/F2): installed as sdmc:/hbmenu.nro
// before launching homebrew in full application mode. Atmosphere's homebrew loader
// starts sdmc:/hbmenu.nro, which immediately chains to the target .nro specified
// in sdmc:/config/OmniLaunch/hbl_next.txt using envSetNextLoad.
// When that app exits, Atmosphere runs this loader again; detecting its own PID
// in hbl_chained.txt, it restores the original hbmenu.nro (if backed up) and
// exits the process, returning cleanly to OmniLaunch HOME. No UI.
#include <switch.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/stat.h>

namespace {

constexpr const char* kNext = "sdmc:/config/OmniLaunch/hbl_next.txt";
constexpr const char* kOriginal = "sdmc:/hbmenu.nro.omnilaunch-original";
constexpr const char* kHbmenu = "sdmc:/hbmenu.nro";
constexpr const char* kChained = "sdmc:/config/OmniLaunch/hbl_chained.txt";
// OmniLaunch-Mod: a file for the homebrew's argv[1] (a ROM for a RetroArch core).
constexpr const char* kArgs = "sdmc:/config/OmniLaunch/hbl_args.txt";
constexpr const char* kRetroResume = "sdmc:/config/OmniLaunch/retroarch_resume.cfg";

// Version 2.4: into an online room, the options of one start of RetroArch.
constexpr const char* kOnline = "sdmc:/config/OmniLaunch/retroarch_online.txt";

bool exists(const std::string& path) {
    struct stat st;
    return !path.empty() && stat(path.c_str(), &st) == 0;
}

// The whole first line, however long: a deep or non-ASCII path used to be cut
// at 511 bytes, and the cut path made the homebrew fall back to hbmenu.
std::string readLine(const char* path) {
    FILE* f = std::fopen(path, "r");
    if (!f) return {};
    std::string line;
    for (int c; (c = std::fgetc(f)) != EOF && c != '\n';)
        line.push_back(static_cast<char>(c));
    std::fclose(f);
    while (!line.empty() && line.back() == '\r')
        line.pop_back();
    return line;
}

// One line per start, overwritten each time: what this loader was asked to
// open and whether it could. Without it a homebrew that did not open left no
// trace at all.
std::string g_lastArgs;
constexpr const char* kLoaderLog = "sdmc:/config/OmniLaunch/loader.log";
void note(const char* what, const std::string& path, Result rc, const std::string& content = {}) {
    if (FILE* f = std::fopen(kLoaderLog, "w")) {
        std::fprintf(f, "%s target=%s exists=%d rc=0x%X\n", what, path.c_str(),
                     exists(path) ? 1 : 0, static_cast<unsigned>(rc));
        if (!content.empty())
            std::fprintf(f, "content=%s exists=%d\n", content.c_str(), exists(content) ? 1 : 0);
        std::fprintf(f, "argv=%s\n", g_lastArgs.c_str());
        std::fclose(f);
    }
}

std::string processId() {
    u64 pid = 0;
    svcGetProcessId(&pid, CUR_PROCESS_HANDLE);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%llu", static_cast<unsigned long long>(pid));
    return buf;
}

bool chain(const std::string& path, const std::string& content = {}, const std::string& online = {}) {
    if (!exists(path) || path == "sdmc:/hbmenu.nro") {
        note("chain-missing", path, 0);
        return false;
    }
    // The same form RetroArch uses when it reopens itself with a game:
    // `path "content"` (argv[0] the .nro, argv[1] the game).
    std::string args = path.find(' ') == std::string::npos ? path : "\"" + path + "\"";
    if (!content.empty()) {
        // RetroArch keeps its paths as "/roms/..." (the SD card is the default
        // device); "sdmc:/roms/..." is not taken as a full path there.
        std::string game = content;
        if (game.rfind("sdmc:/", 0) == 0)
            game = game.substr(5);
        // RetroArch: save the game when it closes (HOME closes it) and load it
        // back when the ROM opens again. Appended to the owner's own settings.
        const bool retro = path.find("/retroarch/cores/") != std::string::npos;
        if (retro && exists(kRetroResume))
            args += " --appendconfig \"/config/OmniLaunch/retroarch_resume.cfg\"";
        if (retro && !online.empty())
            args += " " + online;
        // Toronja Loader (3DS) takes its game by name.
        if (path.size() >= 18 && path.compare(path.size() - 18, 18, "toronja-loader.nro") == 0)
            args += " --game";
        args += " \"" + game + "\"";
    }
    g_lastArgs = args;
    const Result rc = envSetNextLoad(path.c_str(), args.c_str());
    note(R_SUCCEEDED(rc) ? "chain" : "chain-failed", path, rc, content);
    if (R_FAILED(rc)) return false;
    if (FILE* f = std::fopen(kChained, "w")) {
        std::fputs(processId().c_str(), f);
        std::fclose(f);
    }
    return true;
}

// The loader (this file) is parked first and only removed once the original
// is back, so a failed rename never leaves sdmc:/hbmenu.nro missing.
void restoreHbmenu() {
    if (!exists(kOriginal)) return;
    const char* parked = "sdmc:/hbmenu.nro.omnilaunch-loader";
    std::remove(parked);
    if (exists(kHbmenu) && std::rename(kHbmenu, parked) != 0) return;
    if (std::rename(kOriginal, kHbmenu) != 0) {
        std::rename(parked, kHbmenu);
        return;
    }
    std::remove(parked);
}

} // namespace

// libnx's own __appInit without the time service and HID (adapted from HomeNX
// 8d0fd8b): this program never reads the clock or input, and the default
// timeInitialize() aborted the launch (2345-0038, InitFail_Time) whenever the
// console's time service had run out of sessions.
extern "C" void __appInit(void) {
    if (R_FAILED(smInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_SM));
    if (hosversionGet() == 0 && R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fw;
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw))) hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro));
        setsysExit();
    }
    if (R_FAILED(appletInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_AM));
    if (R_FAILED(fsInitialize())) diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_InitFail_FS));
    fsdevMountSdmc();
}

extern "C" void __appExit(void) {
    fsdevUnmountAll();
    fsExit();
    appletExit();
    smExit();
}

int main(int argc, char** argv) {
    if (readLine(kChained) == processId()) {
        std::remove(kChained);
        restoreHbmenu();
        svcExitProcess();
    }

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg.size() > 4 && arg.compare(arg.size() - 4, 4, ".nro") == 0 && chain(arg))
            return 0;
    }

    const std::string next = readLine(kNext);
    if (!next.empty()) {
        const std::string content = readLine(kArgs);
        std::remove(kNext);
        std::remove(kArgs);
        const std::string online = readLine(kOnline);
        std::remove(kOnline); // for this start only
        if (chain(next, content, online))
            return 0;
    }

    // Default: chain to original hbmenu if present
    if (exists(kOriginal)) {
        if (chain(kOriginal))
            return 0;
    }

    return 0;
}
