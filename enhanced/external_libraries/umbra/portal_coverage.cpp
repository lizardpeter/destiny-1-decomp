// P0197 and P0198. See docs/portal-coverage.md.
#include "external_libraries/umbra/portal_coverage.h"

#include <cstring>
#include <immintrin.h>

#define PORTAL_AVX2 __attribute__((target("avx2")))
#define PORTAL_INLINE __attribute__((target("avx2"), always_inline)) inline

namespace umbra {
namespace {

PORTAL_INLINE __m256i load8(const uint32_t* p) {
    return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
}

PORTAL_INLINE void merge8(uint32_t* out, const uint32_t* in, __m256i& changes) {
    const __m256i old = load8(out), incoming = load8(in);
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(out), _mm256_or_si256(old, incoming));
    changes = _mm256_or_si256(changes, _mm256_andnot_si256(old, incoming));
}

// Rows of 2 or 3 words use a pair at each end. Similarly rows of 4..7
// use four words. Read both ends before writing either to avoid a dependency
// where they overlap.
template<class T>
PORTAL_INLINE bool merge_short(uint32_t* out, const uint32_t* in, int stride, int width, int height) {
    constexpr int words = sizeof(T) / sizeof(uint32_t);
    const int end = width - words;
    T changed{};
    for (int i = 0; i < height; ++i) {
        uint32_t* row = out + i * stride;
        T a, b, c, d;
        std::memcpy(&a, in, sizeof(T));
        std::memcpy(&b, row, sizeof(T));
        std::memcpy(&c, in + end, sizeof(T));
        std::memcpy(&d, row + end, sizeof(T));
        changed |= (a & ~b) | (c & ~d);
        b |= a;
        d |= c;
        std::memcpy(row, &b, sizeof(T));
        std::memcpy(row + end, &d, sizeof(T));
        in += width;
    }
    if constexpr (sizeof(T) == 16) return !_mm_testz_si128(changed, changed);
    else return changed != 0;
}

PORTAL_INLINE uint32_t passes(__m256 test, const DepthTile& tile) {
    const __m256 lo = _mm256_cmp_ps(test, _mm256_loadu_ps(tile.z), _CMP_LE_OS);
    const __m256 hi = _mm256_cmp_ps(test, _mm256_loadu_ps(tile.z + 8), _CMP_LE_OS);
    return _mm256_movemask_ps(lo) | (_mm256_movemask_ps(hi) << 8);
}

// Coverage can start at either half of a word.
PORTAL_INLINE uint32_t half(const unsigned char* p) {
    uint16_t bits;
    std::memcpy(&bits, p, sizeof(bits));
    return bits;
}

}  // namespace

PORTAL_AVX2 D1_GAME_ABI bool merge_coverage_enhanced(Coverage* dst, const Coverage* src) {
    int height = src->y1 - src->y0;
    if (height <= 0) return false;
    int width = src->stride();
    const int stride = dst->stride();
    uint32_t* out = dst->words + dst->index(src->x0, src->y0);
    const uint32_t* in = src->words;
    if (stride == width) {
        width *= height;
        height = 1;
    }

    // A preceding store can supply the next input. Preserve the original
    // forward order whenever the source and destination spans intersect.
    const auto a = reinterpret_cast<uintptr_t>(out), b = reinterpret_cast<uintptr_t>(in);
    if (a < b + width * height * sizeof(*in) && b < a + ((height - 1) * stride + width) * sizeof(*out))
        return merge_coverage(dst, src);

    if (width <= 0) return false;
    if (width == 1) {
        uint32_t changes = 0;
        for (int i = 0; i < height; ++i) {
            changes |= ~out[i * stride] & in[i];
            out[i * stride] |= in[i];
        }
        return changes != 0;
    }
    if (width < 4) return merge_short<uint64_t>(out, in, stride, width, height);
    if (width < 8) return merge_short<__m128i>(out, in, stride, width, height);

    __m256i changed = _mm256_setzero_si256();
    // Overlap the final eight with the preceding group on a partial
    // tail. Repeated ORs cannot add a change bit or remove an old one.
    for (int i = 0; i < height; ++i) {
        uint32_t* row = out + i * stride;
        for (int j = 0; j < width - 8; j += 8) merge8(row + j, in + j, changed);
        merge8(row + width - 8, in + width - 8, changed);
        in += width;
    }
    return !_mm256_testz_si256(changed, changed);
}
D1_ENHANCED(00f602c0, merge_coverage_enhanced);

PORTAL_AVX2 D1_GAME_ABI bool coverage_any_enhanced(const Coverage* coverage, const PixelRect* rect) {
    const CoverageWindow<8> w(*rect);
    const int stride = coverage->stride();
    const uint32_t* first = coverage->words + coverage->index(w.x, w.y);
    if (w.width <= 3) {
        const uint32_t left = w.width == 1 ? w.left & w.right : w.left;
        for (int i = 0; i < w.height; ++i) {
            const uint32_t* row = first + i * stride;
            uint32_t bits = row[0] & left;
            if (w.width >= 2) bits |= row[w.width - 1] & w.right;
            if (w.width == 3) bits |= row[1];
            if (bits & w.row_mask(i)) return true;
        }
        return false;
    }
    if (w.width > 8) return coverage_any(coverage, rect);
    // Load four words at each end. Any overlap duplicates only interior
    // words except at width four, which needs both masks on one copy.
    if (w.width == 4) {
        const __m128i cols = _mm_setr_epi32(w.left, -1, -1, w.right);
        for (int i = 0; i < w.height; ++i) {
            const auto* row = reinterpret_cast<const __m128i*>(first + i * stride);
            const __m128i mask = _mm_and_si128(cols, _mm_set1_epi32(w.row_mask(i)));
            if (!_mm_testz_si128(_mm_loadu_si128(row), mask)) return true;
        }
        return false;
    }
    const __m256i cols = _mm256_setr_epi32(w.left, -1, -1, -1, -1, -1, -1, w.right);
    for (int i = 0; i < w.height; ++i) {
        const uint32_t* row = first + i * stride;
        const __m128i lo = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row));
        const __m128i hi = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + w.width - 4));
        const __m256i bits = _mm256_inserti128_si256(_mm256_castsi128_si256(lo), hi, 1);
        const __m256i mask = _mm256_and_si256(cols, _mm256_set1_epi32(w.row_mask(i)));
        if (!_mm256_testz_si256(bits, mask)) return true;
    }
    return false;
}
D1_ENHANCED(00f60370, coverage_any_enhanced);

PORTAL_AVX2 D1_GAME_ABI bool coverage_depth_enhanced(const Coverage* coverage, const PixelRect* rect,
                                                     const DepthGrid* grid, float threshold) {
    const CoverageWindow<4> w(*rect);
    if (w.width <= 0 || w.height <= 0) return false;
    const __m256 test = _mm256_set1_ps(threshold);
    const auto* first = reinterpret_cast<const unsigned char*>(coverage->words)
                      + 4 * coverage->index(w.x / 2, w.y) + 2 * (w.x & 1);
    const DepthTile* tiles = grid->tiles + w.y * 16 + w.x;
    const uint32_t left = w.width == 1 ? w.left & w.right : w.left;
    for (int i = 0; i < w.height; ++i) {
        const auto* row = first + i * coverage->stride() * 4;
        const DepthTile* z = tiles + i * 16;
        // Finish all ordered comparisons on the row before testing for a hit.
        uint32_t bits = passes(test, z[0]) & half(row) & left;
        if (w.width > 1) {
            const int last = w.width - 1;
            for (int j = 1; j < last; ++j)
                bits |= passes(test, z[j]) & half(row + 2 * j);
            bits |= passes(test, z[last]) & half(row + 2 * last) & w.right;
        }
        if (bits & w.row_mask(i)) return true;
    }
    return false;
}
D1_ENHANCED(00f604d0, coverage_depth_enhanced);

namespace {

// Each bit goes to the sign of the corresponding float lane. Inactive
// pixels contribute +0 even for negative or NaN values.
PORTAL_INLINE void update_masked(DepthTile* pair, uint32_t word, __m256 value) {
    const __m256i bits = _mm256_set1_epi32(word);
    for (int k = 0; k < 32; k += 8) {
        const __m256i shifts = _mm256_setr_epi32(31-k, 30-k, 29-k, 28-k, 27-k, 26-k, 25-k, 24-k);
        const __m256 mask = _mm256_castsi256_ps(_mm256_sllv_epi32(bits, shifts));
        const __m256 incoming = _mm256_blendv_ps(_mm256_setzero_ps(), value, mask);
        float* z = pair[k / 16].z + k % 16;
        _mm256_storeu_ps(z, _mm256_max_ps(_mm256_loadu_ps(z), incoming));
    }
}

PORTAL_INLINE void update_full(DepthTile* pair, __m256 value, bool overwrite) {
    for (int k = 0; k < 32; k += 8) {
        float* z = pair[k / 16].z + k % 16;
        _mm256_storeu_ps(z, overwrite ? value : _mm256_max_ps(value, _mm256_loadu_ps(z)));
    }
}

}  // namespace

PORTAL_AVX2 D1_GAME_ABI void update_depth_enhanced(const Coverage* coverage, DepthGrid* grid, float value) {
    const bool overwrite = grid->record_depth(value);
    const __m256 depth = _mm256_set1_ps(value);
    const int width = coverage->stride(), count = width * (coverage->y1 - coverage->y0);
    if ((width & 3) == 0) {
        // No group crosses a row. An empty quartet skips eight depth tiles.
        for (int y = coverage->y0; y < coverage->y1; ++y) {
            DepthTile* row = grid->tiles + y * 16 + coverage->x0 * 2;
            const uint32_t* words = coverage->words + (y - coverage->y0) * width;
            for (int x = 0; x < width; x += 4) {
                const __m128i group = _mm_loadu_si128(reinterpret_cast<const __m128i*>(words + x));
                if (_mm_testz_si128(group, group)) continue;
                if (_mm_testc_si128(group, _mm_set1_epi32(-1))) {
                    for (int j = 0; j < 4; ++j)
                        update_full(row + 2 * (x + j), depth, overwrite);
                } else {
                    for (int j = 0; j < 4; ++j)
                        update_masked(row + 2 * (x + j), words[x + j], depth);
                }
            }
        }
        return;
    }
    int tile = coverage->y0 * 16 + coverage->x0 * 2;
    int left = width;
    int i = 0;
    for (; i + 4 <= count; i += 4) {
        const __m128i group = _mm_loadu_si128(reinterpret_cast<const __m128i*>(coverage->words + i));
        const bool empty = _mm_testz_si128(group, group);
        const bool full = _mm_testc_si128(group, _mm_set1_epi32(-1));
        for (int j = 0; j < 4; ++j) {
            if (full) update_full(grid->tiles + tile, depth, overwrite);
            else if (!empty) update_masked(grid->tiles + tile, coverage->words[i + j], depth);
            tile += 2;
            if (--left == 0) {
                left = width;
                tile += 16 - 2 * width;
            }
        }
    }
    for (; i < count; ++i) {
        update_masked(grid->tiles + tile, coverage->words[i], depth);
        tile += 2;
        if (--left == 0) {
            left = width;
            tile += 16 - 2 * width;
        }
    }
}
D1_ENHANCED(00f60740, update_depth_enhanced);

}  // namespace umbra
