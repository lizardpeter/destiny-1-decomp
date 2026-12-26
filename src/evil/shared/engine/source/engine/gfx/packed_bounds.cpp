// 00832ab0, used by the visibility loops in 0083d2c0.
#include "engine/gfx/packed_bounds.h"
#include "engine/math/ordered.h"

namespace d1::engine::gfx {
D1_GAME_ABI bool packed_bounds_visible(const PackedRenderPlanes* view, const RenderBounds* bounds) {
    const __m128 zero = _mm_setzero_ps();
    const __m128 sphere = bounds->sphere, e = bounds->extents;
    const __m128 center = _mm_or_ps(_mm_and_ps(sphere, image_global<__m128>(0x016633d0)), image_global<__m128>(0x016633e0));
    const __m128 radius = _mm_shuffle_ps(sphere, sphere, 0xff);
    __m128 rejected = zero;
    for (const auto& p : view->groups) {
        const __m128 x = _mm_mul_ps(p.x, _mm_shuffle_ps(center, center, 0));
        const __m128 y = _mm_mul_ps(p.y, _mm_shuffle_ps(center, center, 0x55));
        const __m128 z = _mm_mul_ps(p.z, _mm_shuffle_ps(center, center, 0xaa));
        const __m128 distance = _mm_add_ps(z, _mm_add_ps(y, _mm_add_ps(x, p.offset)));
        const __m128 ex = _mm_mul_ps(_mm_shuffle_ps(e, e, 0), _mm_max_ps(_mm_sub_ps(zero, p.x), p.x));
        const __m128 ey = _mm_mul_ps(_mm_shuffle_ps(e, e, 0x55), _mm_max_ps(_mm_sub_ps(zero, p.y), p.y));
        const __m128 ez = _mm_mul_ps(_mm_shuffle_ps(e, e, 0xaa), _mm_max_ps(_mm_sub_ps(zero, p.z), p.z));
        const __m128 extent = _mm_add_ps(_mm_add_ps(ex, ey), ez);
        rejected = _mm_or_ps(rejected, _mm_cmplt_ps(_mm_min_ps(extent, radius), _mm_sub_ps(zero, distance)));
    }
    return _mm_movemask_ps(rejected) == 0;
}
D1_FAITHFUL(00832ab0, packed_bounds_visible);

namespace {
using V = __m128;
using Group = PackedRenderPlanes::Group;

// A partially set parallel mask can expose payload bits from the
// preceding arithmetic. Preserve the original NaN operand priority.
template<bool CenterFirst = false> __attribute__((target("avx"))) V center_distance(const Group& p, V center) {
    auto axis = [](V plane, V coordinate) __attribute__((target("avx"))) {
        return CenterFirst ? ordered::mul(coordinate, plane) : ordered::mul(plane, coordinate);
    };
    const V x = axis(p.x, _mm_shuffle_ps(center, center, 0));
    const V y = axis(p.y, _mm_shuffle_ps(center, center, 0x55));
    const V z = axis(p.z, _mm_shuffle_ps(center, center, 0xaa));
    return ordered::add(z, ordered::add(y, ordered::add(x, p.offset)));
}

V reach_along(const Group& p, V e, V radius) {
    const V zero = _mm_setzero_ps();
    const V x = _mm_mul_ps(_mm_shuffle_ps(e, e, 0), _mm_max_ps(_mm_sub_ps(zero, p.x), p.x));
    const V y = _mm_mul_ps(_mm_shuffle_ps(e, e, 0x55), _mm_max_ps(_mm_sub_ps(zero, p.y), p.y));
    const V z = _mm_mul_ps(_mm_shuffle_ps(e, e, 0xaa), _mm_max_ps(_mm_sub_ps(zero, p.z), p.z));
    return _mm_min_ps(_mm_add_ps(_mm_add_ps(x, y), z), radius);
}
V select(V mask, V yes, V no) {
    return _mm_or_ps(_mm_and_ps(mask, yes), _mm_andnot_ps(mask, no));
}
}  // namespace

D1_GAME_ABI __attribute__((target("avx"))) bool clipped_bounds_visible(const ClippedRenderPlanes* view, const RenderBounds* bounds) {
    const V zero = _mm_setzero_ps();
    const V center = _mm_or_ps(_mm_and_ps(bounds->sphere, image_global<V>(0x01663410)), image_global<V>(0x01663420));
    const V radius = _mm_shuffle_ps(bounds->sphere, bounds->sphere, 0xff);
    const auto& a = view->planes.groups[0];
    const auto& b = view->planes.groups[1];
    const V da = center_distance(a, center), db = center_distance(b, center);
    const V ra = reach_along(a, bounds->extents, radius), rb = reach_along(b, bounds->extents, radius);
    const V fail_a = _mm_cmplt_ps(ra, _mm_sub_ps(zero, da));
    const V fail_b = _mm_cmplt_ps(_mm_movelh_ps(rb, rb), _mm_sub_ps(zero, _mm_movelh_ps(db, db)));
    if (_mm_movemask_ps(_mm_or_ps(fail_a, fail_b))) return false;

    // The other six planes clip the interval for the bounding sphere.
    const V gap[] = {ordered::add(radius, _mm_shuffle_ps(db, db, 0xea)),
                     ordered::add(radius, center_distance<true>(view->remaining, center))};
    V lower[2], upper[2], rejected = zero;
    for (int i = 0; i < 2; ++i) {
        const V inv = view->inverse[i], parallel = view->parallel[i];
        rejected = _mm_or_ps(rejected, _mm_and_ps(parallel, _mm_cmple_ps(gap[i], zero)));
        const V t = i == 0 ? ordered::mul(inv, gap[i]) : ordered::mul(gap[i], inv);
        lower[i] = select(_mm_andnot_ps(parallel, _mm_cmplt_ps(inv, zero)), t, image_global<V>(0x01663430));
        upper[i] = select(_mm_andnot_ps(parallel, _mm_cmplt_ps(zero, inv)), t, image_global<V>(0x01663440));
    }
    V lo = _mm_max_ps(lower[0], lower[1]), hi = _mm_min_ps(upper[0], upper[1]);
    lo = _mm_max_ps(lo, _mm_shuffle_ps(lo, lo, 0x4e));
    hi = _mm_min_ps(hi, _mm_shuffle_ps(hi, hi, 0x4e));
    lo = _mm_max_ps(lo, _mm_shuffle_ps(lo, lo, 0x1b));
    hi = _mm_min_ps(hi, _mm_shuffle_ps(hi, hi, 0x1b));
    rejected = _mm_or_ps(rejected, _mm_or_ps(_mm_cmple_ps(hi, lo), _mm_cmple_ps(hi, zero)));
    rejected = _mm_or_ps(rejected, _mm_shuffle_ps(rejected, rejected, 0x4e));
    rejected = _mm_or_ps(rejected, _mm_shuffle_ps(rejected, rejected, 0x11));
    return _mm_movemask_ps(clipped_rejection_mask(rejected)) != 15;
}
D1_FAITHFUL(00832c10, clipped_bounds_visible);
}  // namespace d1::engine::gfx
