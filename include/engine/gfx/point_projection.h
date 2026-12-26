// Proposed names for the common point projection path at 008d38c0 and
// 01077d80. The head of the context is initialized by 008d35a0.
#pragma once
#include "engine/gfx/render_view.h"
#include "engine/math/ordered.h"

namespace d1::engine::gfx {
struct alignas(16) ProjectionMatrices {
    Matrix world_to_camera;
    Matrix camera_to_clip;
};
static_assert(offsetof(ProjectionMatrices, camera_to_clip) == 0x40 && sizeof(ProjectionMatrices) == 0x80);
struct PointProjection {
    const ProjectionMatrices* matrices;
};

using Project = D1_GAME_ABI __m128(const PointProjection*, const __m128*);
extern Project point_to_camera, project_camera_point, project_world_point;
extern Project project_camera_point_enhanced, project_world_point_enhanced;
// Both projections use the same 4x4 row-vector transform. Preserve
// multiplication order and the (x + y) + (z + w) product grouping.
__attribute__((target("avx"))) inline __m128 project_transform(__m128 point, const Matrix& m) {
    const __m128 x = ordered::mul(_mm_shuffle_ps(point, point, 0x00), _mm_load_ps(m[0]));
    const __m128 y = ordered::mul(_mm_shuffle_ps(point, point, 0x55), _mm_load_ps(m[1]));
    const __m128 z = ordered::mul(_mm_shuffle_ps(point, point, 0xaa), _mm_load_ps(m[2]));
    const __m128 w = ordered::mul(_mm_shuffle_ps(point, point, 0xff), _mm_load_ps(m[3]));
    return ordered::add(ordered::add(x, y), ordered::add(z, w));
}

}  // namespace d1::engine::gfx
