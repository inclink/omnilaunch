// Prisma overlay (Ronda 80): Prisma's own overlay applet.
//
// It takes the place of Nintendo's (010000000000100C, "overlayDisp"), the
// only program the console lets draw above the games. Only while the owner
// turns it on in Ajustes: the menu puts it in atmosphere/contents and the
// console starts it from the next restart (CardsOverlay.cpp in the menu).
//
// What Nintendo's did and this one must keep doing:
//  - With a game in front, a short press of the power button comes here,
//    not to the HOME: it is passed on to the daemon as the same general
//    channel request ("SAMS" 3) Nintendo's sends. Without it the console
//    would not sleep with a game open.
//  - The power menu (holding the button) and the volume bar: drawn here.
//  - Screenshots are taken by the system itself; only its notice was
//    Nintendo's: here since Ronda 83, with a low battery and the controllers.
// It must never stop: a failure leaves it running without drawing.
#include "draw.hpp"
#include "notice_logic.hpp"
#include "ui.hpp"
#include "volume_logic.hpp"

#include <malloc.h>
#include <switch.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#ifndef SWITCHU_VERSION
#define SWITCHU_VERSION "unknown"
#endif

extern "C" {
u32 __nx_applet_type = AppletType_OverlayApplet;
u32 __nx_fs_num_sessions = 1;
}

namespace {

// ── Memory ─────────────────────────────────────────────────────────────────
// Two 16-bit frames (3.6 MB), the linear copy libnx converts from (1.8 MB),
// the canvas (0.7 MB), the font (0.7 MB) and a few icons. The applet group
// may give less: it tries smaller and draws nothing rather than stop.
size_t g_heapSize = 0;
alignas(16) char g_innerHeap[0x40000]; // the last resort: logs and messages only

// ── Log ────────────────────────────────────────────────────────────────────
constexpr const char* kLogPath = "sdmc:/config/OmniLaunch/overlay.log";
constexpr const char* kLogPrev = "sdmc:/config/OmniLaunch/overlay-anterior.log";
std::FILE* g_log = nullptr;
long g_logBytes = 0;
// While something moves the lines wait in memory: writing to the card in the
// middle of it, with a game reading the same card, held frames back.
bool g_logHold = false, g_logDirty = false;
char g_logBuffer[8 * 1024];

float seconds() { return static_cast<float>(armTicksToNs(armGetSystemTick()) / 1'000'000ULL) / 1000.f; }

void logf(const char* fmt, ...) {
    if (!g_log || g_logBytes > 512 * 1024)
        return;
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    g_logBytes += std::fprintf(g_log, "[%9.3f] %s\n", seconds(), line);
    g_logDirty = true;
    if (!g_logHold) {
        std::fflush(g_log);
        g_logDirty = false;
    }
}

void holdLog(bool hold) {
    g_logHold = hold;
    if (!hold && g_logDirty && g_log) {
        std::fflush(g_log);
        g_logDirty = false;
    }
}

// The report (CardsReport.cpp in the menu) wants the log, which nobody can read
// while it is open here: a copy of it, and on it goes.
void copyLogIfAsked() {
    constexpr const char* kAsk = "sdmc:/config/OmniLaunch/report_ask.txt";
    std::FILE* ask = g_log ? std::fopen(kAsk, "rb") : nullptr;
    if (!ask)
        return;
    std::fclose(ask);
    std::remove(kAsk);
    std::fclose(g_log);
    std::FILE* from = std::fopen(kLogPath, "rb");
    std::FILE* to = from ? std::fopen("sdmc:/config/OmniLaunch/overlay-reporte.tmp", "wb") : nullptr;
    if (to) {
        static char part[4096];
        std::size_t n;
        while ((n = std::fread(part, 1, sizeof(part), from)) > 0) std::fwrite(part, 1, n, to);
        std::fclose(to);
        std::rename("sdmc:/config/OmniLaunch/overlay-reporte.tmp", "sdmc:/config/OmniLaunch/overlay-reporte.log");
    }
    if (from)
        std::fclose(from);
    g_log = std::fopen(kLogPath, "a");
    if (g_log)
        std::setvbuf(g_log, g_logBuffer, _IOFBF, sizeof(g_logBuffer));
    logf("[overlay] log copied for a report");
}

void openLog() {
    std::rename(kLogPath, kLogPrev); // the previous start, kept once
    g_log = std::fopen(kLogPath, "w");
    if (g_log)
        std::setvbuf(g_log, g_logBuffer, _IOFBF, sizeof(g_logBuffer));
}

bool g_setReady = false, g_audctlReady = false, g_gpioReady = false, g_hidReady = false;
bool g_lblReady = false, g_psmReady = false, g_timeReady = false; // the menu of holding HOME
bool g_capsaReady = false;  // Ronda 83: the screenshots just taken
bool g_setsysReady = false; // Ronda 81, parte 4: the Wi-Fi tile
Result g_appletRc = 0;

} // namespace

// The GPU service reserves 8 MB of the heap by default; with the two 1280x720
// pictures and the plain copy it did not fit in 12 MB (build 124: layer open
// rc=0x559, out of memory). The overlays of Ultrahand use 256 KB too.
extern "C" {
u32 __nx_nv_transfermem_size = 0x40000;
}

extern "C" void __libnx_initheap(void) {
    extern char* fake_heap_start;
    extern char* fake_heap_end;
    void* addr = nullptr;
    for (size_t mb : {12u, 10u, 8u, 6u}) {
        if (R_SUCCEEDED(svcSetHeapSize(&addr, mb * 0x100000))) {
            g_heapSize = mb * 0x100000;
            fake_heap_start = static_cast<char*>(addr);
            fake_heap_end = static_cast<char*>(addr) + g_heapSize;
            return;
        }
    }
    fake_heap_start = g_innerHeap;
    fake_heap_end = g_innerHeap + sizeof(g_innerHeap);
}

extern "C" void __appInit(void) {
    // Nothing here may abort: a missing service only takes away what uses it.
    // The micro SD goes first so every step below is in the log (build 123
    // left no log at all: it stopped somewhere before main).
    if (R_FAILED(smInitialize())) {
        for (;;)
            svcSleepThread(1'000'000'000LL);
    }
    const Result fsRc = fsInitialize();
    if (R_SUCCEEDED(fsRc) && R_SUCCEEDED(fsdevMountSdmc()))
        openLog();
    logf("[start] process up, heap %u KB, fs rc=0x%X", (unsigned)(g_heapSize / 1024), fsRc);
    // Kept open since Ronda 81, parte 4 (the Wi-Fi tile writes its flag).
    if (R_SUCCEEDED(setsysInitialize())) {
        g_setsysReady = true;
        SetSysFirmwareVersion fw = {};
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw)))
            hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro) | BIT(31));
    }
    logf("[start] firmware %u.%u.%u", HOSVER_MAJOR(hosversionGet()), HOSVER_MINOR(hosversionGet()),
         HOSVER_MICRO(hosversionGet()));
    // Without the applet service it can do nothing: main() says so in the
    // log and waits forever (stopping might bring the console down).
    logf("[start] applet: asking");
    g_appletRc = appletInitialize();
    logf("[start] applet rc=0x%X", g_appletRc);
    if (R_SUCCEEDED(g_appletRc))
        g_hidReady = R_SUCCEEDED(hidInitialize());
    logf("[start] hid=%d", g_hidReady ? 1 : 0);
    g_setReady = R_SUCCEEDED(setInitialize());
    g_audctlReady = R_SUCCEEDED(audctlInitialize());
    g_gpioReady = R_SUCCEEDED(gpioInitialize());
    logf("[start] set=%d audctl=%d gpio=%d", g_setReady ? 1 : 0, g_audctlReady ? 1 : 0, g_gpioReady ? 1 : 0);
    // Ronda 81, parte 2: brightness, battery and the clock for the menu of
    // holding HOME. Each one missing only hides its part.
    g_lblReady = R_SUCCEEDED(lblInitialize());
    g_psmReady = R_SUCCEEDED(psmInitialize());
    g_timeReady = R_SUCCEEDED(timeInitialize());
    g_capsaReady = R_SUCCEEDED(capsaInitialize());
    logf("[start] capsa=%d", g_capsaReady ? 1 : 0);
    logf("[start] lbl=%d psm=%d time=%d", g_lblReady ? 1 : 0, g_psmReady ? 1 : 0, g_timeReady ? 1 : 0);
}

extern "C" void __appExit(void) {
    if (g_log)
        std::fclose(g_log);
    if (g_capsaReady) capsaExit();
    if (g_timeReady) timeExit();
    if (g_psmReady) psmExit();
    if (g_lblReady) lblExit();
    if (g_gpioReady) gpioExit();
    if (g_audctlReady) audctlExit();
    if (g_setReady) setExit();
    if (g_setsysReady) setsysExit();
    fsdevUnmountAll();
    fsExit();
    if (g_hidReady) hidExit();
    appletExit();
    smExit();
}

namespace {

// ── Asking the daemon ──────────────────────────────────────────────────────
// The general channel request the HOME reads (menu_messages.cpp,
// handleGeneralChannel): 3 sleep, 5 turn off, 6 restart.
void tellHome(u32 msg) {
    AppletStorage st;
    Result rc = appletCreateStorage(&st, 16);
    if (R_SUCCEEDED(rc)) {
        const u32 h[4] = {0x534D4153 /* "SAMS" */, 1, msg, 0};
        rc = appletStorageWrite(&st, 0, h, sizeof(h));
        if (R_SUCCEEDED(rc))
            rc = appletPushToGeneralChannel(&st); // closes the storage
        else
            appletStorageClose(&st);
    }
    logf("[home] request %u rc=0x%X", msg, rc);
}

// ── Settings shared with the menu ─────────────────────────────────────────
// The accent and the language, read from the menu's config.json (only the
// two numbers, no JSON library for that).
struct MenuLook {
    int accent = 1;
    bool spanish = true;
    bool use12Hour = false;
    bool noticesTop = false; // Ajustes › Notificaciones: every notice from the island
};

std::string readSmall(const char* path) {
    std::string out;
    std::FILE* f = std::fopen(path, "rb");
    if (!f)
        return out;
    char buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0 && out.size() < 512 * 1024)
        out.append(buf, n);
    std::fclose(f);
    return out;
}

// The text after "key": (skips spaces and an opening quote).
std::string jsonValue(const std::string& text, const char* key) {
    const std::string k = std::string("\"") + key + "\"";
    const size_t at = text.find(k);
    if (at == std::string::npos)
        return {};
    size_t i = text.find(':', at + k.size());
    if (i == std::string::npos)
        return {};
    ++i;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\n' || text[i] == '\r' || text[i] == '\t'))
        ++i;
    const bool quoted = i < text.size() && text[i] == '"';
    if (quoted)
        ++i;
    size_t end = i;
    while (end < text.size() && (quoted ? text[end] != '"' : (text[end] != ',' && text[end] != '}' && text[end] != '\n')))
        ++end;
    return text.substr(i, end - i);
}

MenuLook readMenuLook() {
    MenuLook look;
    const std::string text = readSmall("sdmc:/config/OmniLaunch/config.json");
    const std::string accent = jsonValue(text, "accent");
    if (!accent.empty() && accent[0] >= '0' && accent[0] <= '6' && accent.size() == 1)
        look.accent = accent[0] - '0';
    look.use12Hour = jsonValue(text, "clockUse12Hour") == "true";
    look.noticesTop = jsonValue(text, "noticesTop") == "true";
    const std::string lang = jsonValue(text, "uiLanguageOverride");
    if (!lang.empty() && lang != "auto") {
        look.spanish = lang.rfind("es", 0) == 0;
    } else if (g_setReady) {
        u64 code = 0;
        SetLanguage sl = SetLanguage_ES;
        if (R_SUCCEEDED(setGetSystemLanguage(&code)) && R_SUCCEEDED(setMakeLanguage(code, &sl)))
            look.spanish = sl == SetLanguage_ES || sl == SetLanguage_ES419;
    }
    return look;
}

// The menu's accents (CardsChrome::kAccents), in the same order.
const ovl::Color kAccents[7] = {{1.f, 1.f, 1.f, 1.f},      {0.36f, 0.68f, 1.f, 1.f}, {0.30f, 0.86f, 0.47f, 1.f},
                                {1.f, 0.46f, 0.72f, 1.f},  {1.f, 0.63f, 0.26f, 1.f}, {0.72f, 0.55f, 1.f, 1.f},
                                {1.f, 0.84f, 0.36f, 1.f}};

// ── Volume ─────────────────────────────────────────────────────────────────
// The bar shows whenever the volume changes. The console answers the buttons;
// only if nobody does, this moves it (volume_logic.hpp, Ronda 82).
struct VolumeWatch {
    bool ready = false;
    s32 level = -1, max = 15;
    AudioTarget target = AudioTarget_Speaker;
    GpioPadSession pad[2] = {};
    bool padOk[2] = {false, false}, held[2] = {false, false};
    ovl::VolumeButtons buttons;
    bool reported[2] = {false, false}; // the log says once who moves it

    AudioTarget currentTarget() const {
        AudioTarget t = AudioTarget_Invalid;
        if (R_FAILED(audctlGetActiveOutputTarget(&t)) || t == AudioTarget_Invalid) {
            if (R_FAILED(audctlGetDefaultTarget(&t)) || t == AudioTarget_Invalid)
                t = AudioTarget_Speaker;
        }
        return t;
    }

    void start() {
        if (!g_audctlReady)
            return;
        s32 mn = 0, mx = 15;
        if (R_SUCCEEDED(audctlGetTargetVolumeMax(&mx)) && mx > 0)
            max = mx;
        (void)mn;
        target = currentTarget();
        ready = R_SUCCEEDED(audctlGetTargetVolume(&level, target));
        if (g_gpioReady) {
            padOk[0] = R_SUCCEEDED(gpioOpenSession(&pad[0], GpioPadName_ButtonVolUp));
            padOk[1] = R_SUCCEEDED(gpioOpenSession(&pad[1], GpioPadName_ButtonVolDown));
        }
        logf("[vol] ready=%d target=%d level=%d max=%d buttons=%d/%d", ready ? 1 : 0, (int)target, (int)level,
             (int)max, padOk[0] ? 1 : 0, padOk[1] ? 1 : 0);
    }

    // Returns true when the island should show (level in `level`). At either
    // end a press shows it too, and the island bounces (VolumeIsland).
    bool poll(float now) {
        if (!ready)
            return false;
        const AudioTarget t = currentTarget();
        s32 v = level;
        if (R_FAILED(audctlGetTargetVolume(&v, t)))
            return false;
        if (t != target) {
            target = t; // headphones in or out: the new level, without the bar
            level = v;
            buttons.waiting = false;
            return false;
        }
        const bool changed = v != level;
        level = v;
        // The buttons: pressed is low.
        for (int i = 0; i < 2; ++i) {
            GpioValue gv = GpioValue_High;
            if (padOk[i] && R_SUCCEEDED(gpioPadGetValue(&pad[i], &gv)))
                held[i] = gv == GpioValue_Low;
        }
        const auto st = buttons.step(now, level, changed, held[0], held[1], max);
        if (buttons.consoleDoes && !reported[0]) {
            reported[0] = true;
            logf("[vol] the console answers the buttons");
        }
        if (st.set >= 0 && R_SUCCEEDED(audctlSetTargetVolume(target, st.set))) {
            level = st.set;
            if (!reported[1]) {
                reported[1] = true;
                logf("[vol] nobody answered the button: the overlay does");
            }
        }
        return st.show;
    }
};

// ── The menu of holding HOME (Ronda 81, parte 2) ──────────────────────────
// The controllers as the menu's Mandos reads them (CardsPads.cpp, readLook):
// J1 to J8, then the Joy-Con on the console.
// Zero means the controller does not say its colour.
ovl::Color padColor(Result rc, const HidNpadControllerColor& c) {
    if (R_FAILED(rc) || c.main == 0)
        return {0.36f, 0.38f, 0.44f, 1.f};
    return {static_cast<float>(c.main & 0xFF) / 255.f, static_cast<float>((c.main >> 8) & 0xFF) / 255.f,
            static_cast<float>((c.main >> 16) & 0xFF) / 255.f, 1.f};
}

void readPads(std::vector<ovl::PadInfo>& out) {
    out.clear();
    if (!g_hidReady)
        return;
    for (int slot = 0; slot < 9; ++slot) {
        const HidNpadIdType id = slot == 8 ? HidNpadIdType_Handheld : static_cast<HidNpadIdType>(HidNpadIdType_No1 + slot);
        PadState pad;
        padInitialize(&pad, id);
        padUpdate(&pad);
        const u32 style = padGetStyleSet(&pad);
        const u32 attr = padGetAttributes(&pad);
        if (style == 0 || (attr & HidNpadAttribute_IsConnected) == 0)
            continue;
        ovl::PadInfo p;
        p.slot = slot;
        HidPowerInfo pl = {}, pr = {};
        if (style & (HidNpadStyleTag_NpadJoyDual | HidNpadStyleTag_NpadHandheld)) {
            const bool l = (attr & HidNpadAttribute_IsLeftConnected) != 0;
            const bool r = (attr & HidNpadAttribute_IsRightConnected) != 0;
            p.kind = l && !r ? ovl::PadKind::Left : r && !l ? ovl::PadKind::Right : ovl::PadKind::Pair;
            hidGetNpadPowerInfoSplit(id, &pl, &pr);
            HidNpadControllerColor cl{}, cr{};
            const Result rc = hidGetNpadControllerColorSplit(id, &cl, &cr);
            p.body = padColor(rc, p.kind == ovl::PadKind::Right ? cr : cl);
            p.bodyR = padColor(rc, cr);
            if (p.kind == ovl::PadKind::Right)
                pl = pr;
            else if (p.kind == ovl::PadKind::Pair) {
                // A pair shows the lower of the two, as Mandos does.
                if (pr.battery_level < pl.battery_level)
                    pl.battery_level = pr.battery_level;
                pl.is_charging = pl.is_charging || pr.is_charging;
            }
        } else {
            const u32 device = hidGetNpadDeviceType(id);
            if (style & HidNpadStyleTag_NpadJoyLeft) p.kind = ovl::PadKind::Left;
            else if (style & HidNpadStyleTag_NpadJoyRight) p.kind = ovl::PadKind::Right;
            else if (device & HidDeviceTypeBits_Lucia) p.kind = ovl::PadKind::Snes;
            else if (device & HidDeviceTypeBits_Lagon) p.kind = ovl::PadKind::N64;
            else if (device & HidDeviceTypeBits_Lager) p.kind = ovl::PadKind::Genesis;
            else if (device & (HidDeviceTypeBits_LarkHvcLeft | HidDeviceTypeBits_LarkHvcRight |
                               HidDeviceTypeBits_LarkNesLeft | HidDeviceTypeBits_LarkNesRight)) p.kind = ovl::PadKind::Nes;
            else if (device & HidDeviceTypeBits_FullKey) p.kind = ovl::PadKind::Pro;
            else p.kind = ovl::PadKind::Other;
            hidGetNpadPowerInfoSingle(id, &pl);
            HidNpadControllerColor cs{};
            const Result rc = hidGetNpadControllerColorSingle(id, &cs);
            p.body = padColor(rc, cs);
            p.wired = (attr & HidNpadAttribute_IsWired) != 0;
        }
        p.bars = std::min<int>(static_cast<int>(pl.battery_level), 4);
        p.charging = pl.is_charging;
        out.push_back(p);
    }
}

void readHomeStatus(ovl::HomeStatus& st, const MenuLook& look) {
    st.use12Hour = look.use12Hour;
    st.timeKnown = false;
    if (g_timeReady) {
        u64 ts = 0;
        TimeCalendarTime cal = {};
        TimeCalendarAdditionalInfo info = {};
        if (R_SUCCEEDED(timeGetCurrentTime(TimeType_Default, &ts)) &&
            R_SUCCEEDED(timeToCalendarTimeWithMyRule(ts, &cal, &info))) {
            st.hour = cal.hour;
            st.minute = cal.minute;
            st.day = cal.day;
            st.month = std::clamp<int>(cal.month - 1, 0, 11);
            st.weekday = std::clamp<int>(static_cast<int>(info.wday), 0, 6);
            st.timeKnown = true;
        }
    }
    st.battery = -1;
    if (g_psmReady) {
        u32 pct = 0;
        if (R_SUCCEEDED(psmGetBatteryChargePercentage(&pct)))
            st.battery = static_cast<int>(std::min<u32>(pct, 100));
        PsmChargerType ct = PsmChargerType_Unconnected;
        st.charging = R_SUCCEEDED(psmGetChargerType(&ct)) && ct != PsmChargerType_Unconnected;
    }
    st.brightnessKnown = false;
    if (g_lblReady) {
        float b = 0.5f;
        bool autoOn = false;
        if (R_SUCCEEDED(lblGetCurrentBrightnessSetting(&b))) {
            st.brightness = std::clamp(b, 0.f, 1.f);
            st.brightnessKnown = true;
        }
        if (R_SUCCEEDED(lblIsAutoBrightnessControlEnabled(&autoOn)))
            st.autoBrightness = autoOn;
    }
    readPads(st.pads);
}

bool sameStatus(const ovl::HomeStatus& a, const ovl::HomeStatus& b) {
    if (a.hour != b.hour || a.minute != b.minute || a.day != b.day || a.timeKnown != b.timeKnown ||
        a.use12Hour != b.use12Hour || !(a.net == b.net) || a.battery != b.battery || a.charging != b.charging ||
        a.brightnessKnown != b.brightnessKnown || a.autoBrightness != b.autoBrightness ||
        std::fabs(a.brightness - b.brightness) > 0.004f || a.volumeKnown != b.volumeKnown || a.volume != b.volume ||
        a.volumeMax != b.volumeMax || a.drive != b.drive || a.pads.size() != b.pads.size())
        return false;
    for (std::size_t i = 0; i < a.pads.size(); ++i) {
        const ovl::PadInfo &p = a.pads[i], &q = b.pads[i];
        if (p.slot != q.slot || p.kind != q.kind || p.bars != q.bars || p.charging != q.charging || p.wired != q.wired ||
            p.body.r != q.body.r || p.body.g != q.body.g || p.body.b != q.body.b)
            return false;
    }
    return true;
}

// "Buscar": Prisma's Mandos, searching. The menu reads this when the HOME it
// is asked for arrives (CardsHomeSystem.cpp, takeOverlayAsk), and only if it
// is recent (the tick is the console's, the same in every process).
// Música ("music"), Mandos ("pads") and Ajustes ("settings") open their screen;
// Recibir ("receive_on", "receive_off") only turns it on or off.
void askMenu(const char* what) {
    std::FILE* f = std::fopen("sdmc:/config/OmniLaunch/overlay_ask.txt", "w");
    if (f) {
        std::fprintf(f, "%s %llu\n", what, (unsigned long long)armGetSystemTick());
        std::fclose(f);
    }
    logf("[home] asked the menu for '%s' (file %d)", what, f ? 1 : 0);
    tellHome(2); // the HOME, as a short press
}

// ── The tiles (Ronda 81, parte 4) ─────────────────────────────────────────
// Airplane mode and Wi-Fi: the same nifm:s calls as Prisma's Wi-Fi
// (core/WifiNifm.cpp). Airplane mode = the console's wireless off (what
// Prisma's old quick panel did; Bluetooth is left alone, so the controllers
// stay). Wi-Fi = the console's Wi-Fi flag; turning it on also takes the
// console out of airplane mode, as "Activar Wi-Fi" does in Prisma.
struct NifmGeneral {
    Service srv{}, s{};
    Result rc;
    NifmGeneral() {
        rc = smGetService(&srv, "nifm:s");
        if (R_SUCCEEDED(rc)) {
            const u64 reserved = 0;
            rc = serviceDispatchIn(&srv, 5, reserved, .in_send_pid = true, .out_num_objects = 1, .out_objects = &s);
        }
    }
    ~NifmGeneral() {
        serviceClose(&s);
        serviceClose(&srv);
    }
    NifmGeneral(const NifmGeneral&) = delete;
    NifmGeneral& operator=(const NifmGeneral&) = delete;
};

// wireless: not in airplane mode; lan: the Wi-Fi flag.
bool readRadios(bool& wireless, bool& lan) {
    NifmGeneral g;
    if (R_FAILED(g.rc))
        return false;
    u8 value = 0;
    if (R_FAILED(serviceDispatchOut(&g.s, 17, value)))
        return false;
    wireless = (value & 1) != 0;
    lan = true;
    if (g_setsysReady)
        setsysGetWirelessLanEnableFlag(&lan);
    return true;
}

Result setWireless(bool on) {
    NifmGeneral g;
    if (R_FAILED(g.rc))
        return g.rc;
    const u8 value = on ? 1 : 0;
    return serviceDispatchIn(&g.s, 16, value);
}

// ── The network, for the panel's header (4.1) ─────────────────────────────
// Asking nifm can take a tenth of a second or more, which would stop the panel
// halfway in: a thread of its own does it, only while the panel is open.
class NetWatch {
public:
    void start() {
        ueventCreate(&m_wake, true);
        const Result rc = threadCreate(&m_thread, [](void* p) { static_cast<NetWatch*>(p)->loop(); }, this, m_stack, sizeof(m_stack), 0x3B, -2);
        m_ready = R_SUCCEEDED(rc) && R_SUCCEEDED(threadStart(&m_thread));
        logf("[net] watch rc=0x%X ready=%d", rc, m_ready ? 1 : 0);
    }
    // The panel is open or not. Opening it asks at once.
    void look(bool on) {
        if (!m_ready || on == m_on.load())
            return;
        m_on = on;
        if (on)
            ueventSignal(&m_wake);
    }
    ovl::NetInfo now() {
        mutexLock(&m_lock);
        ovl::NetInfo copy = m_info;
        mutexUnlock(&m_lock);
        return copy;
    }

private:
    // An entry of a search, as Prisma's Wi-Fi reads it (core/WifiControl.cpp, readSeen).
    static constexpr std::size_t kEntry = 0x34;

    // The access point in use. How it answers is not written anywhere: as a
    // buffer or in the reply itself. A refused try closes its session.
    bool accessPoint(u8 (&entry)[kEntry]) {
        for (int i = 0; i < 2; ++i) {
            const int way = (m_way + i) % 2;
            NifmGeneral g;
            if (R_FAILED(g.rc))
                return false;
            std::memset(entry, 0, sizeof(entry));
            Result rc;
            if (way == 0) {
                rc = serviceDispatch(&g.s, 36, .buffer_attrs = {SfBufferAttr_FixedSize | SfBufferAttr_HipcPointer | SfBufferAttr_Out},
                                     .buffers = {{entry, sizeof(entry)}});
            } else {
                struct { u8 b[kEntry]; } raw{};
                rc = serviceDispatchOut(&g.s, 36, raw);
                if (R_SUCCEEDED(rc))
                    std::memcpy(entry, raw.b, sizeof(entry));
            }
            if (R_SUCCEEDED(rc)) {
                m_way = way;
                return true;
            }
        }
        return false;
    }

    ovl::NetInfo read() {
        using K = ovl::NetInfo::Kind;
        ovl::NetInfo out;
        struct { u8 type, strength, status; } state{};
        {
            NifmGeneral g;
            if (R_FAILED(g.rc))
                return out;
            if (R_FAILED(serviceDispatchOut(&g.s, 18, state)) || state.status != NifmInternetConnectionStatus_Connected) {
                out.kind = K::None;
                return out;
            }
        }
        if (state.type == NifmInternetConnectionType_Ethernet) {
            out.kind = K::Cable;
            return out;
        }
        out.kind = K::Wifi;
        out.bars = std::min<int>(state.strength, 3);
        u8 e[kEntry];
        if (accessPoint(e)) {
            u16 channel = 0;
            std::memcpy(&channel, e + 0x2E, sizeof(channel));
            out.ghz = ovl::bandOf(channel);
            if (e[0] > 0 && e[0] <= 32)
                out.name.assign(reinterpret_cast<const char*>(e + 1), e[0]);
        }
        if (!m_said) {
            m_said = true;
            logf("[net] bars %d, band %s", out.bars, out.ghz.empty() ? "unknown" : out.ghz.c_str());
        }
        return out;
    }

    void loop() {
        for (;;) {
            waitSingle(waiterForUEvent(&m_wake), UINT64_MAX);
            while (m_on.load()) {
                ovl::NetInfo info = read();
                mutexLock(&m_lock);
                m_info = std::move(info);
                mutexUnlock(&m_lock);
                waitSingle(waiterForUEvent(&m_wake), 2'500'000'000ULL);
            }
        }
    }

    alignas(0x1000) u8 m_stack[0x4000];
    Thread m_thread = {};
    UEvent m_wake = {};
    Mutex m_lock = 0;
    ovl::NetInfo m_info;
    std::atomic<bool> m_on{false};
    bool m_ready = false, m_said = false;
    int m_way = 0;
};
NetWatch g_net; // for good: the overlay never stops

// "No molestar": a file the menu looks at (CardsHomeNotices.cpp, quietNow).
constexpr const char* kQuietPath = "sdmc:/config/OmniLaunch/quiet.txt";
// Prisma leaves this one while it receives files (CardsReceive.cpp).
constexpr const char* kReceivingPath = "sdmc:/config/OmniLaunch/receiving.txt";
bool fileThere(const char* path) {
    std::FILE* f = std::fopen(path, "rb");
    if (f)
        std::fclose(f);
    return f != nullptr;
}
bool setQuiet(bool on) {
    if (!on)
        return std::remove(kQuietPath) == 0 || !fileThere(kQuietPath);
    std::FILE* f = std::fopen(kQuietPath, "w");
    if (f) {
        std::fputs("Prisma: No molestar (menu de HOME)\n", f);
        std::fclose(f);
    }
    return f != nullptr;
}

// What is in front (Ronda 82). The daemon writes it when it changes
// (main.cpp, publishFront): "home", "game <title>" or "other" (a homebrew or a
// console screen). Without the file it is taken as the HOME, as before.
struct Front {
    bool game = false; // not the HOME: the panel keeps to what does not leave it
    u64 title = 0;
};
Front readFront() {
    Front out;
    if (std::FILE* f = std::fopen("sdmc:/config/OmniLaunch/front.txt", "rb")) {
        char what[16] = {};
        unsigned long long title = 0;
        const int n = std::fscanf(f, "%15s %llx", what, &title);
        std::fclose(f);
        out.game = n >= 1 && std::strcmp(what, "home") != 0;
        out.title = n >= 2 ? title : 0;
    }
    return out;
}

// The external storage (4.6): the daemon says in drive.txt how many drives a copy
// could go to, and takes them out when it is asked (cart_install.cpp there: the
// same request as Prisma's HOME, CardsUsbGames.cpp).
struct DriveWatch {
#define PRISMA_CART "sdmc:/config/OmniLaunch/cart_install/"
    static constexpr float kTimeout = 45.f; // a hard drive takes a while to stop
    int count = -1;      // -1: not read yet
    float readAt = -100.f, askedAt = -1.f, pollAt = -100.f, saidAt = -100.f, quietUntil = 0.f;
    ovl::Drive said = ovl::Drive::None; // how the last one went, for a moment

    static int drives() {
        int n = 0;
        if (std::FILE* f = std::fopen(PRISMA_CART "drive.txt", "r")) {
            if (std::fscanf(f, "%d", &n) != 1) n = 0;
            std::fclose(f);
        }
        return n;
    }
    static bool copying() {
        if (fileThere(PRISMA_CART "request.txt"))
            return true;
        int state = 0;
        if (std::FILE* f = std::fopen(PRISMA_CART "progress.txt", "r")) {
            if (std::fscanf(f, "%*x %*d %*d %d", &state) != 1) state = 0;
            std::fclose(f);
        }
        return state == 1;
    }
    void say(ovl::Drive d, float now) { said = d; saidAt = now; }
    void eject(float now) {
        if (askedAt >= 0.f)
            return;
        if (copying()) {
            say(ovl::Drive::Copying, now);
            return;
        }
        std::remove(PRISMA_CART "eject.txt");
        std::FILE* f = std::fopen(PRISMA_CART "request.txt", "w");
        if (!f) {
            say(ovl::Drive::Failed, now);
            return;
        }
        std::fputs("0 0 4\n", f);
        std::fclose(f);
        askedAt = pollAt = now;
        logf("[drive] eject asked");
    }
    // What the panel shows of it.
    ovl::Drive now(float t) const {
        return askedAt >= 0.f ? ovl::Drive::Ejecting : t - saidAt < 4.f ? said : count > 0 ? ovl::Drive::Here : ovl::Drive::None;
    }
    // True: what the panel shows may be another thing now. `arrived`: one has just been plugged in.
    bool poll(float t, bool often, bool& arrived) {
        const ovl::Drive was = now(t);
        if (askedAt >= 0.f && t - pollAt >= 0.3f) {
            pollAt = t;
            char word[16] = {};
            if (std::FILE* f = std::fopen(PRISMA_CART "eject.txt", "r")) {
                if (std::fscanf(f, "%15s", word) != 1) word[0] = 0;
                std::fclose(f);
            }
            if (word[0] || t - askedAt > kTimeout) {
                logf("[drive] eject: %s", word[0] ? word : "no answer");
                std::remove(PRISMA_CART "eject.txt");
                const bool gone = !std::strcmp(word, "ok") || !std::strcmp(word, "none");
                say(gone ? ovl::Drive::Ejected : !std::strcmp(word, "busy") ? ovl::Drive::Busy : ovl::Drive::Failed, t);
                askedAt = -1.f;
                if (gone) count = 0;
                readAt = t; // the daemon writes drive.txt a moment later
            }
        }
        if (askedAt < 0.f && t - readAt >= (often ? 0.5f : 3.f)) {
            readAt = t;
            const int n = drives();
            arrived = count == 0 && n > 0 && t > quietUntil && t - saidAt > 4.f;
            count = n;
        }
        return now(t) != was;
    }
    // After sleeping the drives go and come back: that is not news.
    void woke(float t) { quietUntil = t + 20.f; }
#undef PRISMA_CART
};

// Boost (Ronda 82): clock speeds from the console's own table, never beyond
// it (as sys-clk does, through pcv/clkrst). Three levels or chosen by hand
// (ui.hpp, BoostState); "Base en mano" is now part of it. On battery the
// graphics stop where sys-clk stops them. Docked only the CPU changes.
// The console puts its own speeds back on many occasions (a game opening or
// closing, the dock, waking up), so while it is on they are looked at once a
// second. Turned off, the speeds the console's current configuration asks for
// go back (the daemon's table, power.cpp). Only in memory: a restart turns it
// off.
struct Clocks {
    ovl::BoostState boost;
    bool tried = false, ready = false, newer = false;
    float checkAt = -100.f;
    int raised = 0; // log lines, so a console that keeps undoing it does not fill the log

    static constexpr u32 kSafeGpu = 460800000u; // the console's own top in handheld

    bool start() {
        if (!tried) {
            tried = true;
            ready = R_SUCCEEDED(clkrstInitialize());
            std::FILE* f = std::fopen("sdmc:/atmosphere/contents/00FF0000636C6BFF/flags/boot2.flag", "rb");
            if (f)
                std::fclose(f);
            logf("[clock] clkrst=%d sys-clk installed=%d%s", ready ? 1 : 0, f ? 1 : 0,
                 f ? " (it may put its own speeds back)" : "");
        }
        return ready;
    }
    bool active() const { return boost.on(); }
    // Asked every time: libnx's appletGetOperationMode keeps what it was at the
    // start unless its own message loop runs, and here it does not (until
    // Ronda 82 the dock was only noticed if the console started in it).
    static bool docked() {
        u8 mode = AppletOperationMode_Handheld;
        Service* srv = appletGetServiceSession_CommonStateGetter();
        if (!srv || !serviceIsActive(srv))
            return false;
        serviceAssumeDomain(srv);
        return R_SUCCEEDED(serviceDispatchOut(srv, 5, mode)) && mode == AppletOperationMode_Console;
    }

    // Unknown counts as the first model: the lower limit.
    void readModel() {
        SetSysProductModel model = SetSysProductModel_Invalid;
        const Result rc = g_setsysReady ? setsysGetProductModel(&model) : MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
        newer = R_SUCCEEDED(rc) && model >= SetSysProductModel_Iowa;
        logf("[clock] model %d rc=0x%X: graphics on battery up to %u MHz", (int)model, rc,
             ovl::kGpuHz[ovl::boostGpuLimit(false, false, newer)] / 1000000u);
    }
    // Dock and charger now. True when the limit moved.
    bool readPower() {
        const ovl::BoostState old = boost;
        boost.docked = docked();
        PsmChargerType ct = PsmChargerType_Unconnected;
        boost.charging = g_psmReady && R_SUCCEEDED(psmGetChargerType(&ct)) && ct == PsmChargerType_EnoughPower;
        boost.gpuMax = ovl::boostGpuLimit(boost.docked, boost.charging, newer);
        return !(old == boost);
    }

    // Raises the clock to `hz`. Above `most` it comes down to it too.
    void setRate(PcvModuleId module, u32 hz, const char* name, u32 most, const char* why) {
        ClkrstSession session{};
        if (R_FAILED(clkrstOpenSession(&session, module, 3)))
            return;
        u32 cur = 0;
        clkrstGetClockRate(&session, &cur);
        if (cur + 1000000u < hz || cur > most + 1000000u) {
            const Result rc = clkrstSetClockRate(&session, hz);
            u32 now = 0;
            clkrstGetClockRate(&session, &now);
            if (raised < 60) {
                ++raised;
                logf("[clock] %s %s %u -> %u MHz (want %u, rc=0x%X)", why, name, cur / 1000000u, now / 1000000u,
                     hz / 1000000u, rc);
            }
        }
        clkrstCloseSession(&session);
    }

    void apply(float now) {
        checkAt = now;
        if (!active() || !start())
            return;
        readPower();
        constexpr u32 kAny = 0xF0000000u;
        const int cpu = ovl::boostCpuStep(boost), gpu = ovl::boostGpuStep(boost);
        if (cpu > 0)
            setRate(PcvModuleId_CpuBus, ovl::kCpuHz[cpu], "CPU", kAny, "boost");
        if (!boost.docked) {
            // Over what was asked (a lower level, or the charger just taken
            // out) it comes down; the console's own speeds are left alone.
            const u32 want = ovl::kGpuHz[gpu];
            if (gpu > 0)
                setRate(PcvModuleId_GPU, want, "GPU", std::max(want, kSafeGpu), "boost");
            const int mem = ovl::boostMemStep(boost);
            if (mem > 0)
                setRate(PcvModuleId_EMC, ovl::kMemHz[mem], "MEM", kAny, "boost");
        }
    }

    // The console's own speeds for its configuration now.
    void restore() {
        if (!start())
            return;
        struct Rates { u32 config, cpu, gpu, mem; };
        static const Rates kTable[] = {
            {0x00010000, 1020000000, 384000000, 1600000000}, {0x00010001, 1020000000, 768000000, 1600000000},
            {0x00010002, 1224000000, 691200000, 1600000000}, {0x00020000, 1020000000, 230400000, 1600000000},
            {0x00020001, 1020000000, 307200000, 1600000000}, {0x00020002, 1224000000, 230400000, 1600000000},
            {0x00020003, 1020000000, 307200000, 1331200000}, {0x00020004, 1020000000, 384000000, 1331200000},
            {0x00020005, 1020000000, 307200000, 1065600000}, {0x00020006, 1020000000, 384000000, 1065600000},
            {0x92220007, 1020000000, 460800000, 1600000000}, {0x92220008, 1020000000, 460800000, 1331200000},
            // The console's own boost (loading): CPU 1785, GPU 76.8.
            {0x92220009, 1785000000, 76800000, 1600000000},  {0x9222000A, 1785000000, 76800000, 1331200000},
            {0x9222000B, 1020000000, 76800000, 1600000000},  {0x9222000C, 1020000000, 76800000, 1331200000},
        };
        u32 config = 0;
        Result rc = MAKERESULT(Module_Libnx, LibnxError_NotFound);
        Service apmSys{};
        if (!hosversionBefore(7, 0, 0) && R_SUCCEEDED(smGetService(&apmSys, "apm:sys"))) {
            rc = serviceDispatchOut(&apmSys, 7, config); // GetCurrentPerformanceConfiguration
            serviceClose(&apmSys);
        }
        const bool dock = docked();
        Rates want{0, 1020000000, dock ? 768000000u : 307200000u, dock ? 1600000000u : 1331200000u};
        bool known = false;
        for (const Rates& r : kTable)
            if (R_SUCCEEDED(rc) && r.config == config) {
                want = r;
                known = true;
                break;
            }
        logf("[clock] back to the console's speeds: config 0x%08X rc=0x%X%s", config, rc, known ? "" : " (not in the table: the usual ones)");
        setRate(PcvModuleId_CpuBus, want.cpu, "CPU", want.cpu, "restore");
        setRate(PcvModuleId_GPU, want.gpu, "GPU", want.gpu, "restore");
        setRate(PcvModuleId_EMC, want.mem, "MEM", want.mem, "restore");
    }
};

// ── Notices (Ronda 83) ─────────────────────────────────────────────────────
// What Nintendo's said above the games. The battery and the controllers are
// looked at; for a screenshot the console keeps the last one it took with a
// small picture of it (caps:a), and may also say so in a message (92, 93).
struct NoticeWatch {
    ovl::BatteryWatch battery;
    ovl::PadWatch pads;
    std::vector<ovl::PadInfo> list;
    float batteryAt = 0.f, padsAt = 0.f, shotAt = 0.f, shotSoonUntil = -1.f;
    ovl::ShotWatch shots;
    CapsAlbumFileId last[2] = {};  // a screenshot, a video
    bool known[2] = {false, false}, reported[2] = {false, false};
    std::vector<u8> picture;       // 96x54, RGBA8

    // The console's downloads. Its own list says how each title is; a few per
    // second, so neither the game nor the menus here wait for it. (Not its
    // event: the daemon waits on that one.)
    ovl::DownloadWatch downloads;
    std::vector<u64> titles, look;
    std::size_t titleNext = 0;
    bool nsTried = false, nsReady = false, nsSaid = false;
    float viewsAt = 0.f;

    // The name the daemon keeps of each game (switchu/control_cache.hpp, Meta).
    static std::string titleName(u64 title) {
        char path[96];
        std::snprintf(path, sizeof(path), "sdmc:/config/OmniLaunch/control_cache/%016lX.meta", (unsigned long)title);
        std::string name;
        struct {
            u32 magic, version;
            u64 title;
            u8 user[8];
            u64 sizes[9];
            char display[0x10], name[0x201];
        } meta = {};
        static_assert(offsetof(decltype(meta), name) == 0x70);
        if (std::FILE* f = std::fopen(path, "rb")) {
            const size_t want = offsetof(decltype(meta), name) + sizeof(meta.name);
            if (std::fread(&meta, 1, want, f) == want && meta.magic == 0x53554343 && meta.version == 5 && meta.title == title) {
                meta.name[sizeof(meta.name) - 1] = 0;
                name = meta.name;
            }
            std::fclose(f);
        }
        if (!name.empty())
            return name;
        // New, and downloaded with a game open: the daemon has not read it yet.
        std::vector<u8> data;
        try {
            data.resize(sizeof(NsApplicationControlData));
        } catch (...) {
            return name;
        }
        auto* control = reinterpret_cast<NsApplicationControlData*>(data.data());
        u64 size = 0;
        NacpLanguageEntry* entry = nullptr;
        if (R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage, title, control, data.size(), &size)) &&
            size >= sizeof(NacpStruct) && R_SUCCEEDED(nacpGetLanguageEntry(&control->nacp, &entry)) && entry)
            name.assign(entry->name, strnlen_(entry->name, sizeof(entry->name)));
        return name;
    }
    static size_t strnlen_(const char* s, size_t max) {
        size_t n = 0;
        while (n < max && s[n]) ++n;
        return n;
    }

    void readTitles() {
        titles.clear();
        NsApplicationRecord some[16];
        for (s32 at = 0; at < 1024;) {
            s32 n = 0;
            if (R_FAILED(nsListApplicationRecord(some, 16, at, &n)) || n <= 0)
                break;
            for (s32 i = 0; i < n; ++i) titles.push_back(some[i].application_id);
            at += n;
            if (n < 16)
                break;
        }
        titleNext = 0;
    }

    void pollDownloads(ovl::NoticeIsland& island, const ovl::Texts& t, float now) {
        if (!nsTried) {
            nsTried = true;
            const Result rc = nsInitialize();
            nsReady = R_SUCCEEDED(rc);
            logf("[notice] downloads: ns rc=0x%X", rc);
        }
        if (!nsReady)
            return;
        constexpr std::size_t kEach = 16;
        if (titleNext >= titles.size())
            readTitles();
        look.clear();
        for (const auto& i : downloads.going) look.push_back(i.title); // these every time
        for (std::size_t n = 0; n < kEach && titleNext < titles.size(); ++n, ++titleNext)
            if (!downloads.watching(titles[titleNext])) look.push_back(titles[titleNext]);
        if (look.empty())
            return;
        // As switchu/ns_ext.hpp names them.
        struct View {
            u64 title;
            u32 x8, flags;
            u64 done, total;
            u8 rest[0x30];
        };
        static_assert(sizeof(View) == sizeof(NsApplicationView));
        static View views[2 * kEach];
        std::memset(views, 0, sizeof(views));
        const u64 began = armGetSystemTick();
        const Result rc = nsGetApplicationView(reinterpret_cast<NsApplicationView*>(views), look.data(), (s32)look.size());
        if (!nsSaid) {
            nsSaid = true;
            logf("[notice] downloads: %u titles, %u looked at in %.1f ms rc=0x%X", (unsigned)titles.size(), (unsigned)look.size(),
                 (double)armTicksToNs(armGetSystemTick() - began) / 1e6, rc);
        }
        if (R_FAILED(rc)) {
            // One of them may be gone since the list was read.
            readTitles();
            auto& g = downloads.going;
            g.erase(std::remove_if(g.begin(), g.end(), [&](const auto& i) {
                        return std::find(titles.begin(), titles.end(), i.title) == titles.end();
                    }), g.end());
            return;
        }
        const bool inGame = !downloads.going.empty() && readFront().game;
        for (std::size_t i = 0; i < look.size(); ++i) {
            const View& v = views[i];
            const bool going = (v.flags & BIT(5)) != 0, was = downloads.watching(look[i]);
            const bool ended = downloads.step(now, look[i], going, (v.flags & BIT(1)) != 0, v.done, v.total, inGame);
            if (going != was || ended)
                logf("[notice] download %016lX: going=%d flags=0x%X %lu of %lu%s", (unsigned long)look[i], going ? 1 : 0, v.flags,
                     (unsigned long)v.done, (unsigned long)v.total, ended ? ", complete" : "");
            if (!ended || quiet())
                continue;
            ovl::Notice n;
            n.icon = ovl::Notice::Icon::Download;
            const std::string name = titleName(look[i]);
            n.text = name.empty() ? t.noticeDownload : t.noticeDownload + "  ·  " + name;
            island.push(std::move(n));
        }
    }

    // Asleep, or something held it for long: controllers that come back are not news.
    void woke() { pads.forget(); }

    static bool quiet() { return fileThere(kQuietPath); }

    // The newest one, 0 a screenshot, 1 a video. True when it is a new one.
    bool newest(int kind) {
        if (picture.empty())
            picture.resize(96 * 54 * 4);
        CapsAlbumFileId id = {};
        u64 size = 0;
        const Result rc = kind == 0 ? capsaGetLastOverlayScreenShotThumbnail(&id, &size, picture.data(), picture.size())
                                    : capsaGetLastOverlayMovieThumbnail(&id, &size, picture.data(), picture.size());
        if (!reported[kind]) {
            reported[kind] = true;
            logf("[notice] last %s rc=0x%X", kind == 0 ? "screenshot" : "video", rc);
        }
        if (R_FAILED(rc))
            return false;
        // Only what names it: the rest of the structure changed with the firmware.
        const bool same = last[kind].application_id == id.application_id &&
                          std::memcmp(&last[kind].datetime, &id.datetime, sizeof(id.datetime)) == 0;
        const bool fresh = known[kind] && !same;
        last[kind] = id;
        known[kind] = true;
        return fresh;
    }

    void sayShot(ovl::NoticeIsland& island, const ovl::Texts& t, int kind, bool withPicture) {
        if (quiet())
            return;
        ovl::Notice n;
        n.icon = ovl::Notice::Icon::Picture;
        n.text = kind == 0 ? t.noticeShot : t.noticeVideo;
        if (withPicture) {
            n.picture.w = 96;
            n.picture.h = 54;
            n.picture.px = picture;
            for (std::size_t i = 3; i < n.picture.px.size(); i += 4)
                n.picture.px[i] = 255;
        }
        logf("[notice] %s, picture %d", kind == 0 ? "screenshot" : "video", withPicture ? 1 : 0);
        island.push(std::move(n));
    }

    // The console said one was saved. It is looked for at once and often: its
    // small picture may take a moment more.
    void shotMessage(int kind, float now) {
        shots.message(kind, now);
        shotSoonUntil = std::max(shotSoonUntil, now + 1.5f);
        shotAt = -100.f;
    }

    void poll(ovl::NoticeIsland& island, const ovl::Texts& t, float now) {
        if (g_psmReady && now - batteryAt >= 5.f) {
            batteryAt = now;
            u32 pct = 0;
            PsmChargerType ct = PsmChargerType_Unconnected;
            if (R_SUCCEEDED(psmGetBatteryChargePercentage(&pct)) && R_SUCCEEDED(psmGetChargerType(&ct))) {
                const int say = battery.step(static_cast<int>(pct), ct != PsmChargerType_Unconnected);
                if (say >= 0) { // also with No molestar: the console is about to turn off
                    ovl::Notice n;
                    n.icon = ovl::Notice::Icon::Battery;
                    n.percent = say;
                    n.text = t.noticeBattery + "  ·  " + std::to_string(say) + " %";
                    logf("[notice] battery %d", say);
                    island.push(std::move(n));
                }
            }
        }
        // Every 50 ms after the button or the message; else three times a second.
        const bool look = now - shotAt >= (now < shotSoonUntil ? 0.05f : 0.33f);
        if (look)
            shotAt = now;
        for (int kind = 0; kind < 2; ++kind) {
            const bool found = look && g_capsaReady && newest(kind);
            if (const int say = shots.step(kind, found, now))
                sayShot(island, t, kind, say == 1);
        }
        if (g_hidReady && now - padsAt >= 0.5f) {
            padsAt = now;
            readPads(list);
            const auto e = pads.step(now, list);
            // In Prisma's HOME its own island says it (CardsPads.cpp).
            using K = ovl::PadWatch::Event;
            if (e.kind != K::None && readFront().game && !quiet()) {
                ovl::Notice n;
                n.icon = ovl::Notice::Icon::Pad;
                n.pad = e.pad.kind;
                n.body = e.pad.body;
                n.bodyR = e.pad.bodyR;
                const std::string& name = t.padNames[static_cast<int>(e.pad.kind)];
                n.text = e.kind == K::Low ? t.noticeBattery + ": " + name
                                          : name + " " + (e.kind == K::Arrived ? t.noticeArrived : t.noticeLeft);
                logf("[notice] controller %d: %d", e.pad.slot + 1, static_cast<int>(e.kind));
                island.push(std::move(n));
            }
        }
    }
};

// ── The layer ──────────────────────────────────────────────────────────────
struct Layer {
    ViDisplay display = {};
    ViLayer layer = {};
    NWindow window = {};
    Framebuffer fb = {};
    bool ready = false;

    bool open() {
        const char* step = "vi";
        Result rc = viInitialize(ViServiceType_Default);
        if (R_SUCCEEDED(rc)) { step = "display"; rc = viOpenDefaultDisplay(&display); }
        if (R_SUCCEEDED(rc)) { step = "layer"; rc = viCreateLayer(&display, &layer); }
        if (R_SUCCEEDED(rc)) { step = "scaling"; rc = viSetLayerScalingMode(&layer, ViScalingMode_FitToLayer); }
        if (R_SUCCEEDED(rc)) { step = "window"; rc = nwindowCreateFromLayer(&window, &layer); }
        if (R_SUCCEEDED(rc)) { step = "pictures"; rc = framebufferCreate(&fb, &window, 1280, 720, PIXEL_FORMAT_RGBA_4444, 2); }
        // Ronda 81, parte 3: no plain copy from libnx (it converted the whole
        // picture every frame); main.cpp keeps its own and converts only what
        // changed (ovl::toBlockLinear). Both pictures start empty.
        if (R_SUCCEEDED(rc)) {
            std::memset(fb.buf, 0, static_cast<size_t>(fb.num_fbs) * fb.fb_size);
            armDCacheFlush(fb.buf, static_cast<size_t>(fb.num_fbs) * fb.fb_size);
        }
        struct mallinfo mi = mallinfo();
        logf("[layer] open rc=0x%X (%s) layer=%llu, heap used %u KB", rc, R_SUCCEEDED(rc) ? "ok" : step,
             (unsigned long long)layer.layer_id, (unsigned)(mi.uordblks / 1024));
        ready = R_SUCCEEDED(rc);
        return ready;
    }
};

std::string assetsRoot() { return "sdmc:/switch/OmniLaunch"; }

void loadAssets(ovl::Assets& as) {
    const bool font = as.font.load(assetsRoot() + "/fonts/DejaVuSans.ttf");
    auto icon = [](const char* name, int size, ovl::Image& dst) {
        ovl::Image full;
        if (ovl::loadPng(assetsRoot() + "/icons/cards/" + name + ".png", full))
            dst = full.scaled(size);
    };
    icon("speaker", 22, as.speaker);
    icon("power", 22, as.power);
    icon("moon", 26, as.moon);
    icon("restart", 26, as.restart);
    icon("power", 26, as.powerTile);
    icon("sun", 30, as.sun);
    icon("bolt", 20, as.bolt);
    icon("pad", 24, as.pad);
    icon("airplane", 30, as.airplane);
    icon("gauge", 30, as.gauge);
    icon("download", 28, as.download);
    icon("music", 28, as.music);
    icon("bell_off", 30, as.bellOff);
    icon("gear", 28, as.gear);
    icon("moon", 28, as.moonTile);
    icon("pad", 32, as.padTile);
    for (int i = 0; i < 4; ++i)
        icon((std::string("wifi") + static_cast<char>('0' + i)).c_str(), 30, as.wifi[i]);
    icon("wifi_off", 30, as.wifiOff);
    icon("drive", 28, as.drive);
    for (int i = 0; i < 7; ++i) {
        icon((std::string("pads/") + ovl::kPadArt[i] + "_body").c_str(), ovl::padArtSize(i), as.padBody[i]);
        icon((std::string("pads/") + ovl::kPadArt[i] + "_top").c_str(), ovl::padArtSize(i), as.padTop[i]);
    }
    logf("[assets] font=%d icons=%d%d%d%d", font ? 1 : 0, as.speaker.valid() ? 1 : 0, as.moon.valid() ? 1 : 0,
         as.restart.valid() ? 1 : 0, as.power.valid() ? 1 : 0);
}

// Touch while the overlay has the input (needs [14.0.0+]; IOverlayFunctions 21).
void handleTouch(bool on) {
    if (hosversionBefore(14, 0, 0))
        return;
    Service* srv = appletGetServiceSession_Functions();
    if (!srv || !serviceIsActive(srv))
        return;
    const u8 flag = on ? 1 : 0;
    serviceAssumeDomain(srv);
    const Result rc = serviceDispatchIn(srv, 21, flag);
    logf("[input] touch %d rc=0x%X", on ? 1 : 0, rc);
}

} // namespace

int main(int, char**) {
    logf("[start] main");
    if (R_FAILED(g_appletRc)) {
        logf("[overlay] applet service failed rc=0x%X: doing nothing", g_appletRc);
        for (;;)
            svcSleepThread(1'000'000'000LL);
    }
    logf("[overlay] Prisma overlay %s, heap %u KB, firmware %u.%u.%u", SWITCHU_VERSION,
         (unsigned)(g_heapSize / 1024), HOSVER_MAJOR(hosversionGet()), HOSVER_MINOR(hosversionGet()),
         HOSVER_MICRO(hosversionGet()));

    // What Nintendo's sets as it starts (or might): screenshots allowed and
    // the console's own sleep and dimming timers on.
    logf("[overlay] screenshots allowed rc=0x%X", appletSetScreenShotPermissionGlobally(true));
    logf("[overlay] auto sleep and dimming rc=0x%X", appletSetAutoSleepTimeAndDimmingTimeEnabled(true));
    // Ronda 83: the console may then say when a screenshot was saved (92).
    if (!hosversionBefore(7, 0, 0))
        logf("[overlay] screenshot notices rc=0x%X", appletSetAlbumImageTakenNotificationEnabled(true));
    bool health = false;
    const Result hrc = appletIsHealthWarningRequired(&health);
    logf("[overlay] health warning required=%d rc=0x%X", health ? 1 : 0, hrc);

    // Ronda 81, parte 3: below the menu's music and the system on this core
    // (it was 44: drawing took the core and the music cut out).
    logf("[overlay] priority rc=0x%X", svcSetThreadPriority(CUR_THREAD_HANDLE, 52));
    Layer layer;
    ovl::Canvas* canvas = nullptr;
    std::vector<u16> linear;               // the whole picture, row by row
    std::vector<ovl::Region> pending[2];   // changed since each picture was shown
    ovl::Assets assets;
    if (g_heapSize >= 8 * 0x100000 && layer.open()) {
        try {
            canvas = new ovl::Canvas(512 * 340);
            linear.assign(1280 * 720, 0);
            loadAssets(assets);
        } catch (...) {
            logf("[overlay] out of memory for the canvas or the font");
            delete canvas;
            canvas = nullptr;
        }
        // A clear first frame: the layer starts with nothing on it.
        if (framebufferBegin(&layer.fb, nullptr))
            framebufferEnd(&layer.fb);
    } else {
        logf("[overlay] nothing will be drawn (heap %u KB)", (unsigned)(g_heapSize / 1024));
    }
    // The menu needs the buttons too: without them, holding power sleeps.
    bool canDraw = canvas && !linear.empty() && layer.ready && assets.font.valid() && g_hidReady;
    logf("[overlay] draws=%d hid=%d", canDraw ? 1 : 0, g_hidReady ? 1 : 0);

    MenuLook look = readMenuLook();
    float lookReadAt = seconds();
    assets.accent = kAccents[look.accent];
    assets.text = ovl::textsFor(look.spanish);

    PadState pad = {};
    if (g_hidReady) {
        padConfigureInput(8, HidNpadStyleSet_NpadStandard);
        padInitializeAny(&pad);
        hidInitializeTouchScreen();
    }

    // Version 1.0 had a switch for the console's vibration in the panel; it is
    // gone, so it does not stay off with nowhere to turn it back on. Once.
    if (g_hidReady && !fileThere("sdmc:/config/OmniLaunch/vibration_reset.txt")) {
        bool allowed = true;
        const Result rc = hidIsVibrationPermitted(&allowed);
        if (R_SUCCEEDED(rc) && !allowed)
            logf("[overlay] vibration was off: on again rc=0x%X", hidPermitVibration(true));
        if (std::FILE* f = std::fopen("sdmc:/config/OmniLaunch/vibration_reset.txt", "w"))
            std::fclose(f);
    }
    VolumeWatch volume;
    volume.start();
    ovl::VolumeIsland island;
    ovl::NoticeIsland notices; // Ronda 83
    notices.fromTop(look.noticesTop);
    if (canDraw)
        g_net.start();
    NoticeWatch watch;
    DriveWatch drive;
    ovl::Drive driveShown = ovl::Drive::None; // the answer already told
    float askedAt = 0.f;       // a report asks for the log
    ovl::PowerMenu power;
    ovl::HomeMenu home;      // Ronda 81, parte 2: holding HOME
    ovl::HomeStatus homeStatus;
    float statusReadAt = -100.f;
    float homeChangedAt = -100.f; // the menu of HOME is drawn again only after a change
    bool brightnessMoved = false; // saved when the menu closes
    bool watching = false;   // the overlay has the input (a menu open)
    float lastInputAt = 0.f; // the menus close by themselves if left alone
    bool layerShown = false; // something is on the layer
    s32 lastTouches = 0;
    bool running = true;
    ovl::FrameState frame;   // what the layer's picture holds already
    // Ronda 81: the clock the drawings move by. While something is on screen
    // it moves at most 1/15 s per frame, so a slow frame (the first one after
    // the layer was idle, above all) does not eat the start of an animation:
    // the volume island came in cut inside games. (It was 1/40: every frame
    // slower than that stretched the animations, the power menu came in and
    // went out slowly. Ronda 81, parte 3.)
    float anim = seconds(), lastReal = anim;
    // Holding a direction repeats it (the sliders of the HOME menu).
    float repeatAt[4] = {0.f, 0.f, 0.f, 0.f};
    Front front;                 // what was in front when the panel opened
    // How a menu's way in or out went, for the log: frames and the slowest.
    struct { bool on = false; int frames = 0; float slowest = 0.f, draw = 0.f; } moving;

    auto refreshLook = [&](float now) {
        if (now - lookReadAt < 5.f)
            return;
        const int accent = look.accent;
        const bool spanish = look.spanish, hours = look.use12Hour;
        look = readMenuLook();
        lookReadAt = now;
        notices.fromTop(look.noticesTop);
        if (look.accent == accent && look.spanish == spanish && look.use12Hour == hours)
            return;
        assets.accent = kAccents[look.accent];
        assets.text = ovl::textsFor(look.spanish);
        home.redraw();
        homeChangedAt = anim;
    };
    auto startWatching = [&](float now) {
        if (!watching) {
            logf("[input] watch rc=0x%X", appletBeginToWatchShortHomeButtonMessage());
            handleTouch(true);
            watching = true;
            padUpdate(&pad); // what is held now is not a press
            lastTouches = 1;
        }
        lastInputAt = now;
    };
    auto stopWatching = [&]() {
        if (!watching)
            return;
        logf("[input] unwatch rc=0x%X", appletEndToWatchShortHomeButtonMessage());
        handleTouch(false);
        watching = false;
    };
    auto closeHome = [&]() {
        if (!home.isOpen())
            return;
        home.close(anim);
        g_net.look(false);
        if (brightnessMoved && g_lblReady) {
            logf("[home] brightness saved rc=0x%X", lblSaveCurrentSetting());
            brightnessMoved = false;
        }
    };
    auto readStatus = [&](float now) {
        readHomeStatus(homeStatus, look);
        homeStatus.net = g_net.now();
        homeStatus.volumeKnown = volume.ready;
        homeStatus.volume = volume.level;
        homeStatus.volumeMax = volume.max;
        homeStatus.drive = drive.now(now);
        statusReadAt = now;
    };
    auto openPower = [&](float now) {
        if (!canDraw) {
            logf("[power] menu asked, nothing can be drawn: sleeping instead");
            tellHome(3);
            return;
        }
        closeHome();
        island.hide(); // the menu comes out of the island's place
        power.open(anim);
        startWatching(now);
    };
    Clocks clocks; // Boost
    clocks.readModel();
    // What the switches really are now, put on the tiles.
    float receiveAt = -100.f; // Recibir was pressed
    auto readTiles = [&](float now) {
        bool wireless = true, lan = true;
        if (readRadios(wireless, lan)) {
            home.setTileOn(ovl::HomeTile::Airplane, !wireless);
        }
        clocks.readPower();
        home.setBoost(clocks.boost);
        home.setTileOn(ovl::HomeTile::Quiet, fileThere(kQuietPath));
        if (!home.inGame() && now - receiveAt > 1.5f) // the menu takes a moment to answer
            home.setTileOn(ovl::HomeTile::Receive, fileThere(kReceivingPath));
    };
    auto openHome = [&](float now) {
        if (!canDraw) {
            logf("[home] held: nothing can be drawn");
            return;
        }
        if (power.isOpen())
            return; // the power menu stays: it was asked first
        // The look (config.json) is read again once the panel is in place.
        front = readFront();
        g_net.look(true);
        bool arrived = false;
        drive.poll(now, true, arrived);
        readStatus(now);
        island.hide();
        home.open(anim, homeStatus, front.game);
        readTiles(now);
        homeChangedAt = anim;
        brightnessMoved = false;
        logf("[home] menu (%s): battery=%d brightness=%d auto=%d volume=%d pads=%d", front.game ? "game" : "home", homeStatus.battery,
             homeStatus.brightnessKnown ? (int)std::lround(homeStatus.brightness * 100.f) : -1,
             homeStatus.autoBrightness ? 1 : 0, homeStatus.volumeKnown ? homeStatus.volume : -1,
             (int)homeStatus.pads.size());
        startWatching(now);
    };

    while (running) {
        const float now = seconds();
        const float took = now - lastReal;
        anim += layerShown ? std::min(now - lastReal, 1.f / 15.f) : now - lastReal;
        lastReal = now;
        if (took > 3.f)
            watch.woke(), drive.woke(now);

        u32 msg = 0;
        while (R_SUCCEEDED(appletGetMessage(&msg))) {
            logf("[msg] %u", msg);
            switch (msg) {
            case 4: // ExitRequest
                running = false;
                break;
            case 20: // HOME, short: only while a menu has the input
                if (power.isOpen())
                    power.close(anim);
                closeHome();
                break;
            case 21: // HOME, held: Prisma's menu (again: it closes)
                if (home.isOpen())
                    closeHome();
                else
                    openHome(now);
                break;
            case 22: // power, short: with a game in front it comes here
                if (power.isOpen())
                    power.close(anim);
                closeHome();
                tellHome(3);
                break;
            case 23: // power, held (the power menu)
            case 24:
                openPower(now);
                break;
            case 90: // the capture button: the picture comes in a moment
                watch.shotSoonUntil = now + 3.f;
                watch.shotAt = -100.f;
                break;
            case 92: // a screenshot was saved
            case 93: // a video
                watch.shotMessage(msg == 92 ? 0 : 1, now);
                break;
            case 27: // too hot, battery empty, auto power down, TV standby:
            case 28: // passed on as Nintendo's does (the daemon ignores a
            case 29: // second one right after the first)
            case 32:
                if (power.isOpen())
                    power.close(anim);
                closeHome();
                tellHome(3);
                break;
            default:
                break;
            }
        }
        if (!running)
            break;

        // While a menu shows, it is where the island would be.
        if (volume.poll(now) && canDraw && !power.visible(anim) && !home.visible(anim)) {
            notices.hide(); // the volume takes its place at once
            island.changed(anim, volume.level, volume.max);
        }
        if (canDraw) {
            watch.poll(notices, assets.text, now);
            bool arrived = false;
            drive.poll(now, home.isOpen(), arrived);
            const auto tell = [&](const std::string& text) {
                ovl::Notice n;
                n.icon = ovl::Notice::Icon::Drive;
                n.text = text;
                notices.push(std::move(n));
            };
            // Over a game; in the HOME it is the menu that says it.
            if (arrived && !NoticeWatch::quiet() && readFront().game) {
                tell(assets.text.driveIn);
                tell(assets.text.driveHow);
            }
            // The answer, if the panel was closed meanwhile.
            const ovl::Drive goes = drive.now(now);
            if (goes != driveShown) {
                if (driveShown == ovl::Drive::Ejecting && !home.isOpen())
                    tell(goes == ovl::Drive::Ejected ? assets.text.ejected : goes == ovl::Drive::Busy ? assets.text.ejectBusy : assets.text.ejectFailed);
                driveShown = goes;
            }
            // Not while something moves or a menu is open; and well after the start.
            if (now - askedAt >= 2.f && !layerShown) {
                askedAt = now;
                copyLogIfAsked();
            }
            if (now - watch.viewsAt >= 1.f && now > 30.f && !layerShown && !watching) {
                watch.viewsAt = now;
                watch.pollDownloads(notices, assets.text, now);
            }
            if (power.visible(anim) || home.visible(anim))
                notices.hide();
            if (notices.waiting())
                refreshLook(now); // where they come from may have changed in Ajustes
            notices.step(anim, assets, !power.visible(anim) && !home.visible(anim) && !island.visible(anim));
        }

        // The menu of HOME: what it shows, read again twice a second (the
        // volume every frame: the buttons may move it while it is open).
        if (home.isOpen() && !home.animating(anim)) {
            refreshLook(now);
            ovl::HomeStatus st = homeStatus;
            if (now - statusReadAt > 0.5f) {
                readStatus(now);
                if (!home.inGame() && now - receiveAt > 1.5f) {
                    const bool receiving = fileThere(kReceivingPath);
                    if (receiving != home.tileOn(ovl::HomeTile::Receive)) {
                        home.setTileOn(ovl::HomeTile::Receive, receiving);
                        homeChangedAt = anim;
                    }
                }
                if (clocks.readPower()) { // the charger or the dock came or went
                    home.setBoost(clocks.boost);
                    homeChangedAt = anim;
                }
            }
            homeStatus.volumeKnown = volume.ready;
            homeStatus.volume = volume.level;
            homeStatus.drive = drive.now(now);
            if (!sameStatus(st, homeStatus)) {
                home.update(homeStatus, anim);
                homeChangedAt = anim;
            }
        }

        if (watching) {
            padUpdate(&pad);
            const u64 down = padGetButtonsDown(&pad);
            const u64 held = padGetButtons(&pad);
            ovl::PadInput in;
            const u64 dirs[4] = {HidNpadButton_Left | HidNpadButton_StickLLeft, HidNpadButton_Right | HidNpadButton_StickLRight,
                                 HidNpadButton_Up | HidNpadButton_StickLUp, HidNpadButton_Down | HidNpadButton_StickLDown};
            bool fire[4] = {false, false, false, false};
            for (int i = 0; i < 4; ++i) {
                if (down & dirs[i]) {
                    fire[i] = true;
                    repeatAt[i] = now + 0.38f;
                } else if ((held & dirs[i]) && now >= repeatAt[i]) {
                    fire[i] = true;
                    repeatAt[i] = now + 0.07f;
                }
            }
            in.left = fire[0];
            in.right = fire[1];
            // The power menu moves one step per press, as before.
            if (power.isOpen()) {
                in.left = down & dirs[0];
                in.right = down & dirs[1];
            }
            in.up = fire[2];
            in.down = fire[3];
            in.a = down & HidNpadButton_A;
            in.b = down & HidNpadButton_B;
            in.x = down & HidNpadButton_X;
            HidTouchScreenState ts = {};
            if (hidGetTouchScreenStates(&ts, 1) > 0) {
                if (ts.count > 0) {
                    in.touching = true;
                    in.tx = static_cast<float>(ts.touches[0].x);
                    in.ty = static_cast<float>(ts.touches[0].y);
                    in.touchDown = lastTouches == 0;
                }
                lastTouches = ts.count;
            }
            if (down || in.touching || in.left || in.right || in.up || in.down) {
                lastInputAt = now;
                homeChangedAt = anim;
            }
            if (now - lastInputAt > 30.f) {
                logf("[menus] left alone: closed");
                power.close(anim);
                closeHome();
            }
            switch (power.input(in, anim)) {
            case ovl::PowerAction::Sleep:
                power.close(anim);
                tellHome(3);
                break;
            case ovl::PowerAction::Reboot:
                power.close(anim);
                tellHome(6);
                break;
            case ovl::PowerAction::Off:
                power.close(anim);
                tellHome(5);
                break;
            case ovl::PowerAction::Close:
                power.close(anim);
                break;
            case ovl::PowerAction::None:
                break;
            }
            switch (home.input(in, anim)) {
            case ovl::HomeAction::Brightness:
                if (g_lblReady) {
                    const Result rc = lblSetCurrentBrightnessSetting(home.brightness());
                    if (R_FAILED(rc))
                        logf("[home] brightness rc=0x%X", rc);
                    brightnessMoved = true;
                }
                break;
            case ovl::HomeAction::AutoBrightness:
                if (g_lblReady) {
                    const bool on = home.status().autoBrightness;
                    const Result rc = on ? lblEnableAutoBrightnessControl() : lblDisableAutoBrightnessControl();
                    logf("[home] automatic brightness %d rc=0x%X save=0x%X", on ? 1 : 0, rc, lblSaveCurrentSetting());
                }
                break;
            case ovl::HomeAction::Volume:
                if (volume.ready) {
                    const Result rc = audctlSetTargetVolume(volume.target, home.volume());
                    if (R_SUCCEEDED(rc))
                        volume.level = home.volume(); // not a change to show
                    else
                        logf("[home] volume rc=0x%X", rc);
                }
                break;
            case ovl::HomeAction::Tile: {
                // Ronda 81, parte 4: what each tile does. A switch has already
                // turned over in the panel; readTiles puts back the truth.
                const ovl::HomeTile k = home.lastTile();
                const bool on = home.tileOn(k);
                switch (k) {
                case ovl::HomeTile::Airplane: {
                    // Off, the Wi-Fi comes back too (it has no tile of its own).
                    Result flag = 0;
                    if (!on && g_setsysReady)
                        flag = setsysSetWirelessLanEnableFlag(true);
                    const Result rc = setWireless(!on);
                    logf("[home] airplane mode %d rc=0x%X flag=0x%X", on ? 1 : 0, rc, flag);
                    break;
                }
                case ovl::HomeTile::Sleep:
                    closeHome();
                    stopWatching();
                    logf("[home] sleep");
                    tellHome(3);
                    break;
                case ovl::HomeTile::Boost:
                    break; // HomeAction::Boost
                case ovl::HomeTile::Quiet:
                    logf("[home] do not disturb %d ok=%d", on ? 1 : 0, setQuiet(on) ? 1 : 0);
                    break;
                case ovl::HomeTile::Eject:
                    drive.eject(now);
                    break;
                case ovl::HomeTile::Receive:
                    // Prisma turns it on or off by itself: the panel stays.
                    receiveAt = now;
                    askMenu(on ? "receive_on" : "receive_off");
                    break;
                case ovl::HomeTile::Music:
                case ovl::HomeTile::Pads:
                case ovl::HomeTile::Settings:
                    closeHome();
                    stopWatching(); // the HOME needs the buttons back first
                    askMenu(k == ovl::HomeTile::Pads ? "pads" : k == ovl::HomeTile::Music ? "music" : "settings");
                    break;
                }
                if (home.isOpen())
                    readTiles(now);
                break;
            }
            case ovl::HomeAction::Boost: {
                const bool was = clocks.active();
                clocks.boost = home.boost();
                logf("[home] boost level %d: CPU %u, GPU %u, RAM %u (docked=%d charging=%d)", clocks.boost.level,
                     ovl::kCpuHz[ovl::boostCpuStep(clocks.boost)] / 1000000u,
                     ovl::kGpuHz[ovl::boostGpuStep(clocks.boost)] / 1000000u,
                     ovl::kMemHz[ovl::boostMemStep(clocks.boost)] / 1000000u, clocks.boost.docked ? 1 : 0,
                     clocks.boost.charging ? 1 : 0);
                // The console's own first, so a lower level also comes down.
                if (was)
                    clocks.restore();
                clocks.apply(now);
                break;
            }
            case ovl::HomeAction::Close:
                closeHome();
                break;
            case ovl::HomeAction::None:
                break;
            }
            // The input goes back to the game once the menus have closed.
            if (!power.isOpen() && !home.isOpen())
                stopWatching();
        }

        // Boost: the console puts its own speeds back now
        // and then; looked at once a second while one is on.
        if (clocks.active() && now - clocks.checkAt >= 1.f)
            clocks.apply(now);

        const bool wantShown = canDraw && (island.visible(anim) || notices.visible(anim) || power.visible(anim) || home.visible(anim));
        // The menu of HOME standing still, nothing else moving: the layer
        // keeps the last picture (a whole frame costs a lot in software).
        const bool still = home.isOpen() && !home.animating(anim) && !home.dimming(anim) && !power.visible(anim) && !island.visible(anim) &&
                           anim - homeChangedAt > 0.3f && layerShown;
        // Ronda 82: while a menu comes in or goes out it goes before the rest
        // of this core for that third of a second (in some games it was slow);
        // then back behind the music and the system. The log waits meanwhile.
        const bool moves = canDraw && (home.animating(anim) || power.animating(anim));
        if (moves != moving.on) {
            moving.on = moves;
            svcSetThreadPriority(CUR_THREAD_HANDLE, moves ? 44 : 52);
            holdLog(moves);
            if (moves) {
                moving.frames = 0;
                moving.slowest = moving.draw = 0.f;
            } else {
                logf("[frame] menu moved: %d frames, slowest %.1f ms, drawing %.1f ms", moving.frames,
                     moving.slowest * 1000.f, moving.draw * 1000.f);
            }
        } else if (moves) {
            ++moving.frames;
            moving.slowest = std::max(moving.slowest, took);
        }
        if ((wantShown || layerShown) && !still) {
            u8* slotPx = static_cast<u8*>(framebufferBegin(&layer.fb, nullptr));
            if (slotPx) {
                const ptrdiff_t off = slotPx - static_cast<u8*>(layer.fb.buf);
                const u64 drawFrom = armGetSystemTick();
                const int slot = std::clamp<int>(static_cast<int>(off / static_cast<ptrdiff_t>(layer.fb.fb_size)), 0, 1);
                try {
                    layerShown = ovl::renderFrame(linear.data(), 1280, *canvas, assets, island, power, home, anim, frame, &notices);
                } catch (...) {
                    // Out of memory while drawing (letters): clear and stop drawing.
                    std::fill(linear.begin(), linear.end(), 0);
                    frame.cleared();
                    frame.dirty.assign(1, ovl::Region{0, 0, 1280, 720});
                    layerShown = false;
                    canDraw = false;
                    logf("[overlay] out of memory while drawing: drawing stops");
                }
                // What changed goes to both pictures: to this one now, to the
                // other when it is its turn.
                for (auto& list : pending) {
                    for (const ovl::Region& r : frame.dirty)
                        list.push_back(r);
                    if (list.size() > 48)
                        list.assign(1, ovl::Region{0, 0, 1280, 720});
                }
                // All of it once, not each part again on top.
                for (const ovl::Region& r : pending[slot])
                    if (r.w >= 1280 && r.h >= 720) {
                        pending[slot].assign(1, ovl::Region{0, 0, 1280, 720});
                        break;
                    }
                for (const ovl::Region& r : pending[slot])
                    ovl::toBlockLinear(linear.data(), 1280, slotPx, 1280, 720, r.x, r.y, r.w, r.h);
                pending[slot].clear();
                if (moving.on)
                    moving.draw = std::max(moving.draw, static_cast<float>(armTicksToNs(armGetSystemTick() - drawFrom)) / 1e9f);
                framebufferEnd(&layer.fb);
            }
            // framebufferBegin waits for the screen: about 60 times a second.
        } else {
            // Nothing on screen (or nothing changed): wake for a message or to
            // look at the volume (every 16 ms, a frame: at 50 ms the island
            // started late).
            eventWait(appletGetMessageEvent(), 16'000'000ULL);
        }
    }
    logf("[overlay] exit");
    if (layer.ready) {
        framebufferClose(&layer.fb);
        nwindowClose(&layer.window);
        viCloseLayer(&layer.layer);
        viCloseDisplay(&layer.display);
        viExit();
    }
    return 0;
}
