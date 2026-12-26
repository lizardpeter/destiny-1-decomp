// Differential checks and timing for the renderer's eight-plane and interval queries.
#include "engine/gfx/packed_bounds.h"
#include <bit>
#include <chrono>
#include <cstring>
#include <random>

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

namespace {
void pack_clipped(ClippedRenderPlanes& view, __m128* planes, const float* dots) {
    pack(view.planes, planes);
    __m128 a = planes[8], b = planes[9], c = planes[10], d = planes[11];
    _MM_TRANSPOSE4_PS(a, b, c, d);
    view.remaining = {a, b, c, d};
    // 008926b0 stores the first clip plane three times, followed by the
    // other five. The masks come from abs(normal dot direction) < 1e-7.
    const __m128 groups[] = {_mm_setr_ps(dots[0], dots[0], dots[0], dots[1]), _mm_loadu_ps(dots + 2)};
    for (int i = 0; i < 2; ++i) {
        view.inverse[i] = _mm_div_ps(_mm_set1_ps(1), groups[i]);
        const auto magnitude = _mm_max_ps(_mm_sub_ps(_mm_setzero_ps(), groups[i]), groups[i]);
        view.parallel[i] = _mm_cmplt_ps(magnitude, _mm_set1_ps(1e-7f));
    }
}

void clipped_case(unsigned i, ClippedRenderPlanes& view, RenderBounds& b) {
    __m128 planes[12];
    for (auto& p : planes) p = _mm_setr_ps(0, 0, 0, 10);
    float dots[6]{};
    const unsigned lane = i % 6;
    const float delta = float(int(i / 6) % 3 - 1) * 0x1p-20f;
    b = {_mm_setr_ps(0, 0, 0, 1), _mm_set1_ps(2)};
    if (i < 36) {
        // Both caps, touching and one ULP either side in all six lanes.
        planes[lane] = _mm_setr_ps(-1, 0, 0, 10);
        b = {_mm_setr_ps(11 + delta, 0, 0, i < 18 ? 2 : 1), _mm_set1_ps(i < 18 ? 1 : 2)};
    } else if (i < 72) {
        // A parallel plane or the upper limit at zero rejects contact.
        planes[6 + lane] = _mm_setr_ps(-1, 0, 0, 10);
        b.sphere = _mm_setr_ps(11 + delta, 0, 0, 1);
        dots[lane] = i < 54 ? 0 : 1;
    } else if (i < 90) {
        // Compare a lower limit of 1 with an upper limit near 1.
        const unsigned other = (lane + 1) % 6;
        planes[6 + lane] = _mm_setr_ps(0, 0, 0, -2);
        planes[6 + other] = _mm_setr_ps(0, 0, 0, delta);
        dots[lane] = -1;
        dots[other] = 1;
    } else if (i < 102) {
        // Ordering the offset after the products changes the sign.
        planes[i - 90] = _mm_setr_ps(1, 1, 1, 5);
        b = {_mm_setr_ps(1e20f, -1e20f, -4, 1), _mm_setzero_ps()};
    } else {
        const bool odd = i % 3 == 0;
        b = {row(odd), row(odd)};
        // Guarantee many complete interval tests, even on arbitrary float bits.
        if (i % 4 == 0) {
            for (int j = 0; j < 6; ++j) planes[j] = row(odd);
        } else {
            b.sphere[3] = 2;
            b.extents = _mm_set1_ps(1);
        }
        for (int j = 0; j < 6; ++j) {
            planes[6 + j] = row(odd);
            dots[j] = rng() % 4 ? value(odd) : 0.f;
        }
    }
    pack_clipped(view, planes, dots);
    if (i >= 102 && i % 5 == 1) {
        for (auto& v : view.inverse) v = row(true);
        for (auto& v : view.parallel) v = row(true);
    }
}

void clip_cube(ClippedRenderPlanes& view) {
    __m128 planes[12];
    for (int i = 0; i < 12; ++i) {
        float plane[4]{0, 0, 0, i < 6 ? 32.f : 10.f};
        plane[(i % 6) / 2] = i & 1 ? -1.f : 1.f;
        planes[i] = _mm_loadu_ps(plane);
    }
    const float dots[] = {1, -1, 0, 0, 0, 0};
    pack_clipped(view, planes, dots);
}

RenderBounds make_clipped(int mode) {
    float v[4] = {value(false) * .5f, value(false) * .5f, value(false) * .5f, 2};
    if (mode == 4) mode = rng() % 6;
    if (mode == 1) v[0] = 50;  // outside the first six planes
    if (mode == 2) v[1] = 20;  // parallel
    if (mode == 3) v[0] = -20; // upper limit behind the origin
    return {_mm_loadu_ps(v), _mm_setr_ps(1, 1, 1, 0)};
}
}  // namespace

extern "C" unsigned verify_clipped(unsigned cases, unsigned* hits, unsigned mode) {
    struct Restore {
        unsigned csr = _mm_getcsr();
        ~Restore() { _mm_setcsr(csr); }
    } restore;
    _mm_setcsr((restore.csr & ~0x8040u) | mode);
    rng.seed(186);
    const auto original = d1::game_function<decltype(clipped_bounds_visible)>(0x00832c10);
    for (unsigned i = 0; i < cases; ++i) {
        ClippedRenderPlanes view;
        RenderBounds b;
        clipped_case(i, view, b);
        const auto initial = view;
        const auto first = b;
        const bool expected = original(&view, &b);
        if (expected != clipped_bounds_visible(&view, &b) || expected != clipped_bounds_visible_enhanced(&view, &b) ||
            std::memcmp(&view, &initial, sizeof view) || std::memcmp(&b, &first, sizeof b)) return i + 1;
        *hits += expected;
    }
    return 0;
}

template<int Stride, class View, class Function>
unsigned time_bounds(const View& view, const Function (&fn)[3], RenderBounds (*make)(int), int mode,
                     unsigned cases, unsigned repeats, uint64_t* samples) {
    struct Record { RenderBounds bounds; uint8_t padding[Stride - sizeof(RenderBounds)]; };
    static_assert(sizeof(Record) == Stride);
    alignas(64) Record data[512];
    unsigned visible = 0;
    for (unsigned i = 0; i < cases; ++i) {
        for (auto& b : data) b.bounds = make(mode);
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

extern "C" unsigned bench_bounds(int mode, unsigned cases, unsigned repeats, uint64_t* samples) {
    rng.seed(179);
    PackedRenderPlanes view{};
    cube(view);
    decltype(packed_bounds_visible)* const fn[] = {d1::game_function<decltype(packed_bounds_visible)>(0x00832ab0),
        packed_bounds_visible, packed_bounds_visible_enhanced};
    return time_bounds<64>(view, fn, make_bounds, mode, cases, repeats, samples); // 0083d927
}

extern "C" unsigned bench_clipped(int mode, unsigned cases, unsigned repeats, uint64_t* samples) {
    rng.seed(186);
    ClippedRenderPlanes view{};
    clip_cube(view);
    decltype(clipped_bounds_visible)* const fn[] = {d1::game_function<decltype(clipped_bounds_visible)>(0x00832c10),
        clipped_bounds_visible, clipped_bounds_visible_enhanced};
    return time_bounds<96>(view, fn, make_clipped, mode, cases, repeats, samples); // 008b421a
}
