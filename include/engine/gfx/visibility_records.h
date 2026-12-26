// The 64-byte records walked by 0083d2c0. Names are proposed.
#pragma once
#include "engine/gfx/packed_bounds.h"
#include "engine/gfx/visibility_append.h"

namespace d1::engine::gfx::visibility {
struct Record {
    RenderBounds bounds;
    uint32_t unknown20, id, layers;
    float displacement;
    uint16_t group;
    uint8_t bits, channels;
    uint8_t unknown34[12];
};
static_assert(sizeof(Record) == 64 && offsetof(Record, group) == 0x30);
struct Records {
    uint64_t unknown;
    const Record* data;
    uint32_t count, unknown14;
};
static_assert(offsetof(Records, count) == 0x10);

// 0083ceb0 takes a scene and a job. Its view starts at job+0x10,
// and the output lists and statistics share a single allocation.
struct SceneRecords {
    uint8_t unknown00[5], skip_planes, unknown06[0x12];
    int32_t entry;
    uint8_t entries[0x8c];
    Records spans[3];
};
static_assert(offsetof(SceneRecords, entry) == 0x18 && offsetof(SceneRecords, spans) == 0xa8);

struct Job {
    uint8_t unknown00[0x10], view[0x80];
    __m128 direction;
    uint8_t unknowna0[0x310];
    RenderPlanes planes;
    uint8_t unknown420[0x20];
    uint32_t flags, kind, unknown448;
    uint8_t channels, unknown44d[3];
    uint32_t layers;
    uint8_t unknown454[0x2c];
    List lists[2];
    uint8_t unknown4b0[0x28];
    const void* occlusion;
    uint8_t unknown4e0[0x20];
    uint32_t passed, extra, unknown508, considered;
    uint8_t unknown510[0x18];
    uint64_t timing[2];
    uint8_t unknown538[0x38];
    uint16_t counters[19];
    uint8_t unknown596[0x2a];
    uint8_t groups[0x1000];  // next bitset at +0x15c0 (0083cd72)
};
static_assert(offsetof(Job, direction) == 0x90 && offsetof(Job, planes) == 0x3b0);
static_assert(offsetof(Job, flags) == 0x440 && offsetof(Job, channels) == 0x44c);
static_assert(offsetof(Job, layers) == 0x450 && offsetof(Job, lists) == 0x480);
static_assert(offsetof(Job, occlusion) == 0x4d8 && offsetof(Job, passed) == 0x500);
static_assert(offsetof(Job, timing) == 0x528 && offsetof(Job, counters) == 0x570);
static_assert(offsetof(Job, groups) == 0x5c0);
using Walk = D1_GAME_ABI void(const SceneRecords*, Job*, const void*);
using CountExtra = D1_GAME_ABI void(const SceneRecords*, const RenderPlanes*, uint32_t, uint32_t*, uint32_t*);

using Filter = D1_GAME_ABI uint32_t(uint32_t, uint32_t, uint32_t, const Records*, const __m128*,
                                    uint32_t, const uint32_t*, const PackedRenderPlanes*, const void*,
                                    const uint8_t*, uint8_t*);
using Occlusion = D1_GAME_ABI uint32_t(const void*, const float*, const float*, uint32_t);
using Channel = D1_GAME_ABI uint32_t(uint32_t);

inline unsigned filter_mode(uint32_t planes, uint32_t shift, uint32_t notify, const void* occlusion) {
    return (unsigned(uint8_t(planes)) << 3) | (unsigned(uint8_t(shift)) << 2) |
           (unsigned(uint8_t(notify)) << 1) | unsigned(occlusion != nullptr);
}

inline bool selected(const Record& r, uint8_t channels, const uint32_t* layers) {
    return (!channels || (channels & r.channels)) && (r.layers & *layers & 0x7ffff);
}

// This mask is filled at runtime. Preserve the selected bits of the input
// even when the shift has a different sign of zero or a NaN payload.
__attribute__((target("avx"))) inline RenderBounds shifted(const Record& r, const __m128* direction) {
    const auto keep = image_global<__m128>(0x01ac62b0);
    const auto xyz = image_global<__m128>(0x016639c0);
    const auto center = _mm_or_ps(_mm_and_ps(r.bounds.sphere, xyz), image_global<__m128>(0x016639d0));
    const auto delta = ordered::mul(_mm_set1_ps(r.displacement), *direction);
    const auto moved = ordered::add(center, _mm_and_ps(delta, xyz));
    return {_mm_or_ps(_mm_and_ps(keep, r.bounds.sphere), _mm_andnot_ps(keep, moved)), r.bounds.extents};
}

__attribute__((target("avx"))) inline bool occlusion_passes(const void* query, const RenderBounds& b) {
    const auto center = _mm_or_ps(_mm_and_ps(b.sphere, image_global<__m128>(0x016639c0)), image_global<__m128>(0x016639d0));
    const auto lo = _mm_sub_ps(center, b.extents);
    const auto hi = ordered::add(b.extents, center);
    return game_function<Occlusion>(0x00f52740)(query, reinterpret_cast<const float*>(&lo),
                                               reinterpret_cast<const float*>(&hi), 0) != 0;
}

// The loop counts an object and sets its group bits even when the list
// itself is full or the distance test in 00837380 declines the insertion.
inline void submit(const Record& r, const RenderBounds& b, const uint8_t* view, uint8_t* state, unsigned mode) {
    game_function<Choose>(0x00837530)(state, r.id, view, reinterpret_cast<const uint8_t*>(&b.sphere),
                                      r.channels, r.group, r.bits, 0);
    state[offsetof(Job, groups) - offsetof(Job, lists) + r.group] |= r.bits;
    if ((mode & 10) == 10) game_function<Channel>(0x007c9830)(2);
}
}  // namespace d1::engine::gfx::visibility
