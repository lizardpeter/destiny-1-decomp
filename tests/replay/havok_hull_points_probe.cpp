// Direct hkpConvexVerticesShape methods and their hkpConvexTransformShape callers.
#include "external_libraries/havok/convex_vertices.h"
#include "external_libraries/havok/support_points.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>

using namespace d1::havok::collision;

namespace {
constexpr int kMax = 256;

struct Calls {
    HullVertices* vertices;
    HullSpheres* spheres;
    Vertices* parent_vertices;
    Spheres* parent_spheres;
};

struct Scene {
    ConvexVertices hull{};
    ConvexTransform parent{};
    VertexGroup points[kMax / 4]{};
    uint16_t ids[kMax + 64]{};
    uint64_t table[14]{};

    Scene() {
        const auto* vptr = table;
        std::memcpy(hull.unknown_00, &vptr, sizeof vptr);
        hull.groups = points;
        parent.child = &hull;
        // The actual vertex count virtual, not the group count.
        table[12] = d1::kImageBase + 0x0021a1e0;
        d1::image_global<__m128>(0x0291eb10) = _mm_set1_ps(1);
        d1::image_global<__m128>(0x0291ec10) = _mm_set1_ps(0.5f);
    }

    void fill(std::mt19937& rng, int n, bool raw) {
        auto word = [&]() -> uint32_t {
            const uint32_t x = rng();
            return raw ? x : (x & 0x807fffff) | 0x3f000000;
        };
        auto vector = [&]() {
            const auto a = word(), b = word(), c = word(), d = word();
            return _mm_castsi128_ps(_mm_setr_epi32(a, b, c, d));
        };
        parent.translation = vector();
        parent.rotation = vector();
        parent.scale = vector();
        parent.extra = vector();
        parent.radius = vector()[0];
        hull.radius = vector()[0];
        hull.vertex_count = n;
        hull.count = (n + 3) / 4;
        for (int i = 0; i < hull.count; ++i) points[i] = {vector(), vector(), vector()};
        for (auto& id : ids) id = n > 0 ? rng() % n : 0;
    }

    void choose(Calls c) {
        table[10] = reinterpret_cast<uint64_t>(c.vertices);
        table[13] = reinterpret_cast<uint64_t>(c.spheres);
    }
};

// Every possible 16-bit ID, including the last entry of the final group.
bool all_ids(HullVertices* original) {
    constexpr int n = 65536;
    auto groups = std::make_unique<VertexGroup[]>(n / 4);
    auto ids = std::make_unique<uint16_t[]>(n);
    auto expected = std::make_unique<__m128[]>(n);
    auto actual = std::make_unique<__m128[]>(n);
    ConvexVertices hull{};
    hull.count = n / 4;
    hull.vertex_count = n;
    hull.groups = groups.get();
    for (int i = 0; i < n; ++i) {
        ids[i] = uint16_t(i * 391 + 0xffff);
        auto& group = groups[i >> 2];
        group.x[i & 3] = float(i);
        group.y[i & 3] = float(-i);
        group.z[i & 3] = float(17 * i);
    }
    original(&hull, ids.get(), n, expected.get());
    for (auto* fn : {hull_vertices, hull_vertices_indexed}) {
        std::memset(actual.get(), 0xa5, n * sizeof(__m128));
        fn(&hull, ids.get(), n, actual.get());
        if (std::memcmp(expected.get(), actual.get(), n * sizeof(__m128))) return false;
    }
    // The first point can change IDs that have not been read yet. All
    // resulting 16-bit values are valid in this full-size hull.
    for (int count : {2, 3, 8, 15}) {
        for (int delta = -8; delta <= 8; ++delta) {
            auto run = [&](HullVertices* fn, __m128* buffer) {
                auto* shared_ids = reinterpret_cast<uint16_t*>(buffer + 2) + delta;
                std::memset(buffer, 0xa5, 20 * sizeof(__m128));
                std::memcpy(shared_ids, ids.get(), count * sizeof(uint16_t));
                fn(&hull, shared_ids, count, buffer + 2);
            };
            run(original, expected.get());
            for (auto* fn : {hull_vertices, hull_vertices_indexed}) {
                run(fn, actual.get());
                if (std::memcmp(expected.get(), actual.get(), 20 * sizeof(__m128))) return false;
            }
        }
    }
    return true;
}

// Hold an input copy and a separate output with canaries. In overlap
// cases the destination begins a few vector slots either side of group 0.
struct Buffers {
    VertexGroup source[kMax / 4 + 32];
    __m128 separate[kMax + 2];
};

bool run(Scene& f, Calls calls, bool spheres, bool parent, int shift, Buffers& arena) {
    f.choose(calls);
    std::memset(&arena, 0xa5, sizeof arena);
    auto* src = arena.source + 2;
    std::memcpy(src, f.points, sizeof f.points);
    f.hull.groups = src;
    auto* out = shift == 4 ? arena.separate + 1 : reinterpret_cast<__m128*>(arena.source) + 6 + shift;
    if (spheres)
        return (parent ? calls.parent_spheres(&f.parent, out) : calls.spheres(&f.hull, out)) == out;
    const int n = f.hull.vertex_count;
    if (parent) calls.parent_vertices(&f.parent, f.ids, n, out);
    else calls.vertices(&f.hull, f.ids, n, out);
    return true;
}
}  // namespace

extern "C" int check_hull_points(Calls* original, unsigned cases) {
    Scene f;
    if (!all_ids(original->vertices)) return -1;
    std::mt19937 rng(0x00c69520);
    const Calls faithful{hull_vertices, hull_spheres, transform_vertices, transform_spheres};
    const Calls enhanced{hull_vertices_indexed, hull_spheres_paired, transform_vertices_paired, transform_spheres_paired};
    Buffers expected, observed;
    for (unsigned i = 0; i < cases; ++i) {
        const int n = i < kMax + 3 ? int(i) - 2 : int(rng() % 68) - 2;
        f.fill(rng, n, i % 3 == 0);
        const int shift = i % 2 ? int(rng() % 7) - 3 : 4;
        for (bool spheres : {false, true}) {
            for (bool parent : {false, true}) {
                if (!run(f, *original, spheres, parent, shift, expected)) return -2;
                for (auto impl : {faithful, enhanced}) {
                    if (!run(f, impl, spheres, parent, shift, observed)) return -3;
                    if (std::memcmp(&expected, &observed, sizeof expected)) {
                        std::fprintf(stderr, "case %u n=%d shift=%d spheres=%d parent=%d enhanced=%d\n",
                                     i, n, shift, spheres, parent, impl.vertices == enhanced.vertices);
                        return int(i + 1);
                    }
                }
            }
        }
    }
    return 0;
}

extern "C" int time_hull_points(Calls* original, bool spheres, bool parent, int n, int samples, int repeats, double* times) {
    if (n <= 0 || n > kMax) return -1;
    Scene f;
    std::mt19937 rng(0x00c69520);
    f.fill(rng, n, false);
    // Both sides of the parent timing use the P0159 parent. Only the dispatch target changes.
    const Calls candidates[] = {
        {original->vertices, original->spheres, transform_vertices_paired, transform_spheres_paired},
        {hull_vertices_indexed, hull_spheres_paired, transform_vertices_paired, transform_spheres_paired}
    };
    __m128 out[kMax], expected[kMax];
    for (int i = 0; i < samples; ++i) {
        for (int pass = 0; pass < 2; ++pass) {
            const int k = (pass + i) % 2;
            const Calls c = candidates[k];
            f.choose(c);
            const auto start = std::chrono::steady_clock::now();
            if (spheres) {
                if (parent) for (int r = 0; r < repeats; ++r) c.parent_spheres(&f.parent, out);
                else for (int r = 0; r < repeats; ++r) c.spheres(&f.hull, out);
            } else {
                if (parent) for (int r = 0; r < repeats; ++r) c.parent_vertices(&f.parent, f.ids + (r & 63), n, out);
                else for (int r = 0; r < repeats; ++r) c.vertices(&f.hull, f.ids + (r & 63), n, out);
            }
            times[k * samples + i] = std::chrono::duration<double, std::nano>(
                std::chrono::steady_clock::now() - start).count() / repeats;
            if (!pass) std::memcpy(expected, out, n * sizeof(__m128));
            else if (std::memcmp(expected, out, n * sizeof(__m128))) return -2;
        }
    }
    return 0;
}
