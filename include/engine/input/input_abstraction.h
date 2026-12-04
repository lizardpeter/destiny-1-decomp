// The input abstraction (c_input_abstraction_game_system, RTTI): per-player abstract buttons, sticks and axes,
// built each frame by input_abstraction_update (00926910) from the pad or the keyboard and mouse. Settings
// per player at 0273ed48 (stride 0xa8), state per player at 0273efe0 (stride 0x300). Field names are made up
// (records/names.tsv); fields not understood yet are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// One abstract button. Slots 0-16 are the pad's buttons (0 L2, 1 R2, 2-5 d-pad up/down/left/right,
// 6 Options, 7 touch pad, 8 L3, 9 R3, 10 Cross, 11 Circle, 12 Square, 13 Triangle, 14 L1, 15 R1,
// 16 touch pad); 17-20 come only from bindings (the player's remap table) or the keyboard.
struct InputAbstractButton {
    uint16_t held_time;
    uint8_t down_frames;
    uint8_t down_frames_before;  // down_frames of the update before
    uint8_t flags;               // bit 0 cleared on release
    uint8_t unknown_05[3];
    float analog;                // 0-1
    int32_t unknown_0c;          // compared with unknown_10 (0x25 = none) when deciding whether input is idle
    int32_t unknown_10;
};
static_assert(sizeof(InputAbstractButton) == 0x14);
static_assert(offsetof(InputAbstractButton, analog) == 0x8);

constexpr int kInputAbstractButtons = 21, kInputPadButtons = 17;
constexpr int32_t kInputNoBinding = 0x25;

// A touch-pad point, copied from the pad state (+0x50 and +0x80).
struct InputTouchPoint {
    float position[4];      // +0x00 (x, y used)
    float position_b[4];    // +0x10 (x compared with position x for swipes)
    uint8_t unknown_20;
    uint8_t active;         // +0x21
    uint8_t consumed;       // +0x22: set when a swipe binding fires
    uint8_t unknown_23[0xd];
};
static_assert(sizeof(InputTouchPoint) == 0x30);

struct InputAbstractionPlayer {
    InputAbstractButton buttons[kInputAbstractButtons];  // +0x000
    uint8_t settings_copy[0x90];                         // +0x1a4: the player's settings, copied each update
    uint8_t unknown_234[0xc];
    InputTouchPoint touch[2];                            // +0x240
    uint8_t look_per_frame;     // +0x2a0: 1 when the keyboard and mouse set the axes (per-frame look deltas)
    uint8_t unknown_2a1;
    int16_t sticks[2][2];       // +0x2a2: left x, y; right x, y (after dead zones)
    uint8_t unknown_2aa[2];
    float stick_angle[2];       // +0x2ac: atan2(y, x) of each stick
    float motion[3];            // +0x2b4: smoothed from the pad's +0xb0, +0xb4, +0xb8
    float axes[8];              // +0x2c0: move and look; 0x2c8 and 0x2d0 are the mouse's look yaw and pitch
    // +0x2e0: the look acceleration ramp per stick (player_control_update_player): how long each axis has
    // been held past the curve's threshold, and the direction it was held in (cleared by the keyboard section)
    float ramp_time[2][2];
    float ramp_sign[2][2];
};
static_assert(offsetof(InputAbstractionPlayer, ramp_time) == 0x2e0);
static_assert(offsetof(InputAbstractionPlayer, ramp_sign) == 0x2f0);
static_assert(offsetof(InputAbstractionPlayer, settings_copy) == 0x1a4);
static_assert(offsetof(InputAbstractionPlayer, touch) == 0x240);
static_assert(offsetof(InputAbstractionPlayer, look_per_frame) == 0x2a0);
static_assert(offsetof(InputAbstractionPlayer, sticks) == 0x2a2);
static_assert(offsetof(InputAbstractionPlayer, stick_angle) == 0x2ac);
static_assert(offsetof(InputAbstractionPlayer, motion) == 0x2b4);
static_assert(offsetof(InputAbstractionPlayer, axes) == 0x2c0);
static_assert(sizeof(InputAbstractionPlayer) == 0x300);

// The leading part of each player's settings (stride kInputPlayerSettingsStride).
struct InputPlayerSettings {
    uint8_t unknown_00[0x90];  // copied to the player's settings_copy each update
    int16_t stick_layout;      // +0x90: 0-3, which stick moves and which looks, and their signs
    uint8_t unknown_92;
    uint8_t negate_look_vertical;    // +0x93: negates axes 4-7
    uint8_t negate_look_horizontal;  // +0x94: negates axes 2 and 3 (also when 000014d0 says so)
    uint8_t negate_axes_6_7;         // +0x95
};
static_assert(offsetof(InputPlayerSettings, stick_layout) == 0x90);
static_assert(offsetof(InputPlayerSettings, negate_axes_6_7) == 0x95);

constexpr int kInputPlayers = 4;
constexpr uint64_t kInputPlayerSettingsVa = 0x0273ed48, kInputPlayerSettingsStride = 0xa8;
constexpr uint64_t kInputAbstractionPlayersVa = 0x0273efe0;
constexpr uint64_t kInputAbstractionActiveVa = 0x0273fbe4;       // u8 per player: had input last update
constexpr uint64_t kInputCustomDeadZonesVa = 0x0273fbe9;         // u8: per-player stick settings (005287f0) apply
constexpr uint64_t kInputStickDeadZonesVa = 0x0166b8dc;          // s16 per stick: 7849 left, 8689 right
constexpr uint64_t kInputTouchRegionKindVa = 0x019b3300;         // int*: binding kind of touch-pad regions
constexpr uint64_t kInputSwipeKindVa = 0x019b3308;               // int*: binding kind of swipes

inline InputPlayerSettings& input_player_settings(int p) {
    return image_global<InputPlayerSettings>(kInputPlayerSettingsVa + uint64_t(p) * kInputPlayerSettingsStride);
}
inline InputAbstractionPlayer& input_abstraction_player(int p) {
    return image_global<InputAbstractionPlayer>(kInputAbstractionPlayersVa + uint64_t(p) * sizeof(InputAbstractionPlayer));
}

}  // namespace d1::engine
