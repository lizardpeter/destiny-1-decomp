#include "omaha/objects/prism_volume.h"
#include <bit>
#include <cstdio>
#include <ctime>
#include <random>
#include <algorithm>

namespace {
using namespace d1::omaha::prism;
template<class F> F* entry(unsigned address, int mode) {
    if (!mode) return d1::game_function<F>(address);
    for (auto* e = d1::reconstructed_functions(); e; e = e->next)
        if (e->va == address && e->enhanced == (mode == 2))
            return reinterpret_cast<F*>(const_cast<void*>(e->fn));
    std::abort();
}
struct Scene {
    V vertices[256];
    Volume v;
    Triangle triangles[128];
    void bind(int count) {
        v.vertices = {128, reinterpret_cast<intptr_t>(vertices + 128) -
            reinterpret_cast<intptr_t>(&v.vertices.displacement) - 16};
        v.triangles = {count, reinterpret_cast<intptr_t>(triangles) -
            reinterpret_cast<intptr_t>(&v.triangles.displacement) - 16};
    }
};
struct Result { V mask, limit, point; };
Result nearest(const Volume* v, V point, V limit, V initial, int m, int alias) {
    Result out{point, limit, initial};
    const V* p = alias == 1 ? &out.point : alias == 2 ? &out.limit : &point;
    out.mask = entry<Closest>(0x2361f0, m)(v, p, &out.limit, &out.point);
    return out;
}
bool same(V a, V b) { return !std::memcmp(&a, &b, 16); }
void print(V v) { std::fprintf(stderr, "%a %a %a %a\n", v[0], v[1], v[2], v[3]); }

void regular(Scene& s, int n) {
    s.bind(n);
    s.v.lower = _mm_setr_ps(-2, -2, -1, 1);
    s.v.upper = _mm_setr_ps(150, 2, 2, 1);
    s.v.height = 1;
    for (int i = 0; i < n; ++i) {
        const int a = 3 * i;
        s.triangles[i] = {{int8_t(a), int8_t(a+1), int8_t(a+2)}};
        s.vertices[128 + a] = _mm_setr_ps(i*3, 0, 0, 1);
        s.vertices[129 + a] = _mm_setr_ps(i*3+1, 0, 0, 1);
        s.vertices[130 + a] = _mm_setr_ps(i*3, 1, 0, 1);
    }
}
}  // namespace

extern "C" int verify_prism(unsigned cases) {
    std::mt19937 rng(0x235bc0);
    Scene s{};
    // B0361. Above the centre of a side the query chooses the top edge.
    regular(s, 1);
    for (int m : {0, 1, 2}) {
        const auto r = nearest(&s.v, _mm_setr_ps(.5f, -.2f, .875f, 1),
                               _mm_set1_ps(10), _mm_setzero_ps(), m, 0);
        if (!same(r.point, _mm_setr_ps(.5f, 0, 1, 1))) return -4;
    }
    for (unsigned i = 0; i < cases; ++i) {
        bool raw = i % 13 == 0;
        auto value = [&] {
            constexpr unsigned bits[] = {0, 0x80000000, 1, 0x807fffff, 0x7f800000, 0xff800000, 0x7fc00010, 0xff800008};
            if (raw) return std::bit_cast<float>(rng() % 2 ? bits[rng() % 8] : unsigned(rng()));
            return (int(rng() % 257) - 128) * .03125f;
        };
        auto vector = [&] {
            const float x = value(), y = value(), z = value(), w = value();
            return _mm_setr_ps(x, y, z, i % 3 ? 1.f : w);
        };
        const int n = 1 + int(rng() % 16);
        V p = vector(), limit = (i % 4) ? _mm_set1_ps(i % 5 ? 5.f : .25f) : vector(), start = vector();
        s.bind(n);
        s.v.lower = _mm_set1_ps(-5);
        s.v.upper = _mm_set1_ps(5);
        s.v.height = value();
        for (int j = 0; j < n; ++j) {
            for (auto& index : s.triangles[j].index) {
                index = int8_t(rng());
                s.vertices[128 + index] = vector();
            }
        }
        if (i % 6 == 1) {
            regular(s, n);
            const float levels[] = {-.01f, -.011f, 0, .5f, 1, 1.01f, 1.011f};
            p = _mm_setr_ps(3 * (rng() % n) + .25f, .25f, levels[(i / 6) % 7], 1);
        }
        if (i % 17 == 4) s.triangles[0] = {{-128, -128, -128}};
        if (i % 19 == 5) s.v.triangles.count = -1;
        if (i % 19 == 6) s.v.triangles.count = 0;
        if (i % 19 == 7) s.v.vertices.count = 0;
        if (i % 19 == 8) s.v.lower = s.v.upper = vector();
        const auto hit = entry<Contains>(0x235bc0, 0)(&s.v, &p);
        const int alias = i % 9;
        const auto reference = nearest(&s.v, p, limit, start, 0, alias);
        for (int mode : {1, 2}) {
            const auto actual = entry<Contains>(0x235bc0, mode)(&s.v, &p);
            if (!same(hit, actual)) {
                std::fprintf(stderr, "contains mode=%d n=%d\n", mode, n);
                print(hit); print(actual); return i+1;
            }
            const auto got = nearest(&s.v, p, limit, start, mode, alias);
            if (std::memcmp(&got, &reference, sizeof got)) {
                std::fprintf(stderr, "nearest mode=%d n=%d alias=%d\n", mode, n, alias);
                print(p); print(reference.limit); print(got.limit); print(reference.point); print(got.point);
                return i+1;
            }
        }
        V corners[] = {vector(), vector(), vector()}, a = start, b = start;
        const auto da = entry<Surface>(0x90b20, 0)(&p, corners, &a);
        const auto db = entry<Surface>(0x90b20, 1)(&p, corners, &b);
        if (!same(a, b) || !same(da, db)) return -(1 + int(i));
        V box[] = {p, start};
        if (entry<Box>(0x236120, 0)(&s.v, box) != entry<Box>(0x236120, 1)(&s.v, box)) return -2;
        if (!same(entry<Contains>(0x236770, 0)(&s.v, &p), entry<Contains>(0x236770, 1)(&s.v, &p))) return -3;
    }
    return 0;
}

extern "C" const void* prism_target(unsigned va) {
    return reinterpret_cast<const void*>(entry<Contains>(va, 2));
}

extern "C" int prism_caller(int count, int kind, int repeats, unsigned seed, double* result, V* output) {
    Scene scene{};
    regular(scene, count);
    auto* fn = entry<Contains>(kind < 3 ? 0x235bc0 : 0x236770, 0);
    std::mt19937 rng(seed);
    V points[128];
    for (auto& p : points) {
        const int index = kind == 0 ? 0 : kind == 1 ? count - 1 : int(rng() % count);
        const float y = kind == 2 ? 1.5f : kind == 3 ? -.2f : kind == 4 ? 3.5f : .25f;
        const float z = kind == 3 ? .875f : .5f;
        p = _mm_setr_ps(3 * index + .125f + (rng() % 256) / 1024.f, y, z, 1);
    }
    for (int i = 0; i < 128; ++i) output[i] = fn(&scene.v, points + i);
    if (kind < 3) {
        for (int i = 0; i < 128; ++i)
            if (_mm_movemask_ps(output[i]) != (kind == 2 ? 0 : 15)) return 1;
    }
    timespec start, end;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &start);
    for (int j = 0; j < repeats; ++j)
        for (int i = 0; i < 128; ++i) output[i] = fn(&scene.v, points + i);
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &end);
    if (repeats) *result = ((end.tv_sec - start.tv_sec) * 1e9 + (end.tv_nsec - start.tv_nsec)) / (128 * repeats);
    return 0;
}
