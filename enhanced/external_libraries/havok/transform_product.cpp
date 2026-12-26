// P0192. Apply a shared left basis to two columns at a time.
#include "external_libraries/havok/transform_product.h"
#include <cstring>

namespace d1::havok::collision {
namespace {
using engine::ordered::add;
using engine::ordered::mul;
namespace col = transform_column;
#define PRODUCT_AVX2 __attribute__((target("avx2")))

PRODUCT_AVX2 inline __m256 rotate(__m256 x, __m256 y, __m256 z, __m256 columns) {
    const auto a = mul(x, _mm256_permute_ps(columns, 0));
    const auto b = mul(y, _mm256_permute_ps(columns, 0x55));
    const auto c = mul(z, _mm256_permute_ps(columns, 0xaa));
    return add(c, add(a, b));
}

template<bool in_place>
PRODUCT_AVX2 inline void product(__m128* out, const __m128* left, const __m128* right) {
    const auto x = _mm256_broadcast_ps(&left[col::x]);
    const auto y = _mm256_broadcast_ps(&left[col::y]);
    const auto z = _mm256_broadcast_ps(&left[col::z]);
    __m128 p;
    if constexpr (in_place) {
        // The left accumulates in this form. Pair the two independent
        // right inputs with position low, ready for the final addition.
        const auto tz = _mm256_insertf128_ps(_mm256_castps128_ps256(right[col::position]), right[col::z], 1);
        const auto last = rotate(x, y, z, tz);
        out[col::z] = _mm256_extractf128_ps(last, 1);
        p = _mm256_castps256_ps128(last);
    } else {
        // The right can accumulate here. Separate loads avoid reloading
        // the previous call's z and position stores as one wide value.
        const auto a = _mm256_castps256_ps128(x);
        const auto b = _mm256_castps256_ps128(y);
        const auto c = _mm256_castps256_ps128(z);
        const auto t = right[col::position];
        out[col::z] = rotate_column(a, b, c, right[col::z]);
        p = rotate_column(a, b, c, t);
    }
    if (&out[col::y] == &right[col::x]) {
        // A one-column shift feeds each result into the next rotation.
        out[col::y] = _mm256_castps256_ps128(rotate(x, y, z, _mm256_broadcast_ps(&right[col::y])));
        out[col::x] = _mm256_castps256_ps128(rotate(x, y, z, _mm256_broadcast_ps(&right[col::x])));
    } else {
        __m256 xy;
        std::memcpy(&xy, &right[col::x], sizeof xy);
        const auto first = rotate(x, y, z, xy);
        std::memcpy(&out[col::x], &first, sizeof first);
    }
    out[col::position] = in_place ? add(left[col::position], p) : add(p, left[col::position]);
}
}  // namespace

PRODUCT_AVX2 D1_GAME_ABI void transform_product_paired(
        __m128* out, const __m128* left, const __m128* right) {
    product<false>(out, left, right);
}
D1_ENHANCED(00c32d80, transform_product_paired);

PRODUCT_AVX2 D1_GAME_ABI void transform_post_multiply_paired(
        __m128* left, const __m128* right) {
    product<true>(left, left, right);
}
D1_ENHANCED(00c32e60, transform_post_multiply_paired);

}  // namespace d1::havok::collision
