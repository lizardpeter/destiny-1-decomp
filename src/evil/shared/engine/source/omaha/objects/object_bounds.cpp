// 00334a40. Proposed names and path. See tests/replay/verify_object_bounds.py.
#include "omaha/objects/object_bounds.h"

namespace d1::omaha {

__attribute__((target("avx"))) D1_GAME_ABI void bound_object(const ObjectBounds* list, int32_t first, __m128* out) {
    using namespace bounds;
    const auto [hi, lo] = extents(list, first, list->count);

    // The sphere of the box is written before the radius pass. If the
    // destination is itself in the list, that pass sees the new value.
    const V half = table(0x01ac63c0);
    const V middle = add(hi, mul(_mm_sub_ps(lo, hi), half));
    const V box = choose(table(0x01ac62b0), length(mul(_mm_sub_ps(hi, lo), half)), middle);
    *out = box;
    V radius = table(0x01ac6350);
    const int count = list->count;
    for (int i = first; i < count; ++i) {
        const V s = list->spheres[i];
        const V reach = add(copy_lane<3>(s), length(_mm_sub_ps(center(s), center(box))));
        radius = _mm_max_ps(radius, reach);
    }
    *out = choose(table(0x01ac62f0), box, radius);
}
D1_FAITHFUL(00334a40, bound_object);

}  // namespace d1::omaha
