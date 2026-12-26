// Tables consumed by 004b3070, 004b33d0 and 004b66f0. Proposed field names.
#pragma once
#include <cfloat>
#include <immintrin.h>
#include "d1/image.h"
#include "omaha/relative_list.h"
#include "engine/math/ordered.h"

namespace d1::omaha::blend {
struct Key { float threshold; int32_t id; float value; };
struct Range { int32_t id; float scale, upper, lower; };
struct Direction {
    uint8_t unknown00[0x28];
    RelativeList ranges;
    float angle;
    uint8_t unknown3c[12];
};
static_assert(sizeof(Key) == 12 && sizeof(Range) == 16 && sizeof(Direction) == 72);
static_assert(offsetof(Direction, ranges) == 0x28 && offsetof(Direction, angle) == 0x38);
struct Sample { int32_t id = -1; float value = -FLT_MAX, weight = -FLT_MAX; };
struct Pair { Sample first, second; };
struct Layer { int32_t kind; float value, elapsed; Pair samples; };
struct State { Layer active, previous; float previous_weight; };
static_assert(sizeof(Pair) == 24 && offsetof(Pair, second) == 12);
static_assert(offsetof(State, previous) == 0x24 && offsetof(State, previous_weight) == 0x48);
using Pick = D1_GAME_ABI void(const RelativeList*, Pair*, float);
using Apply = D1_GAME_ABI bool(State*, const RelativeList*, float);
using Select = D1_GAME_ABI int(const RelativeList*, float);
using Lookup = D1_GAME_ABI const Direction*(const RelativeList*, int64_t);
using Compute = D1_GAME_ABI void(const Direction*, Pair*, float);

// Both threshold tables select the current entry before its predecessor.
inline void sample(const Key* keys, int i, float value, Pair* out) {
    *out = {};
    if (i < 0) return;
    const auto& k = keys[i];
    out->first = {k.id, k.value, 1.f};
    if (i && !(value >= k.threshold)) {
        const auto& prev = keys[i - 1];
        const float weight = (value - prev.threshold) / (k.threshold - prev.threshold);
        out->first.weight = weight;
        out->second = {prev.id, prev.value, 1.f - weight};
    }
}

__attribute__((target("avx"))) inline bool apply(State* state, const Pair& samples, int kind) {
    if (samples.first.id == -1) return false;
    if (state->active.kind) {
        state->previous = state->active;
        state->previous_weight = 1;
    }
    const auto& a = samples.first;
    const auto& b = samples.second;
    float value = a.value;
    if (b.id != -1) {
        using engine::ordered::add;
        using engine::ordered::mul;
        const auto first = mul(_mm_set_ss(a.weight), _mm_set_ss(a.value));
        const auto second = mul(_mm_set_ss(b.weight), _mm_set_ss(b.value));
        const auto sum = add(first, second);
        value = _mm_cvtss_f32(_mm_div_ss(sum, add(_mm_set_ss(a.weight), _mm_set_ss(b.weight))));
    }
    state->active = {kind, value, 0, samples};
    return true;
}

inline void range_sample(const Range* ranges, int count, int i, float value, Pair* out) {
    *out = {};
    if (i < 0) return;
    const auto& a = ranges[i];
    out->first = {a.id, 1, 0};
    if (!(value > a.upper)) {
        const float at = value + (-.0001f) >= 0.f ? value : .0001f;
        out->first.weight = at / a.scale;
    } else if (i == count - 1) {
        out->first.weight = value / a.scale;
    } else {
        const auto& b = ranges[i+1];
        const float t = (value - a.upper) / (b.lower - a.upper);
        out->first = {a.id, 1.f - t, a.upper / a.scale};
        out->second = {b.id, t, b.lower / b.scale};
    }
}
}  // namespace d1::omaha::blend
