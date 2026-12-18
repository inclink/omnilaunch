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
//    Nintendo's, and it is not shown yet (next rounds).
// It must never stop: a failure leaves it running without drawing.
#include "draw.hpp"
#include "ui.hpp"

#include <malloc.h>
#include <switch.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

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
    std::fflush(g_log);
}

void openLog() {
    std::rename(kLogPath, kLogPrev); // the previous start, kept once
    g_log = std::fopen(kLogPath, "w");
}

bool g_setReady = false, g_audctlReady = false, g_gpioReady = false, g_hidReady = false;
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
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fw = {};
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw)))
            hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro) | BIT(31));
        setsysExit();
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
}

extern "C" void __appExit(void) {
    if (g_log)
        std::fclose(g_log);
    if (g_gpioReady) gpioExit();
    if (g_audctlReady) audctlExit();
    if (g_setReady) setExit();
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
// The bar shows whenever the volume changes. If the buttons can be read and
// a press leaves the volume as it was (nobody else changed it), this changes
// it: the log says which of the two the console does.
struct VolumeWatch {
    bool ready = false;
    s32 level = -1, max = 15;
    AudioTarget target = AudioTarget_Speaker;
    GpioPadSession pad[2] = {};
    bool padOk[2] = {false, false}, held[2] = {false, false};
    float pressAt = -1.f;
    int pressDir = 0;
    s32 pressLevel = -1;
    bool reported = false;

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
        bool show = false;
        if (t != target) {
            target = t; // headphones in or out: the new level, without the bar
            level = v;
            pressAt = -1.f;
            return false;
        }
        if (v != level) {
            level = v;
            show = true;
            if (pressAt >= 0.f && !reported) {
                logf("[vol] the console changed it (%.0f ms after the press)", (now - pressAt) * 1000.f);
                reported = true;
            }
            pressAt = -1.f;
        }
        // The buttons: pressed is low.
        for (int i = 0; i < 2; ++i) {
            if (!padOk[i])
                continue;
            GpioValue gv = GpioValue_High;
            if (R_FAILED(gpioPadGetValue(&pad[i], &gv)))
                continue;
            const bool down = gv == GpioValue_Low;
            if (down && !held[i]) {
                pressAt = now;
                pressDir = i == 0 ? 1 : -1;
                pressLevel = level;
            }
            held[i] = down;
        }
        if (pressAt >= 0.f && now - pressAt > 0.25f) {
            pressAt = -1.f;
            const s32 want = std::clamp<s32>(pressLevel + pressDir, 0, max);
            if (want == level) {
                show = true; // at the end
            } else if (level == pressLevel) {
                if (R_SUCCEEDED(audctlSetTargetVolume(target, want))) {
                    level = want;
                    show = true;
                    if (!reported) {
                        logf("[vol] nobody changed it: the overlay does");
                        reported = true;
                    }
                }
            }
        }
        return show;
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
        if (R_SUCCEEDED(rc)) { step = "plain copy"; rc = framebufferMakeLinear(&fb); }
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
    bool health = false;
    const Result hrc = appletIsHealthWarningRequired(&health);
    logf("[overlay] health warning required=%d rc=0x%X", health ? 1 : 0, hrc);

    Layer layer;
    ovl::Canvas* canvas = nullptr;
    ovl::Assets assets;
    if (g_heapSize >= 8 * 0x100000 && layer.open()) {
        try {
            canvas = new ovl::Canvas(512 * 340);
            loadAssets(assets);
        } catch (...) {
            logf("[overlay] out of memory for the canvas or the font");
            delete canvas;
            canvas = nullptr;
        }
        // A clear first frame: the layer starts with nothing on it.
        u32 stride = 0;
        if (auto* px = static_cast<u16*>(framebufferBegin(&layer.fb, &stride))) {
            std::memset(px, 0, static_cast<size_t>(stride) * 720);
            framebufferEnd(&layer.fb);
        }
    } else {
        logf("[overlay] nothing will be drawn (heap %u KB)", (unsigned)(g_heapSize / 1024));
    }
    // The menu needs the buttons too: without them, holding power sleeps.
    bool canDraw = canvas && layer.ready && assets.font.valid() && g_hidReady;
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

    VolumeWatch volume;
    volume.start();
    ovl::VolumeIsland island;
    ovl::PowerMenu power;
    bool watching = false;   // the overlay has the input (menu open)
    float lastInputAt = 0.f; // the menu closes by itself if left alone
    bool layerShown = false; // something is on the layer
    s32 lastTouches = 0;
    bool running = true;
    ovl::FrameState frame;   // what the layer's picture holds already
    // Ronda 81: the clock the drawings move by. While something is on screen
    // it moves at most 1/40 s per frame, so a slow frame (the first one after
    // the layer was idle, above all) does not eat the start of an animation:
    // the volume island came in cut inside games.
    float anim = seconds(), lastReal = anim;

    auto refreshLook = [&](float now) {
        if (now - lookReadAt < 5.f)
            return;
        look = readMenuLook();
        lookReadAt = now;
        assets.accent = kAccents[look.accent];
        assets.text = ovl::textsFor(look.spanish);
    };
    auto openPower = [&](float now) {
        if (!canDraw) {
            logf("[power] menu asked, nothing can be drawn: sleeping instead");
            tellHome(3);
            return;
        }
        refreshLook(now);
        island.hide(); // the menu comes out of the island's place
        power.open(anim);
        if (!watching) {
            logf("[input] watch rc=0x%X", appletBeginToWatchShortHomeButtonMessage());
            handleTouch(true);
            watching = true;
            padUpdate(&pad); // what is held now is not a press
            lastTouches = 1;
        }
        lastInputAt = now;
    };

    while (running) {
        const float now = seconds();
        anim += layerShown ? std::min(now - lastReal, 1.f / 40.f) : now - lastReal;
        lastReal = now;

        u32 msg = 0;
        while (R_SUCCEEDED(appletGetMessage(&msg))) {
            logf("[msg] %u", msg);
            switch (msg) {
            case 4: // ExitRequest
                running = false;
                break;
            case 20: // HOME, short: only while the menu has the input
                if (power.isOpen())
                    power.close(anim);
                break;
            case 21: // HOME, held: Prisma's own menu comes in the next round
                logf("[home] held: no menu yet");
                break;
            case 22: // power, short: with a game in front it comes here
                if (power.isOpen())
                    power.close(anim);
                tellHome(3);
                break;
            case 23: // power, held (the power menu)
            case 24:
                openPower(now);
                break;
            case 27: // too hot, battery empty, auto power down, TV standby:
            case 28: // passed on as Nintendo's does (the daemon ignores a
            case 29: // second one right after the first)
            case 32:
                if (power.isOpen())
                    power.close(anim);
                tellHome(3);
                break;
            default:
                break;
            }
        }
        if (!running)
            break;

        // While the power menu shows, it is where the island would be.
        if (volume.poll(now) && canDraw && !power.visible(anim))
            island.changed(anim, volume.level, volume.max);

        if (watching) {
            padUpdate(&pad);
            const u64 down = padGetButtonsDown(&pad);
            ovl::PadInput in;
            in.left = down & (HidNpadButton_Left | HidNpadButton_StickLLeft);
            in.right = down & (HidNpadButton_Right | HidNpadButton_StickLRight);
            in.up = down & (HidNpadButton_Up | HidNpadButton_StickLUp);
            in.down = down & (HidNpadButton_Down | HidNpadButton_StickLDown);
            in.a = down & HidNpadButton_A;
            in.b = down & HidNpadButton_B;
            HidTouchScreenState ts = {};
            if (hidGetTouchScreenStates(&ts, 1) > 0) {
                if (ts.count > 0 && lastTouches == 0) {
                    in.touchDown = true;
                    in.tx = static_cast<float>(ts.touches[0].x);
                    in.ty = static_cast<float>(ts.touches[0].y);
                }
                lastTouches = ts.count;
            }
            if (down || in.touchDown)
                lastInputAt = now;
            if (now - lastInputAt > 30.f) {
                logf("[power] left alone: closed");
                power.close(anim);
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
            // The input goes back to the game once the menu has closed.
            if (!power.isOpen()) {
                logf("[input] unwatch rc=0x%X", appletEndToWatchShortHomeButtonMessage());
                handleTouch(false);
                watching = false;
            }
        }

        const bool wantShown = canDraw && (island.visible(anim) || power.visible(anim));
        if (wantShown || layerShown) {
            u32 stride = 0;
            auto* px = static_cast<u16*>(framebufferBegin(&layer.fb, &stride));
            if (px) {
                try {
                    layerShown = ovl::renderFrame(px, static_cast<int>(stride / 2), *canvas, assets, island, power, anim, frame);
                } catch (...) {
                    // Out of memory while drawing (letters): clear and stop drawing.
                    std::memset(px, 0, static_cast<size_t>(stride) * 720);
                    frame.cleared();
                    layerShown = false;
                    canDraw = false;
                    logf("[overlay] out of memory while drawing: drawing stops");
                }
                framebufferEnd(&layer.fb);
            }
            // framebufferBegin waits for the screen: about 60 times a second.
        } else {
            // Nothing on screen: wake for a message or to look at the volume
            // (every 16 ms, a frame: at 50 ms the island started late).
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
