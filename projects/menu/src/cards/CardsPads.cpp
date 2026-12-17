// CardsHomeActivity, controllers (OmniLaunch-Mod): who plays as whom, with
// their colours and batteries; finding new ones, changing the order, making
// one buzz, Joy-Con together or apart, and disconnecting. It opens over the
// HOME, without leaving the menu; the console's own screen stays as the last
// button, in case something fails here.

#include "cards/CardsHomeActivity.hpp"
#include "cards/CardsMotion.hpp"
#include "bluetooth/BluetoothManager.hpp"
#include "cards/CardsPages.hpp"
#include "core/ButtonGlyph.hpp"
#include "core/DebugLog.hpp"
#include "home/HomeCore.hpp"
#include "home/HomeFrontend.hpp"
#include "settings/SystemPrefs.hpp"
#include <nxui/core/I18n.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <switch.h>

namespace cards {

namespace {

constexpr int kSlots = 8;
constexpr int kButtons = 4; // under the slots; 2 while the order is being set
constexpr float kSearchFor = 60.f;
const nxui::Rect kPanel{60.f, 44.f, 1160.f, 622.f};
const nxui::Rect kAsk{390.f, 190.f, 500.f, 330.f};

enum class PadKind { None, Pro, Pair, Left, Right, Nes, Snes, N64, Genesis, Other };

struct PadLook {
    PadKind kind = PadKind::None;
    bool left = false, right = false, wired = false;
    nxui::Color body, bodyR;      // bodyR: the right half of a pair
    int bars = 0, barsR = 0;      // 0..4
    bool power = false, powerR = false;
};

HidNpadIdType idOf(int slot) { return static_cast<HidNpadIdType>(HidNpadIdType_No1 + slot); }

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

std::string playerMark() { return nxui::I18n::instance().tr("cards.pads_player", "P"); } // P1, J1

nxui::Rect slotRect(int i) {
    return {kPanel.x + 32.f + static_cast<float>(i % 4) * 278.f, kPanel.y + 92.f + static_cast<float>(i / 4) * 202.f,
            262.f, 186.f};
}

nxui::Rect buttonRect(int i, int count) {
    const float w = (1096.f - 16.f * static_cast<float>(count - 1)) / static_cast<float>(count);
    return {kPanel.x + 32.f + static_cast<float>(i) * (w + 16.f), kPanel.bottom() - 80.f, w, 54.f};
}

nxui::Color mix(const nxui::Color& c, float white, float a) {
    return {c.r + (1.f - c.r) * white, c.g + (1.f - c.g) * white, c.b + (1.f - c.b) * white, a};
}

bool isDark(const nxui::Color& c) { return c.r * 0.3f + c.g * 0.6f + c.b * 0.1f < 0.55f; }

// Readable over the accent, which may be white.
nxui::Color onAccent(float a) {
    return isDark(CardsChrome::accent()) ? nxui::Color(1.f, 1.f, 1.f, a) : nxui::Color(0.07f, 0.08f, 0.12f, a);
}

// A Joy-Con, 30 x 78 at scale 1: round on its outer side, straight where it
// meets the console. `grow` draws the rim that keeps dark ones visible.
void joyConShape(nxui::Renderer& ren, float cx, float cy, float s, bool left, const nxui::Color& c, float grow) {
    const nxui::Rect r{cx - 15.f * s - grow, cy - 39.f * s - grow, 30.f * s + grow * 2.f, 78.f * s + grow * 2.f};
    ren.pushClipRect(left ? nxui::Rect{r.x, r.y, r.width * 0.55f, r.height}
                          : nxui::Rect{r.x + r.width * 0.45f, r.y, r.width * 0.55f, r.height});
    ren.drawRoundedRect(r, c, 15.f * s + grow);
    ren.popClipRect();
    ren.pushClipRect(left ? nxui::Rect{r.x + r.width * 0.55f, r.y, r.width * 0.45f, r.height}
                          : nxui::Rect{r.x, r.y, r.width * 0.45f, r.height});
    ren.drawRoundedRect(r, c, 4.f * s + grow);
    ren.popClipRect();
}

void fourButtons(nxui::Renderer& ren, float cx, float cy, float gap, float rad, const nxui::Color& c) {
    ren.drawCircle({cx, cy - gap}, rad, c, 16);
    ren.drawCircle({cx, cy + gap}, rad, c, 16);
    ren.drawCircle({cx - gap, cy}, rad, c, 16);
    ren.drawCircle({cx + gap, cy}, rad, c, 16);
}

void drawJoyCon(nxui::Renderer& ren, float cx, float cy, float s, bool left, const nxui::Color& body, float a) {
    joyConShape(ren, cx, cy, s, left, mix(body, 0.45f, a), 1.5f);
    joyConShape(ren, cx, cy, s, left, body.withAlpha(a), 0.f);
    const nxui::Color ink = isDark(body) ? nxui::Color(1.f, 1.f, 1.f, 0.75f * a) : nxui::Color(0.08f, 0.09f, 0.12f, 0.85f * a);
    const float stick = left ? cy - 17.f * s : cy + 8.f * s;
    const float keys = left ? cy + 9.f * s : cy - 17.f * s;
    ren.drawCircle({cx, stick}, 7.f * s, ink, 24);
    ren.drawCircle({cx, stick}, 4.6f * s, body.withAlpha(a), 20);
    fourButtons(ren, cx, keys, 6.4f * s, 2.6f * s, ink);
}

void drawFullPad(nxui::Renderer& ren, float cx, float cy, float s, const nxui::Color& body, float a, bool grips) {
    auto shape = [&](const nxui::Color& c, float g) {
        if (grips) {
            ren.drawRoundedRect({cx - 56.f * s - g, cy - 14.f * s - g, 34.f * s + g * 2.f, 52.f * s + g * 2.f}, c, 17.f * s + g);
            ren.drawRoundedRect({cx + 22.f * s - g, cy - 14.f * s - g, 34.f * s + g * 2.f, 52.f * s + g * 2.f}, c, 17.f * s + g);
        }
        ren.drawRoundedRect({cx - 54.f * s - g, cy - 33.f * s - g, 108.f * s + g * 2.f, 54.f * s + g * 2.f}, c, 25.f * s + g);
    };
    shape(mix(body, 0.45f, a), 1.5f);
    shape(body.withAlpha(a), 0.f);
    const nxui::Color ink = isDark(body) ? nxui::Color(1.f, 1.f, 1.f, 0.75f * a) : nxui::Color(0.08f, 0.09f, 0.12f, 0.85f * a);
    if (grips) {
        for (const nxui::Vec2 at : {nxui::Vec2{cx - 33.f * s, cy - 14.f * s}, nxui::Vec2{cx + 16.f * s, cy + 5.f * s}}) {
            ren.drawCircle(at, 8.5f * s, ink, 24);
            ren.drawCircle(at, 5.6f * s, body.withAlpha(a), 20);
        }
    }
    const float dx = cx - (grips ? 16.f : 32.f) * s, dy = cy + (grips ? 5.f : -6.f) * s;
    ren.drawRoundedRect({dx - 8.f * s, dy - 2.6f * s, 16.f * s, 5.2f * s}, ink, 1.5f * s);
    ren.drawRoundedRect({dx - 2.6f * s, dy - 8.f * s, 5.2f * s, 16.f * s}, ink, 1.5f * s);
    fourButtons(ren, cx + 33.f * s, cy - (grips ? 14.f : 6.f) * s, 7.6f * s, 3.4f * s, ink);
}

void drawLook(nxui::Renderer& ren, const PadLook& k, float cx, float cy, float s, float a) {
    switch (k.kind) {
    case PadKind::None: break;
    case PadKind::Pair:
        drawJoyCon(ren, cx - 21.f * s, cy, s, true, k.body, a);
        drawJoyCon(ren, cx + 21.f * s, cy, s, false, k.bodyR, a);
        break;
    case PadKind::Left: drawJoyCon(ren, cx, cy, s, true, k.body, a); break;
    case PadKind::Right: drawJoyCon(ren, cx, cy, s, false, k.body, a); break;
    case PadKind::Nes: case PadKind::Snes: drawFullPad(ren, cx, cy + 6.f * s, s, k.body, a, false); break;
    default: drawFullPad(ren, cx, cy, s, k.body, a, true); break;
    }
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

} // namespace

struct CardsHomeActivity::Pads {
    enum class Mode { Browse, Menu, Move, Order, Search };
    enum Action { ActMove, ActBuzz, ActApart, ActTogether, ActDisconnect };
    struct Slot {
        PadState pad{};
        bool here = false;
        PadLook look;            // kept while it fades out
        float in = 0.f;          // 0..1, it comes and goes softly
        float dx = 0.f, dy = 0.f, travel = 0.f; // from where it is moving (1..0)
        float newAt = -100.f;
    };
    struct Item { std::string label; int act; };

    bool open = false, back = false;
    float in = 0.f;
    Mode mode = Mode::Browse;
    std::array<Slot, kSlots> slots;
    PadState handheld{};
    PadLook console;
    bool consoleHere = false;
    int focus = 0;                // 0..7 slots, 8.. buttons
    int from = -1;                // the one being moved, or whose menu is open
    float askIn = 0.f;            // the window over the slots (menu or search)
    Mode askShows = Mode::Menu;   // what it draws, also while it goes
    std::vector<Item> items;
    int item = 0;
    std::vector<int> order;       // slots, as they pressed L + R
    float orderFullAt = -1.f;
    float searchAt = 0.f, keepAt = 0.f;
    float settleUntil = 0.f;      // after a change, a blink is not a goodbye
    float frozenUntil = 0.f;      // the console takes a moment to show a change
    int leaving = -1;             // asked to disconnect
    float leavingAt = 0.f;
    std::string note;             // one line at the top, for a while
    float noteAt = -100.f;

    // Buzz: one controller, a few steps.
    std::array<HidVibrationDeviceHandle, 2> motors{};
    int motorCount = 0;
    std::vector<std::pair<float, float>> buzz; // when, how strong

    int count() const {
        return static_cast<int>(std::count_if(slots.begin(), slots.end(), [](const Slot& s) { return s.here; }));
    }
    int buttons() const { return mode == Mode::Order ? 2 : kButtons; }
    void send(float amp) {
        HidVibrationValue v[2];
        for (auto& x : v)
            x = {amp, 160.f, amp * 0.8f, 320.f};
        if (motorCount > 0)
            hidSendVibrationValues(motors.data(), v, motorCount);
    }
    void quiet() {
        if (!buzz.empty())
            send(0.f);
        buzz.clear();
    }
    void startBuzz(int slot, float now) {
        quiet();
        const u32 style = padGetStyleSet(&slots[static_cast<std::size_t>(slot)].pad);
        HidNpadStyleTag tag = HidNpadStyleTag_NpadFullKey;
        motorCount = 1;
        if (style & HidNpadStyleTag_NpadJoyDual) { tag = HidNpadStyleTag_NpadJoyDual; motorCount = 2; }
        else if (style & HidNpadStyleTag_NpadJoyLeft) tag = HidNpadStyleTag_NpadJoyLeft;
        else if (style & HidNpadStyleTag_NpadJoyRight) tag = HidNpadStyleTag_NpadJoyRight;
        const Result rc = hidInitializeVibrationDevices(motors.data(), motorCount, idOf(slot), tag);
        if (R_FAILED(rc)) {
            motorCount = 0;
            DebugLog::log("[pads] buzz P%d rc=0x%x", slot + 1, rc);
            return;
        }
        buzz = {{now, 0.7f}, {now + 0.30f, 0.f}, {now + 0.45f, 0.7f}, {now + 0.75f, 0.f}};
    }
    void stepBuzz(float now) {
        while (!buzz.empty() && buzz.front().first <= now) {
            send(buzz.front().second);
            buzz.erase(buzz.begin());
        }
    }
    void say(const std::string& text, float now) { note = text; noteAt = now; }

    /// Reads every controller; returns a slot where one has just arrived, or -1.
    int read(float now, bool first) {
        if (now < frozenUntil)
            return -1;
        int arrived = -1;
        for (int i = 0; i < kSlots; ++i) {
            Slot& s = slots[static_cast<std::size_t>(i)];
            padUpdate(&s.pad);
            const u32 style = padGetStyleSet(&s.pad);
            const u32 attr = padGetAttributes(&s.pad);
            const bool here = style != 0 && (attr & HidNpadAttribute_IsConnected) != 0;
            if (!here) {
                if (s.here && now >= settleUntil) {
                    s.here = false;
                    DebugLog::log("[pads] P%d gone", i + 1);
                }
                continue;
            }
            const PadLook look = readLook(idOf(i), style, attr);
            const bool completed = s.here && look.kind == PadKind::Pair && s.look.kind != PadKind::Pair;
            if (!s.here || look.kind != s.look.kind) {
                DebugLog::log("[pads] P%d style=0x%x attr=0x%x device=0x%x kind=%d", i + 1, style, attr,
                              hidGetNpadDeviceType(idOf(i)), static_cast<int>(look.kind));
                if (!first && now >= settleUntil && (!s.here || completed)) {
                    arrived = i;
                    s.newAt = now;
                }
            }
            if (!s.here)
                s.in = first ? 1.f : 0.f;
            s.here = true;
            s.look = look;
        }
        padUpdate(&handheld);
        const u32 style = padGetStyleSet(&handheld), attr = padGetAttributes(&handheld);
        consoleHere = (style & HidNpadStyleTag_NpadHandheld) != 0 &&
                      (attr & (HidNpadAttribute_IsLeftConnected | HidNpadAttribute_IsRightConnected)) != 0;
        if (consoleHere)
            console = readLook(HidNpadIdType_Handheld, style, attr);
        return arrived;
    }
};

bool CardsHomeActivity::padsOpen() const { return m_pads && m_pads->open; }

void CardsHomeActivity::openPads(bool fromSettings, bool reorder) {
    if (padsOpen())
        return;
    m_pads = std::make_shared<Pads>();
    Pads& p = *m_pads;
    for (int i = 0; i < kSlots; ++i)
        padInitialize(&p.slots[static_cast<std::size_t>(i)].pad, idOf(i));
    padInitialize(&p.handheld, HidNpadIdType_Handheld);
    p.read(m_time, true);
    p.open = true;
    p.back = fromSettings;
    for (int i = kSlots - 1; i >= 0; --i)
        if (p.slots[static_cast<std::size_t>(i)].here)
            p.focus = i;
    if (p.count() == 0)
        p.focus = kSlots; // nobody yet: straight on "Find"
    else if (reorder)
        p.mode = Pads::Mode::Order;
    m_popupBackdropValid = false;
    m_audio.playSfx(Sfx::ModalShow);
    DebugLog::log("[pads] open: %d wireless, console=%d", p.count(), p.consoleHere ? 1 : 0);
}

void CardsHomeActivity::closePads(bool back) {
    if (!padsOpen())
        return;
    Pads& p = *m_pads;
    if (p.mode == Pads::Mode::Search)
        bluetooth::StopGamepadPairing();
    p.quiet();
    p.mode = Pads::Mode::Browse;
    p.open = false;
    m_waitRelease = true;
    if (back) {
        m_audio.playSfx(Sfx::ModalHide);
        if (p.back)
            reopenSettings();
    }
}

void CardsHomeActivity::startPadSearch() {
    Pads& p = *m_pads;
    m_core.startBluetooth();
    if (!bluetooth::IsAvailable() || !bluetooth::IsRadioEnabled()) {
        p.say(nxui::I18n::instance().tr("cards.pads_bt_off", "Bluetooth is off: turn it on in Settings first"), m_time);
        m_audio.playSfx(Sfx::ToggleOff);
        return;
    }
    p.mode = Pads::Mode::Search;
    p.askShows = Pads::Mode::Search;
    p.searchAt = p.keepAt = m_time;
    bluetooth::StartGamepadPairing();
    m_audio.playSfx(Sfx::ModalShow);
}

void CardsHomeActivity::stopPadSearch() {
    bluetooth::StopGamepadPairing();
    m_pads->mode = Pads::Mode::Browse;
}

void CardsHomeActivity::updatePads(float dt) {
    if (!m_pads)
        return;
    Pads& p = *m_pads;
    using Mode = Pads::Mode;
    auto& t = nxui::I18n::instance();
    for (auto& s : p.slots) {
        s.in = std::clamp(s.in + (s.here ? dt / 0.35f : -dt / 0.20f), 0.f, 1.f);
        s.travel = std::max(0.f, s.travel - dt / 0.28f);
    }
    if (!p.open) {
        if (p.in <= 0.f)
            m_pads.reset(); // faded out
        return;
    }
    p.stepBuzz(m_time);
    const int arrived = p.read(m_time, false);

    if (arrived >= 0) {
        m_audio.playSfx(Sfx::ConfirmPositive);
        if (p.mode == Mode::Search) {
            stopPadSearch();
            p.focus = arrived;
            p.say(t.tr("cards.pads_found", "Controller connected. To add another, search again"), m_time);
            DebugLog::log("[pads] found P%d after %.1f s", arrived + 1, m_time - p.searchAt);
        }
    }
    auto hereAt = [&p](int i) { return i >= 0 && i < kSlots && p.slots[static_cast<std::size_t>(i)].here; };

    if (p.mode == Mode::Search) {
        if (bluetooth::GamepadPairingFailed()) {
            stopPadSearch();
            p.say(t.tr("cards.pads_failed", "The search could not start. Try the Nintendo screen"), m_time);
        } else if (m_time - p.searchAt > kSearchFor) {
            stopPadSearch();
            p.say(t.tr("cards.pads_none", "No controller was found"), m_time);
            m_audio.playSfx(Sfx::ModalHide);
        } else if (m_time - p.keepAt > 4.f) {
            p.keepAt = m_time;
            bluetooth::KeepGamepadPairing();
        }
    }
    // The one being moved, or whose menu is open, left.
    if ((p.mode == Mode::Move || p.mode == Mode::Menu) && !hereAt(p.from))
        p.mode = Mode::Browse;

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
        }
    }
}

// Both the console and what is on screen; the cards cross over.
void CardsHomeActivity::swapPads(int a, int b) {
    if (a == b)
        return;
    Pads& p = *m_pads;
    const Result rc = hidSwapNpadAssignment(idOf(a), idOf(b));
    DebugLog::log("[pads] swap P%d P%d rc=0x%x", a + 1, b + 1, rc);
    if (R_FAILED(rc)) {
        p.say(nxui::I18n::instance().tr("cards.pads_no_move", "The order could not be changed. Try the Nintendo screen"), m_time);
        return;
    }
    auto& x = p.slots[static_cast<std::size_t>(a)];
    auto& y = p.slots[static_cast<std::size_t>(b)];
    std::swap(x.here, y.here);
    std::swap(x.look, y.look);
    std::swap(x.in, y.in);
    std::swap(x.newAt, y.newAt);
    const nxui::Rect ra = slotRect(a), rb = slotRect(b);
    // One may already be on its way (a whole new order): it goes on from there.
    const float ax = ra.x + x.dx * x.travel, ay = ra.y + x.dy * x.travel;
    const float bx = rb.x + y.dx * y.travel, by = rb.y + y.dy * y.travel;
    x.dx = bx - ra.x; x.dy = by - ra.y; x.travel = 1.f;
    y.dx = ax - rb.x; y.dy = ay - rb.y; y.travel = 1.f;
    p.settleUntil = m_time + 0.8f;
    p.frozenUntil = m_time + 0.12f;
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
            swapPads(static_cast<int>(i), static_cast<int>(j));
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
    p.items.push_back({t.tr("cards.pads_move", "Change its place"), Pads::ActMove});
    p.items.push_back({t.tr("cards.pads_buzz", "Make it vibrate"), Pads::ActBuzz});
    if (s.look.kind == PadKind::Pair)
        p.items.push_back({t.tr("cards.pads_apart", "Use them separately"), Pads::ActApart});
    if (s.look.kind == PadKind::Left || s.look.kind == PadKind::Right) {
        const PadKind other = s.look.kind == PadKind::Left ? PadKind::Right : PadKind::Left;
        for (int i = 0; i < kSlots; ++i)
            if (p.slots[static_cast<std::size_t>(i)].here && p.slots[static_cast<std::size_t>(i)].look.kind == other) {
                p.items.push_back({t.tr("cards.pads_together", "Use together with") + " " + playerMark() + std::to_string(i + 1),
                                   Pads::ActTogether});
                break;
            }
    }
    p.items.push_back({t.tr("cards.pads_disconnect", "Disconnect"), Pads::ActDisconnect});
    p.item = 0;
    p.from = slot;
    p.mode = Pads::Mode::Menu;
    p.askShows = Pads::Mode::Menu;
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
            p.say(t.tr("cards.pads_buzz_off", "Vibration is at 0 % in Settings"), m_time);
        p.startBuzz(slot, m_time);
        return;
    }
    p.mode = Pads::Mode::Browse;
    m_audio.playSfx(Sfx::Activate);
    switch (act) {
    case Pads::ActMove:
        p.mode = Pads::Mode::Move;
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
            p.say(t.tr("cards.pads_no_change", "It could not be changed. Try the Nintendo screen"), m_time);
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
            p.say(t.tr("cards.pads_no_change", "It could not be changed. Try the Nintendo screen"), m_time);
        break;
    }
    case Pads::ActDisconnect: {
        if (p.slots[static_cast<std::size_t>(slot)].look.wired) {
            p.say(t.tr("cards.pads_wired", "It is connected by cable: unplug it"), m_time);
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
        if (p.count() < 1) {
            p.say(t.tr("cards.pads_order_none", "There are no wireless controllers to sort"), m_time);
            m_audio.playSfx(Sfx::ToggleOff);
            break;
        }
        p.order.clear();
        p.orderFullAt = -1.f;
        p.mode = Pads::Mode::Order;
        m_audio.playSfx(Sfx::ModalShow);
        break;
    case 2:
        closePads();
        m_core.launcher().launchControllerRemapping();
        break;
    default:
        closePads();
        m_pads.reset(); // not in the picture the console's screen comes back to
        openSystemTile(pages::systemId(pages::SystemTile::Controllers), true);
        break;
    }
}

void CardsHomeActivity::handlePadsInput(nxui::Input& in) {
    using B = nxui::Button;
    using Mode = Pads::Mode;
    const auto keep = m_pads; // closing may let go of it
    Pads& p = *keep;
    if (m_waitRelease) { // the press that opened it, or ended the new order
        if (!home::anyInputHeld(in))
            m_waitRelease = false;
        return;
    }
    const bool up = in.isDown(B::DUp) || in.isDown(B::LStickU), down = in.isDown(B::DDown) || in.isDown(B::LStickD);
    const bool left = in.isDown(B::DLeft) || in.isDown(B::LStickL), right = in.isDown(B::DRight) || in.isDown(B::LStickR);
    const bool tap = in.touchUp();
    const float tx = in.touchX(), ty = in.touchY();

    if (p.mode == Mode::Search) {
        if (in.isDown(B::B) || in.isDown(B::A) || (tap && !kAsk.contains(tx, ty)) ||
            (tap && ty > kAsk.bottom() - 80.f)) {
            stopPadSearch();
            m_audio.playSfx(Sfx::ModalHide);
        }
        return;
    }
    if (p.mode == Mode::Menu) {
        const int n = static_cast<int>(p.items.size());
        if (tap) {
            for (int i = 0; i < n; ++i)
                if (nxui::Rect{kAsk.x + 24.f, kAsk.y + 76.f + static_cast<float>(i) * 58.f, kAsk.width - 48.f, 50.f}.contains(tx, ty)) {
                    p.item = i;
                    runPadMenu(i);
                    return;
                }
            if (!kAsk.contains(tx, ty)) {
                p.mode = Mode::Browse;
                m_audio.playSfx(Sfx::ModalHide);
            }
            return;
        }
        if (up || down) {
            p.item = (p.item + (down ? 1 : n - 1)) % n;
            m_audio.playSfx(Sfx::Navigate);
        }
        if (in.isDown(B::B)) {
            p.mode = Mode::Browse;
            m_audio.playSfx(Sfx::ModalHide);
        } else if (in.isDown(B::A)) {
            runPadMenu(p.item);
        }
        return;
    }
    if (p.mode == Mode::Order) {
        // Everyone is pressing: only + or - (Done) and B (Cancel) count.
        if (tap) {
            for (int i = 0; i < 2; ++i)
                if (buttonRect(i, 2).contains(tx, ty)) {
                    runPadButton(i);
                    return;
                }
        }
        if (in.isDown(B::Plus) || in.isDown(B::Minus))
            runPadButton(0);
        else if (in.isDown(B::B))
            runPadButton(1);
        return;
    }

    auto choose = [&](int slot) {
        if (p.mode == Mode::Move) {
            p.mode = Mode::Browse;
            if (slot != p.from) {
                swapPads(p.from, slot);
                m_audio.playSfx(Sfx::ConfirmPositive);
            } else {
                m_audio.playSfx(Sfx::ModalHide);
            }
        } else if (p.slots[static_cast<std::size_t>(slot)].here) {
            openPadMenu(slot);
        } else {
            startPadSearch(); // an empty place: fill it
        }
    };
    if (tap) {
        for (int i = 0; i < kSlots; ++i)
            if (slotRect(i).contains(tx, ty)) {
                p.focus = i;
                choose(i);
                return;
            }
        if (p.mode == Mode::Browse)
            for (int i = 0; i < kButtons; ++i)
                if (buttonRect(i, kButtons).contains(tx, ty)) {
                    p.focus = kSlots + i;
                    runPadButton(i);
                    return;
                }
        if (!kPanel.contains(tx, ty))
            closePads(true);
        return;
    }
    const int col = p.focus % 4, row = p.focus / 4; // the buttons are a third row
    const int rows = p.mode == Mode::Move ? 2 : 3;
    int nc = col, nr = row;
    if (left) nc = std::max(0, col - 1);
    if (right) nc = std::min(3, col + 1);
    if (up) nr = std::max(0, row - 1);
    if (down) nr = std::min(rows - 1, row + 1);
    if (nc != col || nr != row) {
        p.focus = nr * 4 + nc;
        m_audio.playSfx(Sfx::Navigate);
    }
    if (in.isDown(B::B)) {
        if (p.mode == Mode::Move) {
            p.mode = Mode::Browse;
            p.focus = p.from;
            m_audio.playSfx(Sfx::ModalHide);
        } else {
            closePads(true);
        }
    } else if (in.isDown(B::A)) {
        if (p.focus < kSlots)
            choose(p.focus);
        else
            runPadButton(p.focus - kSlots);
    }
}

void CardsHomeActivity::drawPads(nxui::Renderer& ren) {
    if (!m_pads)
        return;
    Pads& p = *m_pads;
    using Mode = Pads::Mode;
    const float a = motion::step(p.in, p.open);
    if (a <= 0.f)
        return;
    auto& t = nxui::I18n::instance();
    auto& tf = m_chrome.titleFont();
    auto& lf = m_chrome.labelFont();
    auto& sf = m_chrome.smallFont();
    const nxui::Color white = CardsChrome::kWhite;
    const float rise = (1.f - a) * 20.f;
    auto lowered = [rise](nxui::Rect r) { r.y += rise; return r; };
    auto centred = [&](nxui::Font& f, const std::string& s, float cx, float cy, const nxui::Color& c) {
        m_chrome.textMid(ren, f, s, cx - f.measure(s).x * 0.5f, cy, c);
    };
    const nxui::Rect panel = lowered(kPanel);
    drawGlassCard(ren, panel, 32.f, a);

    // Title, and under it what to do now (or what has just happened).
    m_chrome.textMid(ren, tf, t.tr("cards.tile_controllers", "Controllers"), panel.x + 34.f, panel.y + 34.f, white.withAlpha(a));
    std::string line = t.tr("cards.pads_hint", "Choose a controller to move it, find it or disconnect it");
    if (m_time - p.noteAt < 5.f)
        line = p.note;
    else if (p.mode == Mode::Move)
        line = t.tr("cards.pads_move_hint", "Choose its new place");
    else if (p.mode == Mode::Order)
        line = t.tr("cards.pads_order_hint", "Press L + R on each controller, in the order you want (SL + SR on a single Joy-Con)");
    m_chrome.textMarquee(ren, sf, line, panel.x + 34.f, panel.y + 68.f, p.consoleHere ? 760.f : 1090.f,
                         nxui::Color(0.80f, 0.83f, 0.90f, 0.9f * a));

    // The Joy-Con on the console: they are always its own, outside the order.
    if (p.consoleHere) {
        const nxui::Rect r{panel.right() - 32.f - 262.f, panel.y + 18.f, 262.f, 60.f};
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, 0.07f * a}, 18.f);
        const float cy = r.y + r.height * 0.5f;
        if (p.console.left) drawJoyCon(ren, r.x + 24.f, cy, 0.56f, true, p.console.body, a);
        if (p.console.right)
            drawJoyCon(ren, r.x + 46.f, cy, 0.56f, false, p.console.kind == PadKind::Right ? p.console.body : p.console.bodyR, a);
        m_chrome.textMarquee(ren, sf, t.tr("cards.pads_console", "On the console"), r.x + 68.f, r.y + 19.f, 182.f, white.withAlpha(0.85f * a));
        float bx = r.x + 68.f;
        drawBars(ren, bx, r.y + 42.f, p.console.bars, p.console.power, a);
        bx += 50.f;
        if (p.console.kind == PadKind::Pair)
            drawBars(ren, bx, r.y + 42.f, p.console.barsR, p.console.powerR, a);
    }

    // The places. Those on the move go last, over the others.
    auto drawSlot = [&](int i) {
        const auto& s = p.slots[static_cast<std::size_t>(i)];
        const nxui::Rect place = lowered(slotRect(i));
        const bool focused = p.focus == i && p.mode != Mode::Order;
        const bool carried = p.mode == Mode::Move && p.from == i;
        ren.drawRoundedRect(place, {1.f, 1.f, 1.f, (focused ? 0.17f : s.here ? 0.09f : 0.04f) * a}, 24.f);
        if (focused)
            ren.drawRoundedRectOutline(place.expanded(3.f), CardsChrome::accent((0.8f + 0.2f * std::sin(m_time * 5.f)) * a), 27.f, 2.5f);
        else if (carried)
            ren.drawRoundedRectOutline(place, CardsChrome::accent(0.5f * a), 24.f, 2.f);
        m_chrome.textMid(ren, lf, playerMark() + std::to_string(i + 1), place.x + 18.f, place.y + 26.f, white.withAlpha((s.here ? 1.f : 0.4f) * a));
        drawPlayerLights(ren, place.right() - 58.f, place.y + 26.f, i, s.here, a);
        if (s.in < 1.f)
            centred(sf, t.tr("cards.pads_empty", "Empty"), place.x + place.width * 0.5f, place.y + 100.f,
                    white.withAlpha(0.35f * (1.f - s.in) * a));
        if (s.in <= 0.f)
            return;
        const float k = 1.f - (1.f - s.in) * (1.f - s.in);
        const float ease = s.travel * s.travel * (3.f - 2.f * s.travel);
        const float cx = place.x + place.width * 0.5f + s.dx * ease, y0 = place.y + s.dy * ease;
        const float pa = a * k;
        // A ring that opens when it has just arrived.
        const float since = m_time - s.newAt;
        if (since >= 0.f && since < 0.9f) {
            const float o = since / 0.9f;
            ren.drawRoundedRectOutline(place.expanded(2.f + 14.f * o), nxui::Color(0.45f, 1.f, 0.55f, (1.f - o) * a), 26.f + 14.f * o, 3.f);
        }
        const float lift = carried ? -6.f + 3.f * std::sin(m_time * 6.f) : 0.f;
        drawLook(ren, s.look, cx, y0 + 84.f + lift, (0.75f + 0.25f * k) * 0.92f, pa);
        centred(sf, m_chrome.fit(sf, padName(s.look.kind), place.width - 24.f), cx, y0 + 140.f, white.withAlpha(0.92f * pa));
        const bool pair = s.look.kind == PadKind::Pair;
        float x = cx - (pair ? 45.f : 19.f);
        drawBars(ren, x, y0 + 164.f, s.look.bars, s.look.power, pa);
        if (pair)
            drawBars(ren, x + 52.f, y0 + 164.f, s.look.barsR, s.look.powerR, pa);
        // The new order: its number, big, on the ones that already pressed.
        if (p.mode == Mode::Order) {
            const auto it = std::find(p.order.begin(), p.order.end(), i);
            if (it != p.order.end()) {
                ren.drawRoundedRect(place, {0.f, 0.f, 0.f, 0.45f * a}, 24.f);
                ren.drawCircle({cx, place.y + 92.f}, 32.f, CardsChrome::accent(a), 40);
                centred(tf, std::to_string(it - p.order.begin() + 1), cx, place.y + 92.f, onAccent(a));
            }
        }
    };
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < kSlots; ++i)
            if ((p.slots[static_cast<std::size_t>(i)].travel > 0.f) == (pass == 1))
                drawSlot(i);

    // Buttons.
    const bool ordering = p.mode == Mode::Order;
    const std::string labels[kButtons] = {
        ordering ? t.tr("cards.pads_done", "Done") : t.tr("cards.pads_search", "Find controllers"),
        ordering ? t.tr("button.cancel", "Cancel") : t.tr("cards.pads_order", "Sort again"),
        t.tr("cards.pads_remap", "Change buttons"),
        t.tr("cards.pads_nintendo", "Nintendo screen"),
    };
    const int n = p.buttons();
    for (int i = 0; i < n; ++i) {
        const nxui::Rect r = lowered(buttonRect(i, n));
        const bool sel = !ordering && p.focus == kSlots + i;
        const float dim = p.mode == Mode::Move ? 0.4f : 1.f;
        ren.drawRoundedRect(r, {1.f, 1.f, 1.f, (sel ? 0.20f : 0.09f) * dim * a}, 27.f);
        if (sel)
            ren.drawRoundedRectOutline(r.expanded(3.f), CardsChrome::accent((0.8f + 0.2f * std::sin(m_time * 5.f)) * a), 30.f, 2.5f);
        centred(sf, m_chrome.fit(sf, labels[i], r.width - 28.f), r.x + r.width * 0.5f, r.y + r.height * 0.5f, white.withAlpha(dim * a));
    }

    // The window over them: one controller's menu, or the search.
    const bool asking = p.open && (p.mode == Mode::Menu || p.mode == Mode::Search);
    const float q = motion::step(p.askIn, asking) * a;
    if (q > 0.f) {
        ren.drawRoundedRect(panel, {0.f, 0.f, 0.f, 0.50f * q}, 32.f);
        nxui::Rect w = kAsk;
        if (p.askShows == Mode::Menu) // as tall as its rows
            w.height = 92.f + 58.f * static_cast<float>(p.items.size());
        w.y += (1.f - q) * 16.f;
        ren.drawRoundedRect(w, {0.11f, 0.12f, 0.17f, 0.97f * q}, 28.f);
        ren.drawRoundedRectOutline(w, {1.f, 1.f, 1.f, 0.16f * q}, 28.f, 1.5f);
        if (p.askShows == Mode::Search) {
            const nxui::Vec2 c{w.x + w.width * 0.5f, w.y + 74.f};
            for (int i = 0; i < 3; ++i) { // waves going out
                const float o = std::fmod(m_time * 0.55f + static_cast<float>(i) / 3.f, 1.f);
                ren.drawCircle(c, 24.f + 34.f * o, CardsChrome::accent(0.20f * (1.f - o) * q), 48);
            }
            ren.drawCircle(c, 26.f, CardsChrome::accent(q), 40);
            m_chrome.icon(ren, "pad", c.x, c.y, 30.f, onAccent(q));
            centred(lf, t.tr("cards.pads_searching", "Searching..."), c.x, w.y + 150.f, white.withAlpha(q));
            float y = w.y + 180.f;
            for (const auto& s : m_chrome.wrap(sf, t.tr("cards.pads_sync", "Hold the controller's small round sync button "
                                                                            "until its lights move."), w.width - 60.f, 3)) {
                centred(sf, s, c.x, y, white.withAlpha(0.75f * q));
                y += 24.f;
            }
            const float leftover = std::clamp(1.f - (m_time - p.searchAt) / kSearchFor, 0.f, 1.f);
            const nxui::Rect stop{w.x + 130.f, w.bottom() - 62.f, w.width - 260.f, 44.f};
            ren.drawRoundedRect({w.x + 60.f, stop.y - 16.f, w.width - 120.f, 4.f}, {1.f, 1.f, 1.f, 0.14f * q}, 2.f);
            ren.drawRoundedRect({w.x + 60.f, stop.y - 16.f, std::max(4.f, (w.width - 120.f) * leftover), 4.f}, CardsChrome::accent(q), 2.f);
            ren.drawRoundedRect(stop, {1.f, 1.f, 1.f, 0.18f * q}, 22.f);
            ren.drawRoundedRectOutline(stop.expanded(3.f), CardsChrome::accent(q), 25.f, 2.5f);
            centred(sf, t.tr("cards.pads_stop", "Stop"), stop.x + stop.width * 0.5f, stop.y + 22.f, white.withAlpha(q));
        } else if (p.from >= 0) {
            m_chrome.textMid(ren, lf, playerMark() + std::to_string(p.from + 1) + "  ·  " +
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

    std::vector<ui::glyph::ActionHint> hints;
    if (ordering)
        hints = {{ui::glyph::button(nxui::Button::Plus), labels[0]}, {ui::glyph::button(nxui::Button::B), labels[1]}};
    else
        hints = {{ui::glyph::button(nxui::Button::A), t.tr("hint.select", "Select")},
                 {ui::glyph::button(nxui::Button::B), t.tr("hint.back", "Back")}};
    ui::glyph::drawHintBar(ren, m_fontIcons, sf, hints, 1240.f, 696.f, a);
}

} // namespace cards
