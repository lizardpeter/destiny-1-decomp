// The menu cursor (the free cursor of the Director, character and inventory screens): the cursor object the
// stick events move (00a7de40 adds to its velocity) and its per-frame update (00a7e060). Names made up
// (records/names.tsv); fields not yet understood are padding.
#pragma once
#include <xmmintrin.h>

#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::ui {

struct UiCursor {
    uint8_t unknown_00[0x10];
    __m128 region_min;   // +0x10 the area the cursor stays in (screen pixels)
    __m128 region_size;  // +0x20
    __m128 velocity;     // +0x30 this frame's move (screen fractions per second, then per frame)
    __m128 position;     // +0x40 screen pixels (w = 1)
    __m128 normalized;   // +0x50 the position in the area, -1 to 1 (w = 1)
    float stick[2];      // +0x60 the last stick magnitudes (x, y)
    int8_t state;        // +0x68 0 still, 1 started moving, 2 moving, 3 stopped
};
static_assert(offsetof(UiCursor, region_min) == 0x10);
static_assert(offsetof(UiCursor, velocity) == 0x30);
static_assert(offsetof(UiCursor, position) == 0x40);
static_assert(offsetof(UiCursor, normalized) == 0x50);
static_assert(offsetof(UiCursor, stick) == 0x60);
static_assert(offsetof(UiCursor, state) == 0x68);

// The cursor's tuning (tag data): curves for slowing the velocity down.
struct UiCursorTuning {
    uint8_t unknown_00[8];
    int32_t slow_left;   // +0x08 curve handles: x below 0, x above, y below 0, y above
    int32_t slow_right;  // +0x0c
    int32_t slow_down;   // +0x10
    int32_t slow_up;     // +0x14
    int32_t damping;     // +0x18 by the stick's magnitude
};
static_assert(offsetof(UiCursorTuning, slow_left) == 0x08);
static_assert(offsetof(UiCursorTuning, damping) == 0x18);

// Tag data for a tag handle (the engine's inline lookup through *01a238a0); null data stays null.
inline const uint8_t* tag_data(int32_t handle) {
    const int32_t hi = handle >> 13;
    const uint32_t pool = uint32_t(hi) & ((uint32_t(hi) >> 18) | 0x3ffu);
    const uint8_t* rec = *image_global<const uint8_t**>(0x01a238a0) + uint64_t(pool) * 0x40;
    const uint8_t* base = *reinterpret_cast<const uint8_t* const*>(rec + 0x10);
    const uint64_t mask = uint64_t(int64_t(*reinterpret_cast<const int32_t*>(rec + 0x34)));
    const uint32_t off = uint32_t(handle & 0x1fff) * *reinterpret_cast<const uint32_t*>(rec + 0x30);
    const uint64_t header = *reinterpret_cast<const uint64_t*>(base + off + 8);
    return base + off - (mask & header);
}

// 00a7e060: one frame of the cursor: the velocity slowed by the tuning's curves, the moving state, then the
// position moved by velocity x dt (dt at most 0.034 s) in screen pixels and kept in the area.
D1_GAME_ABI void ui_cursor_update(float dt, UiCursor* cursor, const UiCursorTuning* tuning);
// The pieces shared with the enhanced override:
// the moving state from this frame's velocity (still, started, moving, stopped);
void ui_cursor_state(UiCursor* c);
// a position (screen pixels) kept in the cursor's area, with the normalized position (two: the engine's 2s);
void ui_cursor_place(UiCursor* c, __m128 position, __m128 two);
// the state, then velocity x dt (dt at most 0.034 s) x the screen size added to the position.
void ui_cursor_move(float dt, UiCursor* c, __m128 two);

}  // namespace d1::ui
