// P0199, P0200 and P0204. Float and packed animation clips hold read-only keys.
// Pair rotations even for arbitrary bone maps. Scatter in input order.
#include "omaha/animation/track_sample.h"
#include "engine/math/ordered.h"
#include <cstring>
#include <limits>
#include <type_traits>

namespace d1::omaha {
namespace {
using engine::ordered::add;
using engine::ordered::mul;
using V = __m256;

__attribute__((target("avx2"))) V sum(V v) {
    const V pairs = add(v, _mm256_permute_ps(v, 0x4e));
    return add(pairs, _mm256_permute_ps(pairs, 0x93));
}

template<bool packed = false>
__attribute__((target("avx2"))) V rotate(V a, V b, V weight) {
    const V zero = _mm256_setzero_ps(), half = _mm256_set1_ps(0.5f);
    const V flip = _mm256_cmp_ps(sum(mul(a, b)), zero, _CMP_LT_OS);
    const V end = _mm256_blendv_ps(b, _mm256_sub_ps(zero, b), flip);
    // The packed format multiplies the delta on the left (NaN payloads).
    const V delta = _mm256_sub_ps(end, a);
    const V q = add(a, packed ? mul(delta, weight) : mul(weight, delta));
    const V length2 = sum(mul(q, q));
    const V estimate = _mm256_rsqrt_ps(length2);
    const V error = _mm256_sub_ps(half, mul(mul(estimate, estimate), mul(length2, half)));
    const V refined = add(estimate, mul(estimate, error));
    const V inverse = _mm256_blendv_ps(estimate, refined, _mm256_cmp_ps(refined, refined, _CMP_EQ_OQ));
    const V infinite = _mm256_set1_ps(std::numeric_limits<float>::infinity());
    return _mm256_andnot_ps(_mm256_cmp_ps(inverse, infinite, _CMP_EQ_OQ), mul(q, inverse));
}

__attribute__((target("avx2"))) V pair(const __m128* keys, uint32_t a, uint32_t b, uint32_t frame) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(keys[int32_t(a + frame)]), keys[int32_t(b + frame)], 1);
}

__attribute__((target("avx2"))) void set_xyz(Transform& t, __m128 value) {
    auto* row = reinterpret_cast<uint8_t*>(&t) + offsetof(Transform, position);
    __m128 before;
    std::memcpy(&before, row, sizeof before);
    const auto after = _mm_blend_ps(value, before, 8);
    std::memcpy(row, &after, sizeof after);
}

template<class Map>
__attribute__((target("avx2"))) void sample(const TrackClip& clip, const SampleFrames& f, const Map& scales,
                                            const Map& rotations, const Map& positions, Transform* __restrict out) {
    if (scales.size()) {
        // The W-only store avoids reading and rewriting every untouched position.
        const auto* keys = TrackClip::keys<float>(clip.scales_at);
        const __m128 wa = _mm_permute_ps(f.complement, 0xff), wb = _mm_permute_ps(f.weight, 0xff);
        for (uint32_t i = 0; i < scales.size(); ++i) {
            const uint32_t base = scales.source(i) * clip.stride;
            const auto a = _mm_broadcast_ss(keys + int32_t(base + f.first));
            const auto b = _mm_broadcast_ss(keys + int32_t(base + f.second));
            _mm_store_ss(&out[scales.destination(i)].scale, add(mul(wa, a), mul(wb, b)));
        }
    }
    const uint32_t count = rotations.size();
    if (count) {
        const auto* keys = TrackClip::keys<__m128>(clip.rotations_at);
        const V weight = _mm256_broadcast_ps(&f.weight);
        uint32_t i = 0;
        for (; i + 1 < count; i += 2) {
            const uint32_t a = rotations.source(i) * clip.stride, b = rotations.source(i+1) * clip.stride;
            const V q = rotate(pair(keys, a, b, f.first), pair(keys, a, b, f.second), weight);
            _mm_store_ps(out[rotations.destination(i)].rotation, _mm256_castps256_ps128(q));
            _mm_store_ps(out[rotations.destination(i+1)].rotation, _mm256_extractf128_ps(q, 1));
        }
        if (i != count) {
            const uint32_t a = rotations.source(i) * clip.stride;
            const V q = rotate(pair(keys, a, a, f.first), pair(keys, a, a, f.second), weight);
            _mm_store_ps(out[rotations.destination(i)].rotation, _mm256_castps256_ps128(q));
        }
    }
    if (positions.size()) {
        const auto* keys = TrackClip::keys<__m128>(clip.positions_at);
        for (uint32_t i = 0; i < positions.size(); ++i) {
            const uint32_t base = positions.source(i) * clip.stride;
            const auto a = keys[int32_t(base + f.first)], b = keys[int32_t(base + f.second)];
            const auto value = add(a, mul(_mm_sub_ps(b, a), f.weight));
            set_xyz(out[positions.destination(i)], value);
        }
    }
}

__attribute__((target("avx2"))) bool standard_masks() {
    const auto w = _mm_setr_epi32(0, 0, 0, -1);
    const auto diff_w = _mm_xor_si128(image_global<__m128i>(0x01ac62b0), w);
    const auto diff_xyz = _mm_xor_si128(image_global<__m128i>(0x01ac62f0), _mm_setr_epi32(-1, -1, -1, 0));
    const auto diff = _mm_or_si128(diff_w, diff_xyz);
    return _mm_testz_si128(diff, diff);
}
}  // namespace

__attribute__((target("avx2"))) D1_GAME_ABI void sample_pose_ranges_enhanced(const TrackClip* clip, const SampleFrames* f,
                                             const TrackRange* ranges, Transform* out) {
    if (!standard_masks()) return sample_pose_ranges(clip, f, ranges, out);
    sample(*clip, *f, ranges[0], ranges[1], ranges[2], out);
}
D1_ENHANCED(001ccb50, sample_pose_ranges_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_pose_lists_enhanced(const TrackClip* clip, const SampleFrames* f, const TrackList* scales,
                                            const TrackList* rotations, const TrackList* positions, Transform* out) {
    if (!standard_masks()) return sample_pose_lists(clip, f, scales, rotations, positions, out);
    sample(*clip, *f, *scales, *rotations, *positions, out);
}
D1_ENHANCED(001ccdc0, sample_pose_lists_enhanced);

namespace {
// The final position key can end exactly at the allocation boundary.
__attribute__((target("avx2"))) __m128i triple(const uint16_t* src) {
    return _mm_insert_epi16(_mm_loadu_si32(src), src[2], 2);
}

__attribute__((target("avx2"))) V decode(__m128i words, V span, V minimum) {
    const V raw = _mm256_cvtepi32_ps(_mm256_cvtepu16_epi32(words));
    return add(minimum, _mm256_div_ps(mul(span, raw), _mm256_set1_ps(65535.0f)));
}

__attribute__((target("avx2"))) V coefficients(const float* src, uint32_t a, uint32_t b) {
    const V lo = _mm256_castps128_ps256(_mm_loadu_ps(src + int32_t(a)));
    return _mm256_insertf128_ps(lo, _mm_loadu_ps(src + int32_t(b)), 1);
}

__attribute__((target("avx2"))) __m128i quaternions(const uint16_t* keys, uint32_t a, uint32_t b, uint32_t frame) {
    const auto lo = _mm_loadu_si64(keys + int32_t(a + 4*frame));
    const auto hi = _mm_loadu_si64(keys + int32_t(b + 4*frame));
    return _mm_unpacklo_epi64(lo, hi);
}

__attribute__((target("avx2"))) V unit_components(__m128i words) {
    const V raw = _mm256_cvtepi32_ps(_mm256_cvtepu16_epi32(words));
    return add(_mm256_div_ps(add(raw, raw), _mm256_set1_ps(65535.0f)), _mm256_set1_ps(-1.0f));
}

// Each half carries a different track. Reuse format-two coefficients for both frames.
template<class Data>
__attribute__((target("avx2"))) V packed_rotations(const Data& data, const SampleFrames& f, uint32_t a, uint32_t b) {
    const uint32_t i = a * data.stride, j = b * data.stride;
    const auto first = quaternions(data.keys, i, j, f.first);
    const auto second = quaternions(data.keys, i, j, f.second);
    const V weight = _mm256_broadcast_ps(&f.weight);
    if constexpr (std::is_same_v<Data, UniformKeys>) {
        return rotate<true>(unit_components(first), unit_components(second), weight);
    } else {
        const V spans = coefficients(data.spans, a, b);
        const V minima = coefficients(data.minima, a, b);
        return rotate<true>(decode(first, spans, minima), decode(second, spans, minima), weight);
    }
}

// For positions each half carries a different frame of the same three-component track.
template<class Data>
__attribute__((target("avx2"))) __m128 packed_position(const Data& data, const SampleFrames& f, uint32_t src) {
    const uint32_t base = src * data.stride;
    const auto lo = triple(data.keys + int32_t(base + 3*f.first));
    const auto hi = triple(data.keys + int32_t(base + 3*f.second));
    const auto mask = _mm_setr_epi32(-1, -1, -1, 0);
    const auto span = _mm_maskload_ps(data.position_span(src), mask);
    const V spans = _mm256_insertf128_ps(_mm256_castps128_ps256(span), span, 1);
    const auto minimum = _mm_maskload_ps(data.position_minimum(src), mask);
    const V minima = _mm256_insertf128_ps(_mm256_castps128_ps256(minimum), minimum, 1);
    const V pair = decode(_mm_unpacklo_epi64(lo, hi), spans, minima);
    const __m128 a = _mm256_castps256_ps128(pair), b = _mm256_extractf128_ps(pair, 1);
    return add(a, mul(_mm_sub_ps(b, a), f.weight));
}

template<class Clip, class Map>
__attribute__((target("avx2"))) void sample_packed(const Clip& clip, const SampleFrames& f, const Map& scales,
                                                   const Map& rotations, const Map& positions, Transform* __restrict out) {
    const typename Clip::Keys data(clip);
    for (uint32_t i = 0; i < scales.size(); ++i) {
        const uint32_t src = scales.source(i), base = src * data.stride;
        const auto raw = _mm_setr_epi32(data.keys[int32_t(base + f.first)], data.keys[int32_t(base + f.second)], 0, 0);
        const auto product = mul(_mm_set1_ps(data.scale_span(src)), _mm_cvtepi32_ps(raw));
        const auto values = add(_mm_set1_ps(data.scale_minimum(src)), _mm_div_ps(product, _mm_set1_ps(65535.0f)));
        const auto a = mul(f.complement, _mm_permute_ps(values, 0));
        const auto b = mul(f.weight, _mm_permute_ps(values, 0x55));
        _mm_store_ss(&out[scales.destination(i)].scale, _mm_permute_ps(add(a, b), 0xff));
    }
    uint32_t i = 0;
    for (; i + 1 < rotations.size(); i += 2) {
        const uint32_t a = clip.rotation(rotations.source(i)), b = clip.rotation(rotations.source(i+1));
        const V q = packed_rotations(data, f, a, b);
        _mm_store_ps(out[rotations.destination(i)].rotation, _mm256_castps256_ps128(q));
        _mm_store_ps(out[rotations.destination(i+1)].rotation, _mm256_extractf128_ps(q, 1));
    }
    if (i != rotations.size()) {
        const uint32_t a = clip.rotation(rotations.source(i));
        const V q = packed_rotations(data, f, a, a);
        _mm_store_ps(out[rotations.destination(i)].rotation, _mm256_castps256_ps128(q));
    }
    for (i = 0; i < positions.size(); ++i) {
        const auto value = packed_position(data, f, clip.position(positions.source(i)));
        set_xyz(out[positions.destination(i)], value);
    }
}
}  // namespace

__attribute__((target("avx2"))) D1_GAME_ABI void sample_packed_rotation_enhanced(
    const PackedClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    const uint32_t a = clip->rotation(track);
    const V q = packed_rotations(PackedKeys(*clip), *f, a, a);
    _mm_store_ps(out->rotation, _mm256_castps256_ps128(q));
}
D1_ENHANCED(001cbeb0, sample_packed_rotation_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_packed_position_enhanced(
    const PackedClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    if (!standard_masks()) return sample_packed_position(clip, track, f, out);
    set_xyz(*out, packed_position(PackedKeys(*clip), *f, clip->position(track)));
}
D1_ENHANCED(001cc100, sample_packed_position_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_packed_ranges_enhanced(
    const PackedClip* clip, const SampleFrames* f, const TrackRange* ranges, Transform* out) {
    if (!standard_masks()) return sample_packed_ranges(clip, f, ranges, out);
    sample_packed(*clip, *f, ranges[0], ranges[1], ranges[2], out);
}
D1_ENHANCED(001cc370, sample_packed_ranges_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_packed_lists_enhanced(
    const PackedClip* clip, const SampleFrames* f, const TrackList* scales,
    const TrackList* rotations, const TrackList* positions, Transform* out) {
    if (!standard_masks()) return sample_packed_lists(clip, f, scales, rotations, positions, out);
    sample_packed(*clip, *f, *scales, *rotations, *positions, out);
}
D1_ENHANCED(001cc550, sample_packed_lists_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_uniform_rotation_enhanced(
    const UniformClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    const uint32_t a = clip->rotation(track);
    const V q = packed_rotations(UniformKeys(*clip), *f, a, a);
    _mm_store_ps(out->rotation, _mm256_castps256_ps128(q));
}
D1_ENHANCED(001cb270, sample_uniform_rotation_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_uniform_position_enhanced(
    const UniformClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    if (!standard_masks()) return sample_uniform_position(clip, track, f, out);
    set_xyz(*out, packed_position(UniformKeys(*clip), *f, clip->position(track)));
}
D1_ENHANCED(001cb450, sample_uniform_position_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_uniform_ranges_enhanced(
    const UniformClip* clip, const SampleFrames* f, const TrackRange* ranges, Transform* out) {
    if (!standard_masks()) return sample_uniform_ranges(clip, f, ranges, out);
    sample_packed(*clip, *f, ranges[0], ranges[1], ranges[2], out);
}
D1_ENHANCED(001cb6d0, sample_uniform_ranges_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_uniform_lists_enhanced(
    const UniformClip* clip, const SampleFrames* f, const TrackList* scales,
    const TrackList* rotations, const TrackList* positions, Transform* out) {
    if (!standard_masks()) return sample_uniform_lists(clip, f, scales, rotations, positions, out);
    sample_packed(*clip, *f, *scales, *rotations, *positions, out);
}
D1_ENHANCED(001cb870, sample_uniform_lists_enhanced);

}  // namespace d1::omaha
