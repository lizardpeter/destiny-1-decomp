// Umbra portal propagation and object tests. See tests/replay/verify_portal_coverage.py.
#include "external_libraries/umbra/portal_coverage.h"

#include <immintrin.h>

namespace umbra {

// The source block rectangle is contained in the destination's.
D1_GAME_ABI bool merge_coverage(Coverage* dst, const Coverage* src) {
    uint32_t changes = 0;
    const uint32_t* next = src->words;
    for (int y = src->y0; y < src->y1; ++y) {
        uint32_t* row = dst->words + dst->index(src->x0, y);
        for (int i = 0; i < src->stride(); ++i) {
            const uint32_t old = row[i];
            row[i] = old | *next++;
            changes |= old ^ row[i];
        }
    }
    return changes != 0;
}
D1_FAITHFUL(00f602c0, merge_coverage);

D1_GAME_ABI bool coverage_any(const Coverage* coverage, const PixelRect* rect) {
    const CoverageWindow<8> w(*rect);
    const uint32_t* first = coverage->words + coverage->index(w.x, w.y);
    for (int i = 0; i < w.height; ++i) {
        const uint32_t* row = first + i * coverage->stride();
        const uint32_t mask = w.row_mask(i);
        uint32_t hit = 0;
        for (int j = 0; j < w.width; ++j) {
            const uint32_t cols = (j == 0 ? w.left : ~0u) & (j == w.width - 1 ? w.right : ~0u);
            hit |= row[j] & mask & cols;
        }
        if (hit) return true;
    }
    return false;
}
D1_FAITHFUL(00f60370, coverage_any);

D1_GAME_ABI bool coverage_depth(const Coverage* coverage, const PixelRect* rect, const DepthGrid* grid, float threshold) {
    const CoverageWindow<4> w(*rect);
    const __m128 test = _mm_set1_ps(threshold);
    for (int i = 0; i < w.height; ++i) {
        const uint32_t mask = w.row_mask(i);
        uint32_t hit = 0;
        for (int j = 0; j < w.width; ++j) {
            const int x = w.x + j, y = w.y + i;
            const float* z = grid->tiles[16 * y + x].z;
            uint32_t passes = 0;
            for (int k = 0; k < 16; k += 4)
                passes |= _mm_movemask_ps(_mm_cmple_ps(test, _mm_loadu_ps(z + k))) << k;
            const uint32_t bits = coverage->words[coverage->index(x / 2, y)] >> (16 * (x & 1));
            const uint32_t cols = (j == 0 ? w.left : ~0u) & (j == w.width - 1 ? w.right : ~0u);
            hit |= passes & bits & mask & cols;
        }
        if (hit) return true;
    }
    return false;
}
D1_FAITHFUL(00f604d0, coverage_depth);

// The fast paths apply to four whole coverage words, even across row
// boundaries. A final group of 1..3 words always takes the masked path.
D1_GAME_ABI void update_depth(const Coverage* coverage, DepthGrid* grid, float value) {
    const bool overwrite = grid->record_depth(value);
    const __m128 depth = _mm_set1_ps(value);
    const int width = coverage->stride(), count = width * (coverage->y1 - coverage->y0);
    for (int start = 0; start < count; start += 4) {
        const uint32_t* words = coverage->words + start;
        const bool whole = start + 4 <= count;
        if (whole && !(words[0] | words[1] | words[2] | words[3])) continue;
        const bool full = whole && (words[0] & words[1] & words[2] & words[3]) == ~0u;
        for (int j = 0; j < 4 && start + j < count; ++j) {
            const int x = coverage->x0 + (start + j) % width;
            const int y = coverage->y0 + (start + j) / width;
            DepthTile* pair = grid->tiles + y * 16 + x * 2;
            for (int k = 0; k < 32; k += 4) {
                float* z = pair[k / 16].z + k % 16;
                if (full) {
                    _mm_store_ps(z, overwrite ? depth : _mm_max_ps(depth, _mm_load_ps(z)));
                } else {
                    const __m128i select = _mm_setr_epi32(1, 2, 4, 8);
                    const __m128i bits = _mm_and_si128(_mm_set1_epi32(words[j] >> k), select);
                    const __m128 off = _mm_castsi128_ps(_mm_cmpeq_epi32(bits, _mm_setzero_si128()));
                    const __m128 incoming = _mm_andnot_ps(off, depth);
                    _mm_store_ps(z, _mm_max_ps(_mm_load_ps(z), incoming));
                }
            }
        }
    }
}
D1_FAITHFUL(00f60740, update_depth);

}  // namespace umbra
