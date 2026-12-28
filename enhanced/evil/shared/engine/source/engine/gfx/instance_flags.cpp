// P0224. Flags of eight mesh instances at a time in AVX2.
#include <cstring>

#include "engine/gfx/instance_flags.h"

namespace d1::engine::gfx {
namespace {

#define MESH_AVX2 __attribute__((target("avx2")))
#define MESH_AVX2_INLINE __attribute__((target("avx2"), always_inline)) inline

template <class T>
const T* at(const RenderView* view, size_t offset) {
    return reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(view) + offset);
}

// What is the same for every instance, spread over a vector once.
struct Setup {
    __m256 plane[7][4];  // the view's six, then the near one turned round at the far distance
    __m256 inverse[6];
    __m256 not_leaving[6], not_entering[6];  // all ones where the plane says nothing
    __m256 neither[6];
    __m256 eye[3];
    __m256 full, rate, last_rate, smallest;
    __m256 first_odd, first_even, second, last;
};

MESH_AVX2_INLINE __m256 mask_of(bool set) { return _mm256_castsi256_ps(_mm256_set1_epi32(set ? -1 : 0)); }

// Two entries side by side, or one twice.
MESH_AVX2_INLINE __m256 pair(const __m128& low, const __m128& high) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(low), high, 1);
}

MESH_AVX2_INLINE __m256 distance(__m256 x, __m256 y, __m256 z, const __m256 (&p)[4]) {
    const __m256 sum = _mm256_add_ps(_mm256_mul_ps(y, p[1]), _mm256_add_ps(p[3], _mm256_mul_ps(x, p[0])));
    return _mm256_add_ps(_mm256_mul_ps(z, p[2]), sum);
}

// any_neither: some plane runs along the direction, or the direction is not a number.
template <bool any_neither>
MESH_AVX2_INLINE __m128i eight(const Setup& s, const MeshBounds& low, const MeshBounds& high) {
    const __m256 zero = _mm256_setzero_ps();
    const __m256 x = pair(low.x, high.x), y = pair(low.y, high.y), z = pair(low.z, high.z);
    const __m256 radius = pair(low.radius, high.radius);
    const __m256 below = _mm256_sub_ps(zero, radius);

    __m256 d[6];
    for (int i = 0; i < 6; ++i) d[i] = distance(x, y, z, s.plane[i]);
    const __m256 nearest = _mm256_min_ps(_mm256_min_ps(_mm256_min_ps(d[0], d[1]), _mm256_min_ps(d[2], d[3])),
                                         _mm256_min_ps(d[4], d[5]));
    const __m256 outside = _mm256_cmp_ps(nearest, below, _CMP_LE_OS);

    // A plane that says nothing makes its time all ones, which is not a number. MAXPS and MINPS then give their
    // second operand, as they do for the original's comparisons with anything that isn't one.
    const auto time = [&](int i, __m256 reach) MESH_AVX2 {
        return _mm256_mul_ps(s.inverse[i], _mm256_add_ps(radius, reach));
    };
    const __m256 from_near = time(0, d[0]);
    __m256 first = _mm256_blendv_ps(from_near, _mm256_set1_ps(-__FLT_MAX__), s.not_leaving[0]);
    __m256 last = _mm256_blendv_ps(from_near, _mm256_set1_ps(__FLT_MAX__), s.not_entering[0]);
    for (int i = 1; i < 6; ++i) {
        const __m256 t = time(i, i == 1 ? distance(x, y, z, s.plane[6]) : d[i]);
        first = _mm256_max_ps(_mm256_or_ps(t, s.not_leaving[i]), first);
        last = _mm256_min_ps(_mm256_or_ps(t, s.not_entering[i]), last);
    }
    __m256 missed = _mm256_or_ps(_mm256_cmp_ps(last, first, _CMP_LE_OS), _mm256_cmp_ps(last, zero, _CMP_LE_OS));
    if constexpr (any_neither)
        for (int i = 0; i < 6; ++i)
            missed = _mm256_or_ps(missed, _mm256_and_ps(s.neither[i], _mm256_cmp_ps(d[i], below, _CMP_LE_OS)));

    const __m256 dx = _mm256_sub_ps(x, s.eye[0]), dy = _mm256_sub_ps(y, s.eye[1]), dz = _mm256_sub_ps(z, s.eye[2]);
    const __m256 from_eye = _mm256_sqrt_ps(_mm256_add_ps(
        _mm256_mul_ps(dz, dz),
        _mm256_add_ps(_mm256_mul_ps(dy, dy),
                      _mm256_add_ps(_mm256_mul_ps(dx, dx), _mm256_set1_ps(1.0000000116860974e-07f)))));
    const __m256 big = _mm256_cmp_ps(_mm256_mul_ps(s.smallest, from_eye), radius, _CMP_LE_OS);

    // The level of detail. The blend reads each lane's sign: the lowest bit, moved there.
    const __m256 lod_first = pair(low.lod_first, high.lod_first);
    const __m256 scale = _mm256_blendv_ps(
        s.first_even, s.first_odd, _mm256_castsi256_ps(_mm256_slli_epi32(_mm256_castps_si256(lod_first), 31)));
    const __m256 past_first = _mm256_mul_ps(s.rate, _mm256_sub_ps(from_eye, _mm256_mul_ps(lod_first, scale)));
    const __m256 past_second = _mm256_mul_ps(
        s.rate, _mm256_sub_ps(from_eye, _mm256_mul_ps(s.second, pair(low.lod_second, high.lod_second))));
    const __m256 past_last = _mm256_mul_ps(
        s.last_rate, _mm256_sub_ps(from_eye, _mm256_mul_ps(s.last, pair(low.lod_last, high.lod_last))));
    const auto clamp = [&](__m256 v) MESH_AVX2 { return _mm256_min_ps(_mm256_max_ps(v, zero), s.full); };
    const __m256 two = _mm256_add_ps(clamp(_mm256_max_ps(past_first, _mm256_add_ps(s.full, past_second))),
                                     clamp(past_second));
    const __m256 three = _mm256_add_ps(clamp(_mm256_min_ps(past_last, _mm256_sub_ps(past_second, s.full))),
                                       _mm256_set1_ps(8388608.0f));
    const __m256i lod = _mm256_castps_si256(_mm256_add_ps(two, three));

    __m256i flags = _mm256_or_si256(
        lod, _mm256_and_si256(_mm256_castps_si256(outside), _mm256_set1_epi32(instance_flag::hidden)));
    flags = _mm256_or_si256(
        flags, _mm256_and_si256(_mm256_castps_si256(missed), _mm256_set1_epi32(instance_flag::no_sweep)));
    // Small, or past the first level. The original adds the second in a loop of its own after mesh_visibility,
    // which changes only the highest bit.
    const __m256i nearest_level = _mm256_cmpeq_epi32(_mm256_and_si256(flags, _mm256_set1_epi32(instance_flag::lod)),
                                                     _mm256_setzero_si256());
    flags = _mm256_or_si256(flags, _mm256_andnot_si256(_mm256_and_si256(_mm256_castps_si256(big), nearest_level),
                                                       _mm256_set1_epi32(instance_flag::small)));
    const __m256i bytes = _mm256_shuffle_epi8(
        flags, _mm256_setr_epi8(0, 4, 8, 12, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
                                0, 4, 8, 12, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1));
    return _mm_unpacklo_epi32(_mm256_castsi256_si128(bytes), _mm256_extracti128_si256(bytes, 1));
}

template <bool any_neither>
MESH_AVX2 void all(const Setup& s, const MeshBounds* batch, uint32_t count, uint8_t* flags) {
    for (; count >= 2; count -= 2, batch += 2, flags += 8)
        _mm_storel_epi64(reinterpret_cast<__m128i*>(flags), eight<any_neither>(s, batch[0], batch[1]));
    if (count) {
        const int32_t four = _mm_cvtsi128_si32(eight<any_neither>(s, batch[0], batch[0]));
        std::memcpy(flags, &four, sizeof four);
    }
}

}  // namespace

MESH_AVX2 D1_GAME_ABI void instance_flags_enhanced(float far_distance, const Mesh* mesh, uint8_t used, const RenderView* view,
                                               const MeshVisibilityBit* state, const uint8_t* table,
                                               const __m128* direction, uint8_t* flags) {
    const uint32_t count = uint32_t(mesh->bounds.count);
    if (int32_t(count) < 0) return instance_flags(far_distance, mesh, used, view, state, table, direction, flags);
    if (count) {
        ViewPlanes planes;
        game_function<MakeViewPlanes>(0x10726c0)(&planes, at<float>(view, kViewPlaneMatrix),
                                                 at<float>(view, kViewPlaneOrigin), view->matrices.depth_down);
        Setup s;
        const auto spread = [](__m256 (&out)[4], __m128 p) MESH_AVX2 {
            out[0] = _mm256_broadcastss_ps(p);
            out[1] = _mm256_broadcastss_ps(_mm_permute_ps(p, 0x55));
            out[2] = _mm256_broadcastss_ps(_mm_permute_ps(p, 0xaa));
            out[3] = _mm256_broadcastss_ps(_mm_permute_ps(p, 0xff));
        };
        for (int i = 0; i < 6; ++i) spread(s.plane[i], planes.plane[i]);
        spread(s.plane[6], _mm_sub_ps(_mm_setr_ps(0, 0, 0, far_distance - *at<float>(view, kViewNear)),
                                      planes.plane[0]));

        alignas(16) float along[4];
        _mm_store_ps(along, *direction);
        const float parallel = 1.0000000116860974e-07f;
        bool any_neither = false;
        for (int i = 0; i < 6; ++i) {
            alignas(16) float plane[4];
            _mm_store_ps(plane, planes.plane[i]);
            const float dot = plane[2] * along[2] + (plane[0] * along[0] + plane[1] * along[1]);
            const bool leaves = dot < parallel, enters = parallel < dot;
            s.inverse[i] = _mm256_set1_ps(1.0f / dot);
            s.not_leaving[i] = mask_of(!leaves);
            s.not_entering[i] = mask_of(!enters);
            s.neither[i] = mask_of(!leaves && !enters);
            any_neither |= !leaves && !enters;
        }
        const float* const eye = (view->distance_view ? view->distance_view : view)->eye;
        for (int i = 0; i < 3; ++i) s.eye[i] = _mm256_set1_ps(eye[i]);
        const float* const fade = &image_global<float>(kMeshFade);
        s.full = _mm256_set1_ps(fade[0]);
        s.rate = _mm256_set1_ps(fade[1]);
        s.last_rate = _mm256_set1_ps(fade[2]);
        s.smallest = _mm256_set1_ps(image_global<float>(kMeshSmallest));
        const float* const scale = at<float>(view, kViewLodScale);
        s.first_odd = _mm256_set1_ps(scale[0]);
        s.first_even = _mm256_set1_ps(scale[1]);
        s.second = _mm256_set1_ps(scale[2]);
        s.last = _mm256_set1_ps(scale[3]);
        (any_neither ? all<true> : all<false>)(s, reinterpret_cast<const MeshBounds*>(mesh->bounds.data()), count,
                                               flags);
    }
    game_function<MeshFilter>(0x844d00)(mesh, state, table, 0xffffffff, flags);
    if (used)
        game_function<D1_GAME_ABI void(const Mesh*, int32_t, uint8_t*)>(0x845d50)(mesh, int32_t(count * 4), flags);
}
D1_ENHANCED(00844f90, instance_flags_enhanced);

}  // namespace d1::engine::gfx
