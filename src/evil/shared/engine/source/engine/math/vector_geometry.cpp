// Vector math helpers. Proposed path and names (records/names.tsv).
// The packed routines leave the full four-lane result in XMM0, including the comparison mask.
#include <xmmintrin.h>

#include "d1/image.h"

namespace d1 {
namespace {

// The order of the adds is observable. W has no weight in the distance.
inline __m128 length_squared_xyz(__m128 v) {
    const __m128 sq = _mm_mul_ps(v, v);
    const __m128 x = _mm_shuffle_ps(sq, sq, 0x00);
    const __m128 y = _mm_shuffle_ps(sq, sq, 0x55);
    const __m128 z = _mm_shuffle_ps(sq, sq, 0xaa);
    return _mm_add_ps(z, _mm_add_ps(x, y));
}

inline __m128 yzx(__m128 v) { return _mm_shuffle_ps(v, v, 0xc9); }
inline __m128 zxy(__m128 v) { return _mm_shuffle_ps(v, v, 0xd2); }

}  // namespace

D1_GAME_ABI __m128 within_radii_xyz(const __m128* a, const __m128* b, const __m128* radii) {
    const __m128 distance_sq = length_squared_xyz(_mm_sub_ps(*b, *a));
    return _mm_cmple_ps(distance_sq, _mm_mul_ps(*radii, *radii));
}
D1_FAITHFUL(00092c00, within_radii_xyz);

D1_GAME_ABI __m128 point_line_distance_squared_xyz(const __m128* point, const __m128* origin,
                                                  const __m128* direction) {
    const __m128 delta = _mm_sub_ps(*point, *origin);
    const __m128 cross = _mm_sub_ps(_mm_mul_ps(yzx(*direction), zxy(delta)),
                                    _mm_mul_ps(zxy(*direction), yzx(delta)));
    // B0290: the original divides even for a zero-length direction.
    return _mm_div_ps(length_squared_xyz(cross), length_squared_xyz(*direction));
}
D1_FAITHFUL(00098840, point_line_distance_squared_xyz);

D1_GAME_ABI __m128 approach_components(const __m128* current, const __m128* target,
                                      const __m128* rate, const __m128* step) {
    const __m128 delta = _mm_sub_ps(*target, *current);
    const __m128 limit = _mm_mul_ps(*rate, *step);
    // Keep the operand order of maxps and minps for signed zero and unordered inputs.
    const __m128 lower = _mm_sub_ps(_mm_setzero_ps(), limit);
    return _mm_add_ps(*current, _mm_min_ps(_mm_max_ps(delta, lower), limit));
}
D1_FAITHFUL(000999f0, approach_components);

// The following four helpers instead take pairs of consecutive floats, without an alignment
// requirement beyond that of float. They return a scalar in the low lane of XMM0.
D1_GAME_ABI float dot_xy(const float a[2], const float b[2]) {
    return a[0] * b[0] + a[1] * b[1];
}
D1_FAITHFUL(000a8670, dot_xy);

D1_GAME_ABI float determinant_xy(const float a[2], const float b[2]) {
    return a[0] * b[1] - a[1] * b[0];
}
D1_FAITHFUL(000a8690, determinant_xy);

D1_GAME_ABI float length_squared_xy(const float v[2]) {
    return v[0] * v[0] + v[1] * v[1];
}
D1_FAITHFUL(000a9a10, length_squared_xy);

D1_GAME_ABI float length_xy(const float v[2]) {
    const float sq = v[0] * v[0] + v[1] * v[1];
    return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(sq)));
}
D1_FAITHFUL(000aa520, length_xy);

}  // namespace d1
