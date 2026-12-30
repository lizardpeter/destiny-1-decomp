#include "engine/gfx/light_flare.h"

#include "engine/gfx/point_projection.h"

namespace d1::engine::gfx {
namespace {
// The depth a point in the camera's space is drawn with; 0 where the projection has none.
__attribute__((target("avx"))) float depth_of(__m128 point, const Matrix& projection) {
    const __m128 clip = project_transform(point, projection), w = _mm_shuffle_ps(clip, clip, 0xff);
    const __m128 negative = _mm_sub_ps(_mm_setzero_ps(), w);
    const __m128 magnitude = _mm_max_ps(negative, ordered::mul(image_global<__m128>(0x01ac6380), negative));
    const __m128 divided = _mm_andnot_ps(_mm_cmple_ps(magnitude, image_global<__m128>(0x01ac6320)), _mm_div_ps(clip, w));
    return _mm_cvtss_f32(_mm_movehl_ps(divided, divided));
}
}  // namespace

D1_GAME_ABI __attribute__((target("avx"))) float flare_depth_scale(const RenderView* view, const FlareDefinition* flare, const __m128* point, int32_t kind) {
    const float farthest = flare->farthest, nearest = flare->nearest;
    if (!(0 <= farthest && 0 <= nearest && nearest <= farthest) || uint32_t(kind) - 1 < 2 || !flare->keeps_size) return 1;
    const __m128 one = _mm_set_ss(1);
    const __m128 camera = project_transform(_mm_insert_ps(*point, one, 0x30), view->matrices.world_to_camera);
    const Matrix& projection = view->matrices.camera_to_clip;
    const float drawn = depth_of(_mm_insert_ps(camera, one, 0x30), projection);
    const float away = -_mm_cvtss_f32(_mm_movehl_ps(camera, camera));
    float at = farthest + 0.001f;
    if (away <= at) {
        at = nearest + 0.001f;
        if (at < away) return 1;
    }
    const __m128 moved = _mm_insert_ps(_mm_insert_ps(camera, _mm_set_ss(-at), 0x20), one, 0x30);
    return drawn / depth_of(moved, projection);
}
D1_FAITHFUL(007faf90, flare_depth_scale);

}  // namespace d1::engine::gfx
