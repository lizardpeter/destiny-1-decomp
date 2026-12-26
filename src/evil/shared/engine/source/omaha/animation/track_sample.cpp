// Float and compressed pose sampling. See tests/replay/verify_track_sample.py.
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

using track_math::normalize;
using track_math::rotation;
using track_math::select;

void merge(Transform& t, V mask, V value) {
    V before;
    auto* row = reinterpret_cast<uint8_t*>(&t) + offsetof(Transform, position);
    std::memcpy(&before, row, sizeof before);
    const V after = select(mask, value, before);
    std::memcpy(row, &after, sizeof after);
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

D1_GAME_ABI bool locate_curve_segment(const SampleFrames* f, int count, const uint8_t* durations,
                                      int* segment, float* fraction) {
    return CurveClip::locate(*f, count, durations, *segment, *fraction);
}
D1_FAITHFUL(001ca960, locate_curve_segment);

namespace {
using Channel = CurveChannel;

// 001cac30. Words store W, X (whose low bit signs Z) and Y.
V signed_rotation(const int16_t* words) {
    constexpr float unit = 1.0f / 32767.0f;
    const float w = words[0] * unit, x = (words[1] & ~1) * unit, y = words[2] * unit;
    const float z2 = ((1.0f - w*w) - x*x) - y*y;
    const float z = _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(z2 >= 0 ? z2 : 0)));
    return _mm_setr_ps(x, y, z * ((words[1] & 1) ? -1.0f : 1.0f), w);
}

template<Channel channel>
__attribute__((target("avx"))) V signed_key(const CurveKeys& keys, const int16_t* words) {
    if constexpr (channel == Channel::rotation) return signed_rotation(words);
    constexpr unsigned width = channel == Channel::scale ? 1 : 3;
    alignas(16) float values[4]{};
    for (unsigned i = 0; i < width; ++i) {
        const V raw = _mm_set_ss(words[i] * (1.0f / 32767.0f));
        values[i] = _mm_cvtss_f32(add(mul(raw, _mm_set_ss(keys.span)), _mm_set_ss(keys.offset)));
    }
    return _mm_load_ps(values);
}

// 001ca5e0, 001ca660 and 001ca7b0. Each nibble biases the slope
// from the endpoint difference. Code 7 leaves the difference alone.
float bias(int code) {
    const float x = float(code - 7) / 7.0f;
    return (x * 0.3f) * (x < 0 ? -x : x);
}

template<unsigned width>
__attribute__((target("avx"))) V hermite(V a, V b, const CurveKeys& keys) {
    alignas(16) float left[4]{}, right[4]{};
    for (unsigned i = 0; i < width; ++i) {
        left[i] = bias(keys.tangents[i] >> 4);
        right[i] = bias(keys.tangents[i] & 15);
    }
    const V delta = _mm_sub_ps(b, a);
    const V m0 = add(delta, _mm_load_ps(left)), m1 = add(delta, _mm_load_ps(right));
    // Same evaluation order as 001ca4f0 for each component.
    const V t = _mm_set1_ps(keys.fraction), t2 = mul(t, t), t3 = mul(t2, t);
    const V three = mul(t2, _mm_set1_ps(3));
    const V h0 = add(_mm_sub_ps(add(t3, t3), three), _mm_set1_ps(1));
    const V h1 = add(three, mul(t3, _mm_set1_ps(-2)));
    const V h2 = add(_mm_sub_ps(t3, add(t2, t2)), t), h3 = _mm_sub_ps(t3, t2);
    const V result = add(add(add(mul(h0, a), mul(h2, m0)), mul(h1, b)), mul(h3, m1));
    if constexpr (width == 3) return _mm_blend_ps(result, _mm_setzero_ps(), 8);
    return result;
}

template<Channel channel>
__attribute__((target("avx"))) void curve(const CurveClip& clip, uint32_t track, const SampleFrames& f, Transform& out) {
    const CurveKeys keys = clip.resolve<channel>(track, f);
    // B0362. Do not consume the undefined temporary on failed segment lookup.
    if (!keys.first) return;
    const V a = signed_key<channel>(keys, keys.first), b = signed_key<channel>(keys, keys.second);
    if constexpr (channel == Channel::rotation) {
        const V q = keys.tangents ? normalize(hermite<4>(a, b, keys)) : rotation<true>(a, b, f.weight);
        _mm_store_ps(out.rotation, q);
    } else if constexpr (channel == Channel::position) {
        const V p = keys.tangents ? hermite<3>(a, b, keys) : add(a, mul(_mm_sub_ps(b, a), f.weight));
        merge(out, image_global<V>(0x01ac62f0), p);
    } else {
        // Unlike formats 0, 2 and 3, this path broadcasts the *result* of the X lane.
        const V s = keys.tangents ? hermite<1>(a, b, keys) : add(mul(a, f.complement), mul(b, f.weight));
        merge(out, image_global<V>(0x01ac62b0), _mm_permute_ps(s, 0));
    }
}

template<class Map>
void curves(const CurveClip* clip, const SampleFrames* f, const Map& scales, const Map& rotations,
            const Map& positions, Transform* out) {
    for (uint32_t i = 0; i < scales.size(); ++i)
        sample_curve_scale(clip, scales.source(i), f, out + scales.destination(i));
    for (uint32_t i = 0; i < rotations.size(); ++i)
        sample_curve_rotation(clip, rotations.source(i), f, out + rotations.destination(i));
    for (uint32_t i = 0; i < positions.size(); ++i)
        sample_curve_position(clip, positions.source(i), f, out + positions.destination(i));
}
}  // namespace

D1_GAME_ABI void sample_curve_scale(const CurveClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    curve<Channel::scale>(*clip, track, *f, *out);
}
D1_FAITHFUL(001c9e60, sample_curve_scale);

D1_GAME_ABI void sample_curve_rotation(const CurveClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    curve<Channel::rotation>(*clip, track, *f, *out);
}
D1_FAITHFUL(001c9aa0, sample_curve_rotation);

D1_GAME_ABI void sample_curve_position(const CurveClip* clip, uint32_t track, const SampleFrames* f, Transform* out) {
    curve<Channel::position>(*clip, track, *f, *out);
}
D1_FAITHFUL(001c9c90, sample_curve_position);

D1_GAME_ABI void sample_curve_ranges(const CurveClip* clip, const SampleFrames* f,
                                     const TrackRange* ranges, Transform* out) {
    curves(clip, f, ranges[0], ranges[1], ranges[2], out);
}
D1_FAITHFUL(001ca0e0, sample_curve_ranges);

D1_GAME_ABI void sample_curve_lists(const CurveClip* clip, const SampleFrames* f, const TrackList* scales,
                                    const TrackList* rotations, const TrackList* positions, Transform* out) {
    curves(clip, f, *scales, *rotations, *positions, out);
}
D1_FAITHFUL(001ca210, sample_curve_lists);

}  // namespace d1::omaha
