// Differential checks and timing for the renderer's eight-plane query.
#include "engine/gfx/packed_bounds.h"
#include <bit>
#include <chrono>
#include <cstring>
#include <random>

namespace d1::engine::gfx {
extern decltype(packed_bounds_visible) packed_bounds_visible_enhanced;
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

void pack(PackedRenderPlanes& view, __m128* planes) {
    for (auto& group : view.groups) {
        __m128 a = planes[0], b = planes[1], c = planes[2], d = planes[3];
        _MM_TRANSPOSE4_PS(a, b, c, d);
        group = {a, b, c, d};
        planes += 4;
    }
}

void cube(PackedRenderPlanes& view) {
    __m128 planes[8];
    for (int i = 0; i < 8; ++i) {
        float plane[4]{0, 0, 0, 10};
        if (i < 5) plane[i / 2] = i & 1 ? -1.f : 1.f;
        if (i == 7) plane[2] = -1.f;
        planes[i] = _mm_loadu_ps(plane);
    }
    pack(view, planes);
}
RenderBounds make_bounds(int mode) {
    float v[4] = {value(false) * .5f, value(false) * .5f, value(false) * .5f, 2};
    if (mode == 1) v[0] = -20;
    if (mode == 2) v[2] = 20;
    if (mode == 3) {
        int side = int(rng() % 12);
        if (side < 6) v[side / 2] = side & 1 ? 20 : -20;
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
    rng.seed(179);
    const auto original = d1::game_function<decltype(packed_bounds_visible)>(0x00832ab0);
    for (unsigned i = 0; i < cases; ++i) {
        PackedRenderPlanes view{};
        RenderBounds b{};
        __m128 planes[8];
        if (i < 48) {
            for (auto& p : planes) p = _mm_setr_ps(0, 0, 0, 10);
            planes[i % 8] = _mm_setr_ps(-1, 0, 0, 10);
            const float x = 11.f + float(int(i / 8) % 3 - 1) * 0x1p-20f;
            b = {_mm_setr_ps(x, 0, 0, i < 24 ? 2 : 1), _mm_set1_ps(i < 24 ? 1 : 2)};
        } else if (i == 48) {
            // Adding the offset last changes the sign after cancellation.
            for (auto& p : planes) p = _mm_setr_ps(0, 0, 0, 10);
            planes[7] = _mm_setr_ps(1, 1, 1, 5);
            b = {_mm_setr_ps(1e20f, -1e20f, -4, 1), _mm_setzero_ps()};
        } else {
            const bool odd = i % 3 == 0;
            for (auto& p : planes) p = row(odd);
            b = {row(odd), row(odd)};
            if (i % 4 == 0) {
                const unsigned plane = rng() % 8;
                for (unsigned j = 0; j < 8; ++j)
                    if (plane != j) planes[j] = _mm_setr_ps(0, 0, 0, 1024);
            }
        }
        pack(view, planes);
        PackedRenderPlanes initial = view;
        RenderBounds first = b;
        const bool expected = original(&view, &b);
        if (expected != packed_bounds_visible(&view, &b) || expected != packed_bounds_visible_enhanced(&view, &b) ||
            std::memcmp(&view, &initial, sizeof view) || std::memcmp(&b, &first, sizeof b)) return i + 1;
        *hits += expected;
    }
    return 0;
}

extern "C" unsigned bench_bounds(int mode, unsigned cases, unsigned repeats, uint64_t* samples) {
    rng.seed(179);
    PackedRenderPlanes view{};
    cube(view);
    struct alignas(64) Record { RenderBounds bounds; };
    Record data[512];  // 0083d927 iterates with a 64-byte stride.
    decltype(packed_bounds_visible)* const fn[] = {d1::game_function<decltype(packed_bounds_visible)>(0x00832ab0),
        packed_bounds_visible, packed_bounds_visible_enhanced};
    unsigned visible = 0;
    for (unsigned i = 0; i < cases; ++i) {
        for (auto& b : data) b.bounds = make_bounds(mode);
        for (unsigned j = 0; j < 3; ++j) {
            const unsigned side = (i + j) % 3;
            const auto f = fn[side];
            for (const auto& b : data) visible += f(&view, &b.bounds);
            const auto start = std::chrono::steady_clock::now();
            for (unsigned r = 0; r < repeats; ++r)
                for (const auto& b : data) visible += f(&view, &b.bounds);
            samples[side * cases + i] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start).count();
        }
    }
    return visible;
}
