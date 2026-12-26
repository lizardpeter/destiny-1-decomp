// Float and unsigned 16-bit pose sampling. See tests/replay/verify_track_sample.py.
#include "omaha/animation/track_sample.h"
#include "engine/math/ordered.h"
#include <cstring>
#include <limits>
#include <type_traits>

namespace d1::omaha {
namespace {
using engine::ordered::add;
using engine::ordered::mul;
using V = __m128;

V select(V mask, V yes, V no) {
    return _mm_or_ps(_mm_and_ps(mask, yes), _mm_andnot_ps(mask, no));
}

void merge(Transform& t, V mask, V value) {
    V before;
    auto* row = reinterpret_cast<uint8_t*>(&t) + offsetof(Transform, position);
    std::memcpy(&before, row, sizeof before);
    const V after = select(mask, value, before);
    std::memcpy(row, &after, sizeof after);
}

__attribute__((target("avx"))) V sum(V v) {
    const V pairs = add(v, _mm_shuffle_ps(v, v, 0x4e));
    return add(pairs, _mm_shuffle_ps(pairs, pairs, 0x93));
}

template<bool packed = false>
__attribute__((target("avx"))) V rotation(V a, V b, V weight) {
    const V zero = _mm_setzero_ps(), half = _mm_set1_ps(0.5f);
    const V flip = _mm_cmplt_ps(sum(mul(a, b)), zero);
    const V end = select(flip, _mm_sub_ps(zero, b), b);
    // The packed format multiplies the delta on the left (NaN payloads).
    const V delta = _mm_sub_ps(end, a);
    const V q = add(a, packed ? mul(delta, weight) : mul(weight, delta));
    const V length2 = sum(mul(q, q));
    const V estimate = _mm_rsqrt_ps(length2);
    const V error = _mm_sub_ps(half, mul(mul(estimate, estimate), mul(length2, half)));
    const V refined = add(estimate, mul(estimate, error));
    const V inverse = select(_mm_cmpeq_ps(refined, refined), refined, estimate);
    return _mm_andnot_ps(_mm_cmpeq_ps(inverse, _mm_set1_ps(std::numeric_limits<float>::infinity())), mul(q, inverse));
}

template<class Map>
__attribute__((target("avx"))) void sample(const TrackClip& clip, const SampleFrames& f, const Map& scales,
                                          const Map& rotations, const Map& positions, Transform* out) {
    if (scales.size()) {
        const auto* keys = TrackClip::keys<float>(clip.scales_at);
        const V w = image_global<V>(0x01ac62b0);
        for (uint32_t i = 0; i < scales.size(); ++i) {
            const uint32_t base = scales.source(i) * clip.stride;
            const V a = _mm_set1_ps(keys[int32_t(base + f.first)]);
            const V b = _mm_set1_ps(keys[int32_t(base + f.second)]);
            merge(out[scales.destination(i)], w, add(mul(f.complement, a), mul(f.weight, b)));
        }
    }
    if (rotations.size()) {
        const auto* keys = TrackClip::keys<V>(clip.rotations_at);
        for (uint32_t i = 0; i < rotations.size(); ++i) {
            const uint32_t base = rotations.source(i) * clip.stride;
            const V q = rotation(keys[int32_t(base + f.first)], keys[int32_t(base + f.second)], f.weight);
            _mm_store_ps(out[rotations.destination(i)].rotation, q);
        }
    }
    if (positions.size()) {
        const auto* keys = TrackClip::keys<V>(clip.positions_at);
        const V xyz = image_global<V>(0x01ac62f0);
        for (uint32_t i = 0; i < positions.size(); ++i) {
            const uint32_t base = positions.source(i) * clip.stride;
            const V a = keys[int32_t(base + f.first)], b = keys[int32_t(base + f.second)];
            merge(out[positions.destination(i)], xyz, add(a, mul(_mm_sub_ps(b, a), f.weight)));
        }
    }
}
}  // namespace

D1_GAME_ABI void sample_pose_ranges(const TrackClip* clip, const SampleFrames* f, const TrackRange* ranges, Transform* out) {
    sample(*clip, *f, ranges[0], ranges[1], ranges[2], out);
}
D1_FAITHFUL(001ccb50, sample_pose_ranges);

D1_GAME_ABI void sample_pose_lists(const TrackClip* clip, const SampleFrames* f, const TrackList* scales,
                                   const TrackList* rotations, const TrackList* positions, Transform* out) {
    sample(*clip, *f, *scales, *rotations, *positions, out);
}
D1_FAITHFUL(001ccdc0, sample_pose_lists);

namespace {
__attribute__((target("avx"))) float unpack(uint16_t word, float span, float minimum) {
    const V value = mul(_mm_set_ss(span), _mm_set_ss(float(word)));
    const V scaled = _mm_div_ss(value, _mm_set_ss(65535.0f));
    return _mm_cvtss_f32(add(_mm_set_ss(minimum), scaled));
}

template<unsigned width, class Data>
__attribute__((target("avx"))) V unpack_frame(const Data& data, uint32_t component, uint32_t frame) {
    const uint32_t index = data.stride * component + frame * width;
    alignas(16) float v[4]{};
    for (unsigned i = 0; i < width; ++i) {
        const uint16_t word = data.keys[int32_t(index + i)];
        if constexpr (width == 3)
            v[i] = unpack(word, data.position_span(component)[i], data.position_minimum(component)[i]);
        else if constexpr (std::is_same_v<Data, UniformKeys>)
            v[i] = (float(word) + float(word)) / 65535.0f + (-1.0f);
        else
            v[i] = unpack(word, data.spans[int32_t(component + i)], data.minima[int32_t(component + i)]);
    }
    return _mm_load_ps(v);
}
}  // namespace

__attribute__((target("avx"))) D1_GAME_ABI void sample_packed_rotation(
    const PackedClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    const PackedKeys data(*clip);
    const uint32_t base = clip->rotation(track);
    const V a = unpack_frame<4>(data, base, f->first), b = unpack_frame<4>(data, base, f->second);
    _mm_store_ps(out->rotation, rotation<true>(a, b, f->weight));
}
D1_FAITHFUL(001cbeb0, sample_packed_rotation);

__attribute__((target("avx"))) D1_GAME_ABI void sample_packed_position(
    const PackedClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    const PackedKeys data(*clip);
    const uint32_t base = clip->position(track);
    const V a = unpack_frame<3>(data, base, f->first), b = unpack_frame<3>(data, base, f->second);
    merge(*out, image_global<V>(0x01ac62f0), add(a, mul(_mm_sub_ps(b, a), f->weight)));
}
D1_FAITHFUL(001cc100, sample_packed_position);

__attribute__((target("avx"))) D1_GAME_ABI void sample_uniform_rotation(
    const UniformClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    const UniformKeys data(*clip);
    const uint32_t base = clip->rotation(track);
    const V a = unpack_frame<4>(data, base, f->first), b = unpack_frame<4>(data, base, f->second);
    _mm_store_ps(out->rotation, rotation<true>(a, b, f->weight));
}
D1_FAITHFUL(001cb270, sample_uniform_rotation);

__attribute__((target("avx"))) D1_GAME_ABI void sample_uniform_position(
    const UniformClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    const UniformKeys data(*clip);
    const uint32_t base = clip->position(track);
    const V a = unpack_frame<3>(data, base, f->first), b = unpack_frame<3>(data, base, f->second);
    merge(*out, image_global<V>(0x01ac62f0), add(a, mul(_mm_sub_ps(b, a), f->weight)));
}
D1_FAITHFUL(001cb450, sample_uniform_position);

namespace {
template<class Clip, class Map>
__attribute__((target("avx"))) void sample_packed(const Clip& clip, const SampleFrames& f, const Map& scales,
                                                 const Map& rotations, const Map& positions, Transform* out) {
    if (scales.size()) {
        const typename Clip::Keys data(clip);
        const V w = image_global<V>(0x01ac62b0);
        for (uint32_t i = 0; i < scales.size(); ++i) {
            const uint32_t src = scales.source(i), base = src * clip.stride;
            const float span = data.scale_span(src), minimum = data.scale_minimum(src);
            const V a = _mm_set1_ps(unpack(data.keys[int32_t(base + f.first)], span, minimum));
            const V b = _mm_set1_ps(unpack(data.keys[int32_t(base + f.second)], span, minimum));
            merge(out[scales.destination(i)], w, add(mul(f.complement, a), mul(f.weight, b)));
        }
    }
    for (uint32_t i = 0; i < rotations.size(); ++i)
        if constexpr (std::is_same_v<Clip, UniformClip>)
            sample_uniform_rotation(&clip, rotations.source(i), &f, out + rotations.destination(i));
        else
            sample_packed_rotation(&clip, rotations.source(i), &f, out + rotations.destination(i));
    for (uint32_t i = 0; i < positions.size(); ++i)
        if constexpr (std::is_same_v<Clip, UniformClip>)
            sample_uniform_position(&clip, positions.source(i), &f, out + positions.destination(i));
        else
            sample_packed_position(&clip, positions.source(i), &f, out + positions.destination(i));
}
}  // namespace

D1_GAME_ABI void sample_packed_ranges(const PackedClip* clip, const SampleFrames* f,
                                      const TrackRange* ranges, Transform* out) {
    sample_packed(*clip, *f, ranges[0], ranges[1], ranges[2], out);
}
D1_FAITHFUL(001cc370, sample_packed_ranges);

D1_GAME_ABI void sample_packed_lists(const PackedClip* clip, const SampleFrames* f, const TrackList* scales,
                                     const TrackList* rotations, const TrackList* positions, Transform* out) {
    sample_packed(*clip, *f, *scales, *rotations, *positions, out);
}
D1_FAITHFUL(001cc550, sample_packed_lists);

D1_GAME_ABI void sample_uniform_ranges(const UniformClip* clip, const SampleFrames* f,
                                      const TrackRange* ranges, Transform* out) {
    sample_packed(*clip, *f, ranges[0], ranges[1], ranges[2], out);
}
D1_FAITHFUL(001cb6d0, sample_uniform_ranges);

D1_GAME_ABI void sample_uniform_lists(const UniformClip* clip, const SampleFrames* f, const TrackList* scales,
                                     const TrackList* rotations, const TrackList* positions, Transform* out) {
    sample_packed(*clip, *f, *scales, *rotations, *positions, out);
}
D1_FAITHFUL(001cb870, sample_uniform_lists);

}  // namespace d1::omaha
