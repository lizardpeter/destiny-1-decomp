// Havok transform columns, PS4 01.33. The first three form a basis and
// the last is a position. All four lanes of each column are observable.
#pragma once

#include <cstddef>
#include "d1/image.h"
#include "engine/math/ordered.h"

namespace d1::havok::collision {

// These are views on arrays of aligned columns. Calls can overlap by
// one column, so treating the arguments as disjoint structs is unsafe.
namespace transform_column { enum : size_t { x, y, z, position }; }
static_assert(sizeof(__m128) * transform_column::position == 0x30);
using Product = D1_GAME_ABI void(__m128*, const __m128*, const __m128*);
using PostMultiply = D1_GAME_ABI void(__m128*, const __m128*);
Product transform_product;
Product transform_product_paired;
PostMultiply transform_post_multiply;
PostMultiply transform_post_multiply_paired;

__attribute__((target("avx"))) inline __m128 rotate_column(__m128 x, __m128 y, __m128 z, __m128 column) {
    using engine::ordered::add;
    using engine::ordered::mul;
    const auto a = mul(x, _mm_permute_ps(column, 0));
    const auto b = mul(y, _mm_permute_ps(column, 0x55));
    const auto c = mul(z, _mm_permute_ps(column, 0xaa));
    return add(c, add(a, b));
}

}  // namespace d1::havok::collision
