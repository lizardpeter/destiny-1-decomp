// Segment parameters, strided winding and polygon proximity. Proposed names and path.
#include <bit>
#include <cstddef>
#include <xmmintrin.h>

#include "d1/image.h"

namespace d1 {
namespace {
using V = __m128;
V table(uint64_t va) { return image_global<V>(va); }
V x(V a) { return _mm_shuffle_ps(a, a, 0); }
V y(V a) { return _mm_shuffle_ps(a, a, 0x55); }
bool all(V mask) { return _mm_movemask_ps(mask) == 15; }
V dot(V a, V b) {
    const V p = _mm_mul_ps(a, b);
    return _mm_add_ps(_mm_shuffle_ps(p, p, 0xaa), _mm_add_ps(x(p), y(p)));
}
V magnitude(V v) {
    return _mm_max_ps(v, _mm_mul_ps(v, table(0x01ac6380)));
}
V length(V v) {
    const V square = dot(v, v), half = table(0x01610880);
    const V estimate = _mm_rsqrt_ps(square);
    const V term = _mm_mul_ps(_mm_mul_ps(estimate, estimate), _mm_mul_ps(square, half));
    const V better = _mm_add_ps(estimate, _mm_mul_ps(estimate, _mm_sub_ps(half, term)));
    const V valid = _mm_cmpeq_ps(better, better);
    const V inverse = _mm_or_ps(_mm_and_ps(valid, better), _mm_andnot_ps(valid, estimate));
    return _mm_andnot_ps(_mm_cmpeq_ps(inverse, table(0x01610890)), _mm_mul_ps(square, inverse));
}

using LineParameters = D1_GAME_ABI V(const V*, const V*, const V*, const V*, V*, V*);
using DistanceQuery = D1_GAME_ABI V(const V*, const V*, const V*);

D1_GAME_ABI bool segment_polygon_fraction(const V* vertices, int count, const V* start, const V* end, V* fraction) {
    const V delta = _mm_sub_ps(*end, *start);
    const V one = table(0x01610870);
    V best = one;
    bool found = false;
    for (int i = 0; i < count; ++i) {
        const V a = vertices[i], edge = _mm_sub_ps(vertices[(i + 1) % count], a);
        V t, u;
        const V intersect = game_function<LineParameters>(0x000926f0)(start, &delta, &a, &edge, &t, &u);
        const V epsilon = table(0x01ac6320);
        if (all(intersect)) {
            const V high = _mm_add_ps(epsilon, one), low = _mm_sub_ps(_mm_setzero_ps(), epsilon);
            const auto inside = [&](V v) { return _mm_and_ps(_mm_cmplt_ps(low, v), _mm_cmplt_ps(v, high)); };
            if (all(_mm_and_ps(inside(t), inside(u)))) {
                best = _mm_min_ps(t, best);
                found = true;
            }
        } else if (all(_mm_cmplt_ps(magnitude(dot(delta, edge)), epsilon))) {
            const V d = game_function<DistanceQuery>(0x00092810)(start, &a, &edge);
            if (all(_mm_cmplt_ps(d, epsilon))) {
                // B0342: this early return does not guard a zero-length query segment.
                const V nearest = game_function<DistanceQuery>(0x000928b0)(start, &a, &edge);
                *fraction = _mm_div_ps(nearest, length(delta));
                return true;
            }
        }
    }
    *fraction = best;
    return found;
}
D1_FAITHFUL(00092ef0, segment_polygon_fraction);

D1_GAME_ABI bool strided_polygon_contains_xy(const V* point, const V* margin, int count, int stride,
                                            const void* vertices) {
    const auto vertex = [&](int index) {
        // IMUL uses a 32-bit product, then sign extends the byte displacement.
        const uint32_t product = static_cast<uint32_t>(index) * static_cast<uint32_t>(stride);
        const auto* p = static_cast<const std::byte*>(vertices) + std::bit_cast<int32_t>(product);
        return *reinterpret_cast<const V*>(p);
    };
    int winding = 0;
    for (int i = 0; i < count; ++i) {
        const V a = vertex(i), b = vertex(i == count - 1 ? 0 : i + 1);
        const V py = y(*point);
        const bool starts_below = all(_mm_cmple_ps(y(a), py));
        if (starts_below ? !all(_mm_cmplt_ps(py, y(b))) : !all(_mm_cmple_ps(y(b), py))) continue;
        const V p = _mm_mul_ps(_mm_sub_ps(x(b), x(a)), _mm_sub_ps(py, y(a)));
        const V q = _mm_mul_ps(_mm_sub_ps(y(b), y(a)), _mm_sub_ps(x(*point), x(a)));
        const V side = _mm_sub_ps(p, q);
        if (starts_below) {
            if (all(_mm_cmplt_ps(_mm_sub_ps(_mm_setzero_ps(), *margin), side))) ++winding;
        } else if (all(_mm_cmplt_ps(side, table(0x01ac6320)))) {
            --winding;
        }
    }
    return winding != 0;
}
D1_FAITHFUL(00093220, strided_polygon_contains_xy);

D1_GAME_ABI bool polygon_within_radii(const V* vertices, int count, const V* point, const V* radii) {
    using Contains = D1_GAME_ABI bool(const V*, const V*, int, int, const void*);
    using SegmentMask = D1_GAME_ABI V(const V*, const V*, const V*, const V*);
    const V margin = _mm_setzero_ps();
    if (game_function<Contains>(0x00093220)(point, &margin, count, sizeof(V), vertices)) return true;
    for (int i = 0; i < count; ++i) {
        if (all(game_function<DistanceQuery>(0x00092c00)(&vertices[i], point, radii))) return true;
        const V edge = _mm_sub_ps(vertices[(i + 1) % count], vertices[i]);
        if (all(game_function<SegmentMask>(0x00092b00)(&vertices[i], &edge, point, radii))) return true;
    }
    return false;
}
D1_FAITHFUL(000933c0, polygon_within_radii);

D1_GAME_ABI float point_segment_distance_squared(const float point[3], const float origin[3],
                                                 const float delta[3], float* fraction) {
    using Closest = D1_GAME_ABI void(const float*, const float*, const float*, float*, float*);
    float nearest[3];
    game_function<Closest>(0x000a9b00)(point, origin, delta, nearest, fraction);
    const float dx = nearest[0] - point[0], dy = nearest[1] - point[1], dz = nearest[2] - point[2];
    return (dx * dx + dy * dy) + dz * dz;
}
D1_FAITHFUL(000a9a80, point_segment_distance_squared);

}  // namespace
}  // namespace d1
