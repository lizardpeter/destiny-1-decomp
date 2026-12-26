// P0212 and P0213. Retain first-match order for unsorted thresholds,
// overlapping intervals and equal angular distances.
#include "omaha/animation/blend_selection.h"
#include <bit>

namespace d1::omaha::blend {
namespace {
#define AVX2 __attribute__((target("avx2")))
AVX2 inline void thresholds(const RelativeList* list, Pair* out, float value) {
    const int n = int(list->count);
    if (n <= 0) { *out = {}; return; }
    const auto* keys = list->data<Key>();
    const auto target = _mm256_set1_ps(value);
    int i = 0;
    for (; n - i >= 8; i += 8) {
        const auto* p = keys + i;
        const auto group = _mm256_setr_ps(p[0].threshold, p[1].threshold, p[2].threshold, p[3].threshold,
                                          p[4].threshold, p[5].threshold, p[6].threshold, p[7].threshold);
        const unsigned mask = _mm256_movemask_ps(_mm256_cmp_ps(group, target, _CMP_GE_OQ));
        if (mask) {
            sample(keys, i + std::countr_zero(mask), value, out);
            return;
        }
    }
    while (i + 1 < n && !(keys[i].threshold >= value)) ++i;
    sample(keys, i < n ? i : n - 1, value, out);
}
D1_GAME_ABI AVX2 void pick_wide(const RelativeList* list, Pair* out, float value) {
    thresholds(list, out, value);
}
D1_ENHANCED(004b5650, pick_wide);
D1_ENHANCED(004b5750, pick_wide);

D1_GAME_ABI AVX2 bool apply_primary(State* state, const RelativeList* list, float value) {
    Pair samples;
    thresholds(list, &samples, value);
    return apply(state, samples, 1);
}
D1_GAME_ABI AVX2 bool apply_secondary(State* state, const RelativeList* list, float value) {
    Pair samples;
    thresholds(list, &samples, value);
    return apply(state, samples, 2);
}
D1_ENHANCED(004b4b50, apply_primary);
D1_ENHANCED(004b4c40, apply_secondary);

D1_GAME_ABI AVX2 void pick_range(const Direction* direction, Pair* out, float value) {
    const int n = int(direction->ranges.count);
    if (n <= 0) { *out = {}; return; }
    const auto* ranges = direction->ranges.data<Range>();
    if (n <= 4) {
        int i = 0;
        if (n >= 4 && (value > ranges[3].lower || value > ranges[3].upper)) i = 3;
        else if (n >= 3 && (value > ranges[2].lower || value > ranges[2].upper)) i = 2;
        else if (n >= 2 && (value > ranges[1].lower || value > ranges[1].upper)) i = 1;
        range_sample(ranges, n, i, value, out);
        return;
    }
    const auto target = _mm256_set1_ps(value);
    int end = n;
    while (end >= 4) {
        const auto* r = ranges + end - 4;
        const auto bounds = _mm256_setr_ps(r[0].upper, r[0].lower, r[1].upper, r[1].lower,
                                           r[2].upper, r[2].lower, r[3].upper, r[3].lower);
        const unsigned mask = _mm256_movemask_ps(_mm256_cmp_ps(target, bounds, _CMP_GT_OQ));
        end -= 4;
        if (mask) {
            range_sample(ranges, n, end + (std::bit_width(mask) - 1) / 2, value, out);
            return;
        }
    }
    while (end > 1 && !(value > ranges[end-1].upper) && !(value > ranges[end-1].lower)) --end;
    range_sample(ranges, n, end ? end - 1 : 0, value, out);
}
D1_ENHANCED(004b5850, pick_range);

AVX2 inline __m256 angular_distance(__m256 angles, __m256 target) {
    constexpr float pi = 3.14159265f;
    const auto zero = _mm256_setzero_ps();
    auto d = _mm256_sub_ps(angles, target);
    // Two additions and comparisons, not a modulo. Preserve rounding near +/-pi.
    auto high = _mm256_cmp_ps(_mm256_add_ps(d, _mm256_set1_ps(-pi)), zero, _CMP_GE_OQ);
    d = _mm256_blendv_ps(d, _mm256_add_ps(d, _mm256_set1_ps(-2*pi)), high);
    auto low = _mm256_cmp_ps(_mm256_add_ps(d, _mm256_set1_ps(pi)), zero, _CMP_NGE_UQ);
    d = _mm256_blendv_ps(d, _mm256_add_ps(d, _mm256_set1_ps(2*pi)), low);
    return _mm256_and_ps(d, _mm256_castsi256_ps(_mm256_set1_epi32(0x7fffffff)));
}

D1_GAME_ABI AVX2 int nearest_direction(const RelativeList* list, float angle) {
    const int n = int(list->count);
    if (n < 2) return n == 1 ? 0 : -1;
    const auto* p = list->data<Direction>();
    const auto lanes = _mm256_setr_epi32(0,1,2,3,4,5,6,7);
    const auto target = _mm256_set1_ps(angle);
    auto best = _mm256_set1_ps(FLT_MAX);
    if (n <= 8) {
        const float a = p[0].angle, b = p[1].angle;
        if (n == 2) {
            const auto packed = _mm256_setr_ps(a, b, a, b, a, b, a, b);
            const auto d = _mm256_castps256_ps128(_mm256_min_ps(angular_distance(packed, target), best));
            return d[1] < d[0] ? 1 : (d[0] < FLT_MAX ? 0 : -1);
        }
        const float c = p[2].angle;
        const float d = n > 3 ? p[3].angle : c;
        const auto low = _mm_setr_ps(a, b, c, d);
        auto packed = _mm256_broadcast_ps(&low);
        if (n > 4) {
            const float e = p[4].angle;
            const float f = n > 5 ? p[5].angle : e;
            const float g = n > 6 ? p[6].angle : f;
            const float h = n > 7 ? p[7].angle : g;
            packed = _mm256_insertf128_ps(packed, _mm_setr_ps(e, f, g, h), 1);
        }
        // Repeated lanes are always later than the original. Select the
        // first minimum with one mask, ignoring unordered and FLT_MAX.
        const auto delta = angular_distance(packed, target);
        const auto valid = _mm256_min_ps(delta, best);
        auto m = _mm_min_ps(_mm256_castps256_ps128(valid), _mm256_extractf128_ps(valid, 1));
        m = _mm_min_ps(m, _mm_permute_ps(m, 0x4e));
        m = _mm_min_ps(m, _mm_permute_ps(m, 0xb1));
        const unsigned hits = _mm256_movemask_ps(_mm256_cmp_ps(delta, _mm256_broadcastss_ps(m), _CMP_EQ_OQ));
        return _mm_cvtss_f32(m) < FLT_MAX ? int(std::countr_zero(hits)) : -1;
    }
    auto ids = _mm256_set1_epi32(INT32_MAX);
    for (int i = 0;;) {
        const auto* r = p + i;
        const auto values = _mm256_setr_ps(r[0].angle, r[1].angle, r[2].angle, r[3].angle,
                                           r[4].angle, r[5].angle, r[6].angle, r[7].angle);
        const auto d = angular_distance(values, target);
        const auto closer = _mm256_cmp_ps(d, best, _CMP_LT_OQ);
        best = _mm256_min_ps(d, best);
        const auto index = _mm256_add_epi32(lanes, _mm256_set1_epi32(i));
        ids = _mm256_blendv_epi8(ids, index, _mm256_castps_si256(closer));
        if (n - i <= 8) break;
        // Overlap the last full group. A duplicate cannot displace an earlier tie.
        i = n - i < 16 ? n - 8 : i + 8;
    }
    auto m = _mm_min_ps(_mm256_castps256_ps128(best), _mm256_extractf128_ps(best, 1));
    m = _mm_min_ps(m, _mm_permute_ps(m, 0x4e));
    m = _mm_min_ps(m, _mm_permute_ps(m, 0xb1));
    const auto wins = _mm256_cmp_ps(best, _mm256_broadcastss_ps(m), _CMP_EQ_OQ);
    ids = _mm256_blendv_epi8(_mm256_set1_epi32(INT32_MAX), ids, _mm256_castps_si256(wins));
    auto idx = _mm_min_epi32(_mm256_castsi256_si128(ids), _mm256_extracti128_si256(ids, 1));
    idx = _mm_min_epi32(idx, _mm_shuffle_epi32(idx, 0x4e));
    idx = _mm_min_epi32(idx, _mm_shuffle_epi32(idx, 0xb1));
    const int answer = _mm_cvtsi128_si32(idx);
    return answer == INT32_MAX ? -1 : answer;
}
D1_ENHANCED(004b5b50, nearest_direction);
#undef AVX2
}  // namespace
}  // namespace d1::omaha::blend
