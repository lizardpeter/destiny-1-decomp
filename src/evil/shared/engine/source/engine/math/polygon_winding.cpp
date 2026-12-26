// Packed winding tests. Proposed names and source path.
#include <xmmintrin.h>

#include "d1/image.h"
#include "engine/math/ordered.h"

namespace d1 {
namespace {
using V = __m128;
V table(uint64_t va) { return image_global<V>(va); }
V x(V v) { return _mm_shuffle_ps(v, v, 0); }
V y(V v) { return _mm_shuffle_ps(v, v, 0x55); }
V z(V v) { return _mm_shuffle_ps(v, v, 0xaa); }

bool all_true(V condition) {
    const V zero = _mm_setzero_ps();
    const V inverted = _mm_xor_ps(condition, _mm_cmpeq_ps(zero, zero));
    return _mm_movemask_ps(_mm_cmpeq_ps(inverted, zero)) == 15;
}

// Winding increments and projection masks are separate constants at each call site.
template <bool WithMargin>
V winding(const V* point, const V* vertices, int count, const V* tolerance, uint64_t mask_va) {
    const V zero = _mm_setzero_ps();
    V sum = zero;
    if (count > 0) {
        const V mask = table(mask_va), step = table(mask_va + 16);
        const V p = _mm_and_ps(*point, mask);
        const V margin = WithMargin ? *tolerance : zero;
        // 000a3ce2 adds even a zero margin. FTZ can change a subnormal upper bound.
        const V upper = engine::ordered::add(y(p), margin);
        const V lower = WithMargin ? _mm_sub_ps(y(p), margin) : y(p);
        const V margin2 = _mm_mul_ps(margin, margin);
        const V sign = table(0x01ac6380), limit = table(0x01ac6330);
        V a = _mm_and_ps(vertices[count - 1], mask);
        for (int i = 0; i < count; ++i) {
            const V b = _mm_and_ps(vertices[i], mask);
            const V edge = _mm_sub_ps(b, a), delta = _mm_sub_ps(p, a);
            const V products = _mm_mul_ps(edge, _mm_shuffle_ps(delta, delta, 0x11));
            const V cross = x(_mm_sub_ss(products, y(products)));
            const V squares = _mm_mul_ps(edge, edge);
            const V length2 = _mm_add_ps(z(squares), _mm_add_ps(x(squares), y(squares)));
            const V negative = _mm_sub_ps(zero, length2);
            const V magnitude = _mm_max_ps(negative, _mm_mul_ps(sign, negative));
            V distance2 = zero;
            if (!all_true(_mm_cmple_ps(magnitude, limit)))
                distance2 = _mm_div_ps(_mm_mul_ps(cross, cross), length2);

            const V start = _mm_cmple_ps(y(a), upper);
            const V end = _mm_cmplt_ps(lower, y(b));
            const V side = _mm_or_ps(_mm_cmple_ps(zero, cross), _mm_cmple_ps(distance2, margin2));
            const V up = _mm_and_ps(_mm_and_ps(start, end), side);
            const V skip_down = _mm_or_ps(_mm_or_ps(start, end), side);
            sum = _mm_add_ps(sum, _mm_and_ps(up, step));
            sum = _mm_sub_ps(sum, _mm_andnot_ps(skip_down, step));
            a = b;
        }
    }
    const V epsilon = table(0x01ac6320);
    return _mm_or_ps(_mm_cmplt_ps(epsilon, sum), _mm_cmplt_ps(sum, _mm_sub_ps(zero, epsilon)));
}

D1_GAME_ABI V polygon_winding_mask(const V* point, const V* vertices, int count) {
    return winding<false>(point, vertices, count, nullptr, 0x016122e0);
}
D1_FAITHFUL(000a3cc0, polygon_winding_mask);

D1_GAME_ABI V polygon_winding_margin_mask(const V* point, const V* vertices, int count, const V* margin) {
    return winding<true>(point, vertices, count, margin, 0x01612310);
}
D1_FAITHFUL(000a3e40, polygon_winding_margin_mask);

D1_GAME_ABI bool box_overlaps_polygon_prism(const V bounds[2], const V* vertices, int count, const V* height) {
    const V min_z = z(bounds[0]), max_z = z(bounds[1]);
    const V base = z(vertices[0]), top = _mm_add_ps(base, *height);
    const auto contains = [](V lo, V value, V hi) {
        return _mm_and_ps(_mm_cmple_ps(lo, value), _mm_cmple_ps(value, hi));
    };
    const V ends = _mm_or_ps(contains(min_z, base, max_z), contains(min_z, top, max_z));
    const V faces = _mm_or_ps(contains(base, min_z, top), contains(base, max_z, top));
    if (!all_true(_mm_or_ps(ends, faces))) return false;

    if (count > 0) {
        const V fill = table(0x01612400);
        const auto flat = [&](V v) { return _mm_or_ps(_mm_shuffle_ps(v, _mm_setzero_ps(), 4), fill); };
        const V a = _mm_add_ps(flat(bounds[0]), table(0x01612420));
        const V b = _mm_add_ps(flat(bounds[1]), table(0x01612410));
        const V pad = table(0x01ac6300), ignore = table(0x01ac62b0);
        const V lo = _mm_sub_ps(_mm_min_ps(a, b), pad), hi = _mm_add_ps(_mm_max_ps(a, b), pad);
        for (int i = 0; i < count; ++i) {
            const V v = flat(vertices[i]);
            const V inside = _mm_and_ps(_mm_cmplt_ps(lo, v), _mm_cmplt_ps(v, hi));
            if (all_true(_mm_or_ps(inside, ignore))) return true;
        }
    }

    // B0326: up to four attempts, always using the same first corner.
    for (int i = 0; i < 4; ++i)
        if (all_true(winding<false>(bounds, vertices, count, nullptr, 0x01612430))) return true;
    return false;
}
D1_FAITHFUL(000a4020, box_overlaps_polygon_prism);

}  // namespace
}  // namespace d1
