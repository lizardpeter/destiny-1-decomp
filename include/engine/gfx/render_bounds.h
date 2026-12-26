// The renderer's six-plane bounds test, 00832a00. Names and path are proposals.
#pragma once
#include <cstddef>
#include <xmmintrin.h>
#include "d1/image.h"

namespace d1::engine::gfx {
struct RenderPlanes {
    __m128 unknown;
    __m128 planes[6];
};
struct RenderBounds {
    __m128 sphere;   // center.xyz, radius
    __m128 extents;  // xyz, last component unused
};
static_assert(offsetof(RenderPlanes, planes) == 0x10 && sizeof(RenderPlanes) == 0x70);
static_assert(offsetof(RenderBounds, extents) == 0x10 && sizeof(RenderBounds) == 0x20);

D1_GAME_ABI bool render_bounds_visible(const RenderPlanes* view, const RenderBounds* bounds);
}  // namespace d1::engine::gfx
