// P0223. The SHA-1 of a package block with the CPU's SHA instructions, or with the message schedule of two
// blocks at a time in AVX2 where it has none.
#include "engine/io/block_hash.h"

#include <cpuid.h>
#include <immintrin.h>

#include <bit>
#include <cstring>

namespace d1::engine::io {
namespace {

#define HASH_AVX2 __attribute__((target("avx2,bmi,bmi2")))
#define HASH_SHA __attribute__((target("avx,sha")))

constexpr uint32_t kRound[4] = {0x5a827999, 0x6ed9eba1, 0x8f1bbcdc, 0xca62c1d6};

template <int n>
HASH_AVX2 inline __m256i rotate(__m256i v) {
    return _mm256_or_si256(_mm256_slli_epi32(v, n), _mm256_srli_epi32(v, 32 - n));
}

// W + K of two blocks, four words of the first block and four of the second to a row.
HASH_AVX2 inline void schedule(const uint8_t* first, const uint8_t* second, uint32_t (&out)[20][8]) {
    const auto swap = _mm256_broadcastsi128_si256(
        _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12));
    __m256i w[20];
    for (int i = 0; i < 4; ++i) {
        const auto low = _mm_loadu_si128(reinterpret_cast<const __m128i*>(first + 16 * i));
        const auto high = _mm_loadu_si128(reinterpret_cast<const __m128i*>(second + 16 * i));
        w[i] = _mm256_shuffle_epi8(_mm256_inserti128_si256(_mm256_castsi128_si256(low), high, 1), swap);
    }
    for (int i = 4; i < 8; ++i) {
        // The last word of a row needs the row's first, which is rotated in afterwards.
        const auto x = _mm256_xor_si256(
            _mm256_xor_si256(w[i - 4], _mm256_alignr_epi8(w[i - 3], w[i - 4], 8)),
            _mm256_xor_si256(w[i - 2], _mm256_srli_si256(w[i - 1], 4)));
        w[i] = _mm256_xor_si256(rotate<1>(x), rotate<2>(_mm256_slli_si256(x, 12)));
    }
    for (int i = 8; i < 20; ++i) {
        // The recurrence taken twice: rows no longer depend on themselves.
        const auto x = _mm256_xor_si256(
            _mm256_xor_si256(w[i - 8], w[i - 7]),
            _mm256_xor_si256(w[i - 4], _mm256_alignr_epi8(w[i - 1], w[i - 2], 8)));
        w[i] = rotate<2>(x);
    }
    for (int i = 0; i < 20; ++i)
        _mm256_store_si256(reinterpret_cast<__m256i*>(out[i]),
                           _mm256_add_epi32(w[i], _mm256_set1_epi32(int(kRound[i / 5]))));
}

template <int part>
HASH_AVX2 inline void step(uint32_t a, uint32_t& b, uint32_t c, uint32_t d, uint32_t& e, uint32_t wk) {
    e += wk + std::rotl(a, 5);
    // Two disjoint halves of each choice are added one by one, so neither waits for the other.
    if constexpr (part == 0) e += (b & c), e += _andn_u32(b, d);
    else if constexpr (part == 2) e += (b & c), e += ((b ^ c) & d);
    else e += b ^ c ^ d;
    b = std::rotl(b, 30);
}

template <int part>
HASH_AVX2 inline void twenty(uint32_t (&s)[5], const uint32_t (&wk)[20][8], int lane) {
    uint32_t a = s[0], b = s[1], c = s[2], d = s[3], e = s[4];
    // After five steps the names are back in place.
    const auto at = [&](int i) HASH_AVX2 { return wk[part * 5 + i / 4][lane + i % 4]; };
#define HASH_FIVE(i)                         \
    step<part>(a, b, c, d, e, at(i));        \
    step<part>(e, a, b, c, d, at(i + 1));    \
    step<part>(d, e, a, b, c, at(i + 2));    \
    step<part>(c, d, e, a, b, at(i + 3));    \
    step<part>(b, c, d, e, a, at(i + 4))
    HASH_FIVE(0);
    HASH_FIVE(5);
    HASH_FIVE(10);
    HASH_FIVE(15);
#undef HASH_FIVE
    s[0] = a, s[1] = b, s[2] = c, s[3] = d, s[4] = e;
}

HASH_AVX2 inline void rounds(uint32_t* state, const uint32_t (&wk)[20][8], int lane) {
    uint32_t s[5];
    std::memcpy(s, state, sizeof s);
    twenty<0>(s, wk, lane);
    twenty<1>(s, wk, lane);
    twenty<2>(s, wk, lane);
    twenty<3>(s, wk, lane);
    for (int i = 0; i < 5; ++i) state[i] += s[i];
}

}  // namespace

HASH_AVX2 void hash_blocks_avx2(const uint8_t* data, size_t blocks, uint32_t* state) {
    alignas(32) uint32_t wk[20][8];
    for (; blocks >= 2; blocks -= 2, data += 2 * kHashBlockSize) {
        schedule(data, data + kHashBlockSize, wk);
        rounds(state, wk, 0);
        rounds(state, wk, 4);
    }
    if (blocks) {
        schedule(data, data, wk);
        rounds(state, wk, 0);
    }
}

HASH_SHA void hash_blocks_sha(const uint8_t* data, size_t blocks, uint32_t* state) {
    const auto swap = _mm_setr_epi8(15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0);
    // the instructions keep a in the highest word
    auto abcd = _mm_shuffle_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(state)), 0x1b);
    auto e = _mm_insert_epi32(_mm_setzero_si128(), int(state[4]), 3);
    for (; blocks; --blocks, data += kHashBlockSize) {
        __m128i m[4];
        for (int i = 0; i < 4; ++i)
            m[i] = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(data + 16 * i)), swap);
        const auto abcd_in = abcd, e_in = e;
        auto before = abcd;
        abcd = _mm_sha1rnds4_epu32(abcd, _mm_add_epi32(e, m[0]), 0);
#define HASH_ROW(i, part)                                                                        \
    {                                                                                            \
        if constexpr ((i) >= 4)                                                                  \
            m[(i) & 3] = _mm_sha1msg2_epu32(                                                     \
                _mm_xor_si128(_mm_sha1msg1_epu32(m[(i) & 3], m[((i) + 1) & 3]), m[((i) + 2) & 3]), \
                m[((i) + 3) & 3]);                                                               \
        const auto next = _mm_sha1nexte_epu32(before, m[(i) & 3]);                               \
        before = abcd;                                                                           \
        abcd = _mm_sha1rnds4_epu32(abcd, next, part);                                            \
    }
        HASH_ROW(1, 0) HASH_ROW(2, 0) HASH_ROW(3, 0) HASH_ROW(4, 0)
        HASH_ROW(5, 1) HASH_ROW(6, 1) HASH_ROW(7, 1) HASH_ROW(8, 1) HASH_ROW(9, 1)
        HASH_ROW(10, 2) HASH_ROW(11, 2) HASH_ROW(12, 2) HASH_ROW(13, 2) HASH_ROW(14, 2)
        HASH_ROW(15, 3) HASH_ROW(16, 3) HASH_ROW(17, 3) HASH_ROW(18, 3) HASH_ROW(19, 3)
#undef HASH_ROW
        e = _mm_sha1nexte_epu32(before, e_in);
        abcd = _mm_add_epi32(abcd, abcd_in);
    }
    _mm_storeu_si128(reinterpret_cast<__m128i*>(state), _mm_shuffle_epi32(abcd, 0x1b));
    state[4] = uint32_t(_mm_extract_epi32(e, 3));
}

bool cpu_has_sha() {
    unsigned a, b, c, d;
    return __get_cpuid_count(7, 0, &a, &b, &c, &d) && (b >> 29 & 1);
}

D1_GAME_ABI void hash_data_enhanced(BlockHash* hash, uint32_t size) {
    static const auto blocks = cpu_has_sha() ? hash_blocks_sha : hash_blocks_avx2;
    const uint8_t* data = hash->data;
    if (!data) return;
    alignas(16) uint32_t state[5];
    std::memcpy(state, kHashInitial, sizeof state);
    const uint32_t whole = size / kHashBlockSize, left = size % kHashBlockSize;
    blocks(data, whole, state);

    // what is left, a one bit and the length in bits: one block, or two
    uint8_t last[2 * kHashBlockSize] = {};
    if (left) std::memcpy(last, data + size_t(whole) * kHashBlockSize, left);
    last[left] = 0x80;
    const size_t count = left >= 56 ? 2 : 1;
    const uint64_t bits = __builtin_bswap64(uint64_t(size) << 3);
    std::memcpy(last + count * kHashBlockSize - sizeof bits, &bits, sizeof bits);
    blocks(last, count, state);
    for (int i = 0; i < 5; ++i) {
        const uint32_t word = __builtin_bswap32(state[i]);
        std::memcpy(hash->digest + 4 * i, &word, sizeof word);
    }
}
D1_ENHANCED(00084fb0, hash_data_enhanced);

}  // namespace d1::engine::io
