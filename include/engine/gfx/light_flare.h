// The light flares and halos 007fc800 draws: a row of pictures along the line from the light through the picture's middle.
// Names and layout are made up (records/names.tsv).
#pragma once
#include <immintrin.h>

#include "engine/gfx/render_view.h"

namespace d1::engine::gfx {

struct FlareDefinition {
    uint8_t unknown_00[0x18];
    uint8_t keeps_size;  // +0x18 it keeps its size on the screen between the two distances
    uint8_t unknown_19[3];
    float nearest;       // +0x1c
    float farthest;      // +0x20
};
static_assert(offsetof(FlareDefinition, farthest) == 0x20);

// 007faf90: how much larger or smaller a flare at `point` (in the world) is drawn: its depth over the depth it would have
// at the nearer or farther distance, if it is past that. 1 for the sun and the moon (kind 1, 2). Asked once for each flare.
using FlareDepthScale = D1_GAME_ABI float(const RenderView* view, const FlareDefinition* flare, const __m128* point, int32_t kind);
extern FlareDepthScale flare_depth_scale;

}  // namespace d1::engine::gfx
