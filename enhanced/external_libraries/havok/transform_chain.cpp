// P0157. Each link depends on the one before it. Its four columns and two quaternion products
// are independent, so do them in pairs without changing the order of operations within a lane.
#include "external_libraries/havok/transform_chain.h"
#include <cstring>

namespace d1::havok::collision {
namespace {
#define WIDE __attribute__((target("avx2")))
WIDE inline __m256 pair(__m128 a, __m128 b) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(a), b, 1);
}
WIDE inline __m256 rotate(__m256 x, __m256 y, __m256 z, __m256 v) {
    const auto xy = add(mul(x, _mm256_permute_ps(v, 0)), mul(y, _mm256_permute_ps(v, 0x55)));
    return add(mul(z, _mm256_permute_ps(v, 0xaa)), xy);
}
WIDE inline __m256 product(__m256 a, __m256 b) {
    const auto aw = _mm256_permute_ps(a, 0xff), bw = _mm256_permute_ps(b, 0xff);
    const auto w = _mm256_sub_ps(mul(aw, bw), _mm256_dp_ps(a, b, 0x7f));
    const auto cross = _mm256_sub_ps(mul(a, _mm256_permute_ps(b, 0xc9)),
                                    mul(b, _mm256_permute_ps(a, 0xc9)));
    const auto xyz = add(mul(a, bw), add(mul(aw, b), _mm256_permute_ps(cross, 0xc9)));
    return _mm256_blend_ps(xyz, w, 0x88);
}

}  // namespace

WIDE D1_GAME_ABI const Body* unwrap_transforms_paired(const Body* parent, Body* bodies, Motion* motions, int32_t, uint8_t* flag) {
    const Shape* shape = parent->shape;
    if (shape->type != kTransform) return parent;
    const Motion* motion = parent->motion;
    do {
        const Shape& s = *shape;
        const Motion& m = *motion;
        Motion& out = *motions++;
        const auto x = pair(m.basis[0], m.basis[0]), y = pair(m.basis[1], m.basis[1]), z = pair(m.basis[2], m.basis[2]);
        const auto a = rotate(x, y, z, pair(s.basis[0], s.basis[1]));
        const auto b = rotate(x, y, z, pair(s.basis[2], s.position));
        std::memcpy(out.basis, &a, sizeof a);
        out.basis[2] = _mm256_castps256_ps128(b);
        out.position = add(_mm256_extractf128_ps(b, 1), m.position);
        std::memcpy(out.unknown_40, m.unknown_40, sizeof out.unknown_40);
        __m256 rotations;
        std::memcpy(&rotations, m.rotation, sizeof rotations);
        const auto q = product(rotations, pair(s.rotation, s.rotation));
        std::memcpy(out.rotation, &q, sizeof q);
        out.center = local_center(m, s);
        out.unknown_90 = m.unknown_90;
        out.unknown_a0 = m.unknown_a0;
        shape = s.child;
        motion = &out;
        bodies->shape = shape;
        bodies->key = 0;
        bodies->motion = &out;
        bodies->parent = parent;
        parent = bodies++;
        *flag = 8;
    } while (shape->type == kTransform);
    return parent;
}
D1_ENHANCED(00c975c0, unwrap_transforms_paired);

}  // namespace d1::havok::collision
