// The action that plays the end of a melee attack (c_action_impl_melee_recover, the class name from RTTI). Field
// names made up; fields not yet understood are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/tag/tag_handle.h"

namespace d1::omaha {

struct MeleeRecover {
    int32_t unit;                 // +0x00 handle of the unit's data (-1: none)
    uint8_t unknown_04[0x34];
    uint8_t pose_from[0x38];      // +0x38
    uint8_t pose_to[0x31];        // +0x70
    uint8_t blending;             // +0xa1 the attack's motion gives way to the unit's own
    uint8_t unknown_a2[2];
    float weight;                 // +0xa4 what is left of the attack's motion: 1 down to 0
};
static_assert(offsetof(MeleeRecover, pose_from) == 0x38);
static_assert(offsetof(MeleeRecover, pose_to) == 0x70);
static_assert(offsetof(MeleeRecover, blending) == 0xa1);
static_assert(offsetof(MeleeRecover, weight) == 0xa4);

// The action's update with how much of the weight a tick takes.
bool melee_recover_blend(void* context, MeleeRecover* action, float step);
// 00382d40: the action's update, every tick; true when the attack's animation is over.
D1_GAME_ABI bool melee_recover_update(void* self, void* context, MeleeRecover* action);

}  // namespace d1::omaha
