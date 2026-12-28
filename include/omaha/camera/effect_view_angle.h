// The view angle an animation effect asks of a player's camera (sprinting's: 72 to 77 degrees). Names made up
// (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::omaha {

// The part of a player's first-person record (its unit's +0x7b0) used here.
struct FirstPersonView {
    uint8_t unknown_00[0x100];
    float effect_view_angle;  // +0x100 radians, 0: none. 008e6980 and 008e85f0 use it in place of the view angle
};
static_assert(offsetof(FirstPersonView, effect_view_angle) == 0x100);

// 006c0250; 004cadc0, its one caller, works the angle out from the effect's curve, in degrees, every tick.
D1_GAME_ABI void set_effect_view_angle(float radians, FirstPersonView* view);

}  // namespace d1::omaha
