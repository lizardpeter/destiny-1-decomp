// Process eight depth samples or two plane equations per AVX2 register.
#include "external_libraries/umbra/occlusion.h"

namespace umbra::occlusion {
namespace {
#define AVX2 __attribute__((target("avx2")))

template<bool All>
AVX2 inline unsigned tile_hits(const float* tile, __m256 z) {
    const auto a = _mm256_loadu_ps(tile), b = _mm256_loadu_ps(tile + 8);
    const auto lo = All ? _mm256_cmp_ps(a, z, _CMP_LT_OS) : _mm256_cmp_ps(z, a, _CMP_LE_OS);
    const auto hi = All ? _mm256_cmp_ps(b, z, _CMP_LT_OS) : _mm256_cmp_ps(z, b, _CMP_LE_OS);
    return _mm256_movemask_ps(lo) | (_mm256_movemask_ps(hi) << 8);
}

template<bool All>
AVX2 bool scan_tiles(const Buffer* b, const int32_t* low, const int32_t* high, float depth) {
    const int x0 = std::max(0, low[0]), y0 = std::max(0, low[1]);
    const int x1 = std::min(64, high[0]), y1 = std::min(64, high[1]);
    if (x0 >= x1 || y0 >= y1) return false;
    const auto z = _mm256_set1_ps(depth);
    const int first = x0 / 4, last = (x1 - 1) / 4;
    const unsigned left = 0x1111u * (16 - (1u << (x0 & 3)));
    const unsigned right = 0x1111u * ((2u << ((x1 - 1) & 3)) - 1);
    const unsigned bottom = 0xffffu >> (4 * ((-y1) & 3));
    unsigned rows = 0xffffu << (4 * (y0 & 3));
    // The original checks before the final tile, carrying that tile's
    // result to the next check. Preserve which samples raise MXCSR flags.
    unsigned pending = 0;
    const unsigned end_columns = first == last ? left & right : right;
    for (int ty = y0 / 4; ty * 4 < y1; ++ty, rows = 0xffff) {
        if (ty == (y1 - 1) / 4) rows &= bottom;
        const auto* row = b->tiles + ty * 16;
        if (first != last) {
            unsigned hits = tile_hits<All>(row[first].z, z) & left;
            for (int tx = first + 1; tx < last; ++tx) hits |= tile_hits<All>(row[tx].z, z);
            pending |= rows & hits;
        }
        if (pending) return !All;
        pending = tile_hits<All>(row[last].z, z) & rows & end_columns;
    }
    return All ? !pending : bool(pending);
}
D1_GAME_ABI AVX2 bool depth_any(const Buffer* b, const int32_t* lo, const int32_t* hi, float z) {
    return scan_tiles<false>(b, lo, hi, z);
}
D1_GAME_ABI AVX2 bool depth_all(const Buffer* b, const int32_t* lo, const int32_t* hi, float z) {
    return scan_tiles<true>(b, lo, hi, z);
}

AVX2 inline __m256 pair(__m128 a, __m128 b) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(a), b, 1);
}
AVX2 inline __m256 products(const CullCamera& c, int a, int b, __m256 low, __m256 high) {
    const auto mask = pair(_mm_castsi128_ps(_mm_load_si128(reinterpret_cast<const __m128i*>(c.farther[a]))),
                           _mm_castsi128_ps(_mm_load_si128(reinterpret_cast<const __m128i*>(c.farther[b]))));
    const auto corners = _mm256_or_ps(_mm256_and_ps(mask, low), _mm256_andnot_ps(mask, high));
    return _mm256_mul_ps(corners, pair(_mm_load_ps(c.test_planes[a]), _mm_load_ps(c.test_planes[b])));
}
D1_GAME_ABI AVX2 bool contains_box(const CullCamera* c, const Planes* list, __m128 lo, __m128 hi) {
    int n = list ? list->count : c->plane_count;
    const auto* index = list ? list->indices : c->order;
    auto minimum = _mm_set1_ps(1);
    for (; n >= 4; n -= 4, index += 4) {
        const auto a = products(*c, index[0], index[2], pair(lo, lo), pair(hi, hi));
        const auto b = products(*c, index[1], index[3], pair(lo, lo), pair(hi, hi));
        const auto sums = _mm256_hadd_ps(a, b);
        const auto dots = _mm256_hadd_ps(sums, sums);
        // Preserve the original pairwise MINPS tree, including unordered operands.
        const auto m = _mm256_min_ps(dots, _mm256_permute_ps(dots, 0x55));
        minimum = _mm_min_ss(minimum, _mm_min_ss(_mm256_castps256_ps128(m), _mm256_extractf128_ps(m, 1)));
    }
    for (; n > 0; --n, ++index)
        minimum = _mm_min_ss(minimum, dot(select_corner(*c, *index, lo, hi), c->test_planes[*index]));
    return !(_mm_cvtss_f32(minimum) < 0);
}

struct Wide {
    static constexpr auto inside = contains_box;
    template<bool All>
    static AVX2 bool scan(const Buffer* b, const int32_t* lo, const int32_t* hi, float z) {
        return scan_tiles<All>(b, lo, hi, z);
    }
    static AVX2 __m128 bounds(Face f) {
        const auto w = pair(f.w, _mm_add_ps(_mm_shuffle_ps(f.dz, f.dz, 255), f.w));
        const auto zero = _mm256_cmp_ps(w, _mm256_setzero_ps(), _CMP_EQ_OQ);
        const auto inv = _mm256_rcp_ps(_mm256_blendv_ps(w, _mm256_set1_ps(1), zero));
        const auto x = _mm256_mul_ps(inv, pair(f.x, _mm_add_ps(_mm_shuffle_ps(f.dz, f.dz, 0), f.x)));
        const auto y = _mm256_mul_ps(inv, pair(f.y, _mm_add_ps(_mm_shuffle_ps(f.dz, f.dz, 85), f.y)));
        const auto a = _mm256_unpacklo_ps(x, y), b = _mm256_unpackhi_ps(x, y);
        const auto near = _mm256_permute2f128_ps(a, b, 0x20);
        const auto far = _mm256_permute2f128_ps(a, b, 0x31);
        const auto l = _mm256_min_ps(near, far), h = _mm256_max_ps(near, far);
        const auto low = _mm_min_ps(_mm256_castps256_ps128(l), _mm256_extractf128_ps(l, 1));
        const auto high = _mm_max_ps(_mm256_castps256_ps128(h), _mm256_extractf128_ps(h, 1));
        return _mm_movelh_ps(_mm_min_ps(low, _mm_movehl_ps(low, low)), _mm_max_ps(high, _mm_movehl_ps(high, high)));
    }
    static D1_GAME_ABI AVX2 bool any(const Buffer* b, const float* lo, const float* hi) {
        return test_box<false, Wide>(b, lo, hi);
    }
    static D1_GAME_ABI AVX2 bool all(const Buffer* b, const float* lo, const float* hi) {
        return test_box<true, Wide>(b, lo, hi);
    }
};
D1_GAME_ABI AVX2 uint32_t classify_box(const void* b, const float* lo, const float* hi, uint32_t flags) {
    // The direct children never change MXCSR controls. In the usual masked
    // environment avoid two control-register writes per surviving render record.
    if ((_mm_getcsr() & _MM_MASK_MASK) != _MM_MASK_MASK)
        return classify<Wide>(b, lo, hi, flags);
    return classify_masked<Wide>(aligned_buffer(b), lo, hi, flags);
}
D1_ENHANCED(01220eb0, depth_any);
D1_ENHANCED(012210e0, depth_all);
D1_ENHANCED(00f587b0, contains_box);
D1_ENHANCED(00f543c0, Wide::any);
D1_ENHANCED(00f54670, Wide::all);
D1_ENHANCED(00f52740, classify_box);
#undef AVX2
}  // namespace
}  // namespace umbra::occlusion
