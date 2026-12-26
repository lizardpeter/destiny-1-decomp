// Formats zero through three from the dispatchers at 004bea00 and 004bea40.
// Proposed names and layout, see docs/track-sample.md.
#pragma once
#include "omaha/objects/object_draw.h"
#include "engine/math/ordered.h"
#include <limits>
#include <immintrin.h>
#include <cstring>

namespace d1::omaha {

struct TrackClip {
    int8_t format;
    uint8_t unknown_01[0xf];
    uint32_t stride;
    uint8_t unknown_14[0xc];
    int64_t scales_at;
    uint8_t unknown_28[8];
    int64_t rotations_at;
    uint8_t unknown_38[8];
    int64_t positions_at;

    // Each offset starts at its own field and points to a 16-byte header.
    template<class T>
    static const T* keys(const int64_t& at) {
        return reinterpret_cast<const T*>(uintptr_t(&at) + at + 0x10);
    }
};
static_assert(offsetof(TrackClip, stride) == 0x10 && offsetof(TrackClip, scales_at) == 0x20);
static_assert(offsetof(TrackClip, rotations_at) == 0x30 && offsetof(TrackClip, positions_at) == 0x40);

struct SampleFrames {
    float frame;
    uint32_t first, second;
    uint32_t unknown_0c;
    __m128 weight, complement;
};
static_assert(offsetof(SampleFrames, first) == 4 && offsetof(SampleFrames, second) == 8);
static_assert(offsetof(SampleFrames, weight) == 0x10 && offsetof(SampleFrames, complement) == 0x20);

struct TrackRange {
    int32_t first, last; // inclusive source indices
    uint8_t unknown_08[8];
    const uint8_t* bones;

    bool single() const { return first == last; }
    bool empty() const { return first > last; }
    uint32_t size() const { return first > last ? 0 : uint32_t(last) - uint32_t(first) + 1; }
    uint32_t source(uint32_t i) const { return first + i; }
    uint8_t destination(uint32_t i) const { return bones[int32_t(source(i))]; }
};
static_assert(offsetof(TrackRange, bones) == 0x10 && sizeof(TrackRange) == 0x18);

struct TrackPair {
    uint8_t destination, source;
};
static_assert(offsetof(TrackPair, source) == 1 && sizeof(TrackPair) == 2);

struct TrackList {
    uint16_t count;
    // Followed by count pairs, destination then source.
    const TrackPair* pairs() const { return reinterpret_cast<const TrackPair*>(this + 1); }
    bool single() const { return count == 1; }
    bool empty() const { return count == 0; }
    uint32_t size() const { return count; }
    uint8_t source(uint32_t i) const { return pairs()[i].source; }
    uint8_t destination(uint32_t i) const { return pairs()[i].destination; }
};
static_assert(sizeof(TrackList) == 2);

D1_GAME_ABI void sample_pose_ranges(const TrackClip*, const SampleFrames*, const TrackRange*, Transform*);
D1_GAME_ABI void sample_pose_lists(const TrackClip*, const SampleFrames*, const TrackList*, const TrackList*,
                                   const TrackList*, Transform*);

// Format two. The coefficient tables are laid out as S scalars, R quaternions,
// then position triples. In the key table each track has stride frames.
struct PackedKeys;
struct PackedClip {
    using Keys = PackedKeys;
    int8_t format;
    uint8_t unknown_01;
    uint16_t scales, rotations;
    uint8_t unknown_06[10];
    uint32_t stride;
    uint8_t unknown_14[0xc];
    int64_t keys_at;
    uint8_t unknown_28[8];
    int64_t spans_at;
    uint8_t unknown_38[8];
    int64_t minima_at;

    uint32_t rotation(uint32_t i) const { return scales + 4*i; }
    uint32_t position(uint32_t i) const { return rotation(rotations) + 3*i; }
};
static_assert(offsetof(PackedClip, scales) == 2 && offsetof(PackedClip, rotations) == 4);
static_assert(offsetof(PackedClip, stride) == 0x10 && offsetof(PackedClip, keys_at) == 0x20);
static_assert(offsetof(PackedClip, spans_at) == 0x30 && offsetof(PackedClip, minima_at) == 0x40);

struct PackedKeys {
    const uint16_t* keys;
    const float* spans;
    const float* minima;
    uint32_t stride;

    float scale_span(uint32_t i) const { return spans[int32_t(i)]; }
    float scale_minimum(uint32_t i) const { return minima[int32_t(i)]; }
    const float* position_span(uint32_t i) const { return spans + int32_t(i); }
    const float* position_minimum(uint32_t i) const { return minima + int32_t(i); }

    explicit PackedKeys(const PackedClip& clip)
        : keys(TrackClip::keys<uint16_t>(clip.keys_at)), spans(TrackClip::keys<float>(clip.spans_at)),
          minima(TrackClip::keys<float>(clip.minima_at)), stride(clip.stride) {}
};

D1_GAME_ABI void sample_packed_rotation(const PackedClip*, uint32_t, const SampleFrames*, Transform*);
D1_GAME_ABI void sample_packed_position(const PackedClip*, uint32_t, const SampleFrames*, Transform*);
D1_GAME_ABI void sample_packed_ranges(const PackedClip*, const SampleFrames*, const TrackRange*, Transform*);
D1_GAME_ABI void sample_packed_lists(const PackedClip*, const SampleFrames*, const TrackList*, const TrackList*,
                                     const TrackList*, Transform*);

// Format three uses clip-wide coefficients and maps rotation words to [-1,1].
struct UniformKeys;
struct UniformClip {
    using Keys = UniformKeys;
    int8_t format;
    uint8_t unknown_01;
    uint16_t scales, rotations;
    uint8_t unknown_06[10];
    uint32_t stride;
    float scale_span, scale_minimum;
    float position_span[3], position_minimum[3];
    uint8_t unknown_34[12];
    int64_t keys_at;

    uint32_t rotation(uint32_t i) const { return scales + 4*i; }
    uint32_t position(uint32_t i) const { return rotation(rotations) + 3*i; }
};
static_assert(offsetof(UniformClip, scales) == 2 && offsetof(UniformClip, rotations) == 4);
static_assert(offsetof(UniformClip, stride) == 0x10 && offsetof(UniformClip, keys_at) == 0x40);
static_assert(offsetof(UniformClip, scale_span) == 0x14 && offsetof(UniformClip, scale_minimum) == 0x18);
static_assert(offsetof(UniformClip, position_span) == 0x1c && offsetof(UniformClip, position_minimum) == 0x28);

struct UniformKeys {
    const uint16_t* keys;
    const UniformClip& clip;
    uint32_t stride;

    float scale_span(uint32_t) const { return clip.scale_span; }
    float scale_minimum(uint32_t) const { return clip.scale_minimum; }
    const float* position_span(uint32_t) const { return clip.position_span; }
    const float* position_minimum(uint32_t) const { return clip.position_minimum; }

    explicit UniformKeys(const UniformClip& c)
        : keys(TrackClip::keys<uint16_t>(c.keys_at)), clip(c), stride(c.stride) {}
};

D1_GAME_ABI void sample_uniform_rotation(const UniformClip*, uint32_t, const SampleFrames*, Transform*);
D1_GAME_ABI void sample_uniform_position(const UniformClip*, uint32_t, const SampleFrames*, Transform*);
D1_GAME_ABI void sample_uniform_ranges(const UniformClip*, const SampleFrames*, const TrackRange*, Transform*);
D1_GAME_ABI void sample_uniform_lists(const UniformClip*, const SampleFrames*, const TrackList*, const TrackList*,
                                     const TrackList*, Transform*);

// Format one indexes dense keys and Hermite curves from the same pose.
enum class CurveChannel { scale, rotation, position };

struct CurveHeader {
    int16_t durations, tangents, count; // offsets in bytes and segment count
};
static_assert(sizeof(CurveHeader) == 6 && offsetof(CurveHeader, count) == 4);

struct CurveKeys {
    const int16_t* first;
    const int16_t* second;
    const uint8_t* tangents; // null for dense keys
    float fraction;
    float span, offset;
};

struct CurveClip {
    int8_t format;
    uint8_t unknown_01;
    uint16_t scales, rotations;
    uint8_t unknown_06[0x12];
    int64_t dense_at;
    uint8_t unknown_20[8];
    int64_t curves_at;
    uint8_t unknown_30[8];
    int64_t durations_at;
    uint8_t unknown_40[8];
    int64_t tangents_at;
    uint8_t unknown_50[8];
    int64_t spans_at;
    uint8_t unknown_60[8];
    int64_t offsets_at;
    uint8_t unknown_70[8];
    int64_t indices_at;

    // 001ca960. The second frame selects the segment, the fractional
    // frame locates the sample inside it. Ties belong to the earlier one.
    static bool locate(const SampleFrames& f, int count, const uint8_t* durations, int& segment, float& fraction) {
        if (count <= 0 || int32_t(f.second) < 0) return false;
        uint32_t start = 0;
        for (int i = 0; i < count; ++i) {
            if (start + durations[i] >= f.second) {
                segment = i;
                fraction = (f.frame - float(start)) / float(durations[i]);
                return true;
            }
            start += durations[i];
        }
        segment = -1;
        fraction = 0;
        return false;
    }

    template<CurveChannel channel>
    CurveKeys resolve(uint32_t track, const SampleFrames& f) const {
        constexpr bool rotation = channel == CurveChannel::rotation, scale = channel == CurveChannel::scale;
        constexpr unsigned step = scale ? 1 : 3;
        const uint32_t component = (scale ? 0 : scales) + track;
        const uint32_t index = component + (scale || rotation ? 0 : rotations);
        const int ref = TrackClip::keys<int16_t>(indices_at)[int32_t(index)];
        CurveKeys keys{};
        if constexpr (!rotation) {
            keys.span = TrackClip::keys<float>(spans_at)[int32_t(component)];
            keys.offset = TrackClip::keys<float>(offsets_at)[int32_t(component)];
        }
        if (ref < 0) {
            const auto* base = TrackClip::keys<int16_t>(dense_at) + (-ref - 1);
            keys.first = base + int32_t(f.first * step);
            keys.second = base + int32_t(f.second * step);
        } else {
            const auto* base = TrackClip::keys<int16_t>(curves_at) + (ref - 1);
            CurveHeader header;
            std::memcpy(&header, base, sizeof header);
            const auto* durations = TrackClip::keys<uint8_t>(durations_at) + header.durations;
            int segment;
            if (!locate(f, header.count, durations, segment, keys.fraction)) return {};
            keys.first = base + 3 + segment * step;
            keys.second = keys.first + step;
            keys.tangents = TrackClip::keys<uint8_t>(tangents_at) + header.tangents + segment * (rotation ? 4 : step);
        }
        return keys;
    }
};
static_assert(offsetof(CurveClip, scales) == 2 && offsetof(CurveClip, rotations) == 4);
static_assert(offsetof(CurveClip, dense_at) == 0x18 && offsetof(CurveClip, curves_at) == 0x28);
static_assert(offsetof(CurveClip, durations_at) == 0x38 && offsetof(CurveClip, tangents_at) == 0x48);
static_assert(offsetof(CurveClip, spans_at) == 0x58 && offsetof(CurveClip, offsets_at) == 0x68);
static_assert(offsetof(CurveClip, indices_at) == 0x78);

D1_GAME_ABI bool locate_curve_segment(const SampleFrames*, int, const uint8_t*, int*, float*);
D1_GAME_ABI void sample_curve_scale(const CurveClip*, uint32_t, const SampleFrames*, Transform*);
D1_GAME_ABI void sample_curve_rotation(const CurveClip*, uint32_t, const SampleFrames*, Transform*);
D1_GAME_ABI void sample_curve_position(const CurveClip*, uint32_t, const SampleFrames*, Transform*);
D1_GAME_ABI void sample_curve_ranges(const CurveClip*, const SampleFrames*, const TrackRange*, Transform*);
D1_GAME_ABI void sample_curve_lists(const CurveClip*, const SampleFrames*, const TrackList*, const TrackList*,
                                    const TrackList*, Transform*);

// Shared by the faithful samplers and the single-bone float override.
// The horizontal reductions and reciprocal refinement retain lane order.
namespace track_math {
using engine::ordered::add;
using engine::ordered::mul;
using V = __m128;
inline V select(V mask, V yes, V no) {
    return _mm_or_ps(_mm_and_ps(mask, yes), _mm_andnot_ps(mask, no));
}

__attribute__((target("avx"))) inline V sum(V v) {
    const V pairs = add(v, _mm_shuffle_ps(v, v, 0x4e));
    return add(pairs, _mm_shuffle_ps(pairs, pairs, 0x93));
}

__attribute__((target("avx"))) inline V normalize(V q) {
    const V half = _mm_set1_ps(0.5f);
    const V length2 = sum(mul(q, q));
    const V estimate = _mm_rsqrt_ps(length2);
    const V error = _mm_sub_ps(half, mul(mul(estimate, estimate), mul(length2, half)));
    const V refined = add(estimate, mul(estimate, error));
    const V inverse = select(_mm_cmpeq_ps(refined, refined), refined, estimate);
    return _mm_andnot_ps(_mm_cmpeq_ps(inverse, _mm_set1_ps(std::numeric_limits<float>::infinity())), mul(q, inverse));
}

template<bool packed = false>
__attribute__((target("avx"))) inline V rotation(V a, V b, V weight) {
    const V zero = _mm_setzero_ps();
    const V flip = _mm_cmplt_ps(sum(mul(a, b)), zero);
    const V end = select(flip, _mm_sub_ps(zero, b), b);
    // The packed format multiplies the delta on the left (NaN payloads).
    const V delta = _mm_sub_ps(end, a);
    const V q = add(a, packed ? mul(delta, weight) : mul(weight, delta));
    return normalize(q);
}

}  // namespace track_math

}  // namespace d1::omaha
