// The time a view's shaders are given (0082f460), at +0x18960 of the view the renderer is handed. Names made up
// (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

struct ShaderTime {
    uint32_t tick;         // +0x00 the current one
    float tick_seconds;    // +0x04
    int32_t frame;         // +0x08 frames drawn
    float seconds;         // +0x0c the ticks' time, over again every 8 hours,
    float seconds_420;     // +0x10 every 7 minutes
    float second;          // +0x14 and every second
    float frame_seconds;   // +0x18 the same as `seconds` (with 02709848: by frames, not ticks)
    float unknown_1c;      // +0x1c 008b64d0's, of an object made the first time (01949660)
    uint64_t unknown_20;   // +0x20 of the frame's time (+0x20 of it)
};
static_assert(sizeof(ShaderTime) == 0x28);

// 0082f460.
D1_GAME_ABI void shader_time(ShaderTime* time, int32_t frame);

}  // namespace d1::engine
