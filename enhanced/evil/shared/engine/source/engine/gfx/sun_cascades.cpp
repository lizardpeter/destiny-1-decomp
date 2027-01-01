// P0235. A cascade's casters are culled from where the cascade begins (sun_cascades.h, docs/shadow-cascades.md).
#include "engine/gfx/sun_cascades.h"

#include <algorithm>
#include <cmath>

namespace d1::engine::gfx {

// The engine (008926b0) moves the camera's near plane by the depth the cascade begins at, but backwards: a cascade from
// 150 m on takes casters whose shadows end up to 150 m behind the camera. What is shaded with the cascade, the light in
// the air too, is in its box; the plane goes to the box's nearest corner.
void begin_at_box(SunCascade& c) {
    const __m128 lanes[4] = {c.casters.planes.groups[1].x, c.casters.planes.groups[1].y, c.casters.planes.groups[1].z, c.casters.planes.groups[1].offset};
    float plane[4];
    for (int i = 0; i < 4; ++i) {
        alignas(16) float v[4];
        _mm_store_ps(v, lanes[i]);
        plane[i] = v[2];
    }
    float nearest = __FLT_MAX__, farthest = -__FLT_MAX__;
    for (int corner = 0; corner < 8; ++corner) {
        float p[4];
        for (int i = 0; i < 4; ++i)
            p[i] = (corner & 1 ? c.box[0][i] : -c.box[0][i]) + (corner & 2 ? c.box[1][i] : -c.box[1][i]) +
                   (corner & 4 ? c.box[2][i] : -c.box[2][i]) + c.box[3][i];
        const float at = (p[0] * plane[0] + p[1] * plane[1] + p[2] * plane[2]) / p[3];
        if (!(std::fabs(at) < 1e6f)) return;  // (a corner at no place: as the engine has it)
        nearest = std::min(nearest, at), farthest = std::max(farthest, at);
    }
    const float slack = 0.01f + 1e-3f * (farthest - nearest);
    const float begins = slack - nearest;
    if (!(begins < plane[3])) return;  // (never less than the engine takes away)
    alignas(16) float offset[4];
    _mm_store_ps(offset, lanes[3]);
    offset[2] = begins;
    c.casters.planes.groups[1].offset = _mm_load_ps(offset);
}

D1_GAME_ABI void sun_cascades_to_frame_enhanced(uint8_t* renderer, void* memory) {
    sun_cascades_to_frame(renderer, memory);
    auto* const cascades = *reinterpret_cast<SunCascade**>(renderer + 0x18930);
    const int32_t count = *reinterpret_cast<const int32_t*>(renderer + 0x18938);
    for (int32_t i = 1; cascades && i < count; ++i) begin_at_box(cascades[i]);  // (the first begins at the camera)
}
D1_ENHANCED(0088ca60, sun_cascades_to_frame_enhanced);

}  // namespace d1::engine::gfx
