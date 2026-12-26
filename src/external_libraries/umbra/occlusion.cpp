// Reconstructed box occlusion tests. See docs/occlusion.md.
#include "external_libraries/umbra/occlusion.h"

namespace umbra::occlusion {
namespace {
template<bool All>
bool scan_pixels(const Buffer* b, const int32_t* low, const int32_t* high, float depth) {
    const int x0 = std::max(0, low[0]), y0 = std::max(0, low[1]);
    const int x1 = std::min(64, high[0]), y1 = std::min(64, high[1]);
    if (x0 >= x1 || y0 >= y1) return false;
    unsigned hits = 0;
    for (int ty = y0 / 4; ty * 4 < y1; ++ty) {
        for (int tx = x0 / 4; tx * 4 < x1; ++tx) {
            if (tx == (x1 - 1) / 4 && hits) return !All;
            const int left = std::max(x0 - tx * 4, 0), right = std::min(x1 - tx * 4, 4);
            const unsigned columns = (1u << right) - (1u << left);
            for (int row = 0; row < 4; ++row) {
                const auto values = _mm_load_ps(b->tiles[ty * 16 + tx].z + row * 4);
                const auto z = _mm_set1_ps(depth);
                const auto test = All ? _mm_cmplt_ps(values, z) : _mm_cmple_ps(z, values);
                // The original compares even masked rows, which can set status flags.
                __asm__ volatile("" : : "x"(test));
                const unsigned mask = (ty * 4 + row >= y0 && ty * 4 + row < y1) ? columns : 0;
                hits |= mask & _mm_movemask_ps(test);
            }
        }
    }
    return All ? !hits : bool(hits);
}
D1_GAME_ABI bool depth_any(const Buffer* b, const int32_t* lo, const int32_t* hi, float z) {
    return scan_pixels<false>(b, lo, hi, z);
}
D1_GAME_ABI bool depth_all(const Buffer* b, const int32_t* lo, const int32_t* hi, float z) {
    return scan_pixels<true>(b, lo, hi, z);
}

__attribute__((target("avx"))) __m128 distance(const CullCamera& c, int i, __m128 lo, __m128 hi) {
    return dot(select_corner(c, i, lo, hi), c.test_planes[i]);
}
D1_GAME_ABI __attribute__((target("avx"))) bool contains_box(const CullCamera* c, const Planes* list,
                                                            __m128 lo, __m128 hi) {
    int count = list ? list->count : c->plane_count;
    const auto* indices = list ? list->indices : c->order;
    auto minimum = _mm_set1_ps(1);
    for (; count >= 4; count -= 4, indices += 4) {
        const auto a = _mm_min_ps(distance(*c, indices[0], lo, hi), distance(*c, indices[1], lo, hi));
        const auto b = _mm_min_ps(distance(*c, indices[2], lo, hi), distance(*c, indices[3], lo, hi));
        minimum = _mm_min_ps(minimum, _mm_min_ps(a, b));
    }
    for (; count > 0; --count)
        minimum = _mm_min_ps(minimum, distance(*c, *indices++, lo, hi));
    return !_mm_movemask_ps(_mm_cmplt_ps(minimum, _mm_setzero_ps()));
}

struct Original {
    static constexpr auto inside = [](const CullCamera* c, const Planes* list, __m128 lo, __m128 hi) {
        return d1::game_function<Gate>(0x00f587b0)(c, list, lo, hi);
    };
    template<bool All>
    static bool scan(const Buffer* b, const int32_t* lo, const int32_t* hi, float z) {
        return d1::game_function<Scan>(All ? 0x012210e0 : 0x01220eb0)(b, lo, hi, z);
    }
    static __m128 bounds(Face f) {
        const auto a = reciprocal(f.w);
        const auto b = reciprocal(_mm_add_ps(_mm_shuffle_ps(f.dz, f.dz, 255), f.w));
        const auto x = _mm_mul_ps(a, f.x), y = _mm_mul_ps(a, f.y);
        const auto u = _mm_mul_ps(b, _mm_add_ps(_mm_shuffle_ps(f.dz, f.dz, 0), f.x));
        const auto v = _mm_mul_ps(b, _mm_add_ps(_mm_shuffle_ps(f.dz, f.dz, 85), f.y));
        const auto xl = _mm_min_ps(x, u), yl = _mm_min_ps(y, v);
        const auto xh = _mm_max_ps(x, u), yh = _mm_max_ps(y, v);
        const auto l = _mm_min_ps(_mm_unpacklo_ps(xl, yl), _mm_unpackhi_ps(xl, yl));
        const auto h = _mm_max_ps(_mm_unpacklo_ps(xh, yh), _mm_unpackhi_ps(xh, yh));
        return _mm_movelh_ps(_mm_min_ps(l, _mm_movehl_ps(l, l)), _mm_max_ps(h, _mm_movehl_ps(h, h)));
    }
    static bool any(const Buffer* b, const float* lo, const float* hi) {
        return d1::game_function<Test>(0x00f543c0)(b, lo, hi);
    }
    static bool all(const Buffer* b, const float* lo, const float* hi) {
        return d1::game_function<Test>(0x00f54670)(b, lo, hi);
    }
};
D1_GAME_ABI __attribute__((target("avx"))) bool box_any(const Buffer* b, const float* lo, const float* hi) { return test_box<false, Original>(b, lo, hi); }
D1_GAME_ABI __attribute__((target("avx"))) bool box_all(const Buffer* b, const float* lo, const float* hi) { return test_box<true, Original>(b, lo, hi); }
D1_GAME_ABI uint32_t classify_box(const void* b, const float* lo, const float* hi, uint32_t flags) {
    return classify<Original>(b, lo, hi, flags);
}
D1_FAITHFUL(01220eb0, depth_any);
D1_FAITHFUL(012210e0, depth_all);
D1_FAITHFUL(00f587b0, contains_box);
D1_FAITHFUL(00f543c0, box_any);
D1_FAITHFUL(00f54670, box_all);
D1_FAITHFUL(00f52740, classify_box);
}  // namespace
}  // namespace umbra::occlusion
