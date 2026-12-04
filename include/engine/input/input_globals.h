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
// 000ad160 clears the mouse, the mouse buttons and the keys: 01ad4860 up to 01ad4a18.
constexpr int kInputKeyCount = 0x68;
constexpr int kInputKeyEitherShift = 0x69, kInputKeyEitherCtrl = 0x6a, kInputKeyEitherWin = 0x6b,
              kInputKeyEitherAlt = 0x6c;
constexpr int kInputMouseButtonCount = 4;

// One of the two pad-state buffers (the current one is InputGlobals::buffer_index).
struct InputPadBuffer {
    uint8_t unknown_000[0x10];
    uint8_t pads[4][0xc0];        // +0x010: the engine's pad states (000ad490), filled by 000ae1e0
    uint8_t unknown_310[0x40];    // +0x310: passed to 000ae260 with the pads
    uint8_t unknown_350[0x30];    // +0x350: passed to 000ae390
    uint64_t last_tsc;            // +0x380: TSC at the last update (0 before the first)
    uint8_t unknown_388[0x10];
    uint64_t tsc_delta;           // +0x398: TSC ticks since the update before
    uint64_t ms_remainder;        // +0x3a0: sub-millisecond remainder carried between updates (TSC ticks x 1000)
    uint8_t unknown_3a8[8];
};
static_assert(offsetof(InputPadBuffer, pads) == 0x10);
static_assert(offsetof(InputPadBuffer, last_tsc) == 0x380);
static_assert(offsetof(InputPadBuffer, tsc_delta) == 0x398);
static_assert(offsetof(InputPadBuffer, ms_remainder) == 0x3a0);
static_assert(sizeof(InputPadBuffer) == 0x3b0);

struct InputGlobals {
    uint8_t initialized;    // +0x000: set by 000acef0
    uint8_t blocked;        // +0x001: keyboard and mouse read as nothing while set (cleared each frame by 000acf80)
    uint8_t unknown_002;    // +0x002: or'd with blocked into the pad update (000ae260)
    uint8_t mouse_present;  // +0x003
    uint32_t time_ms;       // +0x004: the engine's millisecond clock (000697a0) at the last update
    uint8_t unknown_008[8];
    InputPadBuffer buffers[2];  // +0x010
    int32_t buffer_index;       // +0x770
    uint32_t update_owner;      // +0x774: thread id while 000acf80 runs (taken without waiting)
    uint8_t unknown_778[8];
    uint32_t reset_owner;       // +0x780: thread id while 000ad160 runs (taken without waiting)
    uint8_t unknown_784[0xc];
    InputMouseState mouse;                                   // +0x790 (01ad4860)
    uint8_t mouse_button_down_frames[kInputMouseButtonCount];  // +0x79c
    uint16_t mouse_button_held_time[kInputMouseButtonCount];   // +0x7a0
    InputKeyState keys[kInputKeyCount];                      // +0x7a8 (01ad4878)
    uint8_t unknown_948[0xd30 - 0x948];
};
static_assert(offsetof(InputGlobals, blocked) == 0x1);
static_assert(offsetof(InputGlobals, time_ms) == 0x4);
static_assert(offsetof(InputGlobals, buffers) == 0x10);
static_assert(offsetof(InputGlobals, buffer_index) == 0x770);
static_assert(offsetof(InputGlobals, update_owner) == 0x774);
static_assert(offsetof(InputGlobals, reset_owner) == 0x780);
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
