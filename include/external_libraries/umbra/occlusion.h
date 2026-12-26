// Umbra's projected box tests. Names inferred from 00f52740 and its children.
#pragma once
#include "external_libraries/umbra/depth_tile.h"
#include "external_libraries/umbra/frustum_query.h"
#include <algorithm>

namespace umbra::occlusion {
struct Buffer {
    CullCamera camera;
    uint64_t active;
    uint64_t unknown_598;
    DepthTile tiles[16 * 16];
};
struct Planes {
    int32_t count;
    int32_t indices[kMostPlanes];
};
static_assert(offsetof(CullCamera, clip_columns) == 0x40 && offsetof(CullCamera, expansion) == 0x4c0);
static_assert(offsetof(Buffer, active) == 0x590 && offsetof(Buffer, tiles) == 0x5a0);

using Scan = D1_GAME_ABI bool(const Buffer*, const int32_t*, const int32_t*, float);
using Gate = D1_GAME_ABI bool(const CullCamera*, const Planes*, __m128, __m128);
using Test = D1_GAME_ABI bool(const Buffer*, const float*, const float*);
using Query = D1_GAME_ABI uint32_t(const void*, const float*, const float*, uint32_t);

inline __m128 select_corner(const CullCamera& camera, int i, __m128 a, __m128 b) {
    const auto mask = _mm_castsi128_ps(_mm_load_si128(reinterpret_cast<const __m128i*>(camera.farther[i])));
    return _mm_or_ps(_mm_and_ps(mask, a), _mm_andnot_ps(mask, b));
}
__attribute__((target("avx"))) inline __m128 dot(__m128 a, const float* row) {
    auto p = _mm_mul_ps(a, _mm_load_ps(row));
    p = _mm_hadd_ps(p, p);
    return _mm_hadd_ps(p, p);
}
inline __m128 reciprocal(__m128 w) {
    const auto zero = _mm_cmpeq_ps(w, _mm_setzero_ps());
    return _mm_rcp_ps(_mm_or_ps(_mm_andnot_ps(zero, w), _mm_and_ps(zero, _mm_set1_ps(1))));
}
struct Face {
    __m128 x, y, w, dz;
};
inline Face project(const CullCamera& camera, __m128 low, __m128 high) {
    const auto& col = camera.clip_columns;
    const auto x = _mm_load_ps(col[0]), y = _mm_load_ps(col[1]), z = _mm_load_ps(col[2]);
    auto p = _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(low, low, 170), z), _mm_load_ps(col[3]));
    p = _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(low, low, 85), y), p);
    p = _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(low, low, 0), x), p);
    const auto d = _mm_sub_ps(high, low);
    auto q = _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(d, d, 0), x), p);
    const auto dy = _mm_mul_ps(_mm_shuffle_ps(d, d, 85), y);
    auto r = _mm_add_ps(dy, p), s = _mm_add_ps(dy, q);
    // The two unpack stages pair opposite corners first, then adjacent ones.
    _MM_TRANSPOSE4_PS(p, q, s, r);
    return {p, q, r, _mm_mul_ps(_mm_shuffle_ps(d, d, 170), z)};
}
struct alignas(16) Rect { int32_t xy[4]; };
__attribute__((target("avx"))) inline Rect clip(const CullCamera& camera, __m128 bounds) {
    const float bias = 33.f - 32.f * d1::image_global<const float*>(0x01a1ffa8)[8];
    const auto pixels = _mm_add_ps(_mm_mul_ps(bounds, _mm_set1_ps(32)), _mm_setr_ps(32, 32, bias, bias));
    const auto v = _mm_cvttps_epi32(pixels);
    const auto limit = _mm_load_si128(reinterpret_cast<const __m128i*>(camera.clip_bounds));
    Rect result;
    _mm_store_si128(reinterpret_cast<__m128i*>(result.xy),
                    _mm_blend_epi16(_mm_max_epi32(v, limit), _mm_min_epi32(v, limit), 0xf0));
    return result;
}

template<bool All, class Path>
__attribute__((target("avx"), always_inline)) inline bool test_box(const Buffer* b, const float* lo, const float* hi) {
    if (!All && !b->active) return true;
    const auto& c = b->camera;
    const auto pad = _mm_load_ps(c.expansion);
    const auto low = _mm_sub_ps(_mm_setr_ps(lo[0], lo[1], lo[2], 1), pad);
    const auto high = _mm_add_ps(pad, _mm_setr_ps(hi[0], hi[1], hi[2], 1));
    if constexpr (All) {
        if (!Path::inside(&c, nullptr, low, high)) return false;
        if (!b->active) return true;
    }
    const auto corner = select_corner(c, 0, All ? high : low, All ? low : high);
    const auto z = dot(corner, c.to_clip[2]);
    float depth = 0;
    if (_mm_cvtss_f32(z) <= 0) {
        if (!All) return true;
    } else {
        depth = _mm_cvtss_f32(_mm_div_ss(z, dot(corner, c.to_clip[3])));
        if (!All && depth == 0) return true;
        if (All && !(depth >= 0)) depth = 0;
    }
    const auto rect = clip(c, Path::bounds(project(c, low, high)));
    // MINSS handles an unordered depth and raises invalid even when the
    // clipped rectangle is empty. Keep it ahead of the scan's early exit.
    const auto threshold = _mm_min_ss(_mm_set_ss(depth), _mm_set_ss(1.f));
    __asm__ volatile("" : : "x"(threshold));
    return Path::template scan<All>(b, rect.xy, rect.xy + 2, _mm_cvtss_f32(threshold));
}

inline const Buffer* aligned_buffer(const void* storage) {
    return reinterpret_cast<const Buffer*>((reinterpret_cast<uintptr_t>(storage) + 15) & ~uintptr_t{15});
}

template<class Path>
inline uint32_t classify_masked(const Buffer* b, const float* lo, const float* hi, uint32_t flags) {
    if (!Path::any(b, lo, hi)) return 0;
    return (flags & 1) && Path::all(b, lo, hi) ? 3 : 1;
}

template<class Path>
inline uint32_t classify(const void* storage, const float* lo, const float* hi, uint32_t flags) {
    const auto saved = _mm_getcsr();
    _mm_setcsr(saved | _MM_MASK_MASK);
    const auto result = classify_masked<Path>(aligned_buffer(storage), lo, hi, flags);
    _mm_setcsr((_mm_getcsr() & ~_MM_MASK_MASK) | (saved & _MM_MASK_MASK));
    return result;
}
}  // namespace umbra::occlusion
