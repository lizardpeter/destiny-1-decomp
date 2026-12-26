// 00c975c0. Descend through transform shapes, making one collision body and motion per child.
// The caller provides room for the chain. ECX is 4 in 00cb6d80 but is never read here.
// Names and source path are proposals. See docs/havok-transform.md.
#include "external_libraries/havok/transform_chain.h"

namespace d1::havok::collision {
namespace {
__attribute__((target("avx"))) inline __m128 rotate(const Motion& m, __m128 v) {
    const auto x = mul(m.basis[0], _mm_permute_ps(v, 0));
    const auto y = mul(m.basis[1], _mm_permute_ps(v, 0x55));
    const auto z = mul(m.basis[2], _mm_permute_ps(v, 0xaa));
    return add(z, add(x, y));
}
__attribute__((target("avx"))) inline __m128 product(__m128 a, __m128 b) {
    const auto aw = _mm_permute_ps(a, 0xff), bw = _mm_permute_ps(b, 0xff);
    const auto w = _mm_sub_ps(mul(aw, bw), _mm_dp_ps(a, b, 0x7f));
    const auto cross = _mm_sub_ps(mul(a, _mm_permute_ps(b, 0xc9)), mul(b, _mm_permute_ps(a, 0xc9)));
    const auto xyz = add(mul(a, bw), add(mul(aw, b), _mm_permute_ps(cross, 0xc9)));
    return _mm_blend_ps(xyz, w, 8);
}
}  // namespace

__attribute__((target("avx"))) D1_GAME_ABI const Body* unwrap_transforms(
        const Body* parent, Body* bodies, Motion* motions, int32_t, uint8_t* flag) {
    while (parent->shape->type == kTransform) {
        const Shape& s = *parent->shape;
        const Motion& m = *parent->motion;
        Motion& out = *motions++;
        const auto rotated = rotate(m, s.position);
        out.position = rotated;
        for (int i = 2; i >= 0; --i) out.basis[i] = rotate(m, s.basis[i]);
        out.position = add(rotated, m.position);
        out.unknown_40[0] = m.unknown_40[0];
        out.unknown_40[1] = m.unknown_40[1];
        out.rotation[0] = product(m.rotation[0], s.rotation);
        out.rotation[1] = product(m.rotation[1], s.rotation);
        out.center = local_center(m, s);
        out.unknown_90 = m.unknown_90;
        out.unknown_a0 = m.unknown_a0;
        bodies->parent = parent;
        bodies->motion = &out;
        bodies->shape = s.child;
        bodies->key = 0;
        *flag = 8;
        parent = bodies++;
    }
    return parent;
}
D1_FAITHFUL(00c975c0, unwrap_transforms);

}  // namespace d1::havok::collision
