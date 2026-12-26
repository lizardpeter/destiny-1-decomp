// Query hkpConvexVerticesShape with arbitrary directions and interleave timings at fixed group counts.
#include <cstdio>
#include <cstring>
#include <ctime>
#include <initializer_list>

#include "external_libraries/havok/convex_vertices.h"

using namespace d1::havok::collision;

namespace {
struct Random {
    uint64_t seed;
    uint32_t next() {
        uint64_t z = seed += 0x9e3779b97f4a7c15ull;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return uint32_t(z ^ (z >> 31));
    }
    uint32_t number(int mode) {
        constexpr uint32_t edge[] = {0, 0x80000000, 1, 0x00800000, 0x7f800000, 0xff800000,
                                     0x7fc03210, 0xffc0feff, 0x7f8000ff, 0xff800012, 0x3f800000, 0xbf800000};
        uint32_t x = next();
        if (mode == 1) return edge[x % 12];
        if (mode == 2) return x;
        if (mode == 3) return (x % 2) ? 0x3f800000 : 0xbf800000;
        return (x & 0x807fffff) | ((121u + next() % 10) << 23);
    }
    __m128 vector(int mode) {
        const auto x = number(mode), y = number(mode), z = number(mode), w = number(mode);
        return _mm_castsi128_ps(_mm_setr_epi32(x, y, z, w));
    }
};

constexpr int kMax = 256;
struct Scene {
    VertexGroup groups[kMax];
    __m128 direction;
    __m128 guard[3];
};
struct Restore {
    unsigned mode = _mm_getcsr();
    ~Restore() { _mm_setcsr(mode); }
};
}  // namespace

extern "C" int compare_hull(SupportQuery* original, unsigned cases) {
    Restore restore;
    Random rng{0xc693e0};
    Scene init{}, trial{}, expected{};
    ConvexVertices shape{};
    shape.groups = trial.groups;
    for (unsigned i = 0; i < cases; ++i) {
        constexpr unsigned flush = _MM_FLUSH_ZERO_MASK | _MM_DENORMALS_ZERO_MASK;
        _mm_setcsr((restore.mode & ~flush) | (i % 2 ? flush : 0));
        const int mode = int(rng.next() % 5);
        const int n = i % 127 ? int(rng.next() % 69) - 2 : kMax;
        shape.count = n;
        for (int j = 0; j < n || j == 0; ++j)
            init.groups[j] = {rng.vector(mode), rng.vector(mode), rng.vector(mode)};
        init.direction = rng.vector(mode);
        if (i % 37 == 0) init.direction = _mm_setzero_ps();
        if (n >= 5 && i % 13 == 0) {
            // A tie between group 2 and group 3 should choose group 2; lane priority can beat ID order.
            init.direction = _mm_setr_ps(1, 0, 0, 0);
            for (int j = 0; j < n; ++j)
                init.groups[j] = {_mm_setzero_ps(), rng.vector(0), rng.vector(0)};
            init.groups[2].x = _mm_setr_ps(0, 2, 0, 0);
            init.groups[3].x = _mm_setr_ps(i & 1 ? 2 : 0, 2, 0, 0);
        }
        std::memset(init.guard, 0xa5, sizeof init.guard);
        auto* out = i % 11 == 1 ? &trial.groups[0].x : i % 11 == 2 ? &trial.direction : trial.guard + 1;
        trial = init;
        original(&shape, &trial.direction, out);
        expected = trial;
        for (auto* query : {supporting_vertex, supporting_vertex_paired}) {
            trial = init;
            query(&shape, &trial.direction, out);
            if (std::memcmp(&trial, &expected, sizeof trial)) {
                std::fprintf(stderr, "case %u count %d mode %d %s failed\n", i, n, mode,
                             query == supporting_vertex ? "faithful" : "paired");
                return int(i + 1);
            }
        }
    }
    return 0;
}

extern "C" double time_hull(SupportQuery* original, int kind, int n, int repeats, __m128* output) {
    if (n <= 0 || n > kMax) return -1;
    Random rng{0xc693e0};
    Scene scene;
    for (int i = 0; i < n; ++i) scene.groups[i] = {rng.vector(0), rng.vector(0), rng.vector(0)};
    __m128 directions[64];
    for (auto& d : directions) d = rng.vector(0);
    ConvexVertices shape{};
    shape.groups = scene.groups;
    shape.count = n;
    SupportQuery* query = kind == 0 ? original : kind == 1 ? supporting_vertex : supporting_vertex_paired;
    const auto start = std::clock();
    for (int i = 0; i < repeats; ++i) query(&shape, &directions[i & 63], output + (i & 63));
    return double(std::clock() - start) * 1e9 / CLOCKS_PER_SEC / repeats;
}
