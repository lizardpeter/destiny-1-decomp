// The engine's input globals at 01ad40d0 (0xd30 bytes): two buffers of pad states and the keyboard
// and mouse device. Initialised by 000acef0, updated each frame by 000acf80, cleared by 000ad160.
// On the PS4 nothing writes the keyboard and mouse state; only the reset clears it, and
// input_abstraction_update (00926910) and debug-camera code read it. All names here are made up
// (records/names.tsv); fields not understood yet are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// One key or mouse button. down_frames is 1 on the frame it went down (008e1db0 tests == 1 to toggle).
struct InputKeyState {
    uint16_t held_time;
    uint8_t down_frames;
    uint8_t unknown_3;
};
static_assert(sizeof(InputKeyState) == 4);

struct InputMouseState {
    int32_t dx;  // input_abstraction_update: look yaw from dx * -pi/1000
    int32_t dy;
    uint8_t unknown_8[4];
};
static_assert(sizeof(InputMouseState) == 0xc);

// Bungie's key codes (input_abstraction_update and the debug camera): 0 Esc, 1-12 F1-F12, 17-26 the
// digits, 31 Q, 32 W, 33 E, 34 R, 45 A, 46 S, 47 D, 57 left shift, 68 right shift, 69 left ctrl,
// 70 left win, 71 left alt, 72 space, 73 right alt, 74 right win, 76 right ctrl, 77-80 arrows.
// Codes 0x69-0x6c mean either of a modifier pair (shift, ctrl, win, alt).
constexpr int kInputKeyCount = 0x68;
constexpr int kInputKeyEitherShift = 0x69, kInputKeyEitherCtrl = 0x6a, kInputKeyEitherWin = 0x6b,
              kInputKeyEitherAlt = 0x6c;
constexpr int kInputMouseButtonCount = 4;

struct InputGlobals {
    uint8_t initialized;    // +0x000: set by 000acef0
    uint8_t blocked;        // +0x001: keyboard and mouse read as nothing while set (cleared each frame by 000acf80)
    uint8_t unknown_002;    // +0x002: or'd with blocked into the pad update (000ae260)
    uint8_t mouse_present;  // +0x003
    uint8_t unknown_004[0x790 - 0x004];  // frame time, the two pad-state buffers, buffer index, locks
    InputMouseState mouse;                                   // +0x790 (01ad4860)
    uint8_t mouse_button_down_frames[kInputMouseButtonCount];  // +0x79c
    uint16_t mouse_button_held_time[kInputMouseButtonCount];   // +0x7a0
    InputKeyState keys[kInputKeyCount];                      // +0x7a8 (01ad4878)
    uint8_t unknown_948[0xd30 - 0x948];
};
static_assert(offsetof(InputGlobals, blocked) == 0x1);
static_assert(offsetof(InputGlobals, mouse_present) == 0x3);
static_assert(offsetof(InputGlobals, mouse) == 0x790);
static_assert(offsetof(InputGlobals, mouse_button_down_frames) == 0x79c);
static_assert(offsetof(InputGlobals, mouse_button_held_time) == 0x7a0);
static_assert(offsetof(InputGlobals, keys) == 0x7a8);
static_assert(sizeof(InputGlobals) == 0xd30);

constexpr uint64_t kInputGlobalsVa = 0x01ad40d0;
inline InputGlobals& input_globals() { return image_global<InputGlobals>(kInputGlobalsVa); }

// The mouse state handed out while input is blocked (never written; reads as no movement).
constexpr uint64_t kInputBlockedMouseVa = 0x01ad4ec0;
inline InputMouseState& input_blocked_mouse() { return image_global<InputMouseState>(kInputBlockedMouseVa); }

}  // namespace d1::engine
