// P0167 through the executable's hkpConvexTransformShape virtual dispatch.
#include "external_libraries/havok/convex_vertices.h"
#include "external_libraries/havok/support_points.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <random>

using namespace d1::havok::collision;

namespace {
using Parent = D1_GAME_ABI void(const ConvexTransform*, const __m128*, __m128*);

constexpr int kMaxGroups = 256;
struct Fixture {
    ConvexTransform outer{}, inner{};
    ConvexVertices hull{};
    VertexGroup groups[kMaxGroups];
    __m128 directions[64];
    SupportQuery* queries[3]{};

    bool setup(Parent* parent, SupportQuery* original) {
        queries[0] = original;
        for (auto* e = d1::reconstructed_functions(); e; e = e->next) {
            if (e->va != 0x00c693e0) continue;
            auto& slot = queries[1 + e->enhanced];
            if (slot) return false;
            slot = reinterpret_cast<SupportQuery*>(const_cast<void*>(e->fn));
        }
        // Replay maps segments without relocations. Supply the two vptrs and their +0x48 entries.
        const auto hull_table = d1::kImageBase + 0x019f2cb0, parent_table = d1::kImageBase + 0x019f45f0;
        std::memcpy(hull.unknown_00, &hull_table, sizeof hull_table);
        std::memcpy(inner.unknown_00, &parent_table, sizeof parent_table);
        d1::image_global<Parent*>(0x019f45f0 + 0x48) = parent;
        d1::image_global<__m128>(0x0291eb10) = _mm_set1_ps(1);
        d1::image_global<__m128>(0x0291ec10) = _mm_set1_ps(0.5f);
        inner.child = &hull;
        hull.groups = groups;
        return queries[1] && queries[2];
    }
    void choose(int kind) const {
        d1::image_global<SupportQuery*>(0x019f2cb0 + 0x48) = queries[kind];
    }
    void fill(std::mt19937& rng, int count, bool nested, bool raw) {
        auto lane = [&]() -> uint32_t {
            const auto bits = rng();
            return raw ? bits : (bits & 0x807fffff) | 0x3f000000;
        };
        auto vector = [&]() {
            const auto a = lane(), b = lane(), c = lane(), d = lane();
            return _mm_castsi128_ps(_mm_setr_epi32(a, b, c, d));
        };
        outer.child = nested ? static_cast<void*>(&inner) : &hull;
        for (auto* shape : {&outer, &inner}) {
            shape->rotation = vector();
            shape->translation = vector();
            shape->scale = vector();
            shape->extra = vector();
        }
        hull.count = count;
        for (int j = 0; j < count; ++j) groups[j] = {vector(), vector(), vector()};
        for (auto& d : directions) d = vector();
    }
};

struct Results {
    __m128 before, vertices[64], after;
};
}  // namespace

extern "C" int check_transformed(Parent* parent, SupportQuery* original, unsigned cases) {
    Fixture f;
    if (!f.setup(parent, original)) return -1;
    // A half turn about z reverses x. The child should return vertex 63,
    // and the parent should return x = 5 - 2 * 63 with ID bits intact.
    f.outer.child = &f.hull;
    f.outer.rotation = _mm_setr_ps(0, 0, 1, 0);
    f.outer.scale = _mm_setr_ps(2, 1, 1, 0);
    f.outer.translation = _mm_setr_ps(5, 0, 0, 0);
    f.hull.count = 16;
    for (int j = 0; j < 16; ++j)
        f.groups[j] = {_mm_setr_ps(4 * j, 4 * j + 1, 4 * j + 2, 4 * j + 3), _mm_setzero_ps(), _mm_setzero_ps()};
    for (int k = 0; k < 3; ++k) {
        f.choose(k);
        __m128 d = _mm_setr_ps(-1, 0, 0, 0);
        parent(&f.outer, &d, &d);
        const int id = _mm_cvtsi128_si32(_mm_srli_si128(_mm_castps_si128(d), 12));
        if (d[0] != -121 || d[1] != 0 || d[2] != 0 || id != 63) return -2;
    }
    std::mt19937 rng(0xc82520);
    for (unsigned i = 0; i < cases; ++i) {
        const int groups = i % 31 ? 1 + int(rng() % 66) : kMaxGroups;
        f.fill(rng, groups, i & 1, i % 5 == 0);
        if (i % 17 == 0) f.directions[0] = _mm_setzero_ps();
        Results expected;
        for (int kind = 0; kind < 3; ++kind) {
            f.choose(kind);
            Results observed;
            std::memset(&observed, 0xa5, sizeof observed);
            for (int j = 0; j < 64; ++j)
                parent(&f.outer, f.directions + j, observed.vertices + j);
            if (!kind) expected = observed;
            else if (std::memcmp(&expected, &observed, sizeof expected)) {
                std::fprintf(stderr, "transformed hull %u groups %d kind %d failed\n", i, groups, kind);
                return int(i + 1);
            }
        }
    }
    return 0;
}

extern "C" double time_transformed(Parent* parent, SupportQuery* original, int kind, int groups, int repeats) {
    Fixture f;
    if (!f.setup(parent, original) || groups <= 0 || groups > kMaxGroups) return -1;
    std::mt19937 rng(0xc82520);
    f.fill(rng, groups, false, false);
    f.choose(kind);
    __m128 out[64];
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < repeats; ++i) parent(&f.outer, &f.directions[i & 63], &out[i & 63]);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    f.choose(0);
    for (int i = 0; i < 64; ++i) {
        __m128 expected;
        parent(&f.outer, f.directions + i, &expected);
        if (std::memcmp(&expected, out + i, sizeof expected)) return -1;
    }
    return std::chrono::duration<double, std::nano>(elapsed).count() / repeats;
}
