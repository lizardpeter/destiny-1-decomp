// The end of a frame's simulation tick (0074ce50, a stage of the game graph) and the time each frame of that graph is
// given. Names made up (records/names.tsv); fields not yet understood are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// What 00591d40 gives a frame of the game graph: two at 026c6fd8, the current one's index at 026c7048.
struct FrameTime {
    float elapsed;           // +0x00 real seconds since the last frame
    float measured;          // +0x04
    float step;              // +0x08 the game's seconds in this pass of the graph (a frame with several ticks runs
                             //       one pass for each)
    float seconds;           // +0x0c the game's seconds in the whole frame
    float real_seconds;      // +0x10
    int32_t ticks;           // +0x14 in the whole frame
    int32_t real_ticks;      // +0x18
    uint8_t unknown_1c[0xc];
    uint8_t has_tick;        // +0x28 a tick is due in this pass
    uint8_t first_pass;      // +0x29
    uint8_t ticked;          // +0x2a the tick runs (0074bb00)
    uint8_t last_pass;       // +0x2b
    uint8_t last_pass_too;   // +0x2c
    uint8_t unknown_2d[3];
    uint32_t info;           // +0x30 its frame-info handle
    uint8_t unknown_34[4];
};
static_assert(sizeof(FrameTime) == 0x38);
static_assert(offsetof(FrameTime, ticked) == 0x2a);
inline const FrameTime& frame_time_now() {
    return (&image_global<FrameTime>(0x026c6fd8))[int64_t(image_global<int32_t>(0x026c7048))];
}

// 0074bb00: begins a pass: in a frame's first one the input is read and the player controlled, in every one the world's
// controller updated; then whether the tick runs.
D1_GAME_ABI void tick_begin_stage();
// The same, with what the passes after the first do where that one controls the player.
void tick_begin_stage_with(void (*further_pass)());

// 0074ce50: finishes the tick: objects, simulation, the effects and particles that go with it.
D1_GAME_ABI void tick_end_stage();
// The same, with the seconds its effects advance by, and whether the menus' 3D objects (00acd6e0) are gone through.
void tick_end_stage_with(float effect_seconds, bool menu_objects);

}  // namespace d1::engine
