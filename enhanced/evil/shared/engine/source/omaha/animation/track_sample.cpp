// P0199, P0200, P0204, P0206 and P0207. Float and packed animation clips hold read-only keys.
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

__attribute__((target("avx2"))) V normalize(V q) {
    const V half = _mm256_set1_ps(0.5f);
    const V length2 = sum(mul(q, q));
    const V estimate = _mm256_rsqrt_ps(length2);
    const V error = _mm256_sub_ps(half, mul(mul(estimate, estimate), mul(length2, half)));
    const V refined = add(estimate, mul(estimate, error));
    const V inverse = _mm256_blendv_ps(estimate, refined, _mm256_cmp_ps(refined, refined, _CMP_EQ_OQ));
    const V infinite = _mm256_set1_ps(std::numeric_limits<float>::infinity());
    return _mm256_andnot_ps(_mm256_cmp_ps(inverse, infinite, _CMP_EQ_OQ), mul(q, inverse));
}

template<bool packed = false>
__attribute__((target("avx2"))) V rotate(V a, V b, V weight) {
    const V zero = _mm256_setzero_ps();
    const V flip = _mm256_cmp_ps(sum(mul(a, b)), zero, _CMP_LT_OS);
    const V end = _mm256_blendv_ps(b, _mm256_sub_ps(zero, b), flip);
    // The packed format multiplies the delta on the left (NaN payloads).
    const V delta = _mm256_sub_ps(end, a);
    const V q = add(a, packed ? mul(delta, weight) : mul(weight, delta));
    return normalize(q);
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

// 004bf7a9 sends the same singleton list for all three channels.
// Avoid a partial scale store followed by a wider read of the same row.
template<class Map>
__attribute__((target("avx2"))) bool single_pose(const TrackClip& clip, const SampleFrames& f, const Map& scales,
                                                 const Map& rotations, const Map& positions, Transform* out) {
    if (!rotations.single()) return false;
    const bool full = scales.single() && positions.single();
    if (!full && (!scales.empty() || !positions.empty())) return false;
    const auto dst = rotations.destination(0);
    if (full && (scales.destination(0) != dst || positions.destination(0) != dst)) return false;
    const auto* keys = TrackClip::keys<__m128>(clip.rotations_at);
    const uint32_t q = rotations.source(0) * clip.stride;
    const auto result = track_math::rotation(keys[int32_t(q + f.first)], keys[int32_t(q + f.second)], f.weight);
    _mm_store_ps(out[dst].rotation, result);
    if (full) {
        const uint32_t s = scales.source(0) * clip.stride, p = positions.source(0) * clip.stride;
        const auto* scale = TrackClip::keys<float>(clip.scales_at);
        const auto* position = TrackClip::keys<__m128>(clip.positions_at);
        const auto x = mul(f.complement, _mm_broadcast_ss(scale + int32_t(s + f.first)));
        const auto y = mul(f.weight, _mm_broadcast_ss(scale + int32_t(s + f.second)));
        const auto a = position[int32_t(p + f.first)], b = position[int32_t(p + f.second)];
        const auto xyz = add(a, mul(_mm_sub_ps(b, a), f.weight));
        auto* row = reinterpret_cast<uint8_t*>(&out[dst]) + offsetof(Transform, position);
        __m128 before;
        std::memcpy(&before, row, sizeof before);
        const auto scaled = track_math::select(image_global<__m128>(0x01ac62b0), add(x, y), before);
        const auto after = track_math::select(image_global<__m128>(0x01ac62f0), xyz, scaled);
        std::memcpy(row, &after, sizeof after);
    }
    return true;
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
    if (single_pose(*clip, *f, ranges[0], ranges[1], ranges[2], out)) return;
    if (!standard_masks()) return sample_pose_ranges(clip, f, ranges, out);
    sample(*clip, *f, ranges[0], ranges[1], ranges[2], out);
}
D1_ENHANCED(001ccb50, sample_pose_ranges_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_pose_lists_enhanced(const TrackClip* clip, const SampleFrames* f, const TrackList* scales,
                                            const TrackList* rotations, const TrackList* positions, Transform* out) {
    if (single_pose(*clip, *f, *scales, *rotations, *positions, out)) return;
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

namespace {
using Channel = CurveChannel;

__attribute__((target("avx2"))) V halves(float a, float b) {
    return _mm256_set_m128(_mm_set1_ps(b), _mm_set1_ps(a));
}

template<Channel channel>
__attribute__((target("avx2"))) __m128i signed_words(const int16_t* src) {
    if constexpr (channel == Channel::scale) return _mm_loadu_si16(src);
    return _mm_insert_epi16(_mm_loadu_si32(src), uint16_t(src[2]), 2);
}

template<Channel channel>
__attribute__((target("avx2"))) V endpoints(const CurveKeys& a, const CurveKeys& b, bool second) {
    const auto lo = signed_words<channel>(second ? a.second : a.first);
    const auto hi = signed_words<channel>(second ? b.second : b.first);
    const auto words = _mm256_cvtepi16_epi32(_mm_unpacklo_epi64(lo, hi));
    const V unit = _mm256_set1_ps(1.0f / 32767.0f);
    if constexpr (channel == Channel::rotation) {
        // Each half starts W X Y 0. X bit zero supplies the sign of the missing Z.
        const auto mask = _mm256_setr_epi32(-1, -2, -1, -1, -1, -2, -1, -1);
        const V wxy = mul(_mm256_cvtepi32_ps(_mm256_and_si256(words, mask)), unit);
        const V squares = mul(wxy, wxy);
        V rest = _mm256_sub_ps(_mm256_set1_ps(1), _mm256_permute_ps(squares, 0));
        rest = _mm256_sub_ps(rest, _mm256_permute_ps(squares, 0x55));
        rest = _mm256_sub_ps(rest, _mm256_permute_ps(squares, 0xaa));
        const V z = _mm256_sqrt_ps(_mm256_max_ps(rest, _mm256_setzero_ps()));
        const auto signs = _mm256_slli_epi32(_mm256_shuffle_epi32(words, 0x55), 31);
        const V signed_z = _mm256_xor_ps(z, _mm256_castsi256_ps(signs));
        return _mm256_permute_ps(_mm256_blend_ps(wxy, signed_z, 0x88), 0x39);
    } else {
        const V raw = mul(_mm256_cvtepi32_ps(words), unit);
        const V result = add(mul(raw, halves(a.span, b.span)), halves(a.offset, b.offset));
        return _mm256_blend_ps(result, _mm256_setzero_ps(), 0x88);
    }
}

template<Channel channel>
__attribute__((target("avx2"))) __m128i slopes(const uint8_t* src) {
    if (!src) return _mm_setzero_si128();
    if constexpr (channel == Channel::scale) return _mm_cvtsi32_si128(src[0]);
    if constexpr (channel == Channel::rotation) return _mm_loadu_si32(src);
    return _mm_insert_epi8(_mm_loadu_si16(src), src[2], 2);
}

__attribute__((target("avx2"))) V bias(__m256i codes) {
    const V values = _mm256_cvtepi32_ps(_mm256_sub_epi32(codes, _mm256_set1_epi32(7)));
    const V x = _mm256_div_ps(values, _mm256_set1_ps(7));
    return mul(mul(x, _mm256_set1_ps(0.3f)), _mm256_andnot_ps(_mm256_set1_ps(-0.0f), x));
}

template<Channel channel>
__attribute__((target("avx2"))) V cubic(const CurveKeys& a, const CurveKeys& b, V start, V end) {
    const auto packed = _mm_unpacklo_epi32(slopes<channel>(a.tangents), slopes<channel>(b.tangents));
    const auto codes = _mm256_cvtepu8_epi32(packed);
    const V delta = _mm256_sub_ps(end, start);
    const V m0 = add(delta, bias(_mm256_srli_epi32(codes, 4)));
    const V m1 = add(delta, bias(_mm256_and_si256(codes, _mm256_set1_epi32(15))));
    const V t = halves(a.fraction, b.fraction), t2 = mul(t, t), t3 = mul(t2, t);
    const V three = mul(t2, _mm256_set1_ps(3));
    const V h0 = add(_mm256_sub_ps(add(t3, t3), three), _mm256_set1_ps(1));
    const V h1 = add(three, mul(t3, _mm256_set1_ps(-2)));
    const V h2 = add(_mm256_sub_ps(t3, add(t2, t2)), t), h3 = _mm256_sub_ps(t3, t2);
    const V result = add(add(add(mul(h0, start), mul(h2, m0)), mul(h1, end)), mul(h3, m1));
    if constexpr (channel == Channel::rotation) return normalize(result);
    return result;
}

template<Channel channel>
__attribute__((target("avx2"))) V curve_pair(const CurveKeys& a, const CurveKeys& b, const SampleFrames& f) {
    const V start = endpoints<channel>(a, b, false), end = endpoints<channel>(a, b, true);
    if (a.tangents && b.tangents) return cubic<channel>(a, b, start, end);
    const V weight = _mm256_broadcast_ps(&f.weight);
    V dense;
    if constexpr (channel == Channel::rotation) dense = rotate<true>(start, end, weight);
    else if constexpr (channel == Channel::scale) dense = add(mul(start, _mm256_broadcast_ps(&f.complement)), mul(end, weight));
    else dense = add(start, mul(_mm256_sub_ps(end, start), weight));
    if (!a.tangents && !b.tangents) return dense;
    // A mixed pair only reads the tangent bytes for the cubic half.
    const V curved = cubic<channel>(a, b, start, end);
    return a.tangents ? _mm256_blend_ps(curved, dense, 0xf0) : _mm256_blend_ps(dense, curved, 0xf0);
}

template<Channel channel>
__attribute__((target("avx2"))) void store_curve(Transform& dst, __m128 value) {
    if constexpr (channel == Channel::rotation) _mm_store_ps(dst.rotation, value);
    else if constexpr (channel == Channel::scale) _mm_store_ss(&dst.scale, value);
    else set_xyz(dst, value);
}

template<Channel channel>
__attribute__((target("avx2"))) void single_curve(const CurveKeys& key, const SampleFrames& f, Transform& out) {
    if (key.first) store_curve<channel>(out, _mm256_castps256_ps128(curve_pair<channel>(key, key, f)));
}

template<Channel channel, class Map>
__attribute__((target("avx2"))) void curves(const CurveClip& clip, const SampleFrames& f,
                                            const Map& map, Transform* __restrict out) {
    uint32_t i = 0;
    for (; i + 1 < map.size(); i += 2) {
        const auto a = clip.resolve<channel>(map.source(i), f);
        const auto b = clip.resolve<channel>(map.source(i+1), f);
        Transform& first = out[map.destination(i)];
        Transform& second = out[map.destination(i+1)];
        // B0362. Preserve the valid half and leave failed samples untouched.
        if (!a.first || !b.first) {
            single_curve<channel>(a, f, first);
            single_curve<channel>(b, f, second);
            continue;
        }
        const V result = curve_pair<channel>(a, b, f);
        store_curve<channel>(first, _mm256_castps256_ps128(result));
        store_curve<channel>(second, _mm256_extractf128_ps(result, 1));
    }
    if (i != map.size()) single_curve<channel>(clip.resolve<channel>(map.source(i), f), f, out[map.destination(i)]);
}
}  // namespace

__attribute__((target("avx2"))) D1_GAME_ABI void sample_curve_scale_enhanced(
    const CurveClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    if (!standard_masks()) return sample_curve_scale(clip, track, f, out);
    single_curve<Channel::scale>(clip->resolve<Channel::scale>(track, *f), *f, *out);
}
D1_ENHANCED(001c9e60, sample_curve_scale_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_curve_rotation_enhanced(
    const CurveClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    single_curve<Channel::rotation>(clip->resolve<Channel::rotation>(track, *f), *f, *out);
}
D1_ENHANCED(001c9aa0, sample_curve_rotation_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_curve_position_enhanced(
    const CurveClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    if (!standard_masks()) return sample_curve_position(clip, track, f, out);
    single_curve<Channel::position>(clip->resolve<Channel::position>(track, *f), *f, *out);
}
D1_ENHANCED(001c9c90, sample_curve_position_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_curve_ranges_enhanced(
    const CurveClip* clip, const SampleFrames* f, const TrackRange* ranges, Transform* out) {
    if (!standard_masks()) return sample_curve_ranges(clip, f, ranges, out);
    curves<Channel::scale>(*clip, *f, ranges[0], out);
    curves<Channel::rotation>(*clip, *f, ranges[1], out);
    curves<Channel::position>(*clip, *f, ranges[2], out);
}
D1_ENHANCED(001ca0e0, sample_curve_ranges_enhanced);

__attribute__((target("avx2"))) D1_GAME_ABI void sample_curve_lists_enhanced(
    const CurveClip* clip, const SampleFrames* f, const TrackList* scales,
    const TrackList* rotations, const TrackList* positions, Transform* out) {
    if (!standard_masks()) return sample_curve_lists(clip, f, scales, rotations, positions, out);
    curves<Channel::scale>(*clip, *f, *scales, out);
    curves<Channel::rotation>(*clip, *f, *rotations, out);
    curves<Channel::position>(*clip, *f, *positions, out);
}
D1_ENHANCED(001ca210, sample_curve_lists_enhanced);

}  // namespace d1::omaha
