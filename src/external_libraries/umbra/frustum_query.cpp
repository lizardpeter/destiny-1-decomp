// Umbra's frustum query (include/external_libraries/umbra/frustum_query.h). Verified by
// tests/replay/verify_frustum_query.py. The names and the file's place are made up (records/names.tsv).
#include "external_libraries/umbra/frustum_query.h"

#include <cstring>

namespace umbra {

using d1::game_function;
using d1::image_global;

namespace {
// The box's corner farthest along the plane, times the plane; added up as the original's pairs are, which is what
// keeps the sum the same to the bit.
__m128 plane_terms(const CullCamera& c, int32_t plane, __m128 box_min, __m128 box_max) {
    const __m128 farther = _mm_load_ps(reinterpret_cast<const float*>(c.farther[plane]));
    const __m128 corner = _mm_or_ps(_mm_andnot_ps(farther, box_min), _mm_and_ps(box_max, farther));
    return _mm_mul_ps(corner, _mm_load_ps(c.test_planes[plane]));
}
__m128 pairs(__m128 a, __m128 b) {
    return _mm_add_ps(_mm_shuffle_ps(a, b, _MM_SHUFFLE(2, 0, 2, 0)), _mm_shuffle_ps(a, b, _MM_SHUFFLE(3, 1, 3, 1)));
}
template <class T>
T* aligned(T* p, uintptr_t to) {
    return p ? reinterpret_cast<T*>((reinterpret_cast<uintptr_t>(p) + to - 1) & ~(to - 1)) : nullptr;
}
}  // namespace

D1_GAME_ABI bool box_visible(const CullCamera* camera, __m128 box_min, __m128 box_max) {
    const CullCamera& c = *camera;
    int32_t left = c.plane_count;
    if (left == 0) return true;
    const int32_t* order = c.order;
    __m128 least = _mm_setzero_ps();
    // (the minimum takes its second operand if either is NaN: a NaN forgets the planes before it in its lane)
    for (; left > 3; left -= 4, order += 4) {
        const __m128 a = pairs(plane_terms(c, order[0], box_min, box_max), plane_terms(c, order[1], box_min, box_max));
        const __m128 b = pairs(plane_terms(c, order[2], box_min, box_max), plane_terms(c, order[3], box_min, box_max));
        least = _mm_min_ps(least, pairs(a, b));
    }
    for (; left > 0; --left, ++order) {
        const __m128 t = plane_terms(c, *order, box_min, box_max), half = pairs(t, t);
        least = _mm_min_ps(least, pairs(half, half));
    }
    const __m128 outside = _mm_or_ps(_mm_cmplt_ps(_mm_load_ps(c.bounds_max), box_min), _mm_cmplt_ps(box_max, _mm_load_ps(c.bounds_min)));
    return _mm_movemask_ps(_mm_or_ps(outside, _mm_cmplt_ps(least, _mm_setzero_ps()))) == 0;
}
D1_FAITHFUL(01220cc0, box_visible);

void test_objects(const ObjectTests& t, ObjectList* visible) {
    const __m128 point = _mm_setr_ps(t.point[0], t.point[1], t.point[2], 1.0f);
    const __m128 scale = _mm_set1_ps(t.scale * t.scale);
    __m128 low = _mm_setzero_ps(), high = _mm_setr_ps(0, 0, 0, t.far_squared);
    for (int32_t i = 0; i < t.count; ++i) {
        if (t.ranges) low = _mm_loadu_ps(t.ranges[i].min), high = _mm_loadu_ps(t.ranges[i].max);
        if (t.skip[i >> 5] >> (i & 31) & 1) continue;
        const ObjectBox& b = t.boxes[i];
        if (!game_function<D1_GAME_ABI bool(const CullCamera*, __m128, __m128)>(0x01220cc0)(
                t.camera, _mm_setr_ps(b.min[0], b.min[1], b.min[2], 1.0f), _mm_setr_ps(b.max[0], b.max[1], b.max[2], 1.0f)))
            continue;
        const __m128 nearest = _mm_min_ps(high, _mm_max_ps(low, point));
        __m128 d = _mm_and_ps(_mm_sub_ps(nearest, point), _mm_castsi128_ps(_mm_setr_epi32(-1, -1, -1, 0)));
        d = _mm_mul_ps(d, d);
        d = pairs(d, d), d = _mm_mul_ps(scale, pairs(d, d));
        const __m128 out = _mm_or_ps(_mm_cmplt_ps(d, _mm_shuffle_ps(low, low, 0xff)), _mm_cmple_ps(_mm_shuffle_ps(high, high, 0xff), d));
        if (_mm_movemask_ps(out)) continue;
        if (visible->count < visible->capacity) visible->objects[visible->count] = i;
        ++visible->count;
    }
}

uint32_t query_frustum_with(float distance, const Query* query, uint32_t flags, const void* visibility, const void* camera,
                            const DistanceParameters* parameters, int32_t part, int32_t parts,
                            void (*test)(const ObjectTests& tests, ObjectList* visible)) {
    QueryScope scope;
    game_function<D1_GAME_ABI void(QueryScope*, const Query*, uint32_t)>(0x00f55650)(&scope, aligned(query, 8), flags);
    uint32_t result = 6;
    if (scope.query->tome) {
        result = 3;
        if (uint32_t(parts) - 1u <= 15u && part >= 0 && part < parts) {
            CullCamera c;
            const auto identity = game_function<D1_GAME_ABI void(float (*)[4])>(0x00f65ff0);
            identity(c.to_clip), identity(c.clip_columns);
            std::memset(c.planes, 0, sizeof c.planes);
            for (float& e : c.eye) e = 0;
            for (int32_t& u : c.clip_bounds) u = 0;
            game_function<D1_GAME_ABI void(float, CullCamera*, const void*, int32_t, int32_t)>(0x00f57de0)(distance, &c, aligned(camera, 4), part, parts);
            if (flags & 0x200) game_function<D1_GAME_ABI void(QueryScope*, const CullCamera*)>(0x00f56cb0)(&scope, &c);
            QueryOutput output;
            game_function<D1_GAME_ABI void(QueryOutput*, QueryScope*, const void*, const CullCamera*, bool)>(0x00f53da0)(&output, &scope, visibility, &c, false);
            const Tome* tome = scope.query->tome;
            if (output.visible && tome->boxes_at) {
                const auto at = [tome](uint32_t offset) { return reinterpret_cast<const uint8_t*>(tome) + offset; };
                ObjectTests t;
                t.camera = &c;
                t.boxes = reinterpret_cast<const ObjectBox*>(at(tome->boxes_at));
                t.ranges = tome->ranges_at ? reinterpret_cast<const ObjectRange*>(at(tome->ranges_at)) : nullptr;
                t.far_squared = image_global<const float*>(0x01a1ffa8)[12];  // (libc's _Flt: the most a float holds)
                t.count = tome->object_count;
                t.skip = output.skip;
                parameters = aligned(parameters, 4);
                std::memcpy(t.point, parameters && parameters->has_point ? parameters->point : c.eye, sizeof t.point);
                t.scale = 1.0f;
                if (parameters && !(0.0f >= parameters->scale)) t.scale = 1.0f < parameters->scale ? 1.0f : parameters->scale;  // (NaN stays)
                test(t, output.visible);
            }
            game_function<D1_GAME_ABI void(QueryOutput*)>(0x00f54310)(&output);
            result = scope.error;
        }
    }
    game_function<D1_GAME_ABI void(QueryScope*)>(0x00f55780)(&scope);
    return result;
}

D1_GAME_ABI uint32_t query_frustum(float distance, const Query* query, uint32_t flags, const void* visibility, const void* camera,
                                   const DistanceParameters* parameters, int32_t part, int32_t parts) {
    return query_frustum_with(distance, query, flags, visibility, camera, parameters, part, parts, test_objects);
}
D1_FAITHFUL(00f52c30, query_frustum);

}  // namespace umbra
