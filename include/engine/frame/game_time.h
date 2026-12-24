// Game time: how many simulation ticks each frame runs (00591710). Names made up (records/names.tsv); fields not yet
// understood are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// *026bc880
struct GameTime {
    uint8_t started;        // +0x00
    uint8_t unknown_01[3];
    int32_t tick_rate;      // +0x04 ticks a second (30; less of the world's time per tick under slow motion)
    float tick_seconds;     // +0x08 1 / tick_rate
    uint32_t ticks;         // +0x0c the ticks run so far (00591ba0)
    uint32_t unknown_10[2]; // +0x10 what 00591ba0 is given with each
};
static_assert(offsetof(GameTime, unknown_10) == 0x10);

// *026bc888
struct GameTimeControl {
    uint8_t flags;            // +0x00 bit 1: paused (counts once GameTime::started)
    uint8_t unknown_01[3];
    float speed;              // +0x04 1 = real time
    float remainder;          // +0x08 the part of a tick left over, 0 to 1
    float change_elapsed;     // +0x0c a change of tick length: seconds since it began,
    float change_seconds;     // +0x10 how long it takes (0: none),
    float change_from;        // +0x14 from
    float change_to;          // +0x18 to (as a multiple of the usual tick length)
};
static_assert(offsetof(GameTimeControl, remainder) == 0x08);
static_assert(offsetof(GameTimeControl, change_to) == 0x18);

inline GameTime* game_time() { return image_global<GameTime*>(0x026bc880); }
inline GameTimeControl* game_time_control() { return image_global<GameTimeControl*>(0x026bc888); }

// 00591ba0: one more tick (0074be60, once in every tick it runs), with two values of the caller's.
struct TickInput {
    uint32_t unknown_00[2];
    uint32_t values[2];  // +0x08
};
D1_GAME_ABI void count_tick(const TickInput* input);
// 00591700: makes `tick` the current one (006e78a0, reached only through a table; not seen in a patrol).
D1_GAME_ABI void set_current_tick(int32_t tick);

// 00591710: elapsed real seconds to the frame's ticks. Two pairs of seconds and ticks come out: what the frame runs, and
// what the elapsed time amounts to. The shipped data makes the first one tick for every frame, whatever its length.
D1_GAME_ABI void game_time_advance(float elapsed, float* seconds, int32_t* ticks, float* real_seconds,
                                   int32_t* real_ticks);
// The same; one_tick_a_frame: whether the first pair is one tick for every frame (the shipped data's 018dcaa4);
// limit_by_speed: at most twice the speed's ticks in a frame when online (2 at the usual speed), 10 at another speed offline.
void game_time_advance_as(float elapsed, float* seconds, int32_t* ticks, float* real_seconds, int32_t* real_ticks,
                          bool one_tick_a_frame, bool limit_by_speed);

}  // namespace d1::engine
