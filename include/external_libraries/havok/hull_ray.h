// hkpConvexVerticesShape +30 and its GSK support fallback.
// Proposed names and layouts in docs/havok-hull-ray.md.
#pragma once
#include <array>
#include <bit>
#include "external_libraries/havok/convex_vertices.h"

namespace d1::havok::collision {
struct HullRay { __m128 from, to; };
struct RayHit {
    __m128 normal;
    float fraction;
    uint8_t unknown_14[12];
    int32_t keys[8];
    int32_t level;
};
static_assert(sizeof(HullRay) == 32 && offsetof(HullRay, to) == 16);
static_assert(offsetof(RayHit, normal) == 0 && offsetof(RayHit, fraction) == 0x10 &&
              offsetof(RayHit, keys) == 0x20 && offsetof(RayHit, level) == 0x40);

using HullRayCast = D1_GAME_ABI uint8_t(const ConvexVertices*, const HullRay*, RayHit*);
struct GskPoints { const __m128* data; int32_t count; };
static_assert(offsetof(GskPoints, data) == 0 && offsetof(GskPoints, count) == 8);
using GskSupport = D1_GAME_ABI void(void*, const GskPoints*, const __m128*, void*, void*,
                                    __m128*, __m128*, __m128*);
GskSupport gsk_ray_support, gsk_ray_support_paired;

HullRayCast cast_hull_ray, cast_hull_ray_paired;

namespace hull_ray {
struct Event { const char* name; uint32_t cycles, unknown_0c; };
struct Monitor {
    uint8_t unknown_00[8];
    Event* next;
    uint8_t unknown_10[8];
    Event* limit;
};
static_assert(sizeof(Event) == 16 && offsetof(Event, cycles) == 8);
static_assert(offsetof(Monitor, next) == 8 && offsetof(Monitor, limit) == 0x18);
inline void mark(uint64_t label) {
    const auto slot = uintptr_t(guest_thread_pointer()) + image_global<int64_t>(0x01a1f290);
    auto* monitor = *reinterpret_cast<Monitor**>(slot);
    if (monitor->next < monitor->limit) {
        monitor->next->name = &image_global<char>(label);
        monitor->next->cycles = uint32_t(__builtin_ia32_rdtsc());
        ++monitor->next;
    }
}

struct Timer {
    explicit Timer(bool planes) { mark(planes ? 0x0169fd5b : 0x0169fd44); }
    ~Timer() { mark(0x01664393); }
};

__attribute__((target("avx"))) inline HullRay segment(const HullRay& ray, float limit) {
    const auto one = image_global<__m128>(0x0291eb20);
    const auto dir = _mm_blend_ps(_mm_sub_ps(ray.to, ray.from), one, 8);
    const auto end = _mm_add_ps(ray.from, _mm_mul_ps(dir, _mm_set1_ps(limit)));
    return {_mm_blend_ps(ray.from, one, 8), _mm_blend_ps(end, one, 8)};
}

struct GskRay {
    __m128 from, delta, transform[4], parameters;
};
struct GskHit { __m128 normal, fraction; };
static_assert(sizeof(GskRay) == 0x70 && offsetof(GskRay, delta) == 0x10 &&
              offsetof(GskRay, transform) == 0x20 && offsetof(GskRay, parameters) == 0x60);
static_assert(sizeof(GskHit) == 32 && offsetof(GskHit, fraction) == 16);
inline uint8_t gsk(const ConvexVertices* hull, const HullRay* ray, RayHit* out) {
    const float r = hull->radius + 0.001f;
    const GskRay in{ray->from, _mm_sub_ps(ray->to, ray->from),
                    {image_global<__m128>(0x0291ecc0), image_global<__m128>(0x0291ecd0),
                     image_global<__m128>(0x0291ece0), _mm_setzero_ps()},
                    _mm_setr_ps(hull->radius, r * r, 0, 0)};
    GskHit hit{_mm_setzero_ps(), _mm_set1_ps(out->fraction)};
    using Cast = D1_GAME_ABI uint8_t(const VertexGroup*, int32_t, const GskRay*, GskHit*);
    const auto result = game_function<Cast>(0x00c9cbe0)(hull->groups, hull->vertex_count, &in, &hit);
    if (result) {
        out->normal = hit.normal;
        out->fraction = _mm_cvtss_f32(hit.fraction);
        out->keys[out->level] = -1;
    }
    return result;
}

struct Clip {
    __m128 enter = image_global<__m128>(0x0291eb00);
    __m128 leave = image_global<__m128>(0x0291eb30);
    __m128i ids = _mm_setzero_si128();

    __attribute__((target("avx"))) bool update(__m128 from, __m128 to, __m128i planes) {
        const auto a = _mm_cmple_ps(_mm_setzero_ps(), from);
        const auto b = _mm_cmple_ps(_mm_setzero_ps(), to);
        if (_mm_movemask_ps(_mm_and_ps(a, b))) return false;
        const auto delta = _mm_sub_ps(from, to);
        const auto inv = _mm_rcp_ps(delta);
        const auto scale = _mm_mul_ps(inv, _mm_sub_ps(_mm_set1_ps(2), _mm_mul_ps(inv, delta)));
        const auto t = _mm_mul_ps(from, scale);
        const auto earlier = _mm_andnot_ps(a, _mm_and_ps(b, _mm_cmplt_ps(t, leave)));
        const auto later = _mm_andnot_ps(b, _mm_and_ps(a, _mm_cmplt_ps(enter, t)));
        leave = _mm_blendv_ps(leave, t, earlier);
        enter = _mm_blendv_ps(enter, t, later);
        ids = _mm_blendv_epi8(ids, planes, _mm_castps_si128(later));
        return true;
    }

    uint8_t finish(const __m128* planes, float limit, RayHit* out) const {
        const auto upper = _mm_min_ps(_mm_shuffle_ps(leave, leave, 0x4e), leave);
        const auto lower = _mm_max_ps(_mm_shuffle_ps(enter, enter, 0x4e), enter);
        const auto last = _mm_min_ps(upper, _mm_shuffle_ps(upper, upper, 0xb1));
        const auto first = _mm_max_ps(lower, _mm_shuffle_ps(lower, lower, 0xb1));
        if (!_mm_movemask_ps(_mm_and_ps(_mm_cmple_ps(first, last), _mm_cmple_ps(_mm_setzero_ps(), first))))
            return 0;
        // 00c698c3 compares (0,1) and (2,3) then the pair winners, choosing the second on ties.
        const int ab = enter[0] <= enter[1] ? 1 : 0;
        const int cd = enter[2] <= enter[3] ? 3 : 2;
        const int lane = enter[ab] <= enter[cd] ? cd : ab;
        const auto indices = std::bit_cast<std::array<int32_t, 4>>(ids);
        out->normal = planes[indices[lane]];
        out->fraction = limit * _mm_cvtss_f32(first);
        out->keys[out->level] = -1;
        return 1;
    }
};

inline __m128i plane_ids(int i) { return _mm_setr_epi32(i, i + 1, i + 2, i + 3); }

}  // namespace hull_ray
}  // namespace d1::havok::collision
