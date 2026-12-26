#include "engine/gfx/point_projection.h"
#include "engine/math/ordered.h"

namespace d1::engine::gfx {
namespace {
using V = __m128;
V table(uint64_t va) { return image_global<V>(va); }

V select(V mask, V yes, V no) {
    return _mm_or_ps(_mm_and_ps(mask, yes), _mm_andnot_ps(mask, no));
}

template<uint64_t Inf, uint64_t One>
__attribute__((target("avx"))) V project(V point, const Matrix& projection) {
    const V zero = _mm_setzero_ps(), z = _mm_shuffle_ps(point, point, 0xaa);
    const V inf = table(Inf), nan = table(Inf + 16);
    const V epsilon = table(0x01ac6320);
    const V dz = _mm_andnot_ps(_mm_cmpeq_ps(z, zero), z);
    const V absolute = _mm_max_ps(_mm_sub_ps(zero, dz), dz);
    bool reflected = false;
    if (!_mm_movemask_ps(_mm_cmpeq_ps(_mm_xor_ps(z, inf), zero)) &&
        !_mm_movemask_ps(_mm_cmpeq_ps(_mm_xor_ps(z, nan), zero)) &&
        _mm_movemask_ps(_mm_cmpeq_ps(z, z)) == 15 &&
        !_mm_movemask_ps(_mm_cmpeq_ps(inf, zero)) && !_mm_movemask_ps(_mm_cmpeq_ps(nan, zero)) &&
        _mm_movemask_ps(_mm_cmple_ps(absolute, epsilon)) == 15) {
        const V replacement = ordered::mul(epsilon, _mm_sub_ps(zero, table(0x01ac63d0)));
        point = select(table(0x01ac62a0), replacement, point);
        reflected = true;
    } else if (_mm_movemask_ps(_mm_cmplt_ps(zero, z)) == 15) {
        point = select(table(0x01ac62a0), _mm_sub_ps(zero, z), point);
        reflected = true;
    }

    const V clip = project_transform(point, projection);
    const V w = _mm_shuffle_ps(clip, clip, 0xff), negative = _mm_sub_ps(zero, w);
    const V magnitude = _mm_max_ps(negative, ordered::mul(negative, table(0x01ac6380)));
    const V divided = _mm_andnot_ps(_mm_cmple_ps(magnitude, epsilon), _mm_div_ps(clip, w));
    V result = _mm_shuffle_ps(divided, divided, 0x24);
    result = _mm_move_ss(result, _mm_load_ss(&image_global<float>(One)));
    result = _mm_shuffle_ps(result, result, 0x27);
    if (reflected) {
        const V depth = _mm_shuffle_ps(divided, divided, 0xaa);
        result = _mm_shuffle_ps(result, result, 0xc4);
        result = _mm_move_ss(result, _mm_sub_ps(zero, depth));
        result = _mm_shuffle_ps(result, result, 0xc6);
    }
    return result;
}
}  // namespace

D1_GAME_ABI __attribute__((target("avx"))) V point_to_camera(const PointProjection* context, const V* point) {
    const V camera = project_transform(*point, context->matrices->world_to_camera);
    return _mm_or_ps(_mm_and_ps(camera, table(0x01669a60)), table(0x01669a70));
}
D1_FAITHFUL(008d3870, point_to_camera);

D1_GAME_ABI __attribute__((target("avx"))) V project_camera_point(const PointProjection* context, const V* point) {
    return project<0x01669a80, 0x01669c60>(*point, context->matrices->camera_to_clip);
}
D1_FAITHFUL(008d38c0, project_camera_point);

D1_GAME_ABI __attribute__((target("avx"))) V project_world_point(const PointProjection* context, const V* point) {
    const auto& m = *context->matrices;
    const V camera = project_transform(*point, m.world_to_camera);
    const V position = _mm_or_ps(_mm_and_ps(camera, table(0x01669c20)), table(0x01669c30));
    return project<0x01669c40, 0x01669c98>(position, m.camera_to_clip);
}
D1_FAITHFUL(01077d80, project_world_point);
}  // namespace d1::engine::gfx
