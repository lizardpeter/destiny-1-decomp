// 0064e890. Proposed names and path. tests/replay/verify_sphere_segment.py.
#include "omaha/objects/sphere_segment.h"

namespace d1::omaha {
namespace {
using V = __m128;
template<int i> V lane(V v) { return _mm_shuffle_ps(v, v, 0x55 * i); }
V dot(V a, V b) {
    const V p = _mm_mul_ps(a, b);
    return _mm_add_ps(lane<2>(p), _mm_add_ps(lane<0>(p), lane<1>(p)));
}
bool all(V x) { return _mm_movemask_ps(x) == 15; }
}  // namespace

D1_GAME_ABI bool segment_exits_sphere(const V* point, int32_t handle, const SphereList* list) {
    if (handle == -1) return false;
    const int count = *list->count;
    if (count <= 0) return false;
    const V zero = _mm_setzero_ps(), one = image_global<V>(0x01644010);
    const V direction = _mm_sub_ps(object_center(handle), *point);
    const V a = dot(direction, direction);
    const V inv = _mm_div_ps(one, _mm_add_ps(a, a)), factor = _mm_mul_ps(a, image_global<V>(0x01644020));
    const V threshold = _mm_sub_ps(zero, image_global<V>(0x01ac6320));
    for (int i = 0; i < count; ++i) {
        const V s = list->spheres[i], radius = lane<3>(s), delta = _mm_sub_ps(*point, s);
        const V c = _mm_sub_ps(dot(delta, delta), _mm_mul_ps(radius, radius));
        const V projection = dot(direction, delta), b = _mm_add_ps(projection, projection);
        const V disc = _mm_sub_ps(_mm_mul_ps(b, b), _mm_mul_ps(factor, c));
        if (!all(_mm_and_ps(_mm_cmplt_ps(zero, a), _mm_cmple_ps(threshold, disc)))) continue;
        const V root = _mm_sqrt_ps(_mm_max_ps(disc, zero)), neg = _mm_sub_ps(zero, b);
        const V far = _mm_mul_ps(_mm_add_ps(neg, root), inv);
        const V near = _mm_mul_ps(_mm_sub_ps(neg, root), inv);
        // Both comparisons on the upper side use the farther root, including 0064ea50.
        const V within = _mm_and_ps(_mm_cmple_ps(zero, far), _mm_cmple_ps(far, one));
        const V at_start = _mm_and_ps(_mm_cmple_ps(zero, near), _mm_cmple_ps(far, zero));
        if (all(_mm_or_ps(within, at_start))) return true;
    }
    return false;
}
D1_FAITHFUL(0064e890, segment_exits_sphere);

}  // namespace d1::omaha
