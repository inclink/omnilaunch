// CardsHomeActivity, controllers (OmniLaunch-Mod): who plays as whom, with
// their colours and batteries; finding new ones, changing the order, making
// one buzz, Joy-Con together or apart, and disconnecting. It is the content
// of Settings › Controllers (version 1.1; it was a window of its own). Only the connected ones are shown, and they
// never leave a gap: P1, P2, P3... A game waits for P1, so an empty P1 would
// leave it without a controller.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "bluetooth/BluetoothManager.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "core/PadImagesProbe.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include "settings/SystemPrefs.hpp"
#include <nxui/core/I18n.hpp>
#include <nxui/core/ThreadPool.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <map>
#include <switch.h>

namespace cards {

namespace {

constexpr int kSlots = 8;
constexpr int kConsole = kSlots;    // the Joy-Con on the console: shown, outside the order
constexpr int kPlaces = kSlots + 1;
constexpr int kButtons = 3; // under the controllers; 2 while the order is being set
constexpr float kSearchFor = 60.f;
constexpr float kNoteFor = 3.f;     // a notice at the top, then the usual line again
constexpr float kOrderIdle = 20.f;  // nobody presses L + R: the order stays as it was
constexpr float kAskW = 500.f;      // a controller's menu; as tall as its rows

enum class PadKind { None, Pro, Pair, Left, Right, Nes, Snes, N64, Genesis, Other };

struct PadLook {
    PadKind kind = PadKind::None;
    bool left = false, right = false, wired = false;
    nxui::Color body, bodyR;      // bodyR: the right half of a pair
    int bars = 0, barsR = 0;      // 0..4
    bool power = false, powerR = false;
};

HidNpadIdType idOf(int slot) {
    return slot == kConsole ? HidNpadIdType_Handheld : static_cast<HidNpadIdType>(HidNpadIdType_No1 + slot);
}

// These have no motor inside.
bool canBuzz(PadKind k) { return k != PadKind::Nes && k != PadKind::Snes && k != PadKind::Genesis; }

// Zero means "not set": a controller that does not say its colour.
nxui::Color padColor(Result rc, const HidNpadControllerColor& c) {
    if (R_FAILED(rc) || c.main == 0)
        return {0.36f, 0.38f, 0.44f, 1.f};
    return {static_cast<float>(c.main & 0xFF) / 255.f, static_cast<float>((c.main >> 8) & 0xFF) / 255.f,
            static_cast<float>((c.main >> 16) & 0xFF) / 255.f, 1.f};
}

PadLook readLook(HidNpadIdType id, u32 style, u32 attr) {
    PadLook k;
    HidNpadControllerColor l{}, r{};
    HidPowerInfo pl{}, pr{};
    if (style & (HidNpadStyleTag_NpadJoyDual | HidNpadStyleTag_NpadHandheld)) {
        k.left = (attr & HidNpadAttribute_IsLeftConnected) != 0;
        k.right = (attr & HidNpadAttribute_IsRightConnected) != 0;
        k.kind = k.left && !k.right ? PadKind::Left : k.right && !k.left ? PadKind::Right : PadKind::Pair;
        const Result rc = hidGetNpadControllerColorSplit(id, &l, &r);
        k.body = padColor(rc, k.kind == PadKind::Right ? r : l);
        k.bodyR = padColor(rc, r);
        hidGetNpadPowerInfoSplit(id, &pl, &pr);
        if (k.kind == PadKind::Right)
            pl = pr;
    } else {
        k.left = (style & HidNpadStyleTag_NpadJoyLeft) != 0;
        k.right = (style & HidNpadStyleTag_NpadJoyRight) != 0;
        const u32 device = hidGetNpadDeviceType(id);
        if (k.left) k.kind = PadKind::Left;
        else if (k.right) k.kind = PadKind::Right;
        else if (device & HidDeviceTypeBits_Lucia) k.kind = PadKind::Snes;
        else if (device & HidDeviceTypeBits_Lagon) k.kind = PadKind::N64;
        else if (device & HidDeviceTypeBits_Lager) k.kind = PadKind::Genesis;
        else if (device & (HidDeviceTypeBits_LarkHvcLeft | HidDeviceTypeBits_LarkHvcRight |
                           HidDeviceTypeBits_LarkNesLeft | HidDeviceTypeBits_LarkNesRight)) k.kind = PadKind::Nes;
        else if (device & HidDeviceTypeBits_FullKey) k.kind = PadKind::Pro;
        else k.kind = PadKind::Other;
        const Result rc = hidGetNpadControllerColorSingle(id, &l);
        k.body = padColor(rc, l);
        hidGetNpadPowerInfoSingle(id, &pl);
        k.wired = (attr & HidNpadAttribute_IsWired) != 0;
    }
    k.bars = std::min<int>(static_cast<int>(pl.battery_level), 4);
    k.barsR = std::min<int>(static_cast<int>(pr.battery_level), 4);
    k.power = pl.is_charging;
    k.powerR = pr.is_charging;
    return k;
}

std::string padName(PadKind k) {
    auto& t = nxui::I18n::instance();
    switch (k) {
    case PadKind::Pro: return t.tr("cards.pads_pro", "Pro Controller");
    case PadKind::Pair: return t.tr("cards.pads_pair", "Joy-Con (pair)");
    case PadKind::Left: return t.tr("cards.pads_left", "Joy-Con (left)");
    case PadKind::Right: return t.tr("cards.pads_right", "Joy-Con (right)");
    case PadKind::Nes: return t.tr("cards.pads_nes", "NES controller");
    case PadKind::Snes: return t.tr("cards.pads_snes", "SNES controller");
    case PadKind::N64: return t.tr("cards.pads_n64", "N64 controller");
    case PadKind::Genesis: return t.tr("cards.pads_genesis", "Genesis controller");
    default: return t.tr("cards.pads_other", "Controller");
    }
}

std::string playerName(int i) { return nxui::I18n::instance().tr("cards.pads_player", "Player") + " " + std::to_string(i + 1); }

// Where each one goes in `area`: one row of big ones up to four, two rows from there.
nxui::Rect placeRect(const nxui::Rect& area, int rank, int total) {
    const int rows = total <= 4 ? 1 : 2;
    const int perRow = rows == 1 ? std::max(total, 1) : (total + 1) / 2;
    constexpr float gap = 16.f;
    const float w = std::min(rows == 1 ? 300.f : 262.f, (area.width - gap * static_cast<float>(perRow - 1)) / static_cast<float>(perRow));
    const float h = rows == 1 ? 272.f : 186.f;
    const int row = rank / perRow, col = rank % perRow;
    const int inRow = row == 0 ? perRow : total - perRow;
    const float wide = w * static_cast<float>(inRow) + gap * static_cast<float>(inRow - 1);
    const float tall = h * static_cast<float>(rows) + gap * static_cast<float>(rows - 1);
    return {area.x + (area.width - wide) * 0.5f + static_cast<float>(col) * (w + gap),
            area.y + (area.height - tall) * 0.5f + static_cast<float>(row) * (h + gap), w, h};
}

bool isDark(const nxui::Color& c) { return c.r * 0.3f + c.g * 0.6f + c.b * 0.1f < 0.55f; }

// Readable over the accent, which may be white.
nxui::Color onAccent(float a) {
    return isDark(CardsChrome::accent()) ? nxui::Color(1.f, 1.f, 1.f, a) : nxui::Color(0.07f, 0.08f, 0.12f, a);
}

// Two layers (tools/make_pad_art.py): the body, multiplied by the real colour
// of the controller, and over it the sticks, buttons and rim.
void drawPicture(CardsChrome& chrome, nxui::Renderer& ren, const std::string& name, float cx, float cy, float h,
                 const nxui::Color& body, float a) {
    chrome.iconWide(ren, ("pads/" + name + "_body").c_str(), cx, cy, h, body.withAlpha(a));
    chrome.iconWide(ren, ("pads/" + name + "_top").c_str(), cx, cy, h, nxui::Color(1.f, 1.f, 1.f, a));
}

void drawLook(CardsChrome& chrome, nxui::Renderer& ren, const PadLook& k, float cx, float cy, float s, float a) {
    const float h = 96.f * s;
    const char* name = "pro";
    switch (k.kind) {
    case PadKind::None: return;
    case PadKind::Pair:
        drawPicture(chrome, ren, "joy_left", cx - 23.f * s, cy, h, k.body, a);
        drawPicture(chrome, ren, "joy_right", cx + 23.f * s, cy, h, k.bodyR, a);
        return;
    case PadKind::Left: name = "joy_left"; break;
    case PadKind::Right: name = "joy_right"; break;
    case PadKind::Nes: name = "nes"; break;
    case PadKind::Snes: name = "snes"; break;
    case PadKind::N64: name = "n64"; break;
    case PadKind::Genesis: name = "genesis"; break;
    default: break;
    }
    drawPicture(chrome, ren, name, cx, cy, h, k.body, a);
}

// The Joy-Con on the rails: with the console between them, as they are. The
// sizes are those of make_pad_art.py: 278 the console, 56 each Joy-Con.
void drawOnConsole(CardsChrome& chrome, nxui::Renderer& ren, const PadLook& k, float cx, float cy, float s, float maxW, float a) {
    const float h = std::min(96.f * s, maxW * 176.f / 390.f), px = h / 176.f;
    const float side = (139.f + 27.f) * px; // 1 under the console: no gap
    if (k.kind != PadKind::Right)
        drawPicture(chrome, ren, "joy_left", cx - side, cy, h, k.body, a);
    if (k.kind != PadKind::Left)
        drawPicture(chrome, ren, "joy_right", cx + side, cy, h, k.bodyR, a);
    chrome.iconWide(ren, CardsChrome::consoleIsOled() ? "pads/console_oled" : "pads/console", cx, cy, h, nxui::Color(1.f, 1.f, 1.f, a));
}

// The console only gives five steps, so four bars and no number.
void drawBars(nxui::Renderer& ren, float x, float cy, int bars, bool power, float a) {
    const nxui::Rect body{x, cy - 8.f, 34.f, 16.f};
    ren.drawRoundedRectOutline(body, {1.f, 1.f, 1.f, 0.55f * a}, 5.f, 1.5f);
    ren.drawRoundedRect({body.right() + 1.5f, cy - 3.f, 2.5f, 6.f}, {1.f, 1.f, 1.f, 0.55f * a}, 1.2f);
    const nxui::Color c = power ? CardsChrome::chargeColor().withAlpha(a)
                        : bars <= 1 ? nxui::Color(1.f, 0.34f, 0.30f, a) : nxui::Color(1.f, 1.f, 1.f, 0.92f * a);
    for (int i = 0; i < 4; ++i)
        ren.drawRoundedRect({x + 3.5f + static_cast<float>(i) * 7.f, cy - 4.5f, 6.f, 9.f},
                            i < bars ? c : nxui::Color(1.f, 1.f, 1.f, 0.14f * a), 1.5f);
}

// The lights of the controller itself: the same four, on the same way.
void drawPlayerLights(nxui::Renderer& ren, float x, float cy, int slot, bool on, float a) {
    static constexpr int kLights[kSlots] = {0b1000, 0b1100, 0b1110, 0b1111, 0b1001, 0b1010, 0b1011, 0b0110};
    for (int i = 0; i < 4; ++i) {
        const bool lit = on && (kLights[slot] >> (3 - i)) & 1;
        ren.drawRoundedRect({x + static_cast<float>(i) * 11.f, cy - 3.5f, 7.f, 7.f},
                            lit ? nxui::Color(0.45f, 1.f, 0.55f, a) : nxui::Color(1.f, 1.f, 1.f, 0.16f * a), 2.f);
    }
}

// While it looks for someone to pair with, a controller's lights run from one
// end to the other and back.
void drawSyncLights(nxui::Renderer& ren, float cx, float cy, float now, float a) {
    const float way = std::fmod(now * 1.5f, 2.f);
    const float at = 3.f * (way < 1.f ? way : 2.f - way);
    for (int i = 0; i < 4; ++i) {
        const float lit = std::clamp(1.2f - std::abs(static_cast<float>(i) - at), 0.f, 1.f);
        const nxui::Rect r{cx - 45.f + static_cast<float>(i) * 25.f, cy - 7.5f, 15.f, 15.f};
        if (lit > 0.f)
            ren.drawRoundedRect(r.expanded(4.f), {0.45f, 1.f, 0.55f, 0.20f * lit * a}, 7.f);
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, 0.16f * a}, 4.f);
        ren.drawRoundedRect(r, {0.45f, 1.f, 0.55f, lit * a}, 4.f);
    }
}

// The search shows what can be paired, one after another, all drawn the same
// way: one slides out as the next comes in.
void drawPairing(CardsChrome& chrome, nxui::Renderer& ren, float cx, float cy, float now, float a) {
    constexpr float kEach = 2.6f, kSwap = 0.55f;
    now = std::max(now, 0.f);
    const int turn = static_cast<int>(now / kEach);
    const float in = std::fmod(now, kEach) - (kEach - kSwap);
    const float k = std::clamp(in / kSwap, 0.f, 1.f), e = k * k * (3.f - 2.f * k);
    const float y = cy + 3.f * std::sin(now * 1.9f);
    const auto one = [&](int i, float x, float size, float alpha) {
        const float s = 1.62f * size;
        PadLook pad;
        switch (i % 4) {
        case 0:
            pad.kind = PadKind::Pair;
            pad.body = {0.04f, 0.72f, 0.90f, 1.f};
            pad.bodyR = {1.f, 0.24f, 0.16f, 1.f};
            break;
        case 1:
            pad.kind = PadKind::Pro;
            pad.body = {0.40f, 0.42f, 0.48f, 1.f};
            break;
        default:
            drawPicture(chrome, ren, i % 4 == 2 ? "ps4" : "xbox", x, y, 96.f * s,
                        i % 4 == 2 ? nxui::Color(0.25f, 0.27f, 0.33f, 1.f) : nxui::Color(0.85f, 0.86f, 0.90f, 1.f), alpha);
            return;
        }
        drawLook(chrome, ren, pad, x, y, s, alpha);
    };
    if (e < 1.f)
        one(turn, cx - 90.f * e, 1.f - 0.10f * e, a * (1.f - e));
    if (e > 0.f)
        one(turn + 1, cx + 90.f * (1.f - e), 0.90f + 0.10f * e, a * e);
}

} // namespace

struct CardsHomeActivity::Pads {
    enum class Mode { Browse, Menu, Move, Order, Search };
    enum Action { ActMove, ActBuzz, ActApart, ActTogether, ActDisconnect, ActTest };
    struct Slot {
        PadState pad{};
        bool here = false;
        PadLook look;            // kept while it fades out
        float in = 0.f;          // 0..1, it comes and goes softly
        nxui::Rect at;           // where it is drawn; it glides to its place
        bool placed = false;
        float newAt = -100.f;
    };
    struct Item { std::string label; int act; };

    // CardsSheet::panelArea: a line, the controllers, the buttons.
    nxui::Rect frame{353.f, 96.f, 876.f, 548.f};
    nxui::Rect places() const { return {frame.x, frame.y + 36.f, frame.width, frame.height - 112.f}; }
    nxui::Rect button(int i, int count) const {
        // As wide as their words (2.6), one after another in the middle.
        float all = 16.f * static_cast<float>(count - 1), before = 0.f;
        for (int k = 0; k < count; ++k) {
            if (k < i) before += wide[static_cast<std::size_t>(k)] + 16.f;
            all += wide[static_cast<std::size_t>(k)];
        }
        return {frame.x + (frame.width - all) * 0.5f + before, frame.bottom() - 58.f, wide[static_cast<std::size_t>(i)], 50.f};
    }
    nxui::Rect askWindow() const {
        return {frame.x + (frame.width - kAskW) * 0.5f, frame.y + 70.f, kAskW, 92.f + 58.f * static_cast<float>(items.size())};
    }
    Mode mode = Mode::Browse;
    std::array<Slot, kPlaces> slots; // P1..P8, and the Joy-Con on the console
    int focus = 0;                // 0..8 slots, 9.. buttons
    std::array<float, kButtons> wide{230.f, 230.f, 230.f};
    int from = -1;                // the one being moved, or whose menu is open
    float askIn = 0.f;            // the menu of one, over the rest
    float searchIn = 0.f;         // the search takes the place of the controllers
    std::vector<Item> items;
    int item = 0;
    std::vector<int> order;       // slots, as they pressed L + R
    float orderFullAt = -1.f;
    float orderAt = 0.f;          // the last time someone pressed, or it began
    float searchAt = 0.f, keepAt = 0.f;
    float settleUntil = 0.f;      // after a change, a blink is not a goodbye
    float frozenUntil = 0.f;      // the console takes a moment to show a change
    float compactAt = 0.f;        // the console refused to close a gap: wait
    int leaving = -1;             // asked to disconnect
    float leavingAt = 0.f;
    std::string note;             // one line at the top, for a while
    float noteAt = -100.f;
    std::string line, lineBefore; // what the top says, and what it said: one fades into the other
    float lineAt = -100.f;

    // Buzz: one controller, a few steps. The level is sent again in every frame:
    // a controller may drop a single one, and some stop by themselves.
    std::array<HidVibrationDeviceHandle, 2> motors{};
    int motorCount = 0;
    int buzzing = -1;
    float level = 0.f;
    float buzzLogAt = -1.f;
    bool permit = false;
    std::vector<std::pair<float, float>> buzz; // when, how strong

    std::shared_ptr<std::atomic<bool>> left = std::make_shared<std::atomic<bool>>(false); // the screen was closed

    ~Pads() { *left = true; quiet(); }

    bool hereAt(int i) const { return i >= 0 && i < kPlaces && slots[static_cast<std::size_t>(i)].here; }
    /// Wireless ones: those with a number.
    int count() const {
        return static_cast<int>(std::count_if(slots.begin(), slots.begin() + kSlots, [](const Slot& s) { return s.here; }));
    }
    /// Everyone shown, in the order they are drawn: the console first.
    std::vector<int> shown() const {
        std::vector<int> v;
        if (hereAt(kConsole))
            v.push_back(kConsole);
        for (int i = 0; i < kSlots; ++i)
            if (hereAt(i))
                v.push_back(i);
        return v;
    }
    nxui::Rect placeOf(int slot) const {
        const auto v = shown();
        const auto it = std::find(v.begin(), v.end(), slot);
        return placeRect(places(), static_cast<int>(it - v.begin()), static_cast<int>(v.size()));
    }
    nxui::Rect rectOf(int f) const { return f < kPlaces ? placeOf(f) : button(f - kPlaces, kButtons); }
    /// The closest one that way; the same one if there is nothing there.
    int next(int dx, int dy) const {
        std::vector<int> all = shown();
        if (mode == Mode::Move)
            all.erase(std::remove(all.begin(), all.end(), kConsole), all.end());
        else
            for (int i = 0; i < kButtons; ++i)
                all.push_back(kPlaces + i);
        const nxui::Rect f = rectOf(focus);
        const float fx = f.x + f.width * 0.5f, fy = f.y + f.height * 0.5f;
        int best = focus;
        float cost = 1e9f;
        for (const int i : all) {
            const nxui::Rect r = rectOf(i);
            const float x = r.x + r.width * 0.5f - fx, y = r.y + r.height * 0.5f - fy;
            const bool ok = dx != 0 ? std::abs(y) < 40.f && x * static_cast<float>(dx) > 1.f : y * static_cast<float>(dy) > 40.f;
            const float c = dx != 0 ? std::abs(x) : std::abs(y) * 10.f + std::abs(x);
            if (i != focus && ok && c < cost) {
                cost = c;
                best = i;
            }
        }
        return best;
    }
    int buttons() const { return mode == Mode::Search ? 1 : mode == Mode::Order ? 2 : kButtons; }
    Result send(float amp) {
        const HidVibrationValue v{amp, 160.f, amp * 0.8f, 320.f};
        Result bad = 0;
        for (int i = 0; i < motorCount; ++i) // apart: one that fails does not silence the other
            if (const Result rc = hidSendVibrationValue(motors[static_cast<std::size_t>(i)], &v); R_FAILED(rc))
                bad = rc;
        return bad;
    }
    void quiet() {
        if (buzzing >= 0)
            send(0.f);
        if (permit)
            hidEndPermitVibrationSession();
        permit = false;
        buzzing = -1;
        level = 0.f;
        buzz.clear();
    }
    void startBuzz(int slot, float now) {
        quiet();
        const u32 style = padGetStyleSet(&slots[static_cast<std::size_t>(slot)].pad);
        HidNpadStyleTag tag = HidNpadStyleTag_NpadFullKey; // a Pro Controller has two motors as well
        motorCount = 2;
        if (slot == kConsole) tag = HidNpadStyleTag_NpadHandheld;
        else if (style & HidNpadStyleTag_NpadJoyDual) tag = HidNpadStyleTag_NpadJoyDual;
        else if (style & HidNpadStyleTag_NpadJoyLeft) { tag = HidNpadStyleTag_NpadJoyLeft; motorCount = 1; }
        else if (style & HidNpadStyleTag_NpadJoyRight) { tag = HidNpadStyleTag_NpadJoyRight; motorCount = 1; }
        const Result rc = hidInitializeVibrationDevices(motors.data(), motorCount, idOf(slot), tag);
        // While it lasts, only this menu makes them vibrate (a paused game
        // cannot turn it off). It ends with the buzz, always.
        const Result rcPermit = hidBeginPermitVibrationSession();
        permit = R_SUCCEEDED(rcPermit);
        bool allowed = false;
        hidIsVibrationPermitted(&allowed);
        DebugLog::log("[pads] buzz %s%d tag=0x%x style=0x%x init=0x%x session=0x%x allowed=%d volume=%.2f docked=%d",
                      slot == kConsole ? "console" : "P", slot == kConsole ? 0 : slot + 1, static_cast<u32>(tag), style, rc,
                      rcPermit, allowed ? 1 : 0, settings::system_prefs::vibrationVolume(),
                      appletGetOperationMode() == AppletOperationMode_Console ? 1 : 0);
        buzzing = slot;
        buzzLogAt = now + 0.15f;
        buzz = {{now, 0.7f}, {now + 0.30f, 0.f}, {now + 0.45f, 0.7f}, {now + 0.75f, 0.f}, {now + 0.80f, 0.f}};
    }
    void stepBuzz(float now) {
        if (buzzing < 0)
            return;
        while (!buzz.empty() && buzz.front().first <= now) {
            level = buzz.front().second;
            buzz.erase(buzz.begin());
        }
        const Result rc = send(level);
        if (buzzLogAt > 0.f && now >= buzzLogAt) { // what the console is really doing
            buzzLogAt = -1.f;
            for (int i = 0; i < motorCount; ++i) {
                HidVibrationValue v{};
                bool mounted = false;
                const auto& m = motors[static_cast<std::size_t>(i)];
                const Result rcValue = hidGetActualVibrationValue(m, &v);
                const Result rcMounted = hidIsVibrationDeviceMounted(m, &mounted);
                DebugLog::log("[pads] motor %d sent=%.2f send=0x%x actual=%.2f/%.2f rc=0x%x mounted=%d rc=0x%x", i, level, rc,
                              v.amp_low, v.amp_high, rcValue, mounted ? 1 : 0, rcMounted);
            }
        }
        if (buzz.empty())
            quiet();
    }
    void say(const std::string& text, float now) { note = text; noteAt = now; }
    void hush() { noteAt = -100.f; }
    void startOrder(float now) {
        order.clear();
        orderFullAt = -1.f;
        orderAt = now;
        mode = Mode::Order;
        hush();
    }

    /// Reads every controller; returns a slot where one has just arrived, or -1.
    int read(float now, bool first) {
        if (now < frozenUntil)
            return -1;
        int arrived = -1;
        for (int i = 0; i < kPlaces; ++i) {
            Slot& s = slots[static_cast<std::size_t>(i)];
            padUpdate(&s.pad);
            const u32 style = padGetStyleSet(&s.pad);
            const u32 attr = padGetAttributes(&s.pad);
            const bool here = i == kConsole
                ? (style & HidNpadStyleTag_NpadHandheld) != 0 &&
                      (attr & (HidNpadAttribute_IsLeftConnected | HidNpadAttribute_IsRightConnected)) != 0
                : style != 0 && (attr & HidNpadAttribute_IsConnected) != 0;
            if (!here) {
                if (s.here && now >= settleUntil) {
                    s.here = false;
                    DebugLog::log("[pads] %d gone", i + 1);
                }
                continue;
            }
            const PadLook look = readLook(idOf(i), style, attr);
            const bool completed = s.here && look.kind == PadKind::Pair && s.look.kind != PadKind::Pair;
            if (!s.here || look.kind != s.look.kind) {
                DebugLog::log("[pads] %d style=0x%x attr=0x%x device=0x%x kind=%d", i + 1, style, attr,
                              hidGetNpadDeviceType(idOf(i)), static_cast<int>(look.kind));
                if (i != kConsole && !first && now >= settleUntil && (!s.here || completed)) {
                    arrived = i;
                    s.newAt = now;
                }
            }
            if (!s.here)
                s.in = first ? 1.f : 0.f;
            s.here = true;
            s.look = look;
        }
        return arrived;
    }

    /// Everyone glides to where they go now.
    void glide(float dt) {
        const auto v = shown();
        const float k = 1.f - std::exp(-dt * 13.f);
        for (std::size_t n = 0; n < v.size(); ++n) {
            Slot& s = slots[static_cast<std::size_t>(v[n])];
            const nxui::Rect to = placeRect(places(), static_cast<int>(n), static_cast<int>(v.size()));
            if (!s.placed) {
                s.at = to;
                s.placed = true;
                continue;
            }
            s.at.x += (to.x - s.at.x) * k;
            s.at.y += (to.y - s.at.y) * k;
            s.at.width += (to.width - s.at.width) * k;
            s.at.height += (to.height - s.at.height) * k;
        }
        for (auto& s : slots)
            if (!s.here && s.in <= 0.f)
                s.placed = false;
    }
};

bool CardsHomeActivity::padsOpen() const { return m_pads != nullptr; }

// Ronda 75: "Pro Controller connected · P2" in the island when one connects
// with the menu on screen. Read twice a second; Settings › Controllers shows
// its own arrivals, so not while it is on screen (nor locked: a press to wake can
// connect one).
struct CardsHomeActivity::PadWatch {
    std::array<PadState, kSlots> pads{};
    std::array<bool, kSlots> here{};
    bool ready = false;
    float nextAt = 0.f;
};

void CardsHomeActivity::watchPadArrivals() {
    if (!m_padWatch) {
        m_padWatch = std::make_shared<PadWatch>();
        for (int i = 0; i < kSlots; ++i)
            padInitialize(&m_padWatch->pads[static_cast<std::size_t>(i)], idOf(i));
    }
    PadWatch& w = *m_padWatch;
    if (m_time < w.nextAt)
        return;
    w.nextAt = m_time + 0.5f;
    int arrived = -1;
    PadLook look;
    for (int i = 0; i < kSlots; ++i) {
        PadState& pad = w.pads[static_cast<std::size_t>(i)];
        padUpdate(&pad);
        const u32 style = padGetStyleSet(&pad);
        const u32 attr = padGetAttributes(&pad);
        const bool here = style != 0 && (attr & HidNpadAttribute_IsConnected) != 0;
        if (here && !w.here[static_cast<std::size_t>(i)] && w.ready && arrived < 0) {
            arrived = i;
            look = readLook(idOf(i), style, attr);
        }
        w.here[static_cast<std::size_t>(i)] = here;
    }
    w.ready = true;
    if (arrived < 0 || padsOpen() || m_lock.isLocked() || m_leaving || m_launching)
        return;
    auto& t = nxui::I18n::instance();
    DebugLog::log("[pads] notice: P%d arrived (kind %d)", arrived + 1, static_cast<int>(look.kind));
    // The controller itself, with its colours, and what is left of its battery.
    std::string text = padName(look.kind) + " " + t.tr("cards.pads_arrived", "connected");
    if (!look.wired && !look.power)
        text += "  \u00B7  " + std::to_string(std::clamp(look.bars, 0, 4) * 25) + " %";
    showToast(text, "pad");
    m_toastArt = [this, look](nxui::Renderer& r, float cx, float cy, float a) { drawLook(m_chrome, r, look, cx, cy, 0.40f, a); };
}

CardsSheet::Section CardsHomeActivity::padsSection() {
    CardsSheet::Section s{nxui::I18n::instance().tr("cards.tile_controllers", "Controllers"), {}, "pad", nxui::Color(0.5f, 0.5f, 0.5f)};
    s.key = "pads";
    s.panel.draw = [this](nxui::Renderer& r, const nxui::Rect& area, float a, bool focus) { drawPads(r, area, a, focus); };
    s.panel.input = [this](nxui::Input& in) { return handlePadsInput(in); };
    s.panel.busy = [this]() { return padsBusy(); };
    return s;
}

// From its tile: a window over HOME, without Settings behind (2.0). The same
// content is also a section of Settings.
void CardsHomeActivity::openPads() {
    m_audio.playSfx(Sfx::ModalShow);
    CardsSheet::Section s = padsSection();
    const std::string title = s.title;
    m_sheet.close();
    m_sheet.open(title, {std::move(s), remapSection()});
}

// The section came on screen.
void CardsHomeActivity::startPads() {
    m_pads = std::make_shared<Pads>();
    Pads& p = *m_pads;
    p.frame = m_sheet.panelArea();
    for (int i = 0; i < kPlaces; ++i)
        padInitialize(&p.slots[static_cast<std::size_t>(i)].pad, idOf(i));
    p.read(m_time, true);
    p.focus = -1;
    compactPads();
    p.focus = p.hereAt(0) ? 0 : p.hereAt(kConsole) ? kConsole : kPlaces; // nobody yet: straight on "Find"
    // Once per console, and only while this is on screen: leaving the menu
    // waits for what the workers are doing.
    static std::atomic<bool> listing{false};
    if (m_core.threadPool().acceptingTasks() && !listing.exchange(true)) {
        try {
            (void)m_core.threadPool().submit([left = p.left]() {
                try {
                    padimages::listOnce([left]() { return left->load(); });
                } catch (...) {}
                listing = false;
            });
        } catch (...) {
            listing = false;
        }
    }
    DebugLog::log("[pads] open: %d wireless, console=%d", p.count(), p.hereAt(kConsole) ? 1 : 0);
}

// It left the screen: nothing keeps looking or vibrating.
void CardsHomeActivity::endPads() {
    if (!m_pads)
        return;
    if (m_pads->mode == Pads::Mode::Search)
        bluetooth::StopGamepadPairing();
    m_pads.reset();
}

// Ronda 81, parte 2: the overlay's HOME menu asked for Mandos, searching.
// Or, from its tiles, Música or Ajustes, or Recibir on or off. Only a recent ask
// counts (the tick is the console's, the same in every process): one left
// behind does not open something on some later HOME.
CardsHomeActivity::OverlayAsk CardsHomeActivity::takeOverlayAsk() {
    constexpr const char* kAsk = "sdmc:/config/OmniLaunch/overlay_ask.txt";
    std::FILE* f = std::fopen(kAsk, "rb");
    if (!f)
        return OverlayAsk::None;
    char what[16] = {};
    unsigned long long tick = 0;
    const int n = std::fscanf(f, "%15s %llu", what, &tick);
    std::fclose(f);
    std::remove(kAsk);
    const u64 nowTick = armGetSystemTick();
    const bool recent = n == 2 && tick <= nowTick && armTicksToNs(nowTick - tick) < 20'000'000'000ULL;
    OverlayAsk ask = OverlayAsk::None;
    if (recent) {
        if (std::strcmp(what, "pads") == 0) ask = OverlayAsk::Pads;
        else if (std::strcmp(what, "receive_on") == 0) ask = OverlayAsk::ReceiveOn;
        else if (std::strcmp(what, "receive_off") == 0) ask = OverlayAsk::ReceiveOff;
        else if (std::strcmp(what, "music") == 0) ask = OverlayAsk::Music;
        else if (std::strcmp(what, "settings") == 0) ask = OverlayAsk::Settings;
    }
    DebugLog::log("[overlay-ask] '%s' (%s)", what, ask != OverlayAsk::None ? "opening" : "too old or unknown");
    return ask;
}

void CardsHomeActivity::pumpOverlayAsk() {
    if (!m_overlayAskChecked && m_time > 0.3f) {
        m_overlayAskChecked = true; // started by that HOME, from a game
        m_overlayAsk = takeOverlayAsk();
    }
    if (m_overlayAsk == OverlayAsk::None || m_leaving || m_launching)
        return;
    const OverlayAsk ask = m_overlayAsk;
    m_overlayAsk = OverlayAsk::None;
    if (m_lock.isLocked()) {
        DebugLog::log("[overlay-ask] dropped: locked");
        return;
    }
    switch (ask) {
    case OverlayAsk::Pads:
        openPads();
        break;
    case OverlayAsk::ReceiveOn:
    case OverlayAsk::ReceiveOff:
        // Only on or off: the light of the HOME button and the island say it.
        // On in the settings but not listening (it started without Wi-Fi): again.
        if (ask == OverlayAsk::ReceiveOn && !m_status.receiveListening)
            m_core.config().receiveInBackground = false;
        if (m_core.config().receiveInBackground != (ask == OverlayAsk::ReceiveOn))
            toggleReceive();
        break;
    case OverlayAsk::Music:
        if (!m_musicSheet.isOpen())
            openMusicSheet();
        break;
    case OverlayAsk::Settings:
        if (!m_sheet.isOpen())
            openSettingsSheet();
        break;
    case OverlayAsk::None:
        break;
    }
}

void CardsHomeActivity::startPadSearch() {
    Pads& p = *m_pads;
    m_core.startBluetooth();
    if (!bluetooth::IsAvailable() || !bluetooth::IsRadioEnabled()) {
        p.say(nxui::I18n::instance().tr("cards.pads_bt_off", "Bluetooth is off"), m_time);
        m_audio.playSfx(Sfx::ToggleOff);
        return;
    }
    p.hush();
    p.mode = Pads::Mode::Search;
    p.searchAt = p.keepAt = m_time;
    bluetooth::StartGamepadPairing();
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::stopPadSearch() {
    bluetooth::StopGamepadPairing();
    m_pads->mode = Pads::Mode::Browse;
}

void CardsHomeActivity::updatePads(float dt) {
    const bool shown = m_sheet.sectionKey() == "pads";
    if (shown && !m_pads && !m_sheet.isClosing())
        startPads();
    else if (!shown)
        endPads();
    if (!m_pads)
        return;
    Pads& p = *m_pads;
    using Mode = Pads::Mode;
    auto& t = nxui::I18n::instance();
    for (auto& s : p.slots) {
        s.in = std::clamp(s.in + (s.here ? dt / 0.35f : -dt / 0.20f), 0.f, 1.f);
    }
    p.glide(dt);
    if (m_sheet.isClosing()) { // on its way out
        if (p.mode == Mode::Search)
            stopPadSearch();
        return;
    }
    p.stepBuzz(m_time);
    const int arrived = p.read(m_time, false);

    if (arrived >= 0) {
        m_audio.playSfx(Sfx::ConfirmPositive);
        if (p.mode == Mode::Search) {
            stopPadSearch();
            p.focus = arrived;
            p.say(t.tr("cards.pads_found", "Controller connected"), m_time);
            DebugLog::log("[pads] found P%d after %.1f s", arrived + 1, m_time - p.searchAt);
        }
    }
    auto hereAt = [&p](int i) { return p.hereAt(i); };

    if (p.mode == Mode::Search) {
        if (bluetooth::GamepadPairingFailed()) {
            stopPadSearch();
            p.say(t.tr("cards.pads_failed", "The search could not start. Restart Bluetooth"), m_time);
        } else if (m_time - p.searchAt > kSearchFor) {
            stopPadSearch();
            p.say(t.tr("cards.pads_none", "No controllers found"), m_time);
            m_audio.playSfx(Sfx::ModalHide);
        } else if (m_time - p.keepAt > 4.f) {
            p.keepAt = m_time;
            bluetooth::KeepGamepadPairing();
        }
    }
    // The one being moved, or whose menu is open, left.
    if ((p.mode == Mode::Move || p.mode == Mode::Menu) && !hereAt(p.from))
        p.mode = Mode::Browse;
    // Someone left a gap: the rest move up, once it has faded out. Not with a
    // menu open or an order half done: those remember each place.
    if ((p.mode == Mode::Browse || p.mode == Mode::Search) && m_time >= p.settleUntil && m_time >= p.frozenUntil &&
        m_time >= p.compactAt &&
        std::none_of(p.slots.begin(), p.slots.begin() + kSlots, [](const Pads::Slot& s) { return !s.here && s.in > 0.f; }))
        compactPads();
    if (p.focus < kPlaces && !hereAt(p.focus)) {
        const auto v = p.shown();
        p.focus = v.empty() || p.mode == Mode::Search ? kPlaces : v.back();
    }

    if (p.leaving >= 0) {
        if (!hereAt(p.leaving)) {
            p.leaving = -1;
        } else if (m_time - p.leavingAt > 3.f) {
            p.leaving = -1;
            p.say(t.tr("cards.pads_stays", "It could not be disconnected"), m_time);
        }
    }

    if (p.mode == Mode::Order) {
        const auto before = p.order.size();
        p.order.erase(std::remove_if(p.order.begin(), p.order.end(), [&](int i) { return !hereAt(i); }), p.order.end());
        for (int i = 0; i < kSlots; ++i) {
            if (!hereAt(i) || std::find(p.order.begin(), p.order.end(), i) != p.order.end())
                continue;
            const u64 held = padGetButtons(&p.slots[static_cast<std::size_t>(i)].pad);
            auto both = [held](u64 a, u64 b) { return (held & a) && (held & b); };
            // A Joy-Con on its side has SL and SR there.
            if (both(HidNpadButton_L, HidNpadButton_R) || both(HidNpadButton_LeftSL, HidNpadButton_LeftSR) ||
                both(HidNpadButton_RightSL, HidNpadButton_RightSR)) {
                p.order.push_back(i);
                p.orderAt = m_time;
                p.startBuzz(i, m_time);
                m_audio.playSfx(Sfx::Activate);
            }
        }
        if (p.order.size() != before)
            p.orderFullAt = -1.f;
        if (p.count() == 0) {
            p.mode = Mode::Browse;
        } else if (static_cast<int>(p.order.size()) == p.count()) {
            if (p.orderFullAt < 0.f)
                p.orderFullAt = m_time;
            else if (m_time - p.orderFullAt > 0.7f)
                finishPadOrder();
        } else if (m_time - p.orderAt > kOrderIdle) {
            runPadButton(1); // cancel
        }
    }
}

// Both the console and what is on screen; the cards cross over.
bool CardsHomeActivity::swapPads(int a, int b) {
    if (a == b)
        return true;
    Pads& p = *m_pads;
    p.quiet(); // the buzz belongs to a place, and they are changing
    const Result rc = hidSwapNpadAssignment(idOf(a), idOf(b));
    DebugLog::log("[pads] swap P%d P%d rc=0x%x", a + 1, b + 1, rc);
    if (R_FAILED(rc)) {
        p.say(nxui::I18n::instance().tr("cards.pads_no_move", "The order could not be changed"), m_time);
        return false;
    }
    auto& x = p.slots[static_cast<std::size_t>(a)];
    auto& y = p.slots[static_cast<std::size_t>(b)];
    std::swap(x.here, y.here);
    std::swap(x.look, y.look);
    std::swap(x.in, y.in);
    std::swap(x.newAt, y.newAt);
    std::swap(x.at, y.at);
    std::swap(x.placed, y.placed);
    p.settleUntil = m_time + 0.8f;
    p.frozenUntil = m_time + 0.12f;
    return true;
}

// No gaps: P1, P2, P3... in the order they already had.
void CardsHomeActivity::compactPads() {
    Pads& p = *m_pads;
    int to = 0;
    for (int i = 0; i < kSlots; ++i) {
        if (!p.hereAt(i))
            continue;
        if (i != to) {
            if (!swapPads(to, i)) {
                p.compactAt = m_time + 5.f;
                return;
            }
            if (p.focus == i)
                p.focus = to;
            if (p.leaving == i)
                p.leaving = to;
        }
        ++to;
    }
}

void CardsHomeActivity::finishPadOrder() {
    Pads& p = *m_pads;
    // Who pressed first goes first; the rest stay after them, as they were.
    std::vector<int> want = p.order;
    for (int i = 0; i < kSlots; ++i)
        if (p.slots[static_cast<std::size_t>(i)].here && std::find(want.begin(), want.end(), i) == want.end())
            want.push_back(i);
    std::array<int, kSlots> at{}; // at[slot]: who is there now
    for (int i = 0; i < kSlots; ++i)
        at[static_cast<std::size_t>(i)] = i;
    for (std::size_t i = 0; i < want.size(); ++i) {
        const std::size_t j = static_cast<std::size_t>(std::find(at.begin(), at.end(), want[i]) - at.begin());
        if (j != i && j < at.size()) {
            if (!swapPads(static_cast<int>(i), static_cast<int>(j)))
                break; // what is on screen is still the truth
            std::swap(at[i], at[j]);
        }
    }
    p.order.clear();
    p.orderFullAt = -1.f;
    p.mode = Pads::Mode::Browse;
    p.focus = 0;
    m_audio.playSfx(Sfx::ConfirmPositive);
    m_waitRelease = true;
}

void CardsHomeActivity::openPadMenu(int slot) {
    Pads& p = *m_pads;
    const auto& s = p.slots[static_cast<std::size_t>(slot)];
    auto& t = nxui::I18n::instance();
    p.items.clear();
    const bool console = slot == kConsole;
    if (!console && p.count() > 1)
        p.items.push_back({t.tr("cards.pads_move", "Change its place"), Pads::ActMove});
    if (canBuzz(s.look.kind))
        p.items.push_back({t.tr("cards.pads_buzz", "Test vibration"), Pads::ActBuzz});
    p.items.push_back({t.tr("cards.pads_test", "Test buttons"), Pads::ActTest});
    if (!console && s.look.kind == PadKind::Pair)
        p.items.push_back({t.tr("cards.pads_apart", "Separate Joy-Con"), Pads::ActApart});
    if (!console && (s.look.kind == PadKind::Left || s.look.kind == PadKind::Right)) {
        const PadKind other = s.look.kind == PadKind::Left ? PadKind::Right : PadKind::Left;
        for (int i = 0; i < kSlots; ++i)
            if (p.slots[static_cast<std::size_t>(i)].here && p.slots[static_cast<std::size_t>(i)].look.kind == other) {
                p.items.push_back({t.tr("cards.pads_together", "Use together with") + " " + playerName(i),
                                   Pads::ActTogether});
                break;
            }
    }
    if (!console)
        p.items.push_back({t.tr("cards.pads_disconnect", "Disconnect"), Pads::ActDisconnect});
    p.item = 0;
    p.from = slot;
    p.mode = Pads::Mode::Menu;
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::runPadMenu(int item) {
    Pads& p = *m_pads;
    if (item < 0 || item >= static_cast<int>(p.items.size()))
        return;
    auto& t = nxui::I18n::instance();
    const int slot = p.from;
    const auto kind = p.slots[static_cast<std::size_t>(slot)].look.kind;
    const int act = p.items[static_cast<std::size_t>(item)].act;
    if (act == Pads::ActBuzz) { // the menu stays: it may take a second try
        if (settings::system_prefs::vibrationVolume() <= 0.01f)
            p.say(t.tr("cards.pads_buzz_off", "Vibration is off in Settings"), m_time);
        p.startBuzz(slot, m_time);
        return;
    }
    p.mode = Pads::Mode::Browse;
    m_audio.playSfx(Sfx::Activate);
    switch (act) {
    case Pads::ActMove:
        p.hush();
        p.mode = Pads::Mode::Move;
        break;
    case Pads::ActTest:
        openPadTest();
        break;
    case Pads::ActApart: {
        bool moved = false;
        HidNpadIdType dest = HidNpadIdType_No1;
        const Result rc = hidSetNpadJoyAssignmentModeSingleWithDestination(idOf(slot), HidNpadJoyDeviceType_Left, &moved, &dest);
        Result rc2 = 0;
        if (R_SUCCEEDED(rc) && moved)
            rc2 = hidSetNpadJoyAssignmentModeSingle(dest, HidNpadJoyDeviceType_Right);
        DebugLog::log("[pads] apart P%d rc=0x%x moved=%d dest=%d rc2=0x%x", slot + 1, rc, moved ? 1 : 0, static_cast<int>(dest), rc2);
        if (R_FAILED(rc))
            p.say(t.tr("cards.pads_no_change", "It could not be changed"), m_time);
        break;
    }
    case Pads::ActTogether: {
        const PadKind other = kind == PadKind::Left ? PadKind::Right : PadKind::Left;
        int mate = -1;
        for (int i = 0; i < kSlots && mate < 0; ++i)
            if (p.slots[static_cast<std::size_t>(i)].here && p.slots[static_cast<std::size_t>(i)].look.kind == other)
                mate = i;
        if (mate < 0)
            break;
        hidSetNpadJoyAssignmentModeDual(idOf(slot));
        hidSetNpadJoyAssignmentModeDual(idOf(mate));
        const Result rc = hidMergeSingleJoyAsDualJoy(idOf(slot), idOf(mate));
        DebugLog::log("[pads] together P%d P%d rc=0x%x", slot + 1, mate + 1, rc);
        if (R_FAILED(rc))
            p.say(t.tr("cards.pads_no_change", "It could not be changed"), m_time);
        break;
    }
    case Pads::ActDisconnect: {
        if (p.slots[static_cast<std::size_t>(slot)].look.wired) {
            p.say(t.tr("cards.pads_wired", "Controller connected by cable"), m_time);
            break;
        }
        const Result rc = hidDisconnectNpad(idOf(slot));
        DebugLog::log("[pads] disconnect P%d rc=0x%x", slot + 1, rc);
        p.leaving = slot;
        p.leavingAt = m_time;
        break;
    }
    default: break;
    }
}

void CardsHomeActivity::runPadButton(int button) {
    Pads& p = *m_pads;
    auto& t = nxui::I18n::instance();
    if (p.mode == Pads::Mode::Order) { // Done, Cancel
        if (button == 0) {
            finishPadOrder();
        } else {
            p.order.clear();
            p.orderFullAt = -1.f;
            p.mode = Pads::Mode::Browse;
            m_audio.playSfx(Sfx::ModalHide);
        }
        return;
    }
    switch (button) {
    case 0: startPadSearch(); break;
    case 1:
        if (p.count() < 2) {
            p.say(t.tr("cards.pads_order_none", "Two or more wireless controllers are needed"), m_time);
            m_audio.playSfx(Sfx::ToggleOff);
            break;
        }
        p.startOrder(m_time);
        m_audio.playSfx(Sfx::ModalShow);
        break;
    default:
        m_audio.playSfx(Sfx::Activate);
        m_sheet.goInside("buttons");
        break;
    }
}

// Everything is for it while something is half done (L + R included: they set
// the order, they do not change the section).
bool CardsHomeActivity::padsBusy() const { return m_pads && m_pads->mode != Pads::Mode::Browse; }

// False: not for the controllers (B, or left at the edge).
bool CardsHomeActivity::handlePadsInput(nxui::Input& in) {
    using B = nxui::Button;
    using Mode = Pads::Mode;
    const auto keep = m_pads; // closing may let go of it
    if (!keep)
        return false;
    Pads& p = *keep;
    if (m_waitRelease) { // the press that opened it, or ended the new order
        if (!home::anyInputHeld(in))
            m_waitRelease = false;
        return true;
    }
    const bool up = in.isStep(B::DUp) || in.isStep(B::LStickU), down = in.isStep(B::DDown) || in.isStep(B::LStickD);
    const bool left = in.isStep(B::DLeft) || in.isStep(B::LStickL), right = in.isStep(B::DRight) || in.isStep(B::LStickR);
    const bool tap = in.touchUp();
    const float tx = in.touchX(), ty = in.touchY();

    if (p.mode == Mode::Search) {
        if (in.isDown(B::B) || in.isDown(B::A) || (tap && p.button(0, 1).contains(tx, ty))) {
            stopPadSearch();
            m_audio.playSfx(Sfx::ModalHide);
        }
        return true;
    }
    if (p.mode == Mode::Menu) {
        const int n = static_cast<int>(p.items.size());
        if (tap) {
            const nxui::Rect window = p.askWindow();
            for (int i = 0; i < n; ++i)
                if (nxui::Rect{window.x + 24.f, window.y + 76.f + static_cast<float>(i) * 58.f, window.width - 48.f, 50.f}.contains(tx, ty)) {
                    p.item = i;
                    runPadMenu(i);
                    return true;
                }
            if (!window.contains(tx, ty)) {
                p.mode = Mode::Browse;
                m_audio.playSfx(Sfx::ModalHide);
            }
            return true;
        }
        if (const int to = p.item + (down ? 1 : up ? -1 : 0);
            to != p.item && (!in.isRepeating() || (to >= 0 && to < n))) { // held, it stops at the end
            p.item = (to + n) % n;
            m_audio.playSfx(Sfx::Navigate);
        }
        if (in.isDown(B::B)) {
            p.mode = Mode::Browse;
            m_audio.playSfx(Sfx::ModalHide);
        } else if (in.isDown(B::A)) {
            runPadMenu(p.item);
        }
        return true;
    }
    if (p.mode == Mode::Order) {
        // Everyone is pressing: only + or - (Done) and B (Cancel) count.
        if (tap) {
            for (int i = 0; i < 2; ++i)
                if (p.button(i, 2).contains(tx, ty)) {
                    runPadButton(i);
                    return true;
                }
        }
        if (in.isDown(B::Plus) || in.isDown(B::Minus))
            runPadButton(0);
        else if (in.isDown(B::B))
            runPadButton(1);
        return true;
    }

    auto choose = [&](int slot) {
        if (p.mode == Mode::Move) {
            if (slot == kConsole)
                return; // it has no number to give
            p.mode = Mode::Browse;
            if (slot != p.from) {
                swapPads(p.from, slot);
                m_audio.playSfx(Sfx::ConfirmPositive);
            } else {
                m_audio.playSfx(Sfx::ModalHide);
            }
        } else {
            openPadMenu(slot);
        }
    };
    if (tap) {
        for (const int i : p.shown())
            if (p.placeOf(i).contains(tx, ty)) {
                p.focus = i;
                choose(i);
                return true;
            }
        if (p.mode == Mode::Browse)
            for (int i = 0; i < kButtons; ++i)
                if (p.button(i, kButtons).contains(tx, ty)) {
                    p.focus = kPlaces + i;
                    runPadButton(i);
                    return true;
                }
        return true;
    }
    const int to = left ? p.next(-1, 0) : right ? p.next(1, 0) : up ? p.next(0, -1) : down ? p.next(0, 1) : p.focus;
    if (left && to == p.focus && p.mode == Mode::Browse)
        return false; // to the sections
    if (to != p.focus) {
        p.focus = to;
        p.hush(); // read, and on to something else
        m_audio.playSfx(Sfx::Navigate);
    }
    if (in.isDown(B::B)) {
        if (p.mode == Mode::Move) {
            p.mode = Mode::Browse;
            p.focus = p.from;
            m_audio.playSfx(Sfx::ModalHide);
        } else {
            return false;
        }
    } else if (in.isDown(B::A)) {
        if (p.focus < kPlaces)
            choose(p.focus);
        else
            runPadButton(p.focus - kPlaces);
    }
    return true;
}

void CardsHomeActivity::drawPads(nxui::Renderer& ren, const nxui::Rect& area, float a, bool inIt) {
    if (!m_pads || a <= 0.f)
        return;
    Pads& p = *m_pads;
    using Mode = Pads::Mode;
    const float slide = area.x - p.frame.x; // the section coming in
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite;
    auto moved = [slide](nxui::Rect r) { r.x += slide; return r; };
    auto centred = [&](nxui::Font& f, const std::string& s, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, s, cx - f.measure(s).x * 0.5f, cy, c);
    };
    const nxui::Rect frame = moved(p.frame);
    const bool searching = p.mode == Mode::Search;
    const float sk = motion::step(p.searchIn, searching);

    // What to do now (or what has just happened).
    std::string line = t.tr("cards.pads_hint", "Select a controller");
    const auto here = std::count_if(p.slots.begin(), p.slots.end(), [](const Pads::Slot& s) { return s.here; });
    if (here == 0)
        line.clear(); // the middle of the page says it
    if (m_time - p.noteAt < kNoteFor)
        line = p.note;
    else if (searching)
        line = t.tr("cards.pads_searching", "Searching...");
    else if (p.mode == Mode::Move)
        line = t.tr("cards.pads_move_hint", "Select the new position");
    else if (p.mode == Mode::Order)
        line = t.tr("cards.pads_order_hint", "Press L + R on each controller, in player order. On a single Joy-Con, SL + SR");
    if (line != p.line) {
        p.lineBefore = p.line;
        p.line = line;
        p.lineAt = m_time;
    }
    const float turn = p.lineBefore.empty() ? 1.f : std::clamp((m_time - p.lineAt) / 0.30f, 0.f, 1.f);
    auto topLine = [&](const std::string& s, float k, float dy) {
        if (k > 0.f)
            m_chrome.textMarquee(ren, sf, s, frame.x + 4.f, frame.y + 14.f + dy, frame.width - 8.f, nxui::Color(0.80f, 0.83f, 0.90f, 0.9f * a * k));
    };
    topLine(p.lineBefore, 1.f - turn * 2.f, -5.f * turn);
    topLine(p.line, turn * 2.f - 1.f, 5.f * (1.f - turn));

    // The connected ones. The one being carried goes last, over the others.
    const float shown = a * (1.f - sk);
    auto drawPlace = [&](int i) {
        const auto& s = p.slots[static_cast<std::size_t>(i)];
        if (s.in <= 0.f || !s.placed || shown <= 0.f)
            return;
        const nxui::Rect place = moved(s.at);
        const bool console = i == kConsole;
        const bool focused = inIt && s.here && p.focus == i && p.mode != Mode::Order;
        const bool carried = p.mode == Mode::Move && p.from == i;
        const float in = 1.f - (1.f - s.in) * (1.f - s.in);
        const float pa = shown * in * (console && (p.mode == Mode::Move || p.mode == Mode::Order) ? 0.45f : 1.f);
        const float big = place.height / 186.f, cx = place.x + place.width * 0.5f;
        ren.drawRoundedRect(place, {1.f, 1.f, 1.f, (focused ? 0.17f : 0.09f) * pa}, 24.f);
        if (focused)
            ren.drawRoundedRectOutline(place.expanded(3.f), CardsChrome::accent((0.8f + 0.2f * std::sin(m_time * 5.f)) * pa), 27.f, 2.5f);
        else if (carried)
            ren.drawRoundedRectOutline(place, CardsChrome::accent(0.5f * pa), 24.f, 2.f);
        if (console) {
            m_chrome.textMid(ren, sf, m_chrome.fit(sf, t.tr("cards.pads_console", "On the console"), place.width - 36.f),
                             place.x + 18.f, place.y + 26.f, white.withAlpha(0.8f * pa));
        } else {
            m_chrome.textMid(ren, lf, playerName(i), place.x + 18.f, place.y + 26.f, white.withAlpha(pa));
            drawPlayerLights(ren, place.right() - 58.f, place.y + 26.f, i, true, pa);
        }
        // A ring that opens when it has just arrived.
        const float since = m_time - s.newAt;
        if (since >= 0.f && since < 0.9f) {
            const float o = since / 0.9f;
            ren.drawRoundedRectOutline(place.expanded(2.f + 14.f * o), nxui::Color(0.45f, 1.f, 0.55f, (1.f - o) * shown), 26.f + 14.f * o, 3.f);
        }
        // Carried, it floats; vibrating, it shakes as well.
        const float lift = carried ? -6.f + 3.f * std::sin(m_time * 6.f) : 0.f;
        const float shake = p.buzzing == i && p.level > 0.f ? 2.5f * std::sin(m_time * 90.f) : 0.f;
        const float middle = place.y + (place.height - 8.f) * 0.5f - 4.f;
        const float size = (0.75f + 0.25f * in) * 0.90f * big;
        if (console)
            drawOnConsole(m_chrome, ren, s.look, cx + shake, middle + lift, size, place.width - 24.f, pa);
        else
            drawLook(m_chrome, ren, s.look, cx + shake, middle + lift, size, pa);
        // With many, the cards are narrow: the drawing already tells left from right.
        const bool half = s.look.kind == PadKind::Left || s.look.kind == PadKind::Right;
        centred(sf, m_chrome.fit(sf, half && place.width < 220.f ? std::string("Joy-Con") : padName(s.look.kind), place.width - 10.f), cx, place.bottom() - 46.f, white.withAlpha(0.92f * pa));
        const bool pair = s.look.kind == PadKind::Pair;
        const float x = cx - (pair ? 45.f : 19.f);
        drawBars(ren, x, place.bottom() - 21.f, s.look.bars, s.look.power, pa);
        if (pair)
            drawBars(ren, x + 52.f, place.bottom() - 21.f, s.look.barsR, s.look.powerR, pa);
        // The new order: its number, big, on the ones that already pressed.
        if (p.mode == Mode::Order) {
            const auto it = std::find(p.order.begin(), p.order.end(), i);
            if (it != p.order.end()) {
                ren.drawRoundedRect(place, {0.f, 0.f, 0.f, 0.45f * shown}, 24.f);
                ren.drawCircle({cx, middle}, 32.f, CardsChrome::accent(shown), 40);
                centred(tf, std::to_string(it - p.order.begin() + 1), cx, middle, onAccent(shown));
            }
        }
    };
    const int carriedOne = p.mode == Mode::Move ? p.from : -1;
    for (int i = 0; i < kPlaces; ++i)
        if (i != carriedOne)
            drawPlace(i);
    if (carriedOne >= 0)
        drawPlace(carriedOne);
    if (std::none_of(p.slots.begin(), p.slots.end(), [](const Pads::Slot& s) { return s.in > 0.f; })) {
        PadLook ghost;
        ghost.kind = PadKind::Pro;
        ghost.body = {0.40f, 0.42f, 0.48f, 1.f};
        drawLook(m_chrome, ren, ghost, frame.x + frame.width * 0.5f, frame.y + 210.f, 1.42f, 0.45f * shown);
        centred(sf, t.tr("cards.pads_nobody", "No controllers connected"), frame.x + frame.width * 0.5f, frame.y + 300.f,
                white.withAlpha(0.65f * shown));
    }

    // The search, in the place of the controllers.
    if (sk > 0.f) {
        const float q = a * sk;
        const nxui::Rect w = moved(p.places());
        const float cx = w.x + w.width * 0.5f;
        ren.drawRoundedRect(w, {1.f, 1.f, 1.f, 0.05f * q}, 24.f);
        drawPairing(m_chrome, ren, cx, w.y + 150.f, m_time - p.searchAt, q);
        drawSyncLights(ren, cx, w.y + 266.f, m_time - p.searchAt, q);
        float y = w.y + 322.f;
        for (const auto& s : m_chrome.wrap(sf, t.tr("cards.pads_sync", "Hold down the SYNC Button."), w.width - 80.f, 2)) {
            centred(sf, s, cx, y, white.withAlpha(0.85f * q));
            y += 26.f;
        }
        // The time left runs out from both ends, to the middle.
        const float leftover = std::clamp(1.f - (m_time - p.searchAt) / kSearchFor, 0.f, 1.f);
        const float full = 380.f, now = std::max(4.f, full * leftover);
        ren.drawRoundedRect({cx - full * 0.5f, w.bottom() - 36.f, full, 4.f}, {1.f, 1.f, 1.f, 0.14f * q}, 2.f);
        ren.drawRoundedRect({cx - now * 0.5f, w.bottom() - 36.f, now, 4.f}, CardsChrome::accent(q), 2.f);
    }

    // Buttons.
    const bool ordering = p.mode == Mode::Order;
    const std::string labels[kButtons] = {
        searching ? t.tr("cards.pads_stop", "Stop") : ordering ? t.tr("cards.pads_done", "Done") : t.tr("cards.pads_search", "Find controllers"),
        ordering ? t.tr("button.cancel", "Cancel") : t.tr("cards.pads_order", "Sort controllers"),
        t.tr("cards.pads_remap", "Change buttons"),
    };
    const int n = p.buttons();
    for (int i = 0; i < n; ++i)
        p.wide[static_cast<std::size_t>(i)] = std::clamp(sf.measure(labels[i]).x + 56.f, 130.f, 290.f);
    for (int i = 0; i < n; ++i) {
        const nxui::Rect r = moved(p.button(i, n));
        const bool sel = inIt && (searching || (!ordering && p.focus == kPlaces + i));
        // There is nothing to order with one, nor buttons to change with none.
        const bool idle = !searching && !ordering && ((i == 1 && here < 2) || (i == 2 && here < 1));
        const float dim = p.mode == Mode::Move || idle ? 0.4f : 1.f;
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.20f : 0.09f) * dim * a}, 27.f);
        if (sel)
            ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent((0.8f + 0.2f * std::sin(m_time * 5.f)) * a), 30.f, 2.5f);
        centred(sf, m_chrome.fit(sf, labels[i], r.width - 28.f), r.x + r.width * 0.5f, r.y + r.height * 0.5f, white.withAlpha(dim * a));
    }

    // One controller's menu, over them.
    const float q = motion::step(p.askIn, p.mode == Mode::Menu) * a;
    if (q > 0.f) {
        ren.drawRoundedRect(frame.expanded(8.f), {0.02f, 0.03f, 0.06f, 0.62f * q}, 24.f);
        nxui::Rect w = moved(p.askWindow());
        w.y += (1.f - q) * 16.f;
        ren.drawRoundedRect(w, {0.11f, 0.12f, 0.17f, 0.97f * q}, 28.f);
        ren.drawRoundedRectOutline(w, {1.f, 1.f, 1.f, 0.16f * q}, 28.f, 1.5f);
        if (p.from >= 0) {
            m_chrome.textMid(ren, lf, (p.from == kConsole ? t.tr("cards.pads_console", "On the console")
                                                          : playerName(p.from)) + "  ·  " +
                                          padName(p.slots[static_cast<std::size_t>(p.from)].look.kind),
                             w.x + 30.f, w.y + 40.f, white.withAlpha(q));
            for (std::size_t i = 0; i < p.items.size(); ++i) {
                const nxui::Rect r{w.x + 24.f, w.y + 76.f + static_cast<float>(i) * 58.f, w.width - 48.f, 50.f};
                const bool sel = static_cast<int>(i) == p.item;
                ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.18f : 0.06f) * q}, 16.f);
                if (sel)
                    ren.drawRoundedRectOutline(r.expanded(2.f), CardsChrome::accent(q), 18.f, 2.f);
                m_chrome.textMid(ren, sf, m_chrome.fit(sf, p.items[i].label, r.width - 36.f), r.x + 18.f, r.y + 25.f,
                                 (p.items[i].act == Pads::ActDisconnect ? nxui::Color(1.f, 0.50f, 0.46f, 1.f) : white).withAlpha(q));
            }
        }
    }

    if (!inIt)
        return; // the bar is the one of the sections
    std::vector<ui::glyph::ActionHint> hints;
    if (searching)
        hints = {{ui::glyph::button(nxui::Button::B), labels[0]}};
    else if (ordering)
        hints = {{ui::glyph::button(nxui::Button::Plus), labels[0]}, {ui::glyph::button(nxui::Button::B), labels[1]}};
    else
        hints = {{ui::glyph::button(nxui::Button::A), t.tr("hint.select", "Select")},
                 {ui::glyph::button(nxui::Button::B), t.tr("hint.back", "Back")}};
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, area.right(), area.bottom() + 56.f, a);
}

} // namespace cards
