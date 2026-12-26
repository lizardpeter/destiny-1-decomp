// Segment from a point to the center of an object's bounds, tested against
// spheres from 0064e680. Names and path are proposals.
#pragma once

#include <immintrin.h>
#include <cstddef>
#include "d1/image.h"

namespace d1::omaha {

struct SphereList {
    const __m128* spheres;
    const int32_t* count;
    int32_t capacity;
};
static_assert(offsetof(SphereList, count) == 8 && offsetof(SphereList, capacity) == 16);

struct ObjectWithBounds {
    uint8_t unknown_00[0x60];
    __m128 sphere;
};
static_assert(offsetof(ObjectWithBounds, sphere) == 0x60);

inline __m128 object_center(int32_t handle) {
    const uint32_t stride = image_global<uint32_t>(0x02692230);
    const uint8_t* base = image_global<const uint8_t*>(0x02692228);
    const auto* object = reinterpret_cast<const ObjectWithBounds*>(base + uint32_t(handle & 0x1fff) * stride);
    return _mm_or_ps(_mm_and_ps(object->sphere, image_global<__m128>(0x01643ff0)), image_global<__m128>(0x01644000));
}

// 0064e890. Checks the farther quadratic root, including the endpoints.
D1_GAME_ABI bool segment_exits_sphere(const __m128* point, int32_t handle, const SphereList* list);

}  // namespace d1::omaha
