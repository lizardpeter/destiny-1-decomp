// Collision body, motion and transform shape as used by 00c975c0. Field names and paths are proposals.
#pragma once

#include <immintrin.h>
#include <cstddef>
#include <cstdint>
#include "d1/image.h"

namespace d1::havok::collision {

// 019f61e0, 019f61e8: 14, TRANSFORM. See docs/havok-transform.md.
constexpr uint8_t kTransform = 14;

struct Shape {
    uint8_t unknown_00[12], type, unknown_0d[19];
    const Shape* child;
    uint8_t unknown_28[8];
    __m128 rotation, basis[3], position;
};
struct Motion {
    __m128 basis[3], position, unknown_40[2], rotation[2], center, unknown_90;
    float unknown_a0;
    uint8_t unknown_a4[12];
};
struct Body {
    const Shape* shape;
    uint32_t key;
    uint8_t unknown_0c[4];
    const Motion* motion;
    const Body* parent;
};
static_assert(offsetof(Shape, type) == 0xc && offsetof(Shape, child) == 0x20 &&
              offsetof(Shape, rotation) == 0x30 && offsetof(Shape, position) == 0x70);
static_assert(offsetof(Motion, rotation) == 0x60 && offsetof(Motion, center) == 0x80 &&
              offsetof(Motion, unknown_a0) == 0xa0 && sizeof(Motion) == 0xb0);
static_assert(offsetof(Body, key) == 8 && offsetof(Body, motion) == 0x10 &&
              offsetof(Body, parent) == 0x18 && sizeof(Body) == 0x20);
using Chain = D1_GAME_ABI const Body*(const Body*, Body*, Motion*, int32_t, uint8_t*);

Chain unwrap_transforms;
Chain unwrap_transforms_paired;

// The left input supplies the payload if both are NaNs. Ordinary intrinsics
// permit swapping commutative inputs, even with contraction disabled.
// VEX3 prevents LLVM shortening VEX prefixes by swapping high and low register arguments.
template<class V> __attribute__((target("avx"))) inline V add(V a, V b) {
    V result;
    __asm__("%{vex3%} vaddps {%2, %1, %0|%0, %1, %2}" : "=x"(result) : "x"(a), "x"(b));
    return result;
}
template<class V> __attribute__((target("avx"))) inline V mul(V a, V b) {
    V result;
    __asm__("%{vex3%} vmulps {%2, %1, %0|%0, %1, %2}" : "=x"(result) : "x"(a), "x"(b));
    return result;
}

// Map the center back to the child's frame. Preserve the three masked dots and their positive zero in w.
__attribute__((target("avx"))) inline __m128 local_center(const Motion& m, const Shape& s) {
    const auto d = _mm_sub_ps(m.center, s.position);
    return _mm_or_ps(_mm_or_ps(_mm_dp_ps(d, s.basis[0], 0x71), _mm_dp_ps(d, s.basis[1], 0x72)),
                     _mm_dp_ps(d, s.basis[2], 0x74));
}

}  // namespace d1::havok::collision
