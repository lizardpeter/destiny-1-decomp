// The rate the console's simulation was authored at, for enhanced overrides of code that counts or rounds in its
// ticks (docs/frame-scheduler.md, "Systems that assume 30 ticks a second").
#pragma once
#include <cmath>
#include <cstdint>

#include "d1/image.h"

namespace d1::omaha {

constexpr float kAuthoredTickRate = 30.0f;

// How many of the game's ticks one 30 Hz tick lasts: 1 at the console's rate, 2 at 60. From the game options' tick
// rate (009067e0), not the game time's (00591bf0): that one also changes with slow motion, on the console too.
inline float ticks_per_authored_tick() {
    return float(*game_function<D1_GAME_ABI const int32_t*()>(0x009067e0)()) / kAuthoredTickRate;
}

// For a value that goes `share` of its way to a target each 30 Hz frame: the share of a frame of `seconds`. At the
// console's frame (1/30 s, or its time control's 33,366 us) exactly `share`; what is left of the way after a
// second is the same at any rate.
inline float share_per_authored_tick(float share, float seconds) {
    const float frames = seconds * kAuthoredTickRate;
    return std::fabs(frames - 1.0f) < 0.002f ? share : 1.0f - std::pow(1.0f - share, frames);
}

}  // namespace d1::omaha
