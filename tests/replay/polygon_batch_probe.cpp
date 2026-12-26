// Compare enhanced polygon queries through the existing winding replay fixture.
#include "d1/image.h"
#include <bit>
#include <chrono>
#include <cmath>
#include <immintrin.h>
#include <random>

extern "C" const void* math_entry(uint64_t va) {
    const void* result = nullptr;
    for (auto* entry = d1::reconstructed_functions(); entry; entry = entry->next) {
        if (entry->va != va || !entry->enhanced) continue;
        if (result) return nullptr;
        result = entry->fn;
    }
    return result;
}

namespace {
using V = __m128;
using Mask = D1_GAME_ABI V(const V*, const V*, int);
using Margin = D1_GAME_ABI V(const V*, const V*, int, const V*);
using Prism = D1_GAME_ABI bool(const V*, const V*, int, const V*);
using Strided = D1_GAME_ABI bool(const V*, const V*, int, int, const void*);

template<class F>
uint64_t time_call(F call, int repeats) {
    call();
    const auto begin = std::chrono::steady_clock::now();
    for (int k = 0; k < repeats; ++k) call();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - begin).count();
}
}

extern "C" void time_polygon(uint64_t va, int count, int mode, unsigned cases, int repeats, uint64_t* samples) {
    std::mt19937 rng(165);
    const void* functions[] = {reinterpret_cast<void*>(d1::kImageBase + va), math_entry(va)};
    V vertices[128];
    const V height = _mm_set1_ps(2), margin = _mm_set1_ps(0.01f);
    for (unsigned n = 0; n < cases; ++n) {
        for (int i = 0; i < count; ++i) {
            const float angle = (float(i) + n * .01f) * (6.2831853f / count);
            vertices[i] = _mm_setr_ps(std::cos(angle), std::sin(angle), 0, 1);
        }
        const float x = mode == 1 ? 10 : float(int(rng() % 257) - 128) / 128;
        const float y = mode == 1 ? 10 : float(int(rng() % 257) - 128) / 128;
        const V bounds[2] = {_mm_setr_ps(x, y, -1, 1), _mm_setr_ps(x + .1f, y + .1f, 1, 1)};
        for (unsigned j = 0; j < 2; ++j) {
            const unsigned s = (n + j) & 1;
            auto* f = const_cast<void*>(functions[s]);
            auto& elapsed = samples[s * cases + n];
            if (va == 0xa3cc0) elapsed = time_call([&] { reinterpret_cast<Mask*>(f)(bounds, vertices, count); }, repeats);
            if (va == 0xa3e40) elapsed = time_call([&] { reinterpret_cast<Margin*>(f)(bounds, vertices, count, &margin); }, repeats);
            if (va == 0xa4020) elapsed = time_call([&] { reinterpret_cast<Prism*>(f)(bounds, vertices, count, &height); }, repeats);
            if (va == 0x93220) elapsed = time_call([&] { reinterpret_cast<Strided*>(f)(bounds, &margin, count, 16, vertices); }, repeats);
        }
    }
}

// Include winding masks with mixed per-lane tolerances, arbitrary bit patterns,
// repeated vertices, zero-length edges and reversed or zero byte strides.
extern "C" unsigned compare_polygons(unsigned cases, uint64_t* failed_va) {
    std::mt19937 rng(165);
    auto random_float = [&](bool special) {
        if (special && rng() % 13 == 0) return std::bit_cast<float>(uint32_t(rng()));
        return float(int(rng() % 65) - 32) / 8;
    };
    const auto find = [](uint64_t va) { return const_cast<void*>(math_entry(va)); };
    const auto check = [](V a, V b) { return _mm_movemask_epi8(_mm_cmpeq_epi32(_mm_castps_si128(a), _mm_castps_si128(b))) == 0xffff; };
    for (unsigned n = 0; n < cases; ++n) {
        const int count = n < 130 ? int(n) - 2 : 1 + int(rng() % 128);
        V points[256], bounds[2], margin, height;
        const auto sample = [&] {
            float f[4];
            for (auto& x : f) x = random_float((n & 1) != 0);
            return _mm_loadu_ps(f);
        };
        for (int i = 0; i < (count <= 0 ? 1 : count * 2); ++i) {
            points[i] = sample();
            if (i && rng() % 7 == 0) points[i] = points[i - 1];
        }
        bounds[0] = sample();
        bounds[1] = sample();
        margin = sample();
        height = sample();
        *failed_va = 0xa3cc0;
        if (!check(d1::game_function<Mask>(*failed_va)(bounds, points, count),
                   reinterpret_cast<Mask*>(find(*failed_va))(bounds, points, count))) return n + 1;
        *failed_va = 0xa3e40;
        if (!check(d1::game_function<Margin>(*failed_va)(bounds, points, count, &margin),
                   reinterpret_cast<Margin*>(find(*failed_va))(bounds, points, count, &margin))) return n + 1;
        *failed_va = 0xa4020;
        if (d1::game_function<Prism>(*failed_va)(bounds, points, count, &height) !=
            reinterpret_cast<Prism*>(find(*failed_va))(bounds, points, count, &height)) return n + 1;
        *failed_va = 0x93220;
        for (int stride : {0, 16, -16, 32, -32}) {
            const V* v = points + (count > 0 && stride < 0 ? (count - 1) * (-stride / 16) : 0);
            if (d1::game_function<Strided>(*failed_va)(bounds, &margin, count, stride, v) !=
                reinterpret_cast<Strided*>(find(*failed_va))(bounds, &margin, count, stride, v)) return n + 1;
        }
    }
    return 0;
}
