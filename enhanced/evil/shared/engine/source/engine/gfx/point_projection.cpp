// P0193 and P0194. Camera-space and world-space paths use the same final projection.
#include "engine/gfx/point_projection.h"
#include "engine/math/ordered.h"
#include <limits>

namespace d1::engine::gfx {
namespace {
using V = __m128;
#define PROJECTION_INLINE __attribute__((target("avx2"), always_inline)) inline

PROJECTION_INLINE V transform(V v, const Matrix& m) {
    // The low half computes x*row0 + y*row1, the high half z*row2 + w*row3.
    // Keep the left operand's NaN payload in both halves.
    const auto even = _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_load_ps(m[0])), _mm_load_ps(m[2]), 1);
    const auto odd = _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_load_ps(m[1])), _mm_load_ps(m[3]), 1);
    const auto point = _mm256_castps128_ps256(v);
    const auto xz = _mm256_permutevar8x32_ps(point, _mm256_setr_epi32(0, 0, 0, 0, 2, 2, 2, 2));
    const auto yw = _mm256_permutevar8x32_ps(point, _mm256_setr_epi32(1, 1, 1, 1, 3, 3, 3, 3));
    const auto sums = ordered::add(ordered::mul(xz, even), ordered::mul(yw, odd));
    return ordered::add(_mm256_castps256_ps128(sums), _mm256_extractf128_ps(sums, 1));
}

PROJECTION_INLINE V project(V point, const Matrix& projection) {
    const auto zero = _mm_setzero_ps(), z = _mm_permute_ps(point, 0xaa);
    const auto epsilon = image_global<V>(0x01ac6320), depth_mask = image_global<V>(0x01ac62a0);
    // Subtraction can flush a negative subnormal to zero with FTZ but
    // not DAZ. Clearing the sign bit instead would miss that boundary.
    const auto negative_z = _mm_sub_ps(zero, z);
    const auto absolute = _mm_max_ps(negative_z, z);
    // The original's bitwise infinity and NaN tests exclude all nonfinite
    // depths. Each of the four runtime tolerances must pass.
    const auto near = _mm_cmple_ps(absolute, epsilon);
    auto camera = point;
    auto reflected = _mm_cmplt_ps(zero, z);
    if (_mm_movemask_ps(near) == 15 && absolute[0] < std::numeric_limits<float>::infinity()) [[unlikely]] {
        reflected = near;
        const auto replacement = ordered::mul(epsilon, _mm_sub_ps(zero, image_global<V>(0x01ac63d0)));
        camera = _mm_or_ps(_mm_and_ps(depth_mask, replacement), _mm_andnot_ps(depth_mask, point));
    } else if (_mm_movemask_ps(reflected)) {
        camera = _mm_or_ps(_mm_and_ps(depth_mask, negative_z), _mm_andnot_ps(depth_mask, point));
    }
    const auto clip = transform(camera, projection);
    const auto w = _mm_permute_ps(clip, 0xff), negative = _mm_sub_ps(zero, w);
    const auto magnitude = _mm_max_ps(negative, _mm_mul_ps(negative, image_global<V>(0x01ac6380)));
    const auto divided = _mm_andnot_ps(_mm_cmple_ps(magnitude, epsilon), _mm_div_ps(clip, w));
    const auto depth = _mm_blendv_ps(divided, _mm_sub_ps(zero, divided), reflected);
    return _mm_blend_ps(_mm_blend_ps(divided, depth, 4), _mm_set1_ps(1), 8);
}
#undef PROJECTION_INLINE
}  // namespace

D1_GAME_ABI __attribute__((target("avx2"))) V project_camera_point_enhanced(const PointProjection* context, const V* point) {
    return project(*point, context->matrices->camera_to_clip);
}
D1_ENHANCED(008d38c0, project_camera_point_enhanced);

D1_GAME_ABI __attribute__((target("avx2"))) V project_world_point_enhanced(const PointProjection* context, const V* point) {
    const auto& m = *context->matrices;
    // Keeping the first multiply four lanes wide shortens the chain
    // before testing depth. The final projection uses both AVX2 halves.
    const auto camera = _mm_blend_ps(project_transform(*point, m.world_to_camera), _mm_set1_ps(1), 8);
    return project(camera, m.camera_to_clip);
}
D1_ENHANCED(01077d80, project_world_point_enhanced);
}  // namespace d1::engine::gfx
