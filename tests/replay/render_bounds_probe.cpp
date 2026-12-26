// Differential checks and timing for the renderer's six-plane query.
#include "engine/gfx/render_bounds.h"
#include <bit>
#include <chrono>
#include <cstring>
#include <random>

namespace d1::engine::gfx {
extern decltype(render_bounds_visible) render_bounds_visible_enhanced;
}
using namespace d1::engine::gfx;

namespace {
std::mt19937 rng;
float value(bool special) {
    constexpr uint32_t odd[] = {0, 0x80000000, 1, 0x80000001, 0x7f800000, 0xff800000, 0x7fc12345, 0xff812345};
    if (special && rng() % 8 == 0) return std::bit_cast<float>(odd[rng() % 8]);
    if (special && rng() % 8 == 0) return std::bit_cast<float>(uint32_t(rng()));
    return float(int(rng() % 513) - 256) / 16;
}
__m128 row(bool special) {
    float values[4];
    for (auto& f : values) f = value(special);
    return _mm_loadu_ps(values);
}

void cube(RenderPlanes& view) {
    for (int i = 0; i < 6; ++i) {
        float plane[4]{0, 0, 0, 10};
        plane[i / 2] = i & 1 ? -1.f : 1.f;
        view.planes[i] = _mm_loadu_ps(plane);
    }
}
RenderBounds make_bounds(int mode, int index) {
    float v[4] = {value(false) * .5f, value(false) * .5f, value(false) * .5f, 2};
    if (mode == 1) v[0] = -20;
    if (mode == 2) v[2] = 20;
    if (mode == 3) {
        int side = int(rng() % 12);
        if (side < 6) v[side / 2] = side & 1 ? 20 : -20;
    }
    if (mode == 4) {
        const int side = index % 6;
        v[side / 2] = (side & 1 ? 1 : -1) * (11.f + float((index / 6) % 3 - 1) * 0x1p-20f);
    }
    return {_mm_loadu_ps(v), _mm_setr_ps(1, 1, 1, 0)};
}
}  // namespace

extern "C" unsigned verify_bounds(unsigned cases, unsigned* hits, unsigned mode) {
    struct Restore {
        unsigned csr = _mm_getcsr();
        ~Restore() { _mm_setcsr(csr); }
    } restore;
    _mm_setcsr((restore.csr & ~0x8040u) | mode);
    rng.seed(169);
    const auto original = d1::game_function<decltype(render_bounds_visible)>(0x00832a00);
    for (unsigned i = 0; i < cases; ++i) {
        RenderPlanes view{};
        RenderBounds b{};
        if (i < 180) {
            cube(view);
            b = make_bounds(4, int(i));
            if (i >= 90) {  // Same contact tests limited by the sphere rather than the extents.
                b.sphere = _mm_or_ps(_mm_and_ps(b.sphere, _mm_castsi128_ps(_mm_setr_epi32(-1,-1,-1,0))), _mm_setr_ps(0,0,0,1));
                b.extents = _mm_set1_ps(2);
            }
        } else if (i == 180) {
            // P0182. At the smallest normal distance, a negative subnormal
            // offset moves the box one ULP outside unless flushed before addition.
            cube(view);
            view.planes[0] = _mm_setr_ps(0, 1, 0, -0x1p-149f);
            b = {_mm_setr_ps(0, -0x1p-126f, 0, 1), _mm_setr_ps(0, 0x1p-126f, 0, 0)};
        } else {
            const bool odd = i % 3 == 0;
            for (auto& p : view.planes) p = row(odd);
            b = {row(odd), row(odd)};
            if (i % 4 == 0) {
                const unsigned plane = rng() % 6;
                for (unsigned j = 0; j < 6; ++j)
                    if (plane != j) view.planes[j] = _mm_setr_ps(0, 0, 0, 1024);
            }
        }
        RenderPlanes initial = view;
        RenderBounds first = b;
        const bool expected = original(&view, &b);
        if (expected != render_bounds_visible(&view, &b) || expected != render_bounds_visible_enhanced(&view, &b) ||
            std::memcmp(&view, &initial, sizeof view) || std::memcmp(&b, &first, sizeof b)) return i + 1;
        *hits += expected;
    }
    return 0;
}

extern "C" unsigned bench_bounds(int mode, unsigned cases, unsigned repeats, uint64_t* samples) {
    rng.seed(169);
    RenderPlanes view{};
    cube(view);
    RenderBounds data[512];
    decltype(render_bounds_visible)* const fn[] = {d1::game_function<decltype(render_bounds_visible)>(0x00832a00), render_bounds_visible_enhanced};
    unsigned visible = 0;
    for (unsigned i = 0; i < cases; ++i) {
        for (auto& b : data) b = make_bounds(mode, 0);
        for (unsigned j = 0; j < 2; ++j) {
            const unsigned side = (i + j) & 1;
            const auto f = fn[side];
            for (const auto& b : data) visible += f(&view, &b);
            const auto start = std::chrono::steady_clock::now();
            for (unsigned r = 0; r < repeats; ++r)
                for (const auto& b : data) visible += f(&view, &b);
            samples[side * cases + i] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start).count();
        }
    }
    return visible;
}
