// Child virtuals log which buffers each implementation requests. The sphere source may alias the output.
#include <cstdio>
#include <cstring>
#include <ctime>
#include <initializer_list>

#include "external_libraries/havok/support_points.h"

using namespace d1::havok::collision;

namespace {
constexpr int kMax = 64;
struct Random {
    uint64_t seed;
    uint32_t operator()() {
        uint64_t z = seed += 0x9e3779b97f4a7c15ull;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return uint32_t(z ^ (z >> 31));
    }
};
struct Child {
    const uint64_t* table;
    const __m128* points;
    const uint16_t* ids;
    __m128* out;
    int32_t count;
    unsigned calls;
    bool failed;
};

D1_GAME_ABI void vertices(void* object, const uint16_t* ids, int32_t n, __m128* out) {
    auto* child = static_cast<Child*>(object);
    child->failed |= child->out != out || child->ids != ids || child->count != n;
    child->calls = child->calls * 10 + 1;
    if (n > 0) std::memcpy(out, child->points, sizeof(__m128) * n);
}
D1_GAME_ABI const __m128* spheres(void* object, __m128* out) {
    auto* child = static_cast<Child*>(object);
    child->failed |= child->out != out;
    child->calls = child->calls * 10 + 2;
    return child->points;
}
D1_GAME_ABI int32_t count(void* object) {
    auto* child = static_cast<Child*>(object);
    child->calls = child->calls * 10 + 3;
    return child->count;
}
const uint64_t table[14] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, reinterpret_cast<uint64_t>(vertices),
                            0, reinterpret_cast<uint64_t>(count), reinterpret_cast<uint64_t>(spheres)};

struct Trial {
    Child child;
    ConvexTransform shape;
    uint16_t ids[kMax];
    __m128 input[kMax], initial[kMax + 6], arena[kMax + 6];

    void fill(Random& rng, int n, bool sphere, unsigned mode, int shift) {
        auto number = [&] {
            constexpr uint32_t edge[] = {0, 0x80000000, 1, 0x80800000, 0x7f800000, 0xff800000,
                                         0x7fc03210, 0xffc0feff, 0x7f8000ff, 0xff800012, 0x3f800000};
            const uint32_t x = rng();
            if (!mode) return (x & 0x807fffffu) | ((120u + rng() % 14u) << 23);
            return mode == 2 ? edge[x % 11] : x;
        };
        auto floats = [&] {
            const auto x = number(), y = number(), z = number(), w = number();
            return _mm_castsi128_ps(_mm_setr_epi32(x, y, z, w));
        };
        for (auto& id : ids) id = uint16_t(rng());
        for (auto& v : input) v = floats();
        for (auto& v : initial) v = floats();
        shape.translation = floats();
        shape.rotation = floats();
        shape.scale = floats();
        shape.extra = floats();
        const uint32_t radius = rng();
        std::memcpy(&shape.radius, &radius, sizeof radius);
        shape.child = &child;
        __m128* out = arena + 3;
        child = {table, !sphere || shift == 3 ? input : out + shift, ids, out, n, 0, false};
        d1::image_global<__m128>(0x0291eb10) = mode ? floats() : _mm_set1_ps(1.0f);
        d1::image_global<__m128>(0x0291ec10) = mode ? floats() : _mm_set1_ps(0.5f);
    }

    bool run(Vertices* v, Spheres* s, bool sphere) {
        std::memcpy(arena, initial, sizeof arena);
        child.calls = 0;
        child.failed = false;
        if (sphere) {
            if (s(&shape, child.out) != child.out) return false;
        } else v(&shape, ids, child.count, child.out);
        return !child.failed && child.calls == (sphere ? 23u : 1u);
    }
};
}  // namespace

// Pass the originals from the replay harness. GCC 14 can optimize a constant
// image address called through an inlined function parameter as unreachable.
extern "C" int compare_support(Vertices* v, Spheres* s, unsigned cases) {
    Random rng(0xc826a0);
    Trial t{};
    struct Restore {
        uint32_t mode = _mm_getcsr();
        ~Restore() { _mm_setcsr(mode); }
    } restore;
    for (unsigned i = 0; i < cases; ++i) {
        constexpr unsigned flush = _MM_FLUSH_ZERO_MASK | _MM_DENORMALS_ZERO_MASK;
        _mm_setcsr((restore.mode & ~flush) | (i % 2 ? flush : 0));
        const int n = int(rng() % (kMax + 3)) - 2;
        for (bool sphere : {false, true}) {
            t.fill(rng, n, sphere, i % 3, int(rng() % 6) - 2);
            if (!t.run(v, s, sphere)) return -1;
            unsigned char expected[sizeof t.arena];
            std::memcpy(expected, t.arena, sizeof expected);
            for (bool wide : {false, true}) {
                if (!t.run(wide ? transform_vertices_paired : transform_vertices,
                           wide ? transform_spheres_paired : transform_spheres, sphere)) return -2;
                if (std::memcmp(expected, t.arena, sizeof expected)) {
                    const auto* actual = reinterpret_cast<unsigned char*>(t.arena);
                    size_t j = 0;
                    while (actual[j] == expected[j]) ++j;
                    std::fprintf(stderr, "case %u sphere %d wide %d n %d offset %zx: expected %02x, got %02x\n",
                                 i, sphere, wide, n, j, expected[j], actual[j]);
                    return int(i + 1);
                }
            }
        }
    }
    return 0;
}

extern "C" double time_support(Vertices* v, Spheres* s, bool wide, bool sphere, int n, int rounds) {
    Random rng(0x350);
    Trial t{};
    t.fill(rng, n, sphere, 0, 3);
    if (wide) v = transform_vertices_paired, s = transform_spheres_paired;
    const auto start = std::clock();
    if (sphere) {
        for (int i = 0; i < rounds; ++i) s(&t.shape, t.child.out);
    } else {
        for (int i = 0; i < rounds; ++i) v(&t.shape, t.ids, n, t.child.out);
    }
    return double(std::clock() - start) * 1e9 / CLOCKS_PER_SEC / rounds;
}
