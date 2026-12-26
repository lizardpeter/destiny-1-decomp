// Transform products at 00c32d80 and 00c32e60, including calls that feed a product back into the next.
#include "external_libraries/havok/transform_product.h"
#include <chrono>
#include <cstring>
#include <cstdio>
#include <random>

using namespace d1::havok::collision;

namespace {
struct Arena {
    __m128 data[18];
    __m128* at(unsigned offset) { return data + offset; }
};

void fill(Arena& a, std::mt19937& rng, int mode) {
    auto word = [&]() -> uint32_t {
        constexpr uint32_t edges[] = {0, 0x80000000, 1, 0x80000001, 0x007fffff, 0xff800000,
                                      0x7f800000, 0x7f800123, 0xff804000, 0xffc04321, 0x7fc00042, 0x3f800000};
        const auto bits = rng();
        return mode == 0 ? (bits & 0x807fffffu) | 0x3f000000u : mode == 1 ? bits : edges[bits % 12];
    };
    for (auto& v : a.data) {
        const auto x = word(), y = word(), z = word(), w = word();
        v = _mm_castsi128_ps(_mm_setr_epi32(x, y, z, w));
    }
}
}  // namespace

extern "C" int check_product(Product* original, PostMultiply* post, unsigned cases) {
    std::mt19937 rng(0xc32d80);
    for (unsigned i = 0; i < cases; ++i) {
        Arena input;
        fill(input, rng, i % 3);
        // Sweep all vector-aligned overlaps and in-place calls. Offset 7
        // leaves room for disjoint inputs on either side plus canaries.
        const int dst = 7, a = 2 + (i / 11) % 11, b = 2 + i % 11;
        Arena expected = input;
        original(expected.at(dst), expected.at(a), expected.at(b));
        for (auto fn : {transform_product, transform_product_paired}) {
            Arena actual = input;
            fn(actual.at(dst), actual.at(a), actual.at(b));
            if (std::memcmp(&expected, &actual, sizeof actual)) {
                std::fprintf(stderr, "product %u a=%d b=%d enhanced=%d\n", i, a, b, fn == transform_product_paired);
                return int(i + 1);
            }
        }
        expected = input;
        post(expected.at(dst), expected.at(b));
        for (auto fn : {transform_post_multiply, transform_post_multiply_paired}) {
            Arena actual = input;
            fn(actual.at(dst), actual.at(b));
            if (std::memcmp(&expected, &actual, sizeof actual)) {
                std::fprintf(stderr, "post %u b=%d enhanced=%d\n", i, b, fn == transform_post_multiply_paired);
                return int(i + 1);
            }
        }
    }
    return 0;
}

extern "C" int time_product(Product* original, PostMultiply* post, int mode, int samples, int repeats, double* times) {
    // Quarter-turn basis vectors keep repeated compositions finite.
    const __m128 step[4]{_mm_setr_ps(0, 1, 0, 0), _mm_setr_ps(-1, 0, 0, 0),
                              _mm_setr_ps(0, 0, 1, 0), _mm_setr_ps(2, -4, 1, 0)};
    __m128 initial[64][4], out[64][4], expected[64][4];
    for (int i = 0; i < 64; ++i) {
        std::memcpy(initial[i], step, sizeof step);
        initial[i][3] = _mm_setr_ps(i, -i, i * 3, 0);
    }
    for (int i = 0; i < samples; ++i) {
        for (int pass = 0; pass < 2; ++pass) {
            std::memcpy(out, initial, sizeof out);
            const int k = (i + pass) % 2;
            const auto fn = k ? transform_product_paired : original;
            const auto in_place = k ? transform_post_multiply_paired : post;
            const auto start = std::chrono::steady_clock::now();
            if (mode == 0) for (int j = 0; j < repeats; ++j) fn(out[j & 63], step, initial[j & 63]);
            if (mode == 1) for (int j = 0; j < repeats; ++j) fn(out[j & 63], step, out[j & 63]);
            if (mode == 2) for (int j = 0; j < repeats; ++j) in_place(out[j & 63], step);
            if (mode == 3) for (int j = 0; j < repeats; ++j) fn(out[0], step, out[0]);
            if (mode == 4) for (int j = 0; j < repeats; ++j) in_place(out[0], step);
            times[k * samples + i] = std::chrono::duration<double, std::nano>(
                std::chrono::steady_clock::now() - start).count() / repeats;
            if (!pass) std::memcpy(expected, out, sizeof out);
            else if (std::memcmp(expected, out, sizeof out)) return -1;
        }
    }
    return 0;
}
