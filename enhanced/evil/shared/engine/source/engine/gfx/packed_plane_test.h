// Shared by the single-object tests and the 64-byte visibility walk.
#pragma once
#include "engine/gfx/packed_bounds.h"
#include "engine/math/ordered.h"
#include <immintrin.h>

namespace d1::engine::gfx::wide {
__attribute__((target("avx2"))) inline __m256 pair(__m128 lo, __m128 hi) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(lo), hi, 1);
}
struct Planes {
    __m256 x, y, z, offset, ax, ay, az;
    __attribute__((target("avx2"))) explicit Planes(const PackedRenderPlanes& view) {
        const auto& a = view.groups[0];
        const auto& b = view.groups[1];
        x = pair(a.x, b.x);
        y = pair(a.y, b.y);
        z = pair(a.z, b.z);
        offset = pair(a.offset, b.offset);
        // A sign-bit clear would treat subnormals differently under FTZ.
        const auto zero = _mm256_setzero_ps();
        ax = _mm256_max_ps(_mm256_sub_ps(zero, x), x);
        ay = _mm256_max_ps(_mm256_sub_ps(zero, y), y);
        az = _mm256_max_ps(_mm256_sub_ps(zero, z), z);
    }

    struct Test {
        __m256 distance;
        int rejected;
    };
    // P0186 also consumes the last two distances as bit patterns during
    // interval clipping, so NaN operand priority can affect the result.
    template<bool PreservePayload = false>
    __attribute__((target("avx2"))) Test test(const RenderBounds& bounds) const {
        const auto* c = reinterpret_cast<const float*>(&bounds.sphere);
        const auto* e = reinterpret_cast<const float*>(&bounds.extents);
        const auto cx = _mm256_broadcast_ss(c), cy = _mm256_broadcast_ss(c + 1), cz = _mm256_broadcast_ss(c + 2);
        __m256 distance;
        if constexpr (PreservePayload) {
            const auto dx = ordered::mul(x, cx), dy = ordered::mul(y, cy), dz = ordered::mul(z, cz);
            distance = ordered::add(dz, ordered::add(dy, ordered::add(dx, offset)));
        } else {
            const auto dx = _mm256_mul_ps(x, cx), dy = _mm256_mul_ps(y, cy), dz = _mm256_mul_ps(z, cz);
            distance = _mm256_add_ps(dz, _mm256_add_ps(dy, _mm256_add_ps(dx, offset)));
        }
        const auto ex = _mm256_mul_ps(_mm256_broadcast_ss(e), ax);
        const auto ey = _mm256_mul_ps(_mm256_broadcast_ss(e + 1), ay);
        const auto ez = _mm256_mul_ps(_mm256_broadcast_ss(e + 2), az);
        const auto extent = _mm256_add_ps(_mm256_add_ps(ex, ey), ez);
        const auto reach = _mm256_min_ps(extent, _mm256_broadcast_ss(c + 3));
        const auto neg = _mm256_sub_ps(_mm256_setzero_ps(), distance);
        return {distance, _mm256_movemask_ps(_mm256_cmp_ps(reach, neg, _CMP_LT_OS))};
    }
};
}  // namespace d1::engine::gfx::wide
