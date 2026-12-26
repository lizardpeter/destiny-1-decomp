#include "external_libraries/havok/transform_product.h"

namespace d1::havok::collision {
namespace {
using engine::ordered::add;
namespace col = transform_column;

// Keep the order z, y, x. A store can change the next input column.
template<bool in_place>
__attribute__((target("avx"))) inline void product(
        __m128* out, const __m128* left, const __m128* right) {
    const auto x = left[col::x], y = left[col::y], z = left[col::z];
    const auto t = right[col::position];
    out[col::z] = rotate_column(x, y, z, right[col::z]);
    const auto p = rotate_column(x, y, z, t);
    out[col::y] = rotate_column(x, y, z, right[col::y]);
    out[col::x] = rotate_column(x, y, z, right[col::x]);
    // The in-place variant adds the old position first at 00c32efe.
    out[col::position] = in_place ? add(left[col::position], p) : add(p, left[col::position]);
}
}  // namespace

__attribute__((target("avx"))) D1_GAME_ABI void transform_product(
        __m128* out, const __m128* left, const __m128* right) {
    product<false>(out, left, right);
}
D1_FAITHFUL(00c32d80, transform_product);

__attribute__((target("avx"))) D1_GAME_ABI void transform_post_multiply(
        __m128* left, const __m128* right) {
    product<true>(left, left, right);
}
D1_FAITHFUL(00c32e60, transform_post_multiply);

}  // namespace d1::havok::collision
