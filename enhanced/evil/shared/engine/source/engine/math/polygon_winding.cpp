// P0165. Keep the original four result lanes, using the upper half of an AVX2
// vector for the next edge. The closing edge still goes first.
#include "d1/image.h"
#include "engine/math/ordered.h"
#include <immintrin.h>

namespace d1 {
namespace {
using V = __m128;
using Pair = __m256;
V table(uint64_t va) { return image_global<V>(va); }
#define POLY_INLINE __attribute__((target("avx2"), always_inline)) inline
POLY_INLINE Pair both(V v) { return _mm256_broadcast_ps(&v); }
POLY_INLINE Pair x(Pair v) { return _mm256_permute_ps(v, 0); }
POLY_INLINE Pair y(Pair v) { return _mm256_permute_ps(v, 0x55); }
POLY_INLINE Pair z(Pair v) { return _mm256_permute_ps(v, 0xaa); }

template<bool with_margin>
POLY_INLINE V winding(const V* point, const V* vertices, int count, const V* tolerance, uint64_t mask_va) {
    V sum = _mm_setzero_ps();
    if (count > 0) {
        const Pair zero = _mm256_setzero_ps();
        const Pair mask = both(table(mask_va));
        const V step = table(mask_va + 16);
        const Pair p = _mm256_and_ps(both(*point), mask);
        const Pair margin = with_margin ? both(*tolerance) : zero;
        // P0180. Keep the addition even for a zero margin, as FTZ can affect the result.
        const Pair upper = engine::ordered::add(y(p), margin);
        const Pair lower = with_margin ? _mm256_sub_ps(y(p), margin) : y(p);
        const Pair margin2 = _mm256_mul_ps(margin, margin);
        const Pair sign = both(table(0x01ac6380)), limit = both(table(0x01ac6330));
        Pair previous = _mm256_and_ps(both(vertices[count - 1]), mask);
        for (; count > 0; count -= 2, vertices += 2) {
            const Pair two = count == 1 ? both(*vertices) : _mm256_loadu_ps(reinterpret_cast<const float*>(vertices));
            const Pair b = _mm256_and_ps(two, mask);
            const Pair a = _mm256_permute2f128_ps(previous, b, 0x21);
            previous = b;
            const Pair start = _mm256_cmp_ps(y(a), upper, _CMP_LE_OQ);
            const Pair end = _mm256_cmp_ps(lower, y(b), _CMP_LT_OQ);
            // Only (true,true) or (false,false) can contribute.
            if (_mm256_movemask_ps(_mm256_xor_ps(start, end)) == 255) {
                if (count == 1) break;
                continue;
            }

            const Pair edge = _mm256_sub_ps(b, a), delta = _mm256_sub_ps(p, a);
            const Pair products = _mm256_mul_ps(edge, _mm256_permute_ps(delta, 0x11));
            const Pair cross = _mm256_sub_ps(x(products), y(products));
            const Pair squares = _mm256_mul_ps(edge, edge);
            const Pair length2 = _mm256_add_ps(z(squares), _mm256_add_ps(x(squares), y(squares)));
            const Pair negative = _mm256_sub_ps(zero, length2);
            const Pair magnitude = _mm256_max_ps(negative, _mm256_mul_ps(sign, negative));
            // Each edge independently uses zero distance if all four lanes pass the length test.
            const int small = _mm256_movemask_ps(_mm256_cmp_ps(magnitude, limit, _CMP_LE_OQ));
            Pair distance2 = zero;
            if (small != 255) {
                Pair divisor = length2;
                Pair square = _mm256_mul_ps(cross, cross);
                if ((small & 15) == 15) {
                    square = _mm256_blend_ps(square, zero, 0x0f);
                    divisor = _mm256_blend_ps(divisor, _mm256_set1_ps(1), 0x0f);
                }
                if ((small & 240) == 240) {
                    square = _mm256_blend_ps(square, zero, 0xf0);
                    divisor = _mm256_blend_ps(divisor, _mm256_set1_ps(1), 0xf0);
                }
                distance2 = _mm256_div_ps(square, divisor);
            }
            const Pair side = _mm256_or_ps(_mm256_cmp_ps(zero, cross, _CMP_LE_OQ), _mm256_cmp_ps(distance2, margin2, _CMP_LE_OQ));
            const Pair up = _mm256_and_ps(_mm256_and_ps(start, end), side);
            const Pair skip = _mm256_or_ps(_mm256_or_ps(start, end), side);
            sum = _mm_add_ps(sum, _mm_and_ps(_mm256_castps256_ps128(up), step));
            sum = _mm_sub_ps(sum, _mm_andnot_ps(_mm256_castps256_ps128(skip), step));
            if (count == 1) break;
            sum = _mm_add_ps(sum, _mm_and_ps(_mm256_extractf128_ps(up, 1), step));
            sum = _mm_sub_ps(sum, _mm_andnot_ps(_mm256_extractf128_ps(skip, 1), step));
        }
    }
    const V epsilon = table(0x01ac6320);
    return _mm_or_ps(_mm_cmplt_ps(epsilon, sum), _mm_cmplt_ps(sum, _mm_sub_ps(_mm_setzero_ps(), epsilon)));
}

D1_GAME_ABI __attribute__((target("avx2"))) V polygon_winding_mask(const V* point, const V* vertices, int count) {
    return winding<false>(point, vertices, count, nullptr, 0x016122e0);
}
D1_ENHANCED(000a3cc0, polygon_winding_mask);

D1_GAME_ABI __attribute__((target("avx2"))) V polygon_winding_margin_mask(const V* point, const V* vertices, int count, const V* margin) {
    return winding<true>(point, vertices, count, margin, 0x01612310);
}
D1_ENHANCED(000a3e40, polygon_winding_margin_mask);

V height_of(V v) { return _mm_shuffle_ps(v, v, 0xaa); }
bool all(V condition) {
    // The prism also combines masks with a table entry before testing all four lanes.
    const V zero = _mm_setzero_ps();
    const V inverted = _mm_xor_ps(condition, _mm_cmpeq_ps(zero, zero));
    return _mm_movemask_ps(_mm_cmpeq_ps(inverted, zero)) == 15;
}
D1_GAME_ABI __attribute__((target("avx2"))) bool box_overlaps_polygon_prism(const V bounds[2], const V* vertices, int count, const V* height) {
    const V min_z = height_of(bounds[0]), max_z = height_of(bounds[1]);
    const V base = height_of(vertices[0]), top = _mm_add_ps(base, *height);
    const auto contains = [](V lo, V value, V hi) {
        return _mm_and_ps(_mm_cmple_ps(lo, value), _mm_cmple_ps(value, hi));
    };
    const V ends = _mm_or_ps(contains(min_z, base, max_z), contains(min_z, top, max_z));
    const V faces = _mm_or_ps(contains(base, min_z, top), contains(base, max_z, top));
    if (!all(_mm_or_ps(ends, faces))) return false;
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
            if (all(_mm_or_ps(inside, ignore))) return true;
        }
    }
    // B0326. All four retries see the same first corner and the same vertices.
    return all(winding<false>(bounds, vertices, count, nullptr, 0x01612430));
}
D1_ENHANCED(000a4020, box_overlaps_polygon_prism);
}  // namespace
}  // namespace d1
