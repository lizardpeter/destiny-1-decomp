// The sun's shadow cascades (up to 4), and what may cast into each (P0235, docs/shadow-cascades.md). Names are made up.
#pragma once
#include "engine/gfx/packed_bounds.h"
#include "engine/gfx/render_view.h"

namespace d1::engine::gfx {

struct SunCascade {
    Matrix world_to_map;
    Matrix box;  // +0x040 the cube from -1 to 1 to the cascade's part of the camera's view (in perspective: divided by
                 // the fourth): all that is shaded with the cascade (008306b0)
    uint8_t unknown_080[0x40];
    // +0x0c0 what may cast into it: the first six planes hold the map; the others are the camera's near and far plane moved
    // to the cascade's depths, and the camera's four sides. A caster must enter those on its shadow's way.
    ClippedRenderPlanes casters;
};
static_assert(offsetof(SunCascade, box) == 0x40 && offsetof(SunCascade, casters) == 0xc0 && sizeof(SunCascade) == 0x1c0);

// 0088ca60: the cascades 00890830 made, copied into the memory of the renderer's frame (its +0x18930, their count +0x18938).
D1_GAME_ABI void sun_cascades_to_frame(uint8_t* renderer, void* memory);
extern decltype(sun_cascades_to_frame) sun_cascades_to_frame_enhanced;
// The plane a cascade begins at, moved up to its box where it lies before that.
void begin_at_box(SunCascade& cascade);

}  // namespace d1::engine::gfx
