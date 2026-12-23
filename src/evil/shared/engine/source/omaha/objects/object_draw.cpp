// include/omaha/objects/object_draw.h. Verified by tests/replay/verify_object_draw.py. The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "omaha/objects/object_draw.h"

#include <immintrin.h>

#include <cstring>

namespace d1::omaha {
namespace {

__m128 mask(uint32_t x, uint32_t y, uint32_t z, uint32_t w) {
    return _mm_castsi128_ps(_mm_setr_epi32(int32_t(x), int32_t(y), int32_t(z), int32_t(w)));
}
template <int kOrder>
__m128 order(__m128 v) { return _mm_castsi128_ps(_mm_shuffle_epi32(_mm_castps_si128(v), kOrder)); }

// A function of a component's type at `slot`: its address, or 1 + a place in the component's virtual table; the
// component's own part it works on is `slot + 8`.
template <class F>
F* component_function(const ComponentRef& c, uint32_t slot, uint8_t** self) {
    const uint8_t* const functions = c.type + *reinterpret_cast<const int64_t*>(c.type + 0x18) + slot;
    *self = c.self + *reinterpret_cast<const int64_t*>(functions + 8);
    uint64_t fn = *reinterpret_cast<const uint64_t*>(functions);
    if (fn & 1) fn = *reinterpret_cast<const uint64_t*>(*reinterpret_cast<const uint64_t*>(*self) + fn - 1);
    return reinterpret_cast<F*>(fn);
}

struct Allocation {  // what 00076040 fills
    uint8_t* base;
    uint32_t size;
    uint32_t used;
};
void* frame_memory(void* memory, uint64_t size) {
    Allocation a;
    game_function<D1_GAME_ABI void(Allocation*, void*, uint64_t, uint32_t, uint32_t, uint32_t, uint64_t)>(0x00076040)(
        &a, memory, size, 0xffff, 0, 0, 0);
    return a.used + size <= a.size ? a.base + a.used : nullptr;
}

}  // namespace

void object_place(Transform* out, uint32_t object) {
    game_function<D1_GAME_ABI Transform*(Transform*, uint32_t)>(0x002ddbe0)(out, object);
}

void transform_matrix(float* out, const Transform& place) {
    const __m128 q = _mm_load_ps(place.rotation), p = _mm_load_ps(place.position);
    const __m128 zero = _mm_setzero_ps();
    const __m128 xyz = mask(~0u, ~0u, ~0u, 0), y = mask(0, ~0u, 0, 0), z = mask(0, 0, ~0u, 0);
    // s = 2 / |q|^2, 0 when that is next to nothing (three of the game's constants are set at its start)
    __m128 length = _mm_mul_ps(q, q);
    length = _mm_add_ps(length, order<0x4e>(length));
    length = _mm_add_ps(length, order<0x93>(length));
    const __m128 s = _mm_and_ps(_mm_cmplt_ps(image_global<__m128>(0x01ac6320), length),
                                _mm_mul_ps(_mm_div_ps(_mm_set1_ps(1.0f), length), image_global<__m128>(0x01ac63d0)));
    const __m128 scale = order<0xff>(p);
    const __m128 qs = _mm_mul_ps(q, s);
    const __m128 xq = _mm_mul_ps(order<0x00>(q), qs);  // x * (x y z w) * s
    const __m128 wq = _mm_mul_ps(order<0xff>(q), qs);  // w * (x y z w) * s
    const __m128 wzy = _mm_shuffle_ps(order<0x06>(wq), zero, 4);  // wz wy
    const __m128 xyz_ = _mm_shuffle_ps(order<0x09>(xq), zero, 4);     // xy xz
    const __m128 xx = _mm_shuffle_ps(order<0x00>(xq), zero, 4);
    const __m128 yz = _mm_mul_ps(_mm_and_ps(order<0x25>(q), xyz), _mm_and_ps(order<0x29>(qs), xyz));  // yy zy zz, by s
    const __m128 diagonal = _mm_add_ps(xx, _mm_and_ps(order<0x08>(yz), xyz));
    const __m128 sum = _mm_add_ps(xyz_, wzy), difference = _mm_sub_ps(xyz_, wzy);

    __m128 row = _mm_or_ps(_mm_and_ps(order<0x00>(sum), y), _mm_set_ss(1.0f));
    row = _mm_add_ps(_mm_and_ps(order<0x10>(difference), z), row);
    const __m128 all = _mm_add_ps(_mm_and_ps(yz, z), diagonal);
    row = _mm_sub_ps(row, _mm_move_ss(zero, order<0x02>(all)));
    _mm_store_ps(out, _mm_mul_ps(scale, row));

    const __m128 sign = image_global<__m128>(0x01ac6290);
    const __m128 wx = order<0x00>(wq);
    const __m128 signed_wx = _mm_or_ps(_mm_andnot_ps(sign, wx), _mm_and_ps(sign, _mm_sub_ps(zero, wx)));
    const __m128 cross = _mm_add_ps(order<0x55>(yz), signed_wx);

    row = _mm_or_ps(_mm_move_ss(zero, difference), _mm_setr_ps(0, 1.0f, 0, 0));
    row = _mm_add_ps(row, _mm_and_ps(order<0x00>(cross), z));
    row = _mm_sub_ps(row, _mm_and_ps(all, y));
    _mm_store_ps(out + 4, _mm_mul_ps(scale, row));

    row = _mm_or_ps(_mm_move_ss(zero, order<0x01>(sum)), _mm_setr_ps(0, 0, 1.0f, 0));
    row = _mm_add_ps(row, _mm_and_ps(cross, y));
    row = _mm_sub_ps(row, _mm_and_ps(order<0x00>(all), z));
    _mm_store_ps(out + 8, _mm_mul_ps(scale, row));
    _mm_store_ps(out + 12, _mm_or_ps(_mm_and_ps(p, xyz), _mm_setr_ps(0, 0, 0, 1.0f)));
}

D1_GAME_ABI float* object_matrix(float* out, uint32_t object) {
    Transform place;
    object_place(&place, object);
    transform_matrix(out, place);
    return out;
}
D1_FAITHFUL(002dde50, object_matrix);

D1_GAME_ABI void component_root(const ComponentRef* component, uint8_t which, Transform* out) {
    uint8_t* self;
    auto* const fn = component_function<D1_GAME_ABI void(uint8_t*, uint32_t, Transform*)>(*component, 0x1f8, &self);
    fn(self, which, out);
}
D1_FAITHFUL(00354ef0, component_root);

D1_GAME_ABI bool component_bones(const ComponentRef* component, const BoneRange* range, uint8_t which, Transform* out) {
    uint8_t* self;
    auto* const fn =
        component_function<D1_GAME_ABI bool(uint8_t*, const BoneRange*, uint32_t, Transform*)>(*component, 0x120, &self);
    return fn(self, range, which, out);
}
D1_FAITHFUL(00354d60, component_bones);

SkinnedExtract* skinned_extract_make_with(const RenderObject* object, void* memory, uint8_t* frame, bool more, bool check) {
    auto* const record = static_cast<SkinnedExtract*>(frame_memory(memory, sizeof(SkinnedExtract)));
    SkinnedExtract*& listed = reinterpret_cast<SkinnedExtract**>(frame + 0x658)[int64_t(object->skinned_index)];
    listed = record;
    if (check && !record) return nullptr;
    std::memset(static_cast<void*>(record), 0, sizeof *record);
    if (more) {
        record->unknown_70 = frame_memory(memory, 0x50);
        if (check && !record->unknown_70) return listed = nullptr;
        std::memset(record->unknown_70, 0, 0x50);
    }
    return record;
}

// (B0272: writes to null when the frame's memory is full, though its caller looks for null)
D1_GAME_ABI SkinnedExtract* skinned_extract_make(const RenderObject* object, void* memory, uint8_t* frame, bool more) {
    return skinned_extract_make_with(object, memory, frame, more, false);
}
D1_FAITHFUL(00893df0, skinned_extract_make);

}  // namespace d1::omaha
