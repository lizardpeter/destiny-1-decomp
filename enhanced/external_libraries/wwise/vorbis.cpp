// P0150: Wwise's Vorbis decoder on AVX2 (which every CPU the game runs on has). The same operations as src/ in the same order on
// each value, several values at a time, so the samples are the same bits. The transform's stages walk their twiddles outside and
// their blocks inside, and the bit reversal is no pass of its own: the last butterflies go to a buffer that the untangling reads
// in reversed order. No FMA: it rounds once where the original rounds twice.
#include "external_libraries/wwise/vorbis.h"

#include <immintrin.h>

#include <cstring>
#include <type_traits>

#define AVX2 __attribute__((target("avx2")))
#define AVX2_INLINE __attribute__((target("avx2"), always_inline)) inline

namespace d1::wwise::vorbis {
namespace {
const float* table(uint64_t va) { return &image_global<const float>(va); }

// The order of _MM_SHUFFLE backwards: the first is what lane 0 takes.
constexpr int order(int a, int b, int c, int d) { return a | b << 2 | c << 4 | d << 6; }

// A sign for each place of a half, to turn a sum into a difference (a + -b is a - b, to the bit).
AVX2_INLINE __m256 signs(bool a, bool b, bool c, bool d) {
    const auto s = [](bool n) { return n ? int(0x80000000) : 0; };
    return _mm256_castsi256_ps(_mm256_setr_epi32(s(a), s(b), s(c), s(d), s(a), s(b), s(c), s(d)));
}
// The two pairs of each half changed over.
AVX2_INLINE __m256 crossed(__m256 v) { return _mm256_permute_ps(v, order(2, 3, 0, 1)); }
AVX2_INLINE __m256 halves(const float* low, const float* high) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_loadu_ps(low)), _mm_loadu_ps(high), 1);
}
template <int O>
AVX2_INLINE __m256 pick(__m256 v) { return _mm256_permute_ps(v, O); }

// The sum of what two shuffles picked, as it stands: clang makes a vhaddps of it otherwise, which is two shuffles more.
AVX2_INLINE __m256 plain_sum(__m256 a, __m256 b) {
    __asm__("" : "+x"(a));
    return _mm256_add_ps(a, b);
}

AVX2_INLINE __m128 two_pairs(const float* a, const float* b) {
    return _mm_loadh_pi(_mm_castsi128_ps(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(a))), reinterpret_cast<const __m64*>(b));
}
// Four pairs from four places.
AVX2_INLINE __m256 pairs(const float* a, const float* b, const float* c, const float* d) {
    return _mm256_insertf128_ps(_mm256_castps128_ps256(two_pairs(a, b)), two_pairs(c, d), 1);
}

// The three loops of the original in one: the block's upper half goes down as its lower half goes up, each made of its own odd
// values and the other's even ones, with twiddles a step apart. Two groups of four at a time.
AVX2_INLINE void presymmetry(float* x, int n2, int step) {
    const __m256 last = signs(false, false, false, true), first = signs(true, false, false, false);
    const float* t = table(kSinCos);
    float *a = x + n2 - 8, *b = x;
    for (; a >= x + n2 / 2; a -= 8, b += 8, t += 2 * step) {
        const __m256 va = _mm256_loadu_ps(a), vb = halves(b + 4, b);
        const __m256 ta = halves(t + step, t), tb = halves(t + 2 * step, t + step);
        const __m256 sa = _mm256_blend_ps(vb, va, 0xaa), sb = _mm256_blend_ps(va, vb, 0xaa);
        const __m256 na = _mm256_add_ps(
            _mm256_xor_ps(_mm256_mul_ps(pick<order(2, 3, 0, 1)>(sa), pick<order(1, 1, 1, 1)>(ta)), last),
            _mm256_xor_ps(_mm256_mul_ps(sa, pick<order(0, 0, 0, 0)>(ta)), first));
        const __m256 nb = _mm256_add_ps(
            _mm256_xor_ps(_mm256_mul_ps(pick<order(2, 3, 0, 1)>(sb), pick<order(0, 0, 0, 0)>(tb)), last),
            _mm256_xor_ps(_mm256_mul_ps(sb, pick<order(1, 1, 1, 1)>(tb)), first));
        _mm256_storeu_ps(a, na);
        _mm_storeu_ps(b, _mm256_extractf128_ps(nb, 1));
        _mm_storeu_ps(b + 4, _mm256_castps256_ps128(nb));
    }
}

// One stage: `points` is a block's length, and each of the stage's blocks uses the same twiddles. Both halves of a stage's walk
// (the twiddles up, then back down) take two groups of four at a time.
AVX2_INLINE void butterflies(float* x, int n2, int points, int step) {
    const __m256 back = signs(false, false, true, true), forth = signs(true, true, false, false);
    const float* const middle = table(kSinCos) + kSinCosFloats;
    const float* t = table(kSinCos);
    float* top = x + points - 8;
    const int half = points / 2;
    for (; t < middle; t += 2 * step, top -= 8) {
        const __m256 tt = halves(t + step, t), t0 = pick<order(0, 0, 0, 0)>(tt), t1 = pick<order(1, 1, 1, 1)>(tt);
        for (float* a = top; a < x + n2; a += points) {
            const __m256 va = _mm256_loadu_ps(a), vb = _mm256_loadu_ps(a - half);
            const __m256 m = _mm256_shuffle_ps(va, vb, order(0, 3, 1, 3)), n = _mm256_shuffle_ps(va, vb, order(1, 2, 0, 2));
            const __m256 d = _mm256_sub_ps(m, n);
            _mm256_storeu_ps(a, pick<order(0, 2, 1, 3)>(plain_sum(m, n)));
            _mm256_storeu_ps(a - half, _mm256_add_ps(_mm256_mul_ps(pick<order(1, 2, 0, 3)>(d), t0),
                                                     _mm256_xor_ps(_mm256_mul_ps(pick<order(0, 3, 1, 2)>(d), t1), back)));
        }
    }
    for (; t > table(kSinCos); t -= 2 * step, top -= 8) {
        const __m256 tt = halves(t - step, t), t0 = pick<order(0, 0, 0, 0)>(tt), t1 = pick<order(1, 1, 1, 1)>(tt);
        for (float* a = top; a < x + n2; a += points) {
            const __m256 va = _mm256_loadu_ps(a), vb = _mm256_loadu_ps(a - half);
            const __m256 m = _mm256_shuffle_ps(va, vb, order(0, 2, 0, 3)), n = _mm256_shuffle_ps(va, vb, order(1, 3, 1, 2));
            const __m256 d = _mm256_sub_ps(m, n);
            _mm256_storeu_ps(a, pick<order(0, 2, 1, 3)>(plain_sum(m, n)));
            _mm256_storeu_ps(a - half, _mm256_add_ps(_mm256_mul_ps(pick<order(0, 3, 1, 2)>(d), t0),
                                                     _mm256_xor_ps(_mm256_mul_ps(pick<order(1, 2, 0, 3)>(d), t1), forth)));
        }
    }
}

constexpr float kCos1 = 0x1.d906bcp-1f, kCos2 = 0x1.6a09e6p-1f, kCos3 = 0x1.87de2ap-2f;  // of 1/16, 2/16 and 3/16 of a turn

AVX2_INLINE __m256 first_pairs(__m256 a, __m256 b) {
    return _mm256_castpd_ps(_mm256_unpacklo_pd(_mm256_castps_pd(a), _mm256_castps_pd(b)));
}

// The last five stages: 32 values of x, to `out`. In the first of them a vector holds group 0 and 2, or 1 and 3, of four; after
// it, the lower 16 values and the upper ones.
AVX2_INLINE void butterfly_32(const float* x, float* out) {
    const __m256 minus_mid = signs(false, true, true, false), minus_low = signs(true, true, false, false);
    const __m256 minus_even = signs(true, false, true, false);
    const __m256 cos2 = _mm256_set1_ps(kCos2);

    const __m256 a02 = halves(x + 16, x + 24), b02 = halves(x, x + 8), a13 = halves(x + 20, x + 28);
    __m256 b13 = halves(x + 4, x + 12);
    b13 = _mm256_permutevar_ps(b13, _mm256_setr_epi32(0, 1, 2, 3, 1, 0, 2, 3));  // (group 3 has this difference the other way)
    // of each group: its upper pairs, then its lower ones
    const __m256 m02 = _mm256_shuffle_ps(a02, b02, order(0, 2, 1, 3)), n02 = _mm256_shuffle_ps(a02, b02, order(1, 3, 0, 2));
    const __m256 m13 = _mm256_shuffle_ps(a13, b13, order(0, 2, 1, 3)), n13 = _mm256_shuffle_ps(a13, b13, order(1, 3, 0, 2));
    const __m256 high02 = plain_sum(m02, n02), d02 = _mm256_sub_ps(m02, n02);
    const __m256 high13 = plain_sum(m13, n13), d13 = _mm256_sub_ps(m13, n13);

    // sums and differences of the pairs of the upper 16: the difference of the first four pairs is second - first, but not of the
    // third, and of the others first - second.
    const __m256 up02 = _mm256_add_ps(high02, crossed(high02)), up13 = _mm256_add_ps(high13, crossed(high13));
    const __m256 first02 = _mm256_xor_ps(high02, _mm256_setr_ps(-0.f, -0.f, 0, 0, 0, 0, -0.f, -0.f));
    const __m256 first13 = _mm256_xor_ps(high13, _mm256_setr_ps(0, -0.f, -0.f, 0, 0, 0, -0.f, -0.f));
    const __m256 up_d02 = _mm256_add_ps(first02, crossed(first02)), up_d13 = _mm256_add_ps(first13, crossed(first13));

    // the lower 16 after their turn: groups 0 and 2
    const __m256 low02 = _mm256_add_ps(
        _mm256_mul_ps(pick<order(0, 2, 0, 3)>(d02), _mm256_setr_ps(kCos3, kCos1, kCos1, kCos1, kCos1, kCos3, kCos3, kCos3)),
        _mm256_mul_ps(pick<order(1, 3, 1, 2)>(d02), _mm256_setr_ps(-kCos1, kCos3, kCos3, -kCos3, -kCos3, kCos1, kCos1, -kCos1)));
    const __m256 e02 = pick<order(0, 2, 0, 2)>(low02), f02 = pick<order(1, 3, 1, 3)>(low02);
    const __m256 lo02 = plain_sum(e02, f02);
    const __m256 lo_d02 = _mm256_add_ps(_mm256_xor_ps(e02, _mm256_setr_ps(-0.f, -0.f, -0.f, -0.f, 0, 0, 0, 0)),
                                        _mm256_xor_ps(f02, _mm256_setr_ps(0, 0, 0, 0, -0.f, -0.f, -0.f, -0.f)));
    // groups 1 and 3: group 1 is turned by an eighth, its second pair after the sum, and group 3 not at all
    const __m128 d1 = _mm256_castps256_ps128(d13), d3 = _mm256_extractf128_ps(d13, 1);
    const __m128 c2 = _mm256_castps256_ps128(cos2);
    // [first - second, third + fourth, first + second, fourth - third]
    const __m128 q = _mm_add_ps(_mm_permute_ps(d1, order(0, 2, 0, 3)),
                                _mm_xor_ps(_mm_permute_ps(d1, order(1, 3, 1, 2)), _mm_setr_ps(-0.f, 0, 0, -0.f)));
    const __m128 half = _mm_mul_ps(q, c2);
    const __m128 q_a = _mm_shuffle_ps(half, q, order(0, 0, 3, 3)), q_b = _mm_shuffle_ps(half, q, order(1, 1, 2, 2));
    const __m128 one = _mm_setr_ps(1, 1, kCos2, kCos2);
    const __m128 lo1 = _mm_mul_ps(_mm_add_ps(q_a, q_b), one), lo_d1 = _mm_mul_ps(_mm_sub_ps(q_a, q_b), one);
    const __m128 r_a = _mm_permute_ps(d3, order(0, 1, 0, 1)), r_b = _mm_permute_ps(d3, order(3, 2, 3, 2));
    const __m128 lo3 = _mm_add_ps(r_a, r_b), lo_d3 = _mm_sub_ps(r_a, r_b);

    // the first four pairs and the last four of both 16s
    const __m256 up_s = first_pairs(up02, up13), up_d = first_pairs(up_d02, up_d13);
    const __m256 lo13 = _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_permute_ps(lo1, order(0, 2, 0, 2))), lo3, 1);
    const __m256 lo_d13 = _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_permute_ps(lo_d1, order(0, 2, 0, 2))), lo_d3, 1);
    const __m256 lo_s = first_pairs(lo02, lo13), lo_d = first_pairs(lo_d02, lo_d13);
    const __m256 s0 = _mm256_permute2f128_ps(lo_s, up_s, 0x20), s1 = _mm256_permute2f128_ps(lo_s, up_s, 0x31);
    const __m256 d_0 = _mm256_permute2f128_ps(lo_d, up_d, 0x20), d_1 = _mm256_permute2f128_ps(lo_d, up_d, 0x31);

    // the last four stages of each 16
    const __m256 w = _mm256_add_ps(pick<order(2, 3, 2, 3)>(d_1), _mm256_xor_ps(pick<order(3, 2, 3, 2)>(d_0), minus_low));
    const __m256 f = _mm256_add_ps(_mm256_shuffle_ps(d_0, d_1, order(1, 1, 0, 0)),
                                   _mm256_xor_ps(_mm256_shuffle_ps(d_0, d_1, order(0, 0, 1, 1)), minus_even));
    const __m256 t = _mm256_mul_ps(_mm256_add_ps(pick<order(3, 2, 2, 3)>(f), _mm256_xor_ps(pick<order(0, 1, 1, 0)>(f), minus_low)), cos2);
    const __m256 y0 = _mm256_add_ps(pick<order(0, 1, 0, 1)>(w), _mm256_xor_ps(pick<order(0, 1, 0, 1)>(t), minus_mid));
    const __m256 y1 = _mm256_add_ps(pick<order(2, 3, 2, 3)>(w), _mm256_xor_ps(pick<order(2, 3, 2, 3)>(t), minus_low));
    const __m256 e = _mm256_sub_ps(s1, s0), g = _mm256_add_ps(s1, s0);
    const __m256 y2 = _mm256_add_ps(pick<order(2, 3, 2, 3)>(e), _mm256_xor_ps(pick<order(1, 0, 1, 0)>(e), minus_mid));
    const __m256 y3 = _mm256_add_ps(pick<order(2, 3, 2, 3)>(g), _mm256_xor_ps(pick<order(0, 1, 0, 1)>(g), minus_low));
    _mm256_store_ps(out, _mm256_permute2f128_ps(y0, y1, 0x20));
    _mm256_store_ps(out + 8, _mm256_permute2f128_ps(y2, y3, 0x20));
    _mm256_store_ps(out + 16, _mm256_permute2f128_ps(y0, y1, 0x31));
    _mm256_store_ps(out + 24, _mm256_permute2f128_ps(y2, y3, 0x31));
}

// The bit reversal and the untangling: `in`'s pairs in reversed order to x, four from the start and four from the end at a time.
AVX2_INLINE void untangle(const float* in, float* x, ptrdiff_t n2, ptrdiff_t step) {
    const __m256 odd = signs(false, true, false, true), even = signs(true, false, true, false), half = _mm256_set1_ps(0.5f);
    const float* t = step < 4 ? table(kSinCosBetween) : table(kSinCos) + step / 2;
    const ptrdiff_t count = n2 / 2, quarter = count / 4;
    const float* const end = in + n2 - 2;
    ptrdiff_t r = 0;  // the bits of k, reversed
    for (ptrdiff_t k = 0; k < count / 2;) {
        const ptrdiff_t i0 = 2 * r, i1 = i0 + n2 / 2, i2 = i0 + n2 / 4, i3 = i1 + n2 / 4;
        const __m256 b = pairs(in + i0, in + i1, in + i2, in + i3), a = pairs(end - i0, end - i1, end - i2, end - i3);
        // the twiddles come back down over the second half, sine and cosine changed over
        __m256 t0, t1;
        if (k < count / 4) {
            const __m256 tt = pairs(t, t + step, t + 2 * step, t + 3 * step);
            t0 = _mm256_moveldup_ps(tt), t1 = _mm256_movehdup_ps(tt);
            t += 4 * step;
        } else {
            t -= 4 * step;
            const __m256 tt = pairs(t + 3 * step, t + 2 * step, t + step, t);
            t0 = _mm256_movehdup_ps(tt), t1 = _mm256_moveldup_ps(tt);
        }
        const __m256 m = _mm256_blend_ps(a, b, 0xaa), n = _mm256_blend_ps(b, a, 0xaa);
        const __m256 sd = _mm256_add_ps(m, _mm256_xor_ps(n, odd));
        const __m256 ue = _mm256_add_ps(pick<order(1, 0, 3, 2)>(m), _mm256_xor_ps(pick<order(1, 0, 3, 2)>(n), odd));
        const __m256 pq = _mm256_add_ps(_mm256_mul_ps(sd, t1), _mm256_xor_ps(_mm256_mul_ps(pick<order(1, 0, 3, 2)>(sd), t0), odd));
        const __m256 na = _mm256_mul_ps(_mm256_add_ps(ue, pq), half);
        const __m256 nb = _mm256_mul_ps(_mm256_add_ps(_mm256_xor_ps(ue, odd), _mm256_xor_ps(pq, even)), half);
        _mm256_storeu_ps(x + 2 * k, na);
        _mm256_storeu_ps(x + n2 - 2 * k - 8, _mm256_castpd_ps(_mm256_permute4x64_pd(_mm256_castps_pd(nb), order(3, 2, 1, 0))));
        k += 4;
        r ^= quarter - (quarter >> (__builtin_ctz(unsigned(k) / 4) + 1));
    }
}

AVX2_INLINE void turn(float* x, __m256 t, __m256 odd) {
    const __m256 v = _mm256_loadu_ps(x);
    _mm256_storeu_ps(x, _mm256_sub_ps(_mm256_xor_ps(_mm256_mul_ps(v, _mm256_moveldup_ps(t)), odd),
                                      _mm256_mul_ps(pick<order(1, 0, 3, 2)>(v), _mm256_movehdup_ps(t))));
}
AVX2_INLINE void last_turn(float* x, int n2, int step) {
    const __m256 odd = signs(false, true, false, true);
    if (step == 4) {
        // (4096 samples: every second twiddle is halfway between two)
        const float *t = table(kSinCosBetween), *v = table(kSinCos);
        const __m256 half = _mm256_set1_ps(0.5f);
        for (int i = 0; i < n2; i += 16, t += 8, v += 8) {
            const __m256 at = _mm256_loadu_ps(t), before = _mm256_loadu_ps(v), after = _mm256_loadu_ps(v + 2);
            const __m256d a = _mm256_castps_pd(_mm256_add_ps(_mm256_mul_ps(before, half), _mm256_mul_ps(at, half)));
            const __m256d b = _mm256_castps_pd(_mm256_mul_ps(_mm256_add_ps(at, after), half));
            const __m256 low = _mm256_castpd_ps(_mm256_unpacklo_pd(a, b)), high = _mm256_castpd_ps(_mm256_unpackhi_pd(a, b));
            turn(x + i, _mm256_permute2f128_ps(low, high, 0x20), odd);
            turn(x + i + 8, _mm256_permute2f128_ps(low, high, 0x31), odd);
        }
    } else if (step == 8) {
        const float* t = table(kSinCosBetween);
        for (int i = 0; i < n2; i += 8) turn(x + i, _mm256_loadu_ps(t + i), odd);
    } else {
        const float* t = table(kSinCos) + step / 8;
        const int s = step / 4;
        for (int i = 0; i < n2; i += 8, t += 4 * s) turn(x + i, pairs(t, t + s, t + 2 * s, t + 3 * s), odd);
    }
}

// Two channels lie one after the other in turn: only this one's samples may be written.
AVX2_INLINE void put_8(__m256 v, int16_t*& out, int step) {
    const __m256i i = _mm256_cvttps_epi32(v);
    const __m128i s = _mm_packs_epi32(_mm256_castsi256_si128(i), _mm256_extracti128_si256(i, 1));
    if (step == 1) {
        _mm_storeu_si128(reinterpret_cast<__m128i*>(out), s);
    } else {
        out[0] = int16_t(_mm_extract_epi16(s, 0));
        out[step] = int16_t(_mm_extract_epi16(s, 1));
        out[2 * step] = int16_t(_mm_extract_epi16(s, 2));
        out[3 * step] = int16_t(_mm_extract_epi16(s, 3));
        out[4 * step] = int16_t(_mm_extract_epi16(s, 4));
        out[5 * step] = int16_t(_mm_extract_epi16(s, 5));
        out[6 * step] = int16_t(_mm_extract_epi16(s, 6));
        out[7 * step] = int16_t(_mm_extract_epi16(s, 7));
    }
    out += 8 * step;
}
AVX2_INLINE void put_1(float v, int16_t*& out, int step) {
    const __m128i i = _mm_cvttps_epi32(_mm_set_ss(v));
    *out = int16_t(_mm_extract_epi16(_mm_packs_epi32(i, i), 0));
    out += step;
}
constexpr float kToSample = 0x1p-9f;
int lesser(int a, int b) { return a < b ? a : b; }

AVX2_INLINE __m256 reversed(__m256 v) { return _mm256_permutevar8x32_ps(v, _mm256_setr_epi32(7, 6, 5, 4, 3, 2, 1, 0)); }
// Every second value of 16, forwards or backwards.
AVX2_INLINE __m256 every_second(const float* p, __m256i places) {
    return _mm256_permutevar8x32_ps(_mm256_shuffle_ps(_mm256_loadu_ps(p), _mm256_loadu_ps(p + 8), order(0, 2, 0, 2)), places);
}
}  // namespace

// A line's height at place i is |dy| * i / dx levels from its start, rounded down: what Bresenham's error term adds up to. Here that
// is a fixed-point sum with 22 bits after the point, the slope rounded up, which is right as long as dx is 2048 at most (i / 2^22 is
// then less than 1 / dx). A curve that isn't within the table or that long is left to the faithful one.
D1_GAME_ABI AVX2 int32_t floor_apply_enhanced(const Decoder* decoder, const Floor* floor, const int32_t* heights, float* lines) {
    if (!heights) return floor_apply(decoder, floor, heights, lines);
    constexpr int kPoint = 22, kHighest = 255, kLongest = kLongestBlock / 2;
    const auto used = [&](int at) { return heights[at] >= 0 && heights[at] <= 0x7fff; };
    for (int p = 0, last = -1; p < floor->posts; ++p) {
        const int at = p ? floor->ascending[p] : 0;
        if (p && !used(at)) continue;
        const int where = p ? floor->post_at[at] : 0;
        if (uint32_t(heights[at]) > kHighest || uint32_t(heights[at] * floor->mult) > kHighest || where <= last || where > kLongest)
            return floor_apply(decoder, floor, heights, lines);
        last = where;
    }
    const float* level = table(kFloorLevels);
    int x0 = 0;
    uint32_t y0 = floor->posts > 1 ? uint32_t(heights[0] * floor->mult) : 0;
    for (int p = 1; p < floor->posts; ++p) {
        const int at = floor->ascending[p];
        if (!used(at)) continue;
        const uint32_t y1 = uint32_t(heights[at] * floor->mult);
        const int x1 = floor->post_at[at];
        const uint32_t dx = uint32_t(x1 - x0), rise = y1 > y0 ? y1 - y0 : y0 - y1;
        const uint32_t steepness = ((rise << kPoint) + dx - 1) / dx;
        // (going down, the height is rounded up)
        const uint32_t slope = y1 >= y0 ? steepness : 0 - steepness;
        uint32_t y = y1 >= y0 ? y0 << kPoint : (y0 << kPoint) + (1u << kPoint) - 1;
        int x = x0;
        // (eight loads: a gather is slower on many CPUs)
        const auto four = [&](uint32_t from) AVX2 {
            const __m128 a = _mm_load_ss(level + (from >> kPoint));
            const __m128 b = _mm_insert_ps(a, _mm_load_ss(level + ((from + slope) >> kPoint)), 0x10);
            const __m128 c = _mm_load_ss(level + ((from + 2 * slope) >> kPoint));
            return _mm_movelh_ps(b, _mm_insert_ps(c, _mm_load_ss(level + ((from + 3 * slope) >> kPoint)), 0x10));
        };
        for (; x + 8 <= x1; x += 8, y += 8 * slope) {
            const __m256 levels = _mm256_insertf128_ps(_mm256_castps128_ps256(four(y)), four(y + 4 * slope), 1);
            const __m256 v = _mm256_cvtepi32_ps(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(lines + x)));
            _mm256_storeu_ps(lines + x, _mm256_mul_ps(v, levels));
        }
        for (; x < x1; ++x, y += slope)
            _mm_store_ss(lines + x, _mm_mul_ss(_mm_cvtepi32_ps(_mm_loadu_si32(lines + x)), _mm_load_ss(level + (y >> kPoint))));
        x0 = x1, y0 = y1;
    }
    return 1;
}
D1_ENHANCED(00f30690, floor_apply_enhanced);

D1_GAME_ABI AVX2 void mdct_backward_enhanced(int32_t n, float* x) {
    if (n > kLongestBlock) return mdct_backward(n, x);  // (no window is that long, and the original reads past its tables)
    const int stages = __builtin_ctz(unsigned(n) >> 4) + 1;
    const int shift = 10 - stages, step = 2 << shift, n2 = n / 2;
    alignas(32) float reached[kLongestBlock / 2];
    presymmetry(x, n2, step);
    for (int i = 0; i < stages - 3; ++i) butterflies(x, n2, n2 >> i, 4 << (i + shift));
    for (int j = 0; j < n2; j += 32) butterfly_32(x + j, reached + j);
    untangle(reached, x, n2, step);
    last_turn(x, n2, step);
}
D1_ENHANCED(00f30870, mdct_backward_enhanced);

D1_GAME_ABI AVX2 void mdct_keep_right_enhanced(int32_t n, const float* in, float* right) {
    const int count = n >> 2;
    int i = 0;
    for (; i + 8 <= count; i += 8) {
        const __m256 v = _mm256_shuffle_ps(_mm256_loadu_ps(in + 2 * i), _mm256_loadu_ps(in + 2 * i + 8), order(1, 3, 1, 3));
        _mm256_storeu_ps(right + i, _mm256_castpd_ps(_mm256_permute4x64_pd(_mm256_castps_pd(v), order(0, 2, 1, 3))));
    }
    for (; i < count; ++i) right[i] = in[2 * i + 1];
}
D1_ENHANCED(00f318c0, mdct_keep_right_enhanced);

D1_GAME_ABI AVX2 void mdct_unroll_lap_enhanced(int32_t n0, int32_t n1, int32_t last_long, int32_t now_long, const float* in,
                                               const float* right, const float* window0, const float* window1, int16_t* out,
                                               int32_t step, int32_t start, int32_t end) {
    const bool both = last_long && now_long;
    const float* l = in + ((both ? n1 : n0) >> 1);
    const float* r = right + ((last_long ? n1 : n0) >> 2);
    const float* w_right = both ? window1 + (n1 >> 1) : window0 + (n0 >> 1);
    const float* w_left = both ? window1 : window0;
    const int longer = (n1 >> 2) - (n0 >> 2);
    const int half = (both ? n1 : n0) >> 2;
    const __m256 scale = _mm256_set1_ps(kToSample);
    const __m256i forwards = _mm256_setr_epi32(0, 1, 4, 5, 2, 3, 6, 7), backwards = _mm256_setr_epi32(7, 6, 3, 2, 5, 4, 1, 0);

    // what a long block leaves alone before a short one
    if (last_long && !now_long && longer) {
        const int to = lesser(end, longer), from = lesser(start, longer);
        const float* const last = r - to;
        r -= from, start -= from, end -= to;
        for (; r - last >= 8; r -= 8) put_8(_mm256_mul_ps(reversed(_mm256_loadu_ps(r - 8)), scale), out, step);
        while (r > last) put_1(*--r * kToSample, out, step);
    }
    // the overlap's first half
    int to = lesser(end, half), from = lesser(start, half);
    const float* last = r - to;
    r -= from, l -= from * 2, w_right -= from, w_left += from, start -= from, end -= to;
    for (; r - last >= 8; r -= 8, w_right -= 8, l -= 16, w_left += 8) {
        const __m256 a = reversed(_mm256_mul_ps(_mm256_loadu_ps(r - 8), _mm256_loadu_ps(w_right - 8)));
        const __m256 b = _mm256_mul_ps(every_second(l - 16, backwards), _mm256_loadu_ps(w_left));
        put_8(_mm256_mul_ps(_mm256_add_ps(a, b), scale), out, step);
    }
    while (r > last) {
        l -= 2;
        const float a = *--r * *--w_right, b = *l * *w_left++;
        put_1((a + b) * kToSample, out, step);
    }
    // its second, back over the same values
    to = lesser(end, half), from = lesser(start, half);
    last = r + to;
    r += from, l += from * 2, w_right -= from, w_left += from, start -= from, end -= to;
    for (; last - r >= 8; r += 8, w_right -= 8, l += 16, w_left += 8) {
        const __m256 a = _mm256_mul_ps(_mm256_loadu_ps(r), reversed(_mm256_loadu_ps(w_right - 8)));
        const __m256 b = _mm256_mul_ps(every_second(l, forwards), _mm256_loadu_ps(w_left));
        put_8(_mm256_mul_ps(_mm256_sub_ps(a, b), scale), out, step);
    }
    while (r < last) {
        const float a = *r++ * *--w_right, b = *l * *w_left++;
        put_1((a - b) * kToSample, out, step);
        l += 2;
    }
    // what a long block after a short one has to itself
    if (!last_long && now_long && longer) {
        const float* const stop = l + lesser(end, longer) * 2;
        l += lesser(start, longer) * 2;
        const __m256 negative = _mm256_set1_ps(-kToSample);
        for (; stop - l >= 16; l += 16) put_8(_mm256_mul_ps(every_second(l, forwards), negative), out, step);
        for (; l < stop; l += 2) put_1(*l * -kToSample, out, step);
    }
}
D1_ENHANCED(00f318f0, mdct_unroll_lap_enhanced);

// ---- a run of codewords, with nothing called for each: the trees are the original's, followed bit by bit as there.
namespace {
// The bits from a place on, 57 of them at least. The original reads the bytes it needs and no others: a word is read only where
// that can't reach into another page.
AVX2_INLINE uint64_t bits_from(const uint8_t* p, int longest) {
    uint64_t v;
    if ((reinterpret_cast<uintptr_t>(p) & 0xfff) <= 0xff8) [[likely]] {
        std::memcpy(&v, p, 8);
        return v;
    }
    v = 0;
    for (int i = 0; i * 8 < longest; ++i) v |= uint64_t(p[i]) << (8 * i);
    return v;
}

// (src/ has the two kinds of tree)
template <class T, bool Long>
struct Tree {
    AVX2_INLINE static uint32_t entry(const void* nodes, uint64_t ahead, int longest, int& used) {
        constexpr int kBits = sizeof(T) * 8;
        const T* tree = static_cast<const T*>(nodes);
        uint32_t at = 0;
        int i = 0;
        for (; i < longest; ++i, ahead >>= 1) {
            const uint32_t bit = ahead & 1;
            if constexpr (Long) {
                const uint32_t before = at, here = at + bit;
                at = tree[here];
                if (at >> (kBits - 1)) {
                    at = at << kBits | tree[here + 1 + (!bit || tree[before] >> (kBits - 1))];
                    break;
                }
            } else {
                at = tree[at * 2 + bit];
                if (at >> (kBits - 1)) break;
            }
        }
        used = i + 1;
        return at & ((1u << (Long ? 2 * kBits - 1 : kBits - 1)) - 1);
    }
};

// Follows codewords and gives each one's values to `add` until that says it is enough.
template <class Tree, class Value, class Add>
AVX2_INLINE void follow(const Codebook& book, Bits* bits, int32_t point, Add add) {
    constexpr bool kDirect = std::is_void_v<Value>;
    const void* const nodes = book.tree;
    const int longest = book.longest, count = book.dim > 1 ? book.dim : 1;
    const int width = (kDirect ? book.q_bits : book.q_pack) & 31;
    const uint32_t mask = (1u << width) - 1, delta = uint32_t(book.q_delta);
    const int shift = point - book.q_delta_point, shift_min = point - book.q_min_point;
    const uint32_t least = shift_min > 0 ? uint32_t(book.q_min >> (shift_min & 31)) : uint32_t(book.q_min) << (-shift_min & 31);
    const int right = shift > 0 ? shift & 31 : 0, left = shift > 0 ? 0 : -shift & 31;
    const uint8_t* const from = bits->at;
    int64_t bit = bits->bit;
    bool more;
    do {
        int used;
        uint32_t entry = Tree::entry(nodes, bits_from(from + (bit >> 3), int(bit & 7) + longest) >> (bit & 7), longest, used);
        bit += used;
        int k = 0;
        do {
            uint32_t v = entry & mask;
            if constexpr (!kDirect) v = static_cast<const Value*>(book.values)[v];
            more = add(uint32_t(int32_t(v * delta) >> right << left) + least);
            entry >>= width;
        } while (++k < count);
    } while (more);
    bits->bit = int32_t(bit & 7);
    bits->at = from + (bit >> 3);
    bits->left -= int32_t(bit >> 3);
}
template <class Tree, class Add>
AVX2_INLINE void follow_kind(const Codebook& book, Bits* bits, int32_t point, Add add) {
    if (book.kind == 1) return follow<Tree, void>(book, bits, point, add);
    if (book.q_bits < 9) return follow<Tree, uint8_t>(book, bits, point, add);
    return follow<Tree, uint16_t>(book, bits, point, add);
}
template <class Add>
AVX2_INLINE void follow_any(const Codebook& book, Bits* bits, int32_t point, Add add) {
    if (book.node_bytes == 1)
        return book.leaf_words == 1 ? follow_kind<Tree<uint8_t, false>>(book, bits, point, add)
                                    : follow_kind<Tree<uint8_t, true>>(book, bits, point, add);
    if (book.node_bytes == 2)
        return book.leaf_words == 1 ? follow_kind<Tree<uint16_t, false>>(book, bits, point, add)
                                    : follow_kind<Tree<uint16_t, true>>(book, bits, point, add);
    return follow_kind<Tree<uint32_t, false>>(book, bits, point, add);
}
}  // namespace

D1_GAME_ABI AVX2 uint32_t book_entry_enhanced(const Codebook* book, Bits* bits) {
    const int longest = book->longest, bit = bits->bit;
    const uint64_t ahead = bits_from(bits->at, bit + longest) >> bit;
    const bool one = book->leaf_words == 1;
    int used;
    uint32_t entry;
    if (book->node_bytes == 1)
        entry = one ? Tree<uint8_t, false>::entry(book->tree, ahead, longest, used) : Tree<uint8_t, true>::entry(book->tree, ahead, longest, used);
    else if (book->node_bytes == 2)
        entry = one ? Tree<uint16_t, false>::entry(book->tree, ahead, longest, used) : Tree<uint16_t, true>::entry(book->tree, ahead, longest, used);
    else
        entry = Tree<uint32_t, false>::entry(book->tree, ahead, longest, used);
    const int to = bit + used;
    bits->bit = to & 7;
    bits->at += to >> 3;
    bits->left -= to >> 3;
    return entry;
}
D1_ENHANCED(00f329e0, book_entry_enhanced);

D1_GAME_ABI AVX2 void book_add_enhanced(const Codebook* book, int32_t* lines, Bits* bits, int32_t n, int32_t point) {
    if (n <= 0) return;
    int32_t* const end = lines + n;
    follow_any(*book, bits, point, [&](uint32_t v) AVX2 {
        *lines = int32_t(uint32_t(*lines) + v);
        return ++lines < end;
    });
}
D1_ENHANCED(00f32d00, book_add_enhanced);

D1_GAME_ABI AVX2 void book_add_stereo_enhanced(const Codebook* book, int32_t* const* lines, int64_t first, Bits* bits, int32_t n,
                                               int32_t point) {
    if (int32_t(first) >= first + n) return;
    int32_t *next = lines[0] + int32_t(first), *other = lines[1] + int32_t(first);
    int left = n * 2;
    follow_any(*book, bits, point, [&](uint32_t v) AVX2 {
        *next = int32_t(uint32_t(*next) + v);
        int32_t* const now = next + 1;
        next = other, other = now;
        return --left > 0;
    });
}
D1_ENHANCED(00f32db0, book_add_stereo_enhanced);

}  // namespace d1::wwise::vorbis
