// A view's flags for a mesh's instances (docs/instance-flags.md).
#include "engine/gfx/instance_flags.h"

namespace d1::engine::gfx {
namespace {

#define MESH_AVX __attribute__((target("avx")))

template <class T>
const T* at(const RenderView* view, size_t offset) {
    return reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(view) + offset);
}

MESH_AVX __m128 choose(__m128 mask, __m128 yes, __m128 no) {
    return _mm_or_ps(_mm_andnot_ps(mask, no), _mm_and_ps(mask, yes));
}
MESH_AVX __m128 mask_of(bool set) { return _mm_castsi128_ps(_mm_set1_epi32(set ? -1 : 0)); }

// z + (y + (w + x)), the original's order
MESH_AVX __m128 distance(const MeshBounds& b, const float (&p)[4]) {
    __m128 sum = _mm_add_ps(_mm_set1_ps(p[3]), _mm_mul_ps(b.x, _mm_set1_ps(p[0])));
    sum = _mm_add_ps(_mm_mul_ps(b.y, _mm_set1_ps(p[1])), sum);
    return _mm_add_ps(_mm_mul_ps(b.z, _mm_set1_ps(p[2])), sum);
}

// 0, 1 and the fade between, from the distance past a level's end
MESH_AVX __m128 clamp(__m128 v, __m128 full) { return _mm_min_ps(_mm_max_ps(v, _mm_setzero_ps()), full); }

}  // namespace

MESH_AVX D1_GAME_ABI void instance_flags(float far_distance, const Mesh* mesh, uint8_t used, const RenderView* view,
                                         const MeshVisibilityBit* state, const uint8_t* table, const __m128* direction,
                                         uint8_t* flags) {
    const auto visibility = game_function<MeshFilter>(0x844d00);
    const uint32_t count = uint32_t(mesh->bounds.count);
    if (count) {
        const float* const eye = (view->distance_view ? view->distance_view : view)->eye;
        const float* const fade = &image_global<float>(kMeshFade);
        const __m128 full = _mm_set1_ps(fade[0]), rate = _mm_set1_ps(fade[1]), last_rate = _mm_set1_ps(fade[2]);
        const float* const scale = at<float>(view, kViewLodScale);
        const float smallest = image_global<float>(kMeshSmallest);

        ViewPlanes planes;
        game_function<MakeViewPlanes>(0x10726c0)(&planes, at<float>(view, kViewPlaneMatrix),
                                                 at<float>(view, kViewPlaneOrigin), view->matrices.depth_down);
        alignas(16) float plane[6][4], sweep_far[4], along[4];
        for (int i = 0; i < 6; ++i) _mm_store_ps(plane[i], planes.plane[i]);
        // the near plane turned round, at the far distance
        _mm_store_ps(sweep_far, _mm_sub_ps(_mm_setr_ps(0, 0, 0, far_distance - *at<float>(view, kViewNear)),
                                           planes.plane[0]));
        _mm_store_ps(along, *direction);

        // How a sphere moving along the direction meets each plane: it goes in, it comes out, or neither.
        const float parallel = 1.0000000116860974e-07f;
        float inverse[6];
        bool leaves[6], enters[6], neither[6];
        for (int i = 0; i < 6; ++i) {
            const float dot = plane[i][2] * along[2] + (plane[i][0] * along[0] + plane[i][1] * along[1]);
            leaves[i] = dot < parallel;
            enters[i] = parallel < dot;
            neither[i] = !(leaves[i] || enters[i]);
            inverse[i] = 1.0f / dot;
        }

        const auto* batch = reinterpret_cast<const MeshBounds*>(mesh->bounds.data());
        uint8_t* out = flags;
        const __m128 zero = _mm_setzero_ps();
        for (uint32_t n = 0; n < count; ++n, ++batch, out += 4) {
            const MeshBounds& b = *batch;
            __m128 d[6];
            for (int i = 0; i < 6; ++i) d[i] = distance(b, plane[i]);
            const __m128 dx = _mm_sub_ps(b.x, _mm_set1_ps(eye[0]));
            const __m128 dy = _mm_sub_ps(b.y, _mm_set1_ps(eye[1]));
            const __m128 dz = _mm_sub_ps(b.z, _mm_set1_ps(eye[2]));
            const __m128 from_eye = _mm_sqrt_ps(_mm_add_ps(
                _mm_mul_ps(dz, dz),
                _mm_add_ps(_mm_mul_ps(dy, dy), _mm_add_ps(_mm_mul_ps(dx, dx), _mm_set1_ps(parallel)))));
            const __m128 below = _mm_sub_ps(zero, b.radius);

            // wholly outside one plane
            const __m128 nearest = _mm_min_ps(_mm_min_ps(_mm_min_ps(d[0], d[1]), _mm_min_ps(d[2], d[3])),
                                              _mm_min_ps(d[4], d[5]));
            const __m128 outside = _mm_cmple_ps(nearest, below);
            // Along the direction the view ends at far_distance, not at its own far plane.
            const auto time = [&](int i, __m128 reach) MESH_AVX {
                return _mm_mul_ps(_mm_set1_ps(inverse[i]), _mm_add_ps(b.radius, reach));
            };
            __m128 first = leaves[0] ? time(0, d[0]) : _mm_set1_ps(-__FLT_MAX__);
            __m128 last = enters[0] ? time(0, d[0]) : _mm_set1_ps(__FLT_MAX__);
            for (int i = 1; i < 6; ++i) {
                const __m128 t = time(i, i == 1 ? distance(b, sweep_far) : d[i]);
                first = choose(_mm_and_ps(mask_of(leaves[i]), _mm_cmplt_ps(first, t)), t, first);
                last = choose(_mm_and_ps(mask_of(enters[i]), _mm_cmplt_ps(t, last)), t, last);
            }
            __m128 missed = _mm_or_ps(_mm_cmple_ps(last, first), _mm_cmple_ps(last, zero));
            for (int i = 0; i < 6; ++i)
                missed = _mm_or_ps(missed, _mm_and_ps(mask_of(neither[i]), _mm_cmple_ps(d[i], below)));
            const __m128 big = _mm_cmple_ps(_mm_mul_ps(_mm_set1_ps(smallest), from_eye), b.radius);

            alignas(16) int32_t odd[4];
            _mm_store_si128(reinterpret_cast<__m128i*>(odd), _mm_castps_si128(b.lod_first));
            const __m128 first_scale = _mm_setr_ps(scale[odd[0] & 1 ? 0 : 1], scale[odd[1] & 1 ? 0 : 1],
                                                   scale[odd[2] & 1 ? 0 : 1], scale[odd[3] & 1 ? 0 : 1]);
            const __m128 past_first =
                _mm_mul_ps(rate, _mm_sub_ps(from_eye, _mm_mul_ps(b.lod_first, first_scale)));
            const __m128 past_second =
                _mm_mul_ps(rate, _mm_sub_ps(from_eye, _mm_mul_ps(_mm_set1_ps(scale[2]), b.lod_second)));
            const __m128 past_last =
                _mm_mul_ps(last_rate, _mm_sub_ps(from_eye, _mm_mul_ps(_mm_set1_ps(scale[3]), b.lod_last)));
            const __m128 one = clamp(_mm_max_ps(past_first, _mm_add_ps(full, past_second)), full);
            const __m128 two = _mm_add_ps(one, clamp(past_second, full));
            // 2^23 leaves the rounded sum in the low bits
            const __m128 three = _mm_add_ps(clamp(_mm_min_ps(past_last, _mm_sub_ps(past_second, full)), full),
                                            _mm_set1_ps(8388608.0f));
            alignas(16) uint32_t lod[4];
            _mm_store_ps(reinterpret_cast<float*>(lod), _mm_add_ps(two, three));

            const int hidden = _mm_movemask_ps(outside), unswept = _mm_movemask_ps(missed), keep = _mm_movemask_ps(big);
            for (int i = 0; i < 4; ++i)
                out[i] = uint8_t(lod[i] | (hidden >> i & 1 ? instance_flag::hidden : 0) |
                                 (unswept >> i & 1 ? instance_flag::no_sweep : 0) | (keep >> i & 1 ? 0 : instance_flag::small));
        }
    }
    visibility(mesh, state, table, 0xffffffff, flags);
    for (int64_t i = 0; i < int64_t(int32_t(count)) * 4; ++i)
        if (flags[i] & instance_flag::lod) flags[i] |= instance_flag::small;
    if (used)
        game_function<D1_GAME_ABI void(const Mesh*, int32_t, uint8_t*)>(0x845d50)(mesh, int32_t(count * 4), flags);
}
D1_FAITHFUL(00844f90, instance_flags);

}  // namespace d1::engine::gfx
