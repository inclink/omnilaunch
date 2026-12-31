#pragma once
// What the menu of Prisma DS asks of libnx.
#include <cstdint>
#include <cstddef>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64; typedef u32 Result;
#define R_SUCCEEDED(x) ((x) == 0)
#define R_FAILED(x) ((x) != 0)
typedef enum {
    HidNpadButton_A             = (1ull << 0),  ///< A button / Right face button
    HidNpadButton_B             = (1ull << 1),  ///< B button / Down face button
    HidNpadButton_X             = (1ull << 2),  ///< X button / Up face button
    HidNpadButton_Y             = (1ull << 3),  ///< Y button / Left face button
    HidNpadButton_StickL        = (1ull << 4),  ///< Left Stick button
    HidNpadButton_StickR        = (1ull << 5),  ///< Right Stick button
    HidNpadButton_L             = (1ull << 6),  ///< L button
    HidNpadButton_R             = (1ull << 7),  ///< R button
    HidNpadButton_ZL            = (1ull << 8),  ///< ZL button
    HidNpadButton_ZR            = (1ull << 9),  ///< ZR button
    HidNpadButton_Plus          = (1ull << 10), ///< Plus button
    HidNpadButton_Minus         = (1ull << 11), ///< Minus button
    HidNpadButton_Left          = (1ull << 12), ///< D-Pad Left button
    HidNpadButton_Up            = (1ull << 13), ///< D-Pad Up button
    HidNpadButton_Right         = (1ull << 14), ///< D-Pad Right button
    HidNpadButton_Down          = (1ull << 15), ///< D-Pad Down button
    HidNpadButton_StickLLeft    = (1ull << 16), ///< Left Stick pseudo-button when moved Left
    HidNpadButton_StickLUp      = (1ull << 17), ///< Left Stick pseudo-button when moved Up
    HidNpadButton_StickLRight   = (1ull << 18), ///< Left Stick pseudo-button when moved Right
    HidNpadButton_StickLDown    = (1ull << 19), ///< Left Stick pseudo-button when moved Down
    HidNpadButton_StickRLeft    = (1ull << 20), ///< Right Stick pseudo-button when moved Left
    HidNpadButton_StickRUp      = (1ull << 21), ///< Right Stick pseudo-button when moved Up
    HidNpadButton_StickRRight   = (1ull << 22), ///< Right Stick pseudo-button when moved Right
    HidNpadButton_StickRDown    = (1ull << 23), ///< Right Stick pseudo-button when moved Left
    HidNpadButton_LeftSL        = (1ull << 24), ///< SL button on Left Joy-Con
    HidNpadButton_LeftSR        = (1ull << 25), ///< SR button on Left Joy-Con
    HidNpadButton_RightSL       = (1ull << 26), ///< SL button on Right Joy-Con
    HidNpadButton_RightSR       = (1ull << 27), ///< SR button on Right Joy-Con
    HidNpadButton_Palma         = (1ull << 28), ///< Top button on Poké Ball Plus (Palma) controller
    HidNpadButton_Verification  = (1ull << 29), ///< Verification
    HidNpadButton_HandheldLeftB = (1ull << 30), ///< B button on Left NES/HVC controller in Handheld mode
    HidNpadButton_LagonCLeft    = (1ull << 31), ///< Left C button in N64 controller
    HidNpadButton_LagonCUp      = (1ull << 32), ///< Up C button in N64 controller
    HidNpadButton_LagonCRight   = (1ull << 33), ///< Right C button in N64 controller
    HidNpadButton_LagonCDown    = (1ull << 34), ///< Down C button in N64 controller

    HidNpadButton_AnyLeft  = HidNpadButton_Left   | HidNpadButton_StickLLeft  | HidNpadButton_StickRLeft,  ///< Bitmask containing all buttons that are considered Left (D-Pad, Sticks)
    HidNpadButton_AnyUp    = HidNpadButton_Up     | HidNpadButton_StickLUp    | HidNpadButton_StickRUp,    ///< Bitmask containing all buttons that are considered Up (D-Pad, Sticks)
    HidNpadButton_AnyRight = HidNpadButton_Right  | HidNpadButton_StickLRight | HidNpadButton_StickRRight, ///< Bitmask containing all buttons that are considered Right (D-Pad, Sticks)
    HidNpadButton_AnyDown  = HidNpadButton_Down   | HidNpadButton_StickLDown  | HidNpadButton_StickRDown,  ///< Bitmask containing all buttons that are considered Down (D-Pad, Sticks)
    HidNpadButton_AnySL    = HidNpadButton_LeftSL | HidNpadButton_RightSL,                                 ///< Bitmask containing SL buttons on both Joy-Cons (Left/Right)
    HidNpadButton_AnySR    = HidNpadButton_LeftSR | HidNpadButton_RightSR,                                 ///< Bitmask containing SR buttons on both Joy-Cons (Left/Right)
} HidNpadButton;
struct PadState { u64 held = 0; };
inline u64 padGetButtons(const PadState* p) { return p->held; }
struct HidTouchState { u32 x, y; }; struct HidTouchScreenState { s32 count; HidTouchState touches[4]; };
size_t hidGetTouchScreenStates(HidTouchScreenState* s, size_t n);
struct HidAnalogStickState { s32 x, y; };
struct SwkbdConfig {}; inline Result swkbdCreate(SwkbdConfig*, s32) { return 1; } inline void swkbdClose(SwkbdConfig*) {} inline void swkbdConfigMakePresetPassword(SwkbdConfig*) {} inline void swkbdConfigMakePresetDefault(SwkbdConfig*) {}
inline void swkbdConfigSetHeaderText(SwkbdConfig*, const char*) {} inline void swkbdConfigSetInitialText(SwkbdConfig*, const char*) {} inline Result swkbdShow(SwkbdConfig*, char*, size_t) { return 1; }
