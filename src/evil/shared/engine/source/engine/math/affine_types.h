// Shared layout of the 52-byte uniform-scale transform and its basis.
#pragma once
#include <cstddef>

namespace d1::affine {

struct Triple {
    float x, y, z;
};

struct Basis {
    Triple first, second, third;
};

struct Transform {
    float scale;
    Basis basis;
    Triple translation;
};

static_assert(sizeof(Triple) == 12 && offsetof(Triple, y) == 4 && offsetof(Triple, z) == 8);
static_assert(sizeof(Basis) == 36 && offsetof(Basis, second) == 12 && offsetof(Basis, third) == 24);
static_assert(sizeof(Transform) == 52 && offsetof(Transform, basis) == 4 && offsetof(Transform, translation) == 40);

inline float dot(Triple a, Triple b) {
    return (a.x * b.x + a.y * b.y) + a.z * b.z;
}

inline Triple apply(const Basis& m, Triple v) {
    return {(v.x * m.first.x + v.y * m.second.x) + v.z * m.third.x,
            (v.x * m.first.y + v.y * m.second.y) + v.z * m.third.y,
            (v.x * m.first.z + v.y * m.second.z) + v.z * m.third.z};
}

}  // namespace d1::affine
