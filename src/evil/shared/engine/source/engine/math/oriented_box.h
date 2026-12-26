// Packed center, half extents and three axes (000a44c0, 000a4520, 000a4610).
#pragma once
#include <cstddef>
#include <xmmintrin.h>

namespace d1::bounds {
struct OrientedBox {
    __m128 center, extents, axes[3];
};
static_assert(sizeof(OrientedBox) == 80 && offsetof(OrientedBox, extents) == 16 && offsetof(OrientedBox, axes) == 32);
}  // namespace d1::bounds
