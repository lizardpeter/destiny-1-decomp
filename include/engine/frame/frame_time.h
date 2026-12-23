// The time a frame of the game is given (00591d40), as the main loop starts it. A frame that owes several simulation ticks
// goes through the game's stages once for each ("passes"): the first pass has the time that is not a whole extra step, each
// further one an extra step; input is read in the first, the camera moves and the frame is drawn in the last.
// Names made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/frame/tick_stage.h"

namespace d1::engine {

// The frame-info datum (microseconds; 0x48 bytes, two in use at a time).
struct FrameInfo {
    int64_t start;         // +0x00 the scheduler's clock
    int64_t real_total;    // +0x08
    int64_t game_total;    // +0x10
    int64_t measured;      // +0x18 since the last frame: at most 10 seconds
    int64_t elapsed;       // +0x20 the same
    int64_t step;          // +0x28 the game's in this pass
    int64_t game;          // +0x30 the game's in the frame
    int64_t extra_step;    // +0x38 a further pass's (the time control's +0x40)
    int32_t passes_left;   // +0x40
    uint32_t unknown_44;
};
static_assert(sizeof(FrameInfo) == 0x48);
// (in the tag system's pools, like any datum: the entry says how far away its data is)
inline FrameInfo* frame_info(int32_t handle) {
    const int32_t hi = handle >> 13;
    const uint32_t pool = uint32_t(hi) & ((uint32_t(hi) >> 18) | 0x3ffu);
    const uint8_t* const rec = *image_global<const uint8_t**>(0x01a238a0) + uint64_t(pool) * 0x40;
    uint8_t* const base = *reinterpret_cast<uint8_t* const*>(rec + 0x10);
    const uint32_t offset = uint32_t(handle & 0x1fff) * *reinterpret_cast<const uint32_t*>(rec + 0x30);
    const uint64_t header = *reinterpret_cast<const uint64_t*>(base + offset + 8);
    const uint64_t mask = uint64_t(int64_t(*reinterpret_cast<const int32_t*>(rec + 0x34)));
    return reinterpret_cast<FrameInfo*>(base + offset - (header & mask));
}

// 00591d40: works out the pass that starts now, `next`, from the one before it, publishes it (FrameTime) and leaves a copy
// in `previous`.
D1_GAME_ABI void frame_time_publish(int32_t previous, int32_t next);

// *026c70d8 "simulation timeslicing": 0074bb00 adds one in every pass; work done every other time goes by whether it is
// odd (0074b2f0) or even (0074b310).
inline uint8_t* timeslice() { return image_global<uint8_t*>(0x026c70d8); }

}  // namespace d1::engine
