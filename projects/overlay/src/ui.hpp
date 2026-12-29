// Prisma overlay (Ronda 80): what it shows above the games.
//
// The volume island and the power menu, drawn with the same look as the
// menu (CardsHomeNotices::drawToast and CardsHomePower::drawPower). Plain
// state and drawing, no libnx: tools/overlay_test draws these on the PC.
#pragma once
#include "draw.hpp"
#include "switchu/notice_blob.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace ovl {

struct Texts {
    std::string powerTitle, sleep, reboot, off, sleepAbout, rebootAbout, offAbout;
    std::string gamesClose, cancel, select, back;
    // Ronda 81, parte 2: the menu of holding HOME (the menu's own words).
    std::string brightness, volume, autoBrightness, pads, wired, change, player;
    // Ronda 81, parte 3: the tiles (only how they look for now).
    std::string tileAirplane, tileSleep, tileSleepAgain, tileBoost, tileReceive, tileMusic, tileQuiet, tilePads, tileSettings;
    std::string turnOn, turnOff, openIt;
    // Ronda 82: the levels of Boost and its own page.
    std::string boostLevel[5], boostNext, boostAdjust, boostTurnOn, boostTurnOff, boostIsOff, boostNormal, boostAuto;
    std::string boostBattery, boostCharger, boostDocked, boostAbout;
    // Ronda 83: the notices above a game.
    std::string noNetwork, cable;
    std::string driveIn, driveHow, eject, ejecting, ejected, ejectBusy, ejectCopying, ejectFailed; // the external storage (4.6)
    std::string noticeBattery, noticeShot, noticeVideo, noticeArrived, noticeLeft, noticeDownload, padNames[9]; // by PadKind
    std::string days[7], months[12];
    bool spanish = true;
    // "¿Apagar?" / "Turn off?"
    std::string ask(const std::string& what) const { return (spanish ? "\u00BF" : "") + what + "?"; }
};
Texts textsFor(bool spanish);

struct Assets {
    Font font;
    Image speaker, power, moon, restart, powerTile;
    Image sun, bolt, pad; // the menu of holding HOME
    // Its tiles (Ronda 81, parte 3).
    Image airplane, gauge, download, music, bellOff, gear, moonTile, padTile;
    // The controllers as Mandos draws them (tools/make_pad_art.py): the body,
    // tinted with the real colour, and the rest over it. By PadArt.
    Image padBody[7], padTop[7];
    Image wifi[4], wifiOff; // by bars
    Image drive;
    Color accent{0.36f, 0.68f, 1.f, 1.f};
    Texts text = textsFor(true);
};

// A part of the screen that needs drawing this frame (whole pixels).
struct Region {
    int x = 0, y = 0, w = 0, h = 0;
};

// ── Volume ─────────────────────────────────────────────────────────────────
class VolumeIsland {
public:
    // Seconds on screen after the last change.
    static constexpr float kHold = 1.6f;
    void changed(float now, int level, int max);
    bool visible(float now) const;
    Region region() const;
    void draw(Canvas& c, const Assets& a, float now) const;
    void hide() { m_at = -100.f; m_until = -100.f; }

private:
    float m_at = -100.f, m_until = -100.f;
    float m_from = 0.f, m_changedAt = -100.f; // the bar slides to the new level
    int m_level = 0, m_max = 15;
};

enum class PadKind { Pro, Pair, Left, Right, Nes, Snes, N64, Genesis, Other };

// ── Notices (Ronda 83) ─────────────────────────────────────────────────────
// The same island, with a drawing and one line: a low battery, a screenshot, a
// controller that came or went. One at a time; the rest wait.
struct Notice {
    enum class Icon { Battery, Pad, Picture, Download, Drive } icon = Icon::Pad;
    std::string text;
    int percent = 0;                 // Battery
    PadKind pad = PadKind::Pro;      // Pad
    Color body, bodyR;
    Image picture;                   // the screenshot, small
};
class NoticeIsland {
public:
    static constexpr float kHold = 2.6f;
    // A capture goes before the rest and does not wait: it takes the place of
    // the one shown (version 2.5).
    void push(Notice n);
    bool waiting() const { return !m_next.empty(); }
    // Shows the next one if there is one and `free` (nothing else in its place).
    void step(float now, const Assets& a, bool free);
    bool visible(float now) const;
    Region region() const;
    void draw(Canvas& c, const Assets& a, float now) const;
    // The volume or a menu takes its place: this one is over.
    void hide() { m_at = -100.f; }
    void drop() { hide(); m_next.clear(); }
    // 4.1: all of them from the island at the top, as the volume, and not from
    // beside the HOME and capture buttons (Ajustes › Notificaciones).
    void fromTop(bool on) { m_top = on; }

private:
    void show(Notice n, const Assets& a, float widest);
    std::vector<Notice> m_next;
    Notice m_now;
    float m_popAt = -100.f; // another capture took the place of this one
    void drawTop(Canvas& c, const Assets& a, float now) const;
    void drawContent(Canvas& c, const Assets& a, float now, float left, float cy, float alpha) const;
    float m_at = -100.f, m_width = 0.f, m_height = 0.f;
    bool m_top = false;
};
// The controller's drawing, in its colour (also in the HOME panel).
void drawPadArt(Canvas& c, const Assets& as, PadKind kind, Color body, Color bodyR, float cx, float cy, float alpha,
                float scale = 1.f);

// ── Power menu ─────────────────────────────────────────────────────────────
enum class PowerAction { None, Sleep, Reboot, Off, Close };

struct PadInput {
    bool left = false, right = false, up = false, down = false, a = false, b = false, x = false;
    bool touchDown = false; // a finger touched the screen this frame
    bool touching = false;  // a finger is on the screen (tx, ty: where, every frame)
    float tx = 0.f, ty = 0.f;
};

// Ronda 81: it comes out of the island. A small pill drops from the top,
// opens wide, then grows down into the card; closing runs the same way back.
class PowerMenu {
public:
    // Seconds to open and to close all the way.
    static constexpr float kGrow = 0.40f, kShrink = 0.30f; // were 0.55 and 0.42 ("lenta")
    void open(float now);
    void close(float now);
    bool isOpen() const { return m_open; }
    bool visible(float now) const;
    // How much of the screen behind is darkened (0 to 1).
    float dim(float now) const;
    // Coming in or going out.
    bool animating(float now) const { const float p = progress(now); return m_open ? p < 1.f : p > 0.f; }
    std::vector<Region> regions(float now) const;
    void draw(Canvas& c, const Assets& a, float now) const;
    PowerAction input(const PadInput& in, float now);

    // 0 = the island is gone, 1 = the card is fully open.
    float progress(float now) const;

private:
    // The card's shape at this moment, and how much of its content shows.
    struct Shape {
        Rect box;
        float radius = 0.f, grown = 0.f, content = 0.f;
    };
    Shape shape(float now) const;
    static Rect card();
    static Rect tile(int i);
    static Rect button(int i);

    bool m_open = false;
    float m_p0 = 0.f, m_t0 = -100.f; // progress at the last open or close, and when
    float m_dim0 = 0.f;              // the darkening when it started to close
    int m_sel = 0;
    // Restart and turn off ask first, as in the menu: -1 = not asking.
    int m_ask = -1, m_askSel = 0;
    float m_askAt = -100.f, m_selAt = -100.f;
};

// ── The menu of holding HOME (Ronda 81, parte 2) ──────────────────────────
// What it shows, read by main.cpp (here no libnx).

enum PadArt { ArtPro, ArtLeft, ArtRight, ArtNes, ArtSnes, ArtN64, ArtGenesis };
constexpr const char* kPadArt[7] = {"pro", "joy_left", "joy_right", "nes", "snes", "n64", "genesis"};
constexpr float kPadArtH = 42.f; // how tall they are drawn
// The size they are loaded at (their longer side): 240x176, the Joy-Con 84x176.
constexpr int padArtSize(int art) { return art == ArtLeft || art == ArtRight ? 42 : 57; }


struct PadInfo {
    int slot = 0;            // 0-7 = J1-J8, 8 = the Joy-Con on the console
    PadKind kind = PadKind::Other;
    int bars = 0;            // 0-4, as the menu's Mandos
    bool charging = false, wired = false;
    Color body{0.36f, 0.38f, 0.44f, 1.f}, bodyR{0.36f, 0.38f, 0.44f, 1.f}; // bodyR: the right one of a pair
};

// The network, for the header (4.1): how it is connected, its bars (0 to 3), its
// name and the band. `ghz` is empty while it is not known.
struct NetInfo {
    enum class Kind { Unknown, None, Wifi, Cable } kind = Kind::Unknown;
    int bars = 0;
    std::string name, ghz;
    bool operator==(const NetInfo&) const = default;
};
// "2.4 GHz" or "5 GHz" for the channel of an access point; empty: not a channel.
std::string bandOf(int channel);

// The external storage: there, and how taking it out goes (4.6).
enum class Drive { None, Here, Ejecting, Ejected, Busy, Copying, Failed };

struct HomeStatus {
    Drive drive = Drive::None;
    NetInfo net;
    int hour = 0, minute = 0, weekday = 0, day = 1, month = 0; // weekday 0 = Sunday, month 0 = January
    bool use12Hour = false, timeKnown = false;
    int battery = -1;        // percent, -1 = not known
    bool charging = false;
    bool brightnessKnown = false, autoBrightness = false;
    float brightness = 0.5f; // 0-1
    bool volumeKnown = false;
    int volume = 0, volumeMax = 15;
    std::vector<PadInfo> pads;
};

// Tile: a tile was pressed. Boost: its level or its speeds changed (boost()).
enum class HomeAction { None, Close, Brightness, AutoBrightness, Volume, Tile, Boost };

// The tiles under the sliders, four to a row. A on a switch turns it over in
// the panel and main.cpp does it, then puts back what is really true
// (setTileOn). The first row is the same everywhere; the second one is about
// Prisma's HOME, so it is not there over a game (homeTiles, version 1.1).
enum class HomeTile { Airplane, Boost, Quiet, Sleep, Receive, Music, Pads, Settings, Eject };
constexpr int kHomeTiles = 9;
constexpr int kTilesAcross = 4;
constexpr bool homeTileSwitch(HomeTile t) {
    return t == HomeTile::Airplane || t == HomeTile::Quiet || t == HomeTile::Receive;
}
// Eject is last and has a row for itself, only with an external storage in (4.6).
const std::vector<HomeTile>& homeTiles(bool inGame, bool drive = false);

// ── Boost (Ronda 82) ───────────────────────────────────────────────────────
// Three levels, or speeds chosen by hand with two sliders. All of them are
// speeds of the console's own table. On battery the graphics stop at 614 MHz
// (460 on the first model), as sys-clk does, so the battery is not strained.
constexpr int kCpuSteps = 8, kGpuSteps = 7, kMemSteps = 2;
constexpr std::uint32_t kCpuHz[kCpuSteps] = {1020000000u, 1122000000u, 1224000000u, 1326000000u,
                                             1428000000u, 1581000000u, 1683000000u, 1785000000u};
constexpr std::uint32_t kGpuHz[kGpuSteps] = {307200000u, 384000000u, 460800000u, 537600000u,
                                             614400000u, 691200000u, 768000000u};
constexpr std::uint32_t kMemHz[kMemSteps] = {1331200000u, 1600000000u};
constexpr int kGpu460 = 2, kGpu614 = 4, kGpu768 = 6;
struct BoostState {
    int level = 0;                    // 0 off, 1 to 3, 4 = by hand
    int cpu = 0, gpu = 0, mem = 0;    // steps chosen by hand (level 4)
    int gpuMax = kGpu460;             // the highest step allowed now
    bool docked = false, charging = false;
    bool on() const { return level > 0; }
    bool operator==(const BoostState&) const = default;
};
// The steps a state asks for now, inside its limit.
int boostCpuStep(const BoostState& b);
int boostGpuStep(const BoostState& b);
int boostMemStep(const BoostState& b);
// The highest graphics step: docked and with a good charger, all of them.
constexpr int boostGpuLimit(bool docked, bool charging, bool newerModel) {
    return docked || charging ? kGpu768 : newerModel ? kGpu614 : kGpu460;
}

// Ronda 81, parte 3: a panel the height of the screen that slides in from
// the right, where Nintendo's quick settings were. It is drawn once into a
// picture of its own and only moved while it slides; afterwards only the
// part that changes is drawn again (takeDirty).
class HomeMenu {
public:
    static constexpr float kIn = 0.26f, kOut = 0.26f;
    static constexpr int kWidth = 420;
    // inGame: a game or a program is in front, not Prisma's HOME.
    void open(float now, const HomeStatus& st, bool inGame = false);
    void close(float now);
    bool isOpen() const { return m_open; }
    bool inGame() const { return m_inGame; }
    bool visible(float now) const;
    float dim(float now) const;
    float progress(float now) const;
    // Sliding in or out.
    bool animating(float now) const;
    // Suspender was pressed once (4.2): everything else goes dark, and only a
    // second time sleeps. It forgets by itself after kSleepWait seconds.
    static constexpr float kSleepWait = 4.f, kSleepDim = 0.20f;
    bool asksSleep() const { return m_sleepAsk; }
    bool dimming(float now) const { return now - m_sleepAt < kSleepDim + 0.1f; }
    // Its left edge on the screen now (1280 = not on screen).
    int panelX(float now) const;
    // The panel at its place, open (the picture that slides).
    void draw(Canvas& c, const Assets& a) const;
    // The parts of that picture to draw again: true = all of it.
    bool takeDirty(std::vector<Rect>& parts) const;
    void update(const HomeStatus& st, float now);
    HomeAction input(const PadInput& in, float now);
    float brightness() const { return m_st.brightness; }
    int volume() const { return m_st.volume; }
    const HomeStatus& status() const { return m_st; }
    // The tile of the last HomeAction::Tile, and whether a switch is on.
    HomeTile lastTile() const { return m_lastTile; }
    bool tileOn(HomeTile t) const { return m_tileOn[static_cast<int>(t)]; }
    // What the console says (Ronda 81, parte 4): drawn again if it differs.
    void setTileOn(HomeTile t, bool on);
    int selected() const { return m_sel; }
    // The tile that has the focus (only when selected() is one).
    HomeTile selectedTile() const { return tiles()[static_cast<std::size_t>(m_sel - kTile0)]; }
    const BoostState& boost() const { return m_boost; }
    void setBoost(const BoostState& b);
    bool boostPage() const { return m_boostPage; }
    // Everything drawn again (the accent or the language changed).
    void redraw() { m_allDirty = true; }

    // The focus: the two sliders, then the tiles.
    enum Row { kBright = 0, kVolume = 1, kTile0 = 2 };
    static Rect panel();

private:
    float rowY() const;    // the sliders, under the tiles
    Rect row(int i) const;
    Rect bar(int i) const;
    const std::vector<HomeTile>& tiles() const { return homeTiles(m_inGame, hasDrive()); }
    bool hasDrive() const { return m_st.drive != Drive::None; }
    int gridCount() const { return tileCount() - (hasDrive() ? 1 : 0); } // the ones four to a row
    int tileCount() const { return static_cast<int>(tiles().size()); }
    float padsY() const;   // at the bottom: more rows of them, higher up
    int padRows() const;   // how many rows of controllers fit
    Rect padCard(int i) const;
    void drawPads(Canvas& c, const Assets& a) const;
    void drawNetwork(Canvas& c, const Assets& a) const;
    std::string dateText(const Texts& t) const;
    float dateWidth(const Assets& a) const;
    Rect tile(int i) const;
    Rect focusRect(int sel) const;
    static Rect header();
    static Rect hints();
    Rect padsArea() const;
    float shownPart(float now) const; // 0 to 1, how far in it is
    void dirtyTile(HomeTile t) const;
    // Boost's own page (X on its tile, or holding it with a finger).
    static Rect boostRow(int i);
    static Rect boostBar(int i);
    static Rect boostButton();
    void openBoost(bool on);
    int boostStep(int i) const;  // 0 CPU, 1 GPU, 2 RAM
    int boostTop(int i) const;   // the highest step allowed now
    bool boostFixed(int i) const { return i > 0 && m_boost.docked; } // the dock's own
    void setBoostStep(int i, int step);
    HomeAction switchBoost();
    HomeAction boostInput(const PadInput& in);
    void drawBoost(Canvas& c, const Assets& a) const;
    void drawHints(Canvas& c, const Assets& a) const;
    void setFromTouch(int i, float x);
    HomeAction pressTile(int i, float now);
    void askSleep(bool on, float now);
    void select(int i);
    void dirty(const Rect& r) const { m_dirty.push_back(r); }

    bool m_open = false, m_inGame = false;
    float m_p0 = 0.f, m_t0 = -100.f;
    float m_from = 0.f; // how far in it was when it started to close
    BoostState m_boost;
    bool m_boostPage = false;
    int m_boostSel = 0, m_boostDrag = -1;
    int m_boostLast = 2; // what "Activar Boost" goes back to
    float m_boostTouchAt = -1.f; // a finger down on the Boost tile
    int m_sel = kBright;
    int m_dragging = -1;
    int m_col = 0; // the tiles' column to go back to from above or below
    HomeTile m_lastTile = HomeTile::Airplane;
    bool m_tileOn[kHomeTiles] = {};
    bool m_sleepAsk = false;
    float m_sleepAt = -100.f; // when that changed
    float m_brightAt = -100.f, m_volumeAt = -100.f;
    HomeStatus m_st;
    mutable bool m_allDirty = true;
    mutable std::vector<Rect> m_dirty;
};

// What the layer's (single, linear) picture holds from the frame before:
// only what changed is drawn again (a whole 1280x720 every frame is slow).
struct FrameState {
    float dim = 0.f;            // the darkening all over the picture
    std::vector<Region> drawn;  // the parts drawn last frame
    // Ronda 81, parte 3: every part of the picture written this frame (main.cpp
    // puts only those in the layer's block order).
    std::vector<Region> dirty;
    // The HOME panel's own picture, and where its left edge was last frame.
    Canvas* panel = nullptr;
    bool panelTried = false;
    int panelX = 1280;
    // Ronda 82: that picture already in the layer's 16 bits, so sliding it is
    // only copying rows. Empty if there was no memory for it.
    std::vector<std::uint16_t> panel16;
    void cleared() { dim = 0.f; drawn.clear(); panelX = 1280; }
    FrameState() = default;
    FrameState(const FrameState&) = delete;
    FrameState& operator=(const FrameState&) = delete;
    ~FrameState() { delete panel; }
};

// One frame of the layer: the darkened screen (or nothing) and every part
// that shows. Returns whether anything is on screen.
// Parts bigger than the canvas are drawn in strips.
bool renderFrame(std::uint16_t* fb, int stride, Canvas& canvas, const Assets& assets, const VolumeIsland& volume,
                 const PowerMenu& power, const HomeMenu& home, float now, FrameState& state,
                 const NoticeIsland* notice = nullptr);

namespace ease {
float outCubic(float t);
float inCubic(float t);
} // namespace ease

} // namespace ovl
