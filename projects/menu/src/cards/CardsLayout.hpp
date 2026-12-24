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
inline constexpr float kLogoTop = 318.f;  // top of the logo / big title box
inline constexpr float kLogoMaxW = 520.f;
inline constexpr float kLogoMaxH = 120.f;
inline constexpr float kInfoLineY = 462.f; // centre of the playtime line
inline constexpr float kBtnTop = 494.f;   // the buttons (back up here in 2.2, as before 1.8)
inline const nxui::Rect kPlay{kInfoX, kBtnTop, 230.f, 60.f};
inline constexpr float kBtnCy = kBtnTop + 30.f;
inline constexpr float kDotsCx = kInfoX + 230.f + 44.f;
inline constexpr float kPanelBtnCx = kDotsCx + 66.f;
inline constexpr float kPinPitch = 66.f; // OmniLaunch-Mod: up to 3 shortcuts in a row
inline constexpr float kBtnD = 60.f;       // round buttons next to Play
// OmniLaunch-Mod: next to Play, an "Options" pill (the + menu), then
// Settings and Power (moved down from the top bar).
inline const nxui::Rect kOptBtn{kInfoX + 230.f + 14.f, kBtnTop, 176.f, 60.f};
inline constexpr float kGearCx = kInfoX + 230.f + 14.f + 176.f + 14.f + kBtnD * 0.5f;
inline constexpr float kPowerCx = kGearCx + kBtnD + 12.f;
// Touch / focus region of the info area.
inline const nxui::Rect kPanel{40.f, 300.f, 720.f, 290.f};

/// Pure placement of card `index` for a row scrolled to `scroll` (in cards).
/// Returns false when the card is off screen. `chosen` is 1 for the focused
/// card and falls to 0 one card away.
bool cardRect(int index, float scroll, nxui::Rect& out, float& chosen);

// Game library grid (OmniLaunch-Mod).
inline constexpr int kLibCols = 6;
inline constexpr int kLibRowsVisible = 3;
inline constexpr float kLibTile = 150.f, kLibGap = 26.f, kLibPitchY = 186.f;
inline constexpr float kLibX = (1280.f - (kLibCols * kLibTile + (kLibCols - 1) * kLibGap)) * 0.5f;
inline constexpr float kLibTop = 168.f;

} // namespace cards::layout
