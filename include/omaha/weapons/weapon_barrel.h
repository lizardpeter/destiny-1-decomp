// A weapon's barrel: its rate of fire, bursts and the recovery after them. Names made up (records/names.tsv);
// fields not yet understood are padding. The barrel's update is 006fe1c0 (not reconstructed); it fires with
// 006ff2e0 and starts the recovery with 006ff080.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/tag/tag_handle.h"

namespace d1::omaha {

struct WeaponBarrel {
    uint8_t unknown_0000[0x1dc];
    // Each of these is kept for the weapon's two modes, 0x30 apart (the mode is weapon_barrel_mode's).
    float recovery_seconds;          // +0x1dc from a burst's end until the next can start
    uint8_t unknown_01e0[0x53c - 0x1e0];
    float burst_least;               // +0x53c shots a burst fires even if the trigger is let go (0: none)
    uint8_t unknown_0540[0x59c - 0x540];
    float burst_most;                // +0x59c shots after which a burst ends (0: no end)
    uint8_t unknown_05a0[0x65c - 0x5a0];
    float recovery_second_part;      // +0x65c share of the recovery after its first part
    uint8_t unknown_0660[0xcd8 - 0x660];
    uint8_t flags;                   // +0xcd8 bit 2: the burst is ended
    uint8_t unknown_0cd9[0x1434 - 0xcd9];
    int32_t last_shot_tick;          // +0x1434
    uint8_t unknown_1438[8];
    int32_t burst_shots;             // +0x1440 shots fired in this burst
};
static_assert(offsetof(WeaponBarrel, recovery_seconds) == 0x1dc);
static_assert(offsetof(WeaponBarrel, burst_least) == 0x53c);
static_assert(offsetof(WeaponBarrel, burst_most) == 0x59c);
static_assert(offsetof(WeaponBarrel, recovery_second_part) == 0x65c);
static_assert(offsetof(WeaponBarrel, flags) == 0xcd8);
static_assert(offsetof(WeaponBarrel, last_shot_tick) == 0x1434);
static_assert(offsetof(WeaponBarrel, burst_shots) == 0x1440);

constexpr int kWeaponModeStride = 0x30;

// A per-mode value of the barrel (first: the one of mode 0).
inline float weapon_mode_value(const float& first, bool mode) {
    return *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(&first) + (mode ? kWeaponModeStride : 0));
}

// The rest of 006feef0 once it is known whether the time between two shots has passed (shared by the faithful
// function and its enhanced override): may the barrel fire now, the burst's trigger can be let go, it is over.
bool weapon_barrel_burst(WeaponBarrel* barrel, bool ready, uint8_t* can_stop, uint8_t* over);
// The weapon's mode (0070xxxx reads it the same way): 0 or 1.
bool weapon_barrel_mode(WeaponBarrel* barrel);
// The weapon fires without waiting (006f8400).
bool weapon_barrel_no_wait(WeaponBarrel* barrel);

// 006feef0: whether the time between two shots has passed, and where the burst stands.
D1_GAME_ABI bool weapon_barrel_can_fire(WeaponBarrel* barrel, uint8_t* can_stop, uint8_t* over);
// 007007c0: ticks of the recovery after a burst: all of it, and its first part.
D1_GAME_ABI void weapon_barrel_recovery_ticks(WeaponBarrel* barrel, int32_t* all, int32_t* first_part);

}  // namespace d1::omaha
