// P0166. Compose the 52-byte transforms used by the camera and player-control code.
#include "evil/shared/engine/source/engine/math/affine_types.h"
#include "engine/math/ordered.h"
#include "d1/image.h"
#include <cstring>

namespace d1::affine {
namespace {
using namespace engine::ordered;
#define COMPOSE_INLINE __attribute__((target("avx2"), always_inline)) inline
// Every triple has a float immediately before it. This also works at the
// end of the 52-byte record, without loading any byte after the record.
COMPOSE_INLINE __m128 block(const Transform* t, int column) {
    __m128 v;
    std::memcpy(&v, reinterpret_cast<const char*>(t) + 12 * column, 16);
    return v;
}
COMPOSE_INLINE void store(Transform* t, int column, __m128 v) {
    std::memcpy(reinterpret_cast<char*>(t) + 12 * column, &v, 16);
}
COMPOSE_INLINE __m256 pair(__m128 a, __m128 b) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(a), b, 1);
}
template<bool first> COMPOSE_INLINE __m256 term(__m256 a, __m256 b) {
    if constexpr (first) {
        // The original uses the reversed multiply for column zero's Y and Z.
        return mul(_mm256_blend_ps(a, b, 0x0c), _mm256_blend_ps(b, a, 0x0c));
    }
    return mul(a, b);
}
template<bool first> COMPOSE_INLINE __m256 apply_pair(__m256 x, __m256 y, __m256 z, __m256 v) {
    const auto a = term<first>(x, _mm256_permute_ps(v, 0x55));
    const auto b = term<first>(y, _mm256_permute_ps(v, 0xaa));
    const auto c = term<first>(z, _mm256_permute_ps(v, 0xff));
    return add(add(a, b), c);
}
#undef COMPOSE_INLINE
}
__attribute__((target("avx2"))) D1_GAME_ABI void compose_wide(const Transform* a, const Transform* b, Transform* out) {
    const auto col0 = block(a, 0), col1 = block(a, 1), col2 = block(a, 2);
    // Duplicate X in the unused lane. Multiplying a neighboring scale or
    // translation there could otherwise raise a spurious FP exception.
    const auto x = _mm256_permute_ps(pair(col0, col0), 0xe5);
    const auto y = _mm256_permute_ps(pair(col1, col1), 0xe5);
    const auto z = _mm256_permute_ps(pair(col2, col2), 0xe5);
    const auto first = apply_pair<true>(x, y, z, pair(block(b, 0), block(b, 1)));
    const auto last = apply_pair<false>(x, y, z, pair(block(b, 2), block(b, 3)));
    const auto scale = _mm_permute_ps(col0, 0);
    const auto translation = add(_mm_permute_ps(block(a, 3), 0xe5), mul(scale, _mm256_extractf128_ps(last, 1)));

    // Write backwards so the unused lane is overwritten by the preceding
    // triple. All basis and translation inputs have been read.
    store(out, 3, translation);
    store(out, 2, _mm256_castps256_ps128(last));
    store(out, 1, _mm256_extractf128_ps(first, 1));
    const auto col = _mm256_castps256_ps128(first);
    std::memcpy(&out->basis.first, reinterpret_cast<const char*>(&col) + 4, sizeof(Triple));
    // Like the original, read the scales after all other output stores.
    const auto product = mul(_mm_set1_ps(a->scale), _mm_set1_ps(b->scale));
    out->scale = _mm_cvtss_f32(product);
}
D1_ENHANCED(000a7d00, compose_wide);
}
