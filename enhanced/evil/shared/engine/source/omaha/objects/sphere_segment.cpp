// P0163. Eight independent sphere exit tests together.
#include "omaha/objects/sphere_segment.h"

#include <cstring>

namespace d1::omaha {
namespace {
#define SEGMENT_AVX2 __attribute__((target("avx2")))
using Wide = __m256;
using V = __m128;
float dot(V a, V b) {
    const V p = _mm_mul_ps(a, b);
    return p[2] + (p[0] + p[1]);
}

struct Segment {
    V start, direction;
    float factor, inv;
    V threshold;

    // A positive squared length gives a nonnegative reciprocal, so the
    // nearer root cannot exceed the farther one. The second clause in
    // 0064ea4b..0064ea5a only adds cases with far == 0, already accepted.
    bool one(V s) const {
        const V delta = _mm_sub_ps(start, s);
        const float c = dot(delta, delta) - s[3] * s[3];
        const float p = dot(direction, delta), b = p + p;
        const float d = b * b - factor * c;
        if (_mm_movemask_ps(_mm_cmple_ps(threshold, _mm_set1_ps(d))) != 15) return false;
        const float root = _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(d > 0 ? d : 0)));
        const float far = ((0.0f - b) + root) * inv;
        return 0.0f <= far && far <= 1.0f;
    }

    SEGMENT_AVX2 bool eight(const V* spheres, Wide limit) const {
        Wide s[4];
        std::memcpy(s, spheres, sizeof s);
        const Wide a = _mm256_unpacklo_ps(s[0], s[1]), b = _mm256_unpacklo_ps(s[2], s[3]);
        const Wide c = _mm256_unpackhi_ps(s[0], s[1]), d = _mm256_unpackhi_ps(s[2], s[3]);
        const Wide x = _mm256_sub_ps(_mm256_set1_ps(start[0]), _mm256_shuffle_ps(a, b, 0x44));
        const Wide y = _mm256_sub_ps(_mm256_set1_ps(start[1]), _mm256_shuffle_ps(a, b, 0xee));
        const Wide z = _mm256_sub_ps(_mm256_set1_ps(start[2]), _mm256_shuffle_ps(c, d, 0x44));
        const Wide radius = _mm256_shuffle_ps(c, d, 0xee);
        const Wide squared = z * z + (x * x + y * y) - radius * radius;
        const Wide p = _mm256_set1_ps(direction[2]) * z + (_mm256_set1_ps(direction[0]) * x + _mm256_set1_ps(direction[1]) * y);
        const Wide twice = p + p, disc = twice * twice - _mm256_set1_ps(factor) * squared;
        const Wide valid = _mm256_cmp_ps(limit, disc, _CMP_LE_OQ);
        if (!_mm256_movemask_ps(valid)) return false;
        const Wide zero = _mm256_setzero_ps();
        const Wide root = _mm256_sqrt_ps(_mm256_max_ps(disc, zero));
        const Wide far = ((zero - twice) + root) * _mm256_set1_ps(inv);
        const Wide within = _mm256_and_ps(_mm256_cmp_ps(zero, far, _CMP_LE_OQ),
                                         _mm256_cmp_ps(far, _mm256_set1_ps(1.0f), _CMP_LE_OQ));
        return _mm256_movemask_ps(_mm256_and_ps(valid, within)) != 0;
    }

    SEGMENT_AVX2 bool groups(const V* spheres, int n) const {
        // Every lane of the original threshold must accept the discriminant.
        if (_mm_movemask_ps(_mm_cmpunord_ps(threshold, threshold))) return false;
        const V pairs = _mm_max_ps(threshold, _mm_movehl_ps(threshold, threshold));
        const Wide limit = _mm256_set1_ps(_mm_max_ss(pairs, _mm_movehdup_ps(pairs))[0]);
        for (int i = 0; i < n; i += 8)
            if (eight(spheres + i, limit)) return true;
        return false;
    }
};
}  // namespace

__attribute__((target("avx"))) D1_GAME_ABI bool segment_exits_sphere_enhanced(const V* point, int32_t handle, const SphereList* list) {
    if (handle == -1) return false;
    const int count = *list->count;
    if (count <= 0) return false;
    const V direction = _mm_sub_ps(object_center(handle), *point);
    const float a = dot(direction, direction);
    if (!(a > 0.0f)) return false;
    const V threshold = _mm_sub_ps(_mm_setzero_ps(), image_global<V>(0x01ac6320));
    const Segment segment{*point, direction, 4.0f * a, 1.0f / (a + a), threshold};
    // Keep early hits cheap. Handle the ragged end at the front so the
    // remainder is all full groups, even for unaligned starts.
    const int prefix = count < 12 ? count : 4 + ((count - 4) & 7);
    for (int i = 0; i < prefix; ++i)
        if (segment.one(list->spheres[i])) return true;
    return prefix < count && segment.groups(list->spheres + prefix, count - prefix);
}
#undef SEGMENT_AVX2
D1_ENHANCED(0064e890, segment_exits_sphere_enhanced);

}  // namespace d1::omaha
