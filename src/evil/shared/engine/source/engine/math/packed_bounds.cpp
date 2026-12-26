// Packed bounding volumes. Names and source path are proposals.
#include <cstddef>
#include <xmmintrin.h>

#include "d1/image.h"
#include "oriented_box.h"

namespace d1 {
namespace {
using V = __m128;

using bounds::OrientedBox;
struct AxisBounds {
    V low, high;
};
struct RotationTranslation {
    V quaternion, translation_scale;
};
static_assert(sizeof(AxisBounds) == 32 && offsetof(AxisBounds, high) == 16);
static_assert(sizeof(RotationTranslation) == 32 && offsetof(RotationTranslation, translation_scale) == 16);

V table(uint64_t va) { return image_global<V>(va); }
V pick(V mask, V a, V b) { return _mm_or_ps(_mm_and_ps(mask, a), _mm_andnot_ps(mask, b)); }
V lane_x(V a) { return _mm_shuffle_ps(a, a, 0); }
V lane_y(V a) { return _mm_shuffle_ps(a, a, 0x55); }
V lane_z(V a) { return _mm_shuffle_ps(a, a, 0xaa); }
V lane_w(V a) { return _mm_shuffle_ps(a, a, 0xff); }
V dot3(V a, V b) {
    const V p = _mm_mul_ps(a, b);
    return _mm_add_ps(lane_z(p), _mm_add_ps(lane_x(p), lane_y(p)));
}

D1_GAME_ABI void make_oriented_box(OrientedBox* out, const V columns[4], const V* extents) {
    out->axes[0] = columns[0];
    out->axes[1] = columns[1];
    out->axes[2] = columns[2];
    out->center = columns[3];
    out->extents = *extents;
}
D1_FAITHFUL(000a44c0, make_oriented_box);

D1_GAME_ABI AxisBounds* enclosing_axis_bounds(AxisBounds* out, const OrientedBox* box) {
    const V x = _mm_mul_ps(lane_x(box->extents), box->axes[0]);
    const V y = _mm_mul_ps(lane_y(box->extents), box->axes[1]);
    const V z = _mm_mul_ps(lane_z(box->extents), box->axes[2]);
    const V mask = table(0x016124b0), fill = table(0x016124c0);
    V lo = _mm_or_ps(_mm_and_ps(mask, table(0x01ac6340)), fill);
    V hi = _mm_or_ps(_mm_and_ps(mask, table(0x01ac6350)), fill);
    // Preserve traversal and operand order. An algebraic center +/- absolute extent
    // shortcut changes rounding and the min/max result on equal or unordered inputs.
    const V left = _mm_sub_ps(box->center, x), right = _mm_add_ps(x, box->center);
    const V corners[] = {_mm_sub_ps(left, y), _mm_sub_ps(right, y), _mm_add_ps(y, right), _mm_add_ps(y, left)};
    const auto include = [&](V v) {
        lo = _mm_min_ps(lo, v);
        hi = _mm_max_ps(hi, v);
    };
    for (V corner : corners) include(_mm_sub_ps(corner, z));
    for (V corner : corners) include(_mm_add_ps(z, corner));
    out->low = lo;
    out->high = hi;
    return out;
}
D1_FAITHFUL(000a4520, enclosing_axis_bounds);

D1_GAME_ABI V sphere_box_slab_mask(const OrientedBox* box, const V* sphere) {
    // Compare the center with each radius-expanded slab independently.
    const V center = _mm_or_ps(_mm_and_ps(*sphere, table(0x016124d0)), table(0x016124e0));
    const V delta = _mm_sub_ps(center, box->center), radius = lane_w(*sphere);
    const V sign = table(0x01ac6380);
    const auto in_slab = [&](V axis, V extent) {
        const V d = dot3(delta, axis);
        return _mm_cmple_ps(_mm_max_ps(d, _mm_mul_ps(sign, d)), _mm_add_ps(radius, extent));
    };
    const V x = in_slab(box->axes[0], lane_x(box->extents));
    const V y = in_slab(box->axes[1], lane_y(box->extents));
    const V z = in_slab(box->axes[2], lane_z(box->extents));
    return _mm_and_ps(_mm_and_ps(x, y), z);
}
D1_FAITHFUL(000a4610, sphere_box_slab_mask);

D1_GAME_ABI void expand_sphere_by_point(V* sphere, const V* point) {
    const V delta = _mm_sub_ps(*sphere, *point);
    const V square = dot3(delta, delta);
    const V distance = _mm_sqrt_ps(square);
    const V radius = lane_w(*sphere);
    const V outside = _mm_cmplt_ps(_mm_mul_ps(radius, radius), square);
    const V sum = _mm_add_ps(radius, distance);
    const V half = _mm_mul_ps(sum, table(0x01ac63c0));
    const V pad = _mm_max_ps(_mm_mul_ps(sum, table(0x01612730)), table(0x01612740));
    const V center = _mm_add_ps(*point, _mm_div_ps(_mm_mul_ps(delta, half), distance));
    const V expanded = pick(table(0x01ac62b0), _mm_add_ps(half, pad), center);
    *sphere = pick(outside, expanded, *sphere);
}
D1_FAITHFUL(000a5e20, expand_sphere_by_point);

V matrix_center(const V columns[4], V center) {
    const V xy = _mm_add_ps(_mm_mul_ps(columns[0], lane_x(center)), _mm_mul_ps(columns[1], lane_y(center)));
    const V zw = _mm_add_ps(_mm_mul_ps(columns[2], lane_z(center)), _mm_mul_ps(lane_w(center), columns[3]));
    return _mm_add_ps(xy, zw);
}

D1_GAME_ABI V* transform_sphere_max_axis(V* out, const V* sphere, const V columns[4]) {
    const V xy = _mm_max_ps(dot3(columns[0], columns[0]), dot3(columns[1], columns[1]));
    const V scale = _mm_sqrt_ps(_mm_max_ps(xy, dot3(columns[2], columns[2])));
    const V center = _mm_or_ps(_mm_and_ps(*sphere, table(0x01612890)), table(0x016128a0));
    *out = pick(table(0x01ac62b0), _mm_mul_ps(*sphere, scale), matrix_center(columns, center));
    return out;
}
D1_FAITHFUL(000a6c80, transform_sphere_max_axis);

D1_GAME_ABI V* transform_sphere_first_axis(V* out, const V* sphere, const V columns[4]) {
    const V center = _mm_or_ps(_mm_and_ps(*sphere, table(0x016128b0)), table(0x016128c0));
    const V square = dot3(columns[0], columns[0]);
    const V half = table(0x016128d0), estimate = _mm_rsqrt_ps(square);
    const V term = _mm_mul_ps(_mm_mul_ps(estimate, estimate), _mm_mul_ps(square, half));
    const V refined = _mm_add_ps(estimate, _mm_mul_ps(estimate, _mm_sub_ps(half, term)));
    const V inverse = pick(_mm_cmpeq_ps(refined, refined), refined, estimate);
    const V scale = _mm_andnot_ps(_mm_cmpeq_ps(inverse, table(0x016128e0)), _mm_mul_ps(square, inverse));
    *out = pick(table(0x01ac62b0), _mm_mul_ps(*sphere, scale), matrix_center(columns, center));
    return out;
}
D1_FAITHFUL(000a6d60, transform_sphere_first_axis);

D1_GAME_ABI V* transform_sphere_quaternion(V* out, const V* sphere, const RotationTranslation* tr) {
    const V mask = table(0x016128f0);
    const V center = _mm_or_ps(_mm_and_ps(*sphere, mask), table(0x01612900));
    const V q = tr->quaternion, offset = tr->translation_scale;
    const V point = _mm_mul_ps(lane_w(offset), center);
    const V a = _mm_mul_ps(_mm_shuffle_ps(q, q, 0xc9), _mm_shuffle_ps(point, point, 0xd2));
    const V b = _mm_mul_ps(_mm_shuffle_ps(q, q, 0xd2), _mm_shuffle_ps(point, point, 0xc9));
    const V w = lane_w(q);
    const V factor = _mm_sub_ps(_mm_mul_ps(w, w), table(0x01ac63c0));
    const V direct = _mm_add_ps(_mm_mul_ps(point, factor), _mm_mul_ps(q, dot3(q, point)));
    const V rotated = _mm_add_ps(_mm_mul_ps(w, _mm_sub_ps(a, b)), direct);
    const V moved = _mm_add_ps(_mm_and_ps(offset, mask), _mm_and_ps(_mm_add_ps(rotated, rotated), mask));
    *out = pick(table(0x01ac62b0), _mm_mul_ps(*sphere, offset), moved);
    return out;
}
D1_FAITHFUL(000a6e30, transform_sphere_quaternion);

}  // namespace
}  // namespace d1
