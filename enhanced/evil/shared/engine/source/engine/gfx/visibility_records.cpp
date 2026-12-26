// P0188. Keep a single set of eight plane coefficients for a record span.
#include "engine/gfx/visibility_records.h"
#include "packed_plane_test.h"
#include "visibility_store.h"

namespace d1::engine::gfx::visibility {
namespace {
template<bool Shift>
__attribute__((target("avx2"))) uint32_t filter_boxes(
    const Record* data, uint32_t count, const __m128* direction, uint8_t channels, const uint32_t* layers,
    const PackedRenderPlanes* view_planes, const void* occlusion, const uint8_t* view, uint8_t* state, unsigned mode) {
    // The original permits absent planes when no record reaches the test.
    uint32_t i = 0;
    while (i < count && !selected(data[i], channels, layers)) ++i;
    if (i == count) return 0;
    const wide::Planes planes(*view_planes);
    uint32_t passed = 0;
    for (; i < count; ++i) {
        const auto& r = data[i];
        if (!selected(r, channels, layers)) continue;
        const auto* b = &r.bounds;
        RenderBounds moved;
        if constexpr (Shift) {
            moved = shifted(r, direction);
            b = &moved;
        }
        if (planes.test(*b).rejected) continue;
        if (occlusion && !occlusion_passes(occlusion, *b)) continue;
        submit(r, *b, view, state, mode);
        ++passed;
    }
    return passed;
}

// Eight records in the third span can reach insertion without any
// plane tests. Transpose only the centers and keep the scalar sum order.
__attribute__((target("avx2"))) inline __m256 eye_distances(const Record* p, const uint8_t* camera) {
    const auto* other = read<const uint8_t*>(camera + offsetof(RenderView, distance_view));
    const auto eye = read<__m128>((other ? other : camera) + offsetof(RenderView, eye));
    const auto a = wide::pair(p[0].bounds.sphere, p[4].bounds.sphere);
    const auto b = wide::pair(p[1].bounds.sphere, p[5].bounds.sphere);
    const auto c = wide::pair(p[2].bounds.sphere, p[6].bounds.sphere);
    const auto d = wide::pair(p[3].bounds.sphere, p[7].bounds.sphere);
    const auto ab = _mm256_unpacklo_ps(a, b), cd = _mm256_unpacklo_ps(c, d);
    const auto x = _mm256_sub_ps(_mm256_set1_ps(eye[0]), _mm256_shuffle_ps(ab, cd, 0x44));
    const auto y = _mm256_sub_ps(_mm256_set1_ps(eye[1]), _mm256_shuffle_ps(ab, cd, 0xee));
    const auto z = _mm256_sub_ps(_mm256_set1_ps(eye[2]),
        _mm256_shuffle_ps(_mm256_unpackhi_ps(a, b), _mm256_unpackhi_ps(c, d), 0x44));
    const auto xy = ordered::add(_mm256_mul_ps(x, x), _mm256_mul_ps(y, y));
    const auto d2 = ordered::add(_mm256_mul_ps(z, z), xy);
    const auto half = _mm256_set1_ps(0.5f);
    const auto r = _mm256_rsqrt_ps(d2);
    const auto error = _mm256_sub_ps(half, _mm256_mul_ps(_mm256_mul_ps(r, r), _mm256_mul_ps(d2, half)));
    const auto refined = _mm256_add_ps(r, _mm256_mul_ps(r, error));
    const auto inv = _mm256_blendv_ps(refined, r, _mm256_cmp_ps(refined, refined, _CMP_UNORD_Q));
    const auto inf = _mm256_castsi256_ps(_mm256_set1_epi32(0x7f800000));
    return _mm256_andnot_ps(_mm256_cmp_ps(inv, inf, _CMP_EQ_OQ), ordered::mul(d2, inv));
}

__attribute__((target("avx2"))) uint32_t filter_without_planes(const Record* data, uint32_t count, const uint32_t* layers,
                                                 const uint8_t* view, uint8_t* state) {
    auto* list = reinterpret_cast<List*>(state + sizeof(List));
    uint32_t passed = 0, i = 0;
    // Stop batching at the first partial group. Repeatedly searching for
    // more full groups is expensive on sparsely selected layers. Keep
    // the same capacity rule and never evaluate a skipped distance.
    while (count - i >= 8 && list->count >= 0 && int64_t(list->capacity) - list->count >= 8) {
        const auto* p = data + i;
        unsigned n = 0;
        while (n != 8 && (p[n].layers & *layers & 0x7ffff) && p[n].id != UINT32_MAX) ++n;
        if (n != 8) break;
        const auto* camera = read<const uint8_t*>(view + 0x458);
        alignas(32) float distances[8];
        _mm256_store_ps(distances, eye_distances(p, camera));
        for (unsigned j = 0; j < 8; ++j) {
            const auto& r = p[j];
            append_at_distance<store_and_add_wide>(state, reinterpret_cast<const uint8_t*>(&r.bounds.sphere),
                view, r.channels, r.id, list, camera, distances[j]);
            state[offsetof(Job, groups) - offsetof(Job, lists) + r.group] |= r.bits;
        }
        passed += 8;
        i += 8;
    }
    for (; i < count; ++i) {
        if (!(data[i].layers & *layers & 0x7ffff)) continue;
        submit(data[i], data[i].bounds, view, state, 0);
        ++passed;
    }
    return passed;
}

D1_GAME_ABI __attribute__((target("avx2"))) uint32_t visibility_filter_records_enhanced(
    uint32_t planes, uint32_t shift, uint32_t notify, const Records* records, const __m128* direction,
    uint32_t channels, const uint32_t* layers, const PackedRenderPlanes* view_planes, const void* occlusion,
    const uint8_t* view, uint8_t* state) {
    const unsigned mode = filter_mode(planes, shift, notify, occlusion);
    if (mode > 15) return 0;
    const auto count = records->count;
    if (!count) return 0;
    const auto* data = records->data;
    if (mode >= 8) {
        const auto filter = (mode & 4) ? filter_boxes<true> : filter_boxes<false>;
        return filter(data, count, direction, uint8_t(channels), layers, view_planes, occlusion, view, state, mode);
    }
    if (!uint8_t(channels)) return filter_without_planes(data, count, layers, view, state);
    uint32_t passed = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& r = data[i];
        if (!selected(r, uint8_t(channels), layers)) continue;
        submit(r, r.bounds, view, state, mode);
        ++passed;
    }
    return passed;
}
D1_ENHANCED(0083d2c0, visibility_filter_records_enhanced);
}  // namespace
}  // namespace d1::engine::gfx::visibility
