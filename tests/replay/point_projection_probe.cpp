// Complete camera transform and point projection, compared by raw 16-byte result.
#include "engine/gfx/point_projection.h"
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>

using namespace d1::engine::gfx;
namespace {
using V = __m128;
struct Random {
    uint32_t state;
    uint32_t next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    float value(bool odd) {
        constexpr uint32_t special[] = {0u, 0x80000000u, 1u, 0x80000001u, 0x7f800000u, 0xff800000u, 0x7fc12345u, 0xff812345u};
        if (odd && (next() & 3) == 0) return std::bit_cast<float>(special[next() % 8]);
        if (odd && (next() & 7) == 0) return std::bit_cast<float>(next());
        return float(int(next() % 1025) - 512) / 16;
    }
    V vector(bool odd) {
        float v[4];
        for (auto& x : v) x = value(odd);
        return _mm_loadu_ps(v);
    }
};

void constants() {
    d1::image_global<V>(0x01ac62a0) = _mm_castsi128_ps(_mm_setr_epi32(0, 0, -1, 0));
    d1::image_global<V>(0x01ac6320) = _mm_set1_ps(0.0001f);
    d1::image_global<V>(0x01ac6380) = _mm_set1_ps(-1);
    d1::image_global<V>(0x01ac63d0) = _mm_set1_ps(2);
}

void init(ProjectionMatrices& m) {
    m = {};
    for (int j = 0; j < 4; ++j) m.world_to_camera[j][j] = 1;
    m.camera_to_clip[0][0] = 1.25f;
    m.camera_to_clip[1][1] = 1.75f;
    m.camera_to_clip[2][2] = .01f;
    m.camera_to_clip[2][3] = -1;
    m.camera_to_clip[3][2] = .25f;
}
void make_case(Random& rng, unsigned i, ProjectionMatrices& m, V& v) {
    constants();
    init(m);
    if (i < 48) {
        constexpr auto eps = std::bit_cast<uint32_t>(.0001f);
        constexpr uint32_t depths[] = {0, 0x80000000, 1, 0x80000001, eps - 1, eps, eps + 1,
            eps + 0x80000000, eps + 0x80000001, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345, 0x3f800000, 0xbf800000, 0xc0400000};
        const auto d = std::bit_cast<float>(depths[i % 16]);
        v = _mm_setr_ps(1, -2, d, 1);
        if (i >= 16) {
            m.camera_to_clip[2][3] = 0;
            m.camera_to_clip[3][3] = d;
        }
        if (i >= 32) d1::image_global<V>(0x01ac6320) = _mm_setr_ps(0, .25f, .5f, .125f);
        return;
    }
    if (i == 48) {
        // With FTZ alone, 0 - z flushes and all tolerances pass.
        v = _mm_setr_ps(1, -2, std::bit_cast<float>(0x80000001u), 1);
        d1::image_global<V>(0x01ac6320) = _mm_setr_ps(0, .25f, .5f, .125f);
        m.camera_to_clip[2][3] = 0;
        m.camera_to_clip[3][3] = 1;
        return;
    }
    const bool odd = i % 3 == 0;
    v = rng.vector(odd);
    if (i % 4 != 0) {
        for (auto& row : m.world_to_camera) _mm_storeu_ps(row, rng.vector(odd));
        for (auto& row : m.camera_to_clip) _mm_storeu_ps(row, rng.vector(odd));
    }
    if (i % 7 == 0) {
        d1::image_global<V>(0x01ac6320) = rng.vector(odd);
        d1::image_global<V>(0x01ac6380) = rng.vector(odd);
        d1::image_global<V>(0x01ac63d0) = rng.vector(odd);
        d1::image_global<V>(0x01ac62a0) = rng.vector(odd);
    }
}
}  // namespace

extern "C" unsigned verify_projection(unsigned count, unsigned mode) {
    struct Restore {
        unsigned old = _mm_getcsr();
        ~Restore() { _mm_setcsr(old); }
    } restore;
    _mm_setcsr((restore.old & ~0x8040u) | mode);
    Random rng{193};
    auto* transform = d1::game_function<Project>(0x008d3870);
    auto* camera = d1::game_function<Project>(0x008d38c0);
    auto* world = d1::game_function<Project>(0x01077d80);
    for (unsigned i = 0; i < count; ++i) {
        ProjectionMatrices m;
        V p;
        make_case(rng, i, m, p);
        const auto before = m;
        const V initial = p;
        const PointProjection context{&m};
        const V local = transform(&context, &p);
        const V expected[] = {local, camera(&context, &p), world(&context, &p)};
        const V results[] = {point_to_camera(&context, &p), project_camera_point(&context, &p),
            project_world_point(&context, &p), camera(&context, &local),
            project_camera_point_enhanced(&context, &p), project_world_point_enhanced(&context, &p)};
        const unsigned which[] = {0, 1, 2, 2, 1, 2};
        for (unsigned j = 0; j < 6; ++j) {
            if (std::memcmp(&expected[which[j]], &results[j], sizeof(V))) {
                std::fprintf(stderr, "case %u, result %u differs\n", i, j);
                return i + 1;
            }
        }
        if (std::memcmp(&before, &m, sizeof m) || std::memcmp(&initial, &p, sizeof p)) return i + 1;
    }
    return 0;
}

extern "C" void bench_projection(unsigned mode, unsigned samples, unsigned repeats, uint64_t* times) {
    Random rng{194};
    ProjectionMatrices m;
    init(m);
    constants();
    const PointProjection context{&m};
    Project* const camera[] = {d1::game_function<Project>(0x008d38c0), project_camera_point, project_camera_point_enhanced};
    Project* const world[] = {d1::game_function<Project>(0x01077d80), project_world_point, project_world_point_enhanced};
    V points[512];
    for (unsigned i = 0; i < samples; ++i) {
        for (auto& p : points) {
            const float x = rng.value(false), y = rng.value(false);
            const float z = 1.f + float(rng.next() % 512);
            const unsigned side = mode % 3 == 2 ? rng.next() % 16 : mode % 3 * 8;
            p = _mm_setr_ps(x, y, side == 15 ? 0 : side < 8 ? -z : z, 1);
        }
        for (unsigned j = 0; j < 3; ++j) {
            const unsigned side = (i + j) % 3;
            auto* fn = mode < 3 || mode >= 6 ? camera[side] : world[side];
            auto* first = side == 0 ? d1::game_function<Project>(0x008d3870) : point_to_camera;
            const auto sweep = [&] {
                if (mode < 6) {
                    for (const auto& p : points) fn(&context, &p);
                } else {
                    // The two-call path at 00a68ca4 and 00a68cbb.
                    for (const auto& p : points) {
                        const auto local = first(&context, &p);
                        fn(&context, &local);
                    }
                }
            };
            sweep();
            const auto start = std::chrono::steady_clock::now();
            for (unsigned r = 0; r < repeats; ++r) sweep();
            times[side * samples + i] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start).count();
        }
    }
}
