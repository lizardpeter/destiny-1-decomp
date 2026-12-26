// P0165. Test two strided edges at once. Each edge must still pass all four margin lanes.
#include "d1/image.h"

#include <bit>
#include <cstddef>
#include <immintrin.h>

namespace d1 {
namespace {
using V = __m128;
D1_GAME_ABI __attribute__((target("avx2"))) bool strided_polygon_contains_xy(
    const V* point, const V* margin, int count, int stride, const void* vertices) {
    if (count <= 0) return false;
    const auto vertex = [&](uint32_t index) {
        // The byte offset is a signed 32-bit product, including for reverse traversal.
        const int32_t offset = std::bit_cast<int32_t>(index * uint32_t(stride));
        return *reinterpret_cast<const V*>(static_cast<const std::byte*>(vertices) + offset);
    };
    const __m256 px = _mm256_set1_ps(_mm_cvtss_f32(*point));
    const __m256 py = _mm256_set1_ps(_mm_cvtss_f32(_mm_shuffle_ps(*point, *point, 0x55)));
    const __m256 threshold = _mm256_sub_ps(_mm256_setzero_ps(), _mm256_broadcast_ps(margin));
    const __m256 epsilon = _mm256_broadcast_ps(&image_global<V>(0x01ac6320));
    int winding = 0;
    // The closing edge moves first. The signed integer sum cannot exceed the edge count.
    const V closing = vertex(count - 1);
    __m256 previous = _mm256_broadcast_ps(&closing);
    for (uint32_t i = 0; i < uint32_t(count); i += 2) {
        const V first = vertex(i);
        const bool last = i + 1 == uint32_t(count);
        const __m256 b = _mm256_insertf128_ps(_mm256_castps128_ps256(first), last ? first : vertex(i + 1), 1);
        const __m256 a = _mm256_permute2f128_ps(previous, b, 0x21);
        previous = b;
        const __m256 ay = _mm256_permute_ps(a, 0x55), by = _mm256_permute_ps(b, 0x55);
        const __m256 starts = _mm256_cmp_ps(ay, py, _CMP_LE_OQ);
        const __m256 up = _mm256_and_ps(starts, _mm256_cmp_ps(py, by, _CMP_LT_OQ));
        const __m256 down = _mm256_andnot_ps(starts, _mm256_cmp_ps(by, py, _CMP_LE_OQ));
        if (_mm256_movemask_ps(_mm256_or_ps(up, down)) == 0) continue;
        const __m256 ax = _mm256_permute_ps(a, 0), bx = _mm256_permute_ps(b, 0);
        const __m256 p = _mm256_mul_ps(_mm256_sub_ps(bx, ax), _mm256_sub_ps(py, ay));
        const __m256 q = _mm256_mul_ps(_mm256_sub_ps(by, ay), _mm256_sub_ps(px, ax));
        const __m256 side = _mm256_sub_ps(p, q);
        const int inc = _mm256_movemask_ps(_mm256_and_ps(up, _mm256_cmp_ps(threshold, side, _CMP_LT_OQ)));
        const int dec = _mm256_movemask_ps(_mm256_and_ps(down, _mm256_cmp_ps(side, epsilon, _CMP_LT_OQ)));
        winding += ((inc & 15) == 15) - ((dec & 15) == 15);
        // High nibble all ones. A duplicated last vertex forms a self-edge
        // whose two ordered Y comparisons cannot define a crossing.
        winding += (inc >= 240) - (dec >= 240);
    }
    return winding != 0;
}
D1_ENHANCED(00093220, strided_polygon_contains_xy);
}  // namespace
}  // namespace d1
