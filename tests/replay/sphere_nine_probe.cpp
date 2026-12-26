#include "d1/image.h"

#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <immintrin.h>
#include <random>

namespace {
using V = __m128;
using Fit = D1_GAME_ABI void(V*, const V*, int);
Fit* find(bool enhanced) {
    Fit* f = nullptr;
    for (auto* e = d1::reconstructed_functions(); e; e = e->next) {
        if (e->va != 0x000a5eb0 || e->enhanced != enhanced) continue;
        if (f) return nullptr;
        f = reinterpret_cast<Fit*>(const_cast<void*>(e->fn));
    }
    return f;
}
std::mt19937 rng;
float sample() { return (int(rng() % 2001) - 1000) / 32.f; }
struct Cloud {
    V before;
    V points[9];
    V out;
    V after;
};

void make(Cloud& cloud, unsigned mode) {
    cloud.before = cloud.after = cloud.out = _mm_set1_ps(-123.f);
    const auto* corners = &d1::image_global<float>(0x018dcb90);
    const float ox = sample(), oy = sample(), oz = sample();
    const float sx = sample(), sy = sample(), sz = sample();
    for (int i = 0; i < 9; ++i) {
        const float x = corners[i * 3], y = corners[i * 3 + 1], z = corners[i * 3 + 2];
        if (mode <= 1) {
            // The caller transforms the center and eight corners then divides by W.
            const float w = mode ? (1 + .125f * x + .25f * z) : 1;
            cloud.points[i] = _mm_setr_ps((ox + sx*x)/w, (oy + sy*y)/w, (oz + sz*z)/w, 1);
        } else if (mode == 2) {
            cloud.points[i] = _mm_setr_ps(x, y, z, 1);
        } else if (mode == 3) {
            cloud.points[i] = _mm_setr_ps(ox, oy, oz, 1);
        } else {
            float f[4];
            for (auto& a : f) {
                a = sample();
                if (mode == 5) a = float(int(rng() % 3) - 1);
                if (mode == 6 && rng() % 3 == 0) a = std::bit_cast<float>(uint32_t(rng()));
                if (mode == 7 && rng() % 3 == 0) {
                    constexpr uint32_t odd[] = {1, 0x80000000, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345};
                    a = std::bit_cast<float>(odd[rng() % 6]);
                }
            }
            cloud.points[i] = _mm_loadu_ps(f);
        }
    }
}
}  // namespace

extern "C" unsigned verify_spheres(unsigned cases) {
    rng.seed(171);
    Fit* functions[] = {d1::game_function<Fit>(0x000a5eb0), find(false), find(true)};
    if (!functions[1] || !functions[2]) return ~0u;
    for (unsigned i = 0; i < cases; ++i) {
        Cloud input{}, results[3];
        make(input, i % 8);
        if (i == 1) {
            // The midpoint VADDPS at 000a6208 preserves the second point's
            // +NaN payload when both W lanes are NaNs and the mask is zero.
            for (auto& point : input.points) point = _mm_setzero_ps();
            input.points[0] = _mm_setr_ps(0, 0, 0, std::bit_cast<float>(0xff812345u));
            input.points[1] = _mm_setr_ps(10, 0, 0, std::bit_cast<float>(0x7fc12345u));
        }
        const int count = (i % 127 == 0) ? int(rng() % 10) - 1 : 9;
        const int dest = (i / 8) % 10;
        for (int j = 0; j < 3; ++j) {
            auto& r = results[j];
            r = input;
            V* out = dest < 9 ? r.points + dest : &r.out;
            functions[j](out, count ? r.points : nullptr, count);
            if (j && std::memcmp(&results[0], &r, sizeof r)) {
                const V expected = dest < 9 ? results[0].points[dest] : results[0].out;
                uint32_t a[4], b[4];
                std::memcpy(a, &expected, sizeof a);
                std::memcpy(b, out, sizeof b);
                std::fprintf(stderr, "sphere case %u count %d impl %d mode %u dst %d: %08x %08x %08x %08x vs %08x %08x %08x %08x\n",
                             i, count, j, i % 8, dest, a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3]);
                return i + 1;
            }
        }
    }
    return 0;
}

extern "C" void time_spheres(unsigned mode, unsigned cases, unsigned repeats, uint64_t* samples) {
    rng.seed(171);
    Cloud data[128];
    Fit* functions[] = {d1::game_function<Fit>(0x000a5eb0), find(true)};
    const int count = mode == 8 ? 1 : 9;
    for (unsigned i = 0; i < cases; ++i) {
        for (auto& cloud : data) make(cloud, mode);
        for (unsigned j = 0; j < 2; ++j) {
            const unsigned side = (i + j) & 1;
            const auto f = functions[side];
            for (auto& cloud : data) f(&cloud.out, cloud.points, count);
            const auto begin = std::chrono::steady_clock::now();
            for (unsigned k = 0; k < repeats; ++k)
                for (auto& cloud : data) f(&cloud.out, cloud.points, count);
            samples[side * cases + i] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - begin).count();
        }
    }
}
