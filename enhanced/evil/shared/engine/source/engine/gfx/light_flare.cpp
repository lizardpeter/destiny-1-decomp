// A flare turns with the late latch (P0234): 007fc800 puts its pictures where the camera saw the light, and asks for each
// flare how large it is drawn (007faf90) before it does. The answer is the original's; the place is kept for late_latch.cpp.
#include "engine/gfx/light_flare.h"

#include "late_latch.h"

namespace d1::engine::gfx {
namespace {
D1_GAME_ABI float flare_depth_scale_enhanced(const RenderView* view, const FlareDefinition* flare, const __m128* point, int32_t kind) {
    alignas(16) float at[4];
    _mm_store_ps(at, *point);
    late_latch::flare(view->matrices.world_to_camera, at);
    return flare_depth_scale(view, flare, point, kind);
}
}  // namespace
D1_ENHANCED(007faf90, flare_depth_scale_enhanced);

}  // namespace d1::engine::gfx
