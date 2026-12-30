#pragma once
// Geometry of the Cards HOME, PS5-style layout (OmniLaunch-Mod).
// Originally adapted from upstream/homenx @ 0448cd4,
// projects/cards/src/CardsActivity.cpp:51-62 (CardsNX build 185), with
// attribution recorded in integration/provenance/homenx-intake.md.
//
// PS5 layout:
//   - Top bar: page tabs on the left, a compact icon cluster on the right.
//   - Row of small square tiles near the top; the focused one is larger and
//     stays anchored at the left edge while the row scrolls.
//   - The game art fills the screen; title/logo, info and the Play button
//     sit at the lower left with no glass panel over the art.

#include <nxui/core/Types.hpp>

namespace cards::layout {

// ── Top bar ────────────────────────────────────────────────────────────────
inline constexpr float kTopY = 40.f;      // vertical centre of the top bar
inline constexpr float kCircle = 56.f;    // focus/hover circle of a top icon
inline constexpr float kTopIcon = 33.f;   // icon glyph size
inline constexpr float kTabsX = 60.f;     // first page tab
// Top bar icon centres. Order left to right must follow TopButton:
// Menu, Sort, [User pill], Bell, Music, Power, Settings.
// Top bar (OmniLaunch-Mod): status pill, Power, Settings. Menu/Sort/Bell are gone;
// kMenuX still anchors nothing visible.
inline constexpr float kMenuX = 770.f, kSortX = 818.f, kPillRight = 1240.f; // OmniLaunch-Mod: Power/Settings moved next to Play
// Music has no top icon any more (OmniLaunch-Mod): the player lives in the "..." menu.
inline constexpr float kBellX = 1140.f, kMusicX = -1000.f, kPowerX = 1168.f, kGearX = 1228.f;

// ── Tile row ───────────────────────────────────────────────────────────────
inline constexpr float kRowX = 60.f;      // left edge of the focused tile
inline constexpr float kRowTop = 100.f;   // tiles are top-aligned here
inline constexpr float kTileS = 112.f;    // unfocused tile side
inline constexpr float kTileB = 164.f;    // focused tile side
inline constexpr float kTileGap = 16.f;
inline constexpr float kCardPitch = kTileS + kTileGap; // per-card scroll step
inline constexpr float kCardRadius = 18.f;
inline constexpr int kVisibleAhead = 10;  // tiles to keep loaded after the focus

// ── Info area (lower left, replaces the old glass panel) ──────────────────
inline constexpr float kInfoX = 60.f;
inline constexpr float kLogoTop = 366.f;  // top of the logo / big title box
inline constexpr float kLogoMaxW = 520.f;
inline constexpr float kLogoMaxH = 120.f;
inline constexpr float kInfoLineY = 510.f; // centre of the playtime line
inline constexpr float kBtnTop = 542.f;   // the buttons (a little lower since 2.9, clear of the edge)
inline const nxui::Rect kPlay{kInfoX, kBtnTop, 230.f, 60.f};
inline constexpr float kBtnCy = kBtnTop + 30.f;
inline constexpr float kBtnD = 60.f;       // round buttons next to Play
// OmniLaunch-Mod: next to Play, an "Options" pill (the + menu), then
// Settings and Power (moved down from the top bar).
inline const nxui::Rect kOptBtn{kInfoX + 230.f + 14.f, kBtnTop, 176.f, 60.f};
inline constexpr float kGearCx = kInfoX + 230.f + 14.f + 176.f + 14.f + kBtnD * 0.5f;
// 4.9: from there on it is a row of places: Settings and Power, always together,
// and what the owner left there, before or after them.
inline constexpr float kDockPitch = kBtnD + 12.f;
inline constexpr float dockCx(int place) { return kGearCx + kDockPitch * static_cast<float>(place); }
// Touch / focus region of the info area.
inline const nxui::Rect kPanel{40.f, 348.f, 720.f, 290.f};
// "Close", after all of them, while the chosen one is open (2.9). How wide, its words say.
inline constexpr float closeX(int pins) { return dockCx(pins + 2) - kBtnD * 0.5f; }

/// How the row is shown (2.7, Settings > Home): the square icons, the box arts,
/// or a list at the right that goes up and down, as a PSP's.
enum class View { Icons = 0, Covers = 1, List = 2 };
inline View g_view = View::Icons;
inline bool isList() { return g_view == View::List; }
// The same row with box arts: 2 wide, 3 tall.
inline constexpr float kCoverW = 104.f, kCoverB = 142.f, kCoverTop = 98.f;
// The list: its icons, where the chosen one is and what is between two.
inline constexpr float kListX = 772.f, kListS = 62.f, kListB = 100.f, kListCy = 352.f, kListPitch = 82.f, kListText = 24.f;
/// What moving one place takes, and how much bigger the chosen one is.
inline float pitch() { return isList() ? kListPitch : g_view == View::Covers ? kCoverW + kTileGap : kCardPitch; }
inline float extra() { return isList() ? kListB - kListS : g_view == View::Covers ? kCoverB - kCoverW : kTileB - kTileS; }
/// Top of "Now playing": clear of the light around the chosen icon.
inline float nowPlayingTop() {
    return isList() ? kLogoTop - 40.f : g_view == View::Covers ? kCoverTop + kCoverB * 1.5f + 22.f : kRowTop + kTileB + 28.f;
}
/// Where a finger takes the row.
bool onRow(float x, float y);

/// Pure placement of card `index` for a row scrolled to `scroll` (in cards).
/// Returns false when the card is off screen. `chosen` is 1 for the focused
/// card and falls to 0 one card away.
bool cardRect(int index, float scroll, nxui::Rect& out, float& chosen);

// Game library (2.7): three rows that go on to the right; the games are placed
// down each column, then the next one.
inline constexpr int kLibRows = 3;
inline constexpr int kLibColsVisible = 7; // the last one, partly
inline constexpr float kLibTile = 150.f, kLibPitchX = 176.f, kLibPitchY = 184.f;
inline constexpr float kLibX = 72.f, kLibTop = 146.f;
/// The first column on screen that keeps `index` in sight, from `scroll` on.
float libraryTarget(int index, float scroll);

} // namespace cards::layout
