// control_program_run (00744990): one frame of the local player's control. The controls are data: a control
// program (a tag, per player slot at 026c6ee0) reads this frame's input (move, look, facing, the 21 abstract
// buttons) and writes the control event the simulation gets (00b9ffc0). Around it, this function runs the look
// (player_control_update_player), keeps the zoom level and the strafe counter, and holds the player's wanted
// weapon index: the program's swap button moves it, and the event carries it to the simulation. While the
// interface, a cinematic or a missing program holds the input, the event only repeats the player's state.
// On the PC (P0082) the weapon keys set the wanted weapon here.
// Names and the file path are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "omaha/player_control/player_control_player.h"

namespace d1::omaha {

// A player slot's control program and what it keeps from frame to frame (0x80).
struct alignas(16) ControlProgramSlot {
    int32_t tag;             // +0x00 the program's tag (-1: none yet; 00744850 looks it up)
    uint8_t unknown_04[4];
    int64_t block;           // +0x08 the program in the tag's data
    uint8_t unknown_10[0x10];
    uint8_t target[0x40];    // +0x20 the last look's target block (0062a590 clears it)
    int32_t target_id;       // +0x60
    uint8_t unknown_64[0x10];
    int32_t weapon_set;      // +0x74 the unit's weapon state this last read (00bd5b80 writes this and weapon)
    int32_t weapon;          // +0x78 the wanted weapon index (0 primary, 1 special, 2 heavy, 3; -1 none)
    uint8_t unknown_7c[4];
};
static_assert(offsetof(ControlProgramSlot, target) == 0x20 && offsetof(ControlProgramSlot, target_id) == 0x60);
static_assert(offsetof(ControlProgramSlot, weapon) == 0x78 && sizeof(ControlProgramSlot) == 0x80);
struct alignas(16) ControlPrograms {
    int32_t loaded;          // +0x00 (-1: no programs)
    uint8_t unknown_04[0xc];
    ControlProgramSlot slot[4];  // +0x10
};
static_assert(offsetof(ControlPrograms, slot) == 0x10);
constexpr uint64_t kControlPrograms = 0x026c6ee0;
inline ControlPrograms* control_programs() { return image_global<ControlPrograms*>(kControlPrograms); }

// What a program reads: this frame's input (0xa0).
struct alignas(16) ControlProgramInput {
    float move[4];       // +0x00 the abstraction's axes 0 and 1
    float look[4];       // +0x10 axes 3 and 5
    float facing[4];     // +0x20 the record's yaw, pitch, roll
    float unknown_30[4]; // +0x30 the record's +0x24..+0x2c
    float button[21];    // +0x40 each abstract button's value (0 when released, consumed or rebound)
    uint8_t unknown_94[0xc];
};
static_assert(offsetof(ControlProgramInput, button) == 0x40 && sizeof(ControlProgramInput) == 0xa0);

// The unit action the look writes (0x80; player_control_update_player's `action`).
struct alignas(16) UnitAction {
    float value[12];         // +0x00 move 0-1, yaw and pitch 5-6
    uint8_t target[0x40];    // +0x30
    int32_t target_id;       // +0x70
    uint8_t unknown_74[0xc];
};
static_assert(sizeof(UnitAction) == 0x80);

// The control event (0xe0).
struct alignas(16) ControlEvent {
    uint8_t unknown_00[2];   // +0x00
    uint8_t unknown_02[2];
    uint32_t flags;          // +0x04
    float facing[3];         // +0x08
    uint8_t unknown_14[0x26];
    uint8_t only_move;       // +0x3a (009828d0)
    uint8_t unknown_3b;
    int32_t unknown_3c;      // +0x3c
    uint8_t unknown_40[0x3c];
    int32_t weapon_set;      // +0x7c
    int32_t weapon;          // +0x80
    uint8_t unknown_84[0xc];
    uint8_t target[0x40];    // +0x90
    uint64_t target_ref;     // +0xd0
    uint8_t unknown_d8[8];
};
static_assert(offsetof(ControlEvent, only_move) == 0x3a && offsetof(ControlEvent, unknown_3c) == 0x3c);
static_assert(offsetof(ControlEvent, weapon) == 0x80 && offsetof(ControlEvent, target) == 0x90);
static_assert(offsetof(ControlEvent, target_ref) == 0xd0 && sizeof(ControlEvent) == 0xe0);

// The PC's weapon choice: called once a frame after the program ran, for a player with a unit; it may change the
// wanted weapon, which the event then carries. The faithful function has none.
using WeaponChoice = void (*)(int32_t unit, int32_t& weapon);
void control_program_run_with(float dt, float f2, int32_t slot, uint32_t player, ControlEvent* event, WeaponChoice choice);

D1_GAME_ABI void control_program_run(float dt, float f2, int32_t slot, uint32_t player, ControlEvent* event);

}  // namespace d1::omaha
