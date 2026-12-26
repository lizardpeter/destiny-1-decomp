// Compare the production loop against the faithful loop without needing the game image.
// Build with -std=c++20 -O3 -march=x86-64-v3 -ffp-contract=off -Iinclude.
#include "external_libraries/umbra/frustum_query.h"
#include <algorithm>
#include <ctime>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <vector>

// Only test_objects' box call goes through an image address. Bind it to its faithful definition.
namespace d1 {
using BoxTest = decltype(umbra::box_visible);
template <> inline BoxTest *game_function<BoxTest>(uint64_t va) {
    if (va != 0x01220cc0)
        std::abort();
    return umbra::box_visible;
}
} // namespace d1
#include "../../src/external_libraries/umbra/frustum_query.cpp"
#include "../../enhanced/external_libraries/umbra/frustum_query.cpp"
#ifdef COMPARE_BASELINE
namespace umbra {
void baseline(const ObjectTests &, ObjectList *);
}
#endif

using namespace umbra;
static std::mt19937 rng(149);
static float sample(bool special) {
    static constexpr float odd[] = {NAN, INFINITY, -INFINITY, -0.f, 1e-40f, -1e-40f, 3e38f};
    if (special && rng() % 23 == 0)
        return odd[rng() % 7];
    return float(int(rng() % 129) - 64) * 0.25f;
}

struct Scene {
    CullCamera camera{};
    std::vector<ObjectBox> boxes;
    std::vector<ObjectRange> ranges;
    std::vector<uint32_t> skip;
    ObjectTests t{};
    Scene(int n, int planes, bool ranged, bool odd, unsigned density) : boxes(n), ranges(n), skip((n + 31) / 32) {
        camera.plane_count = planes;
        for (int k = 0; k < 4; ++k) {
            camera.bounds_min[k] = -100;
            camera.bounds_max[k] = 100;
        }
        for (int p = 0; p < planes; ++p) {
            camera.order[p] = p;
            for (int k = 0; k < 3; ++k) {
                float v = sample(odd) / 16;
                camera.test_planes[p][k] = v;
                camera.farther[p][k] = v > 0 ? ~0u : 0;
            }
            camera.test_planes[p][3] = odd ? sample(true) : 25;
        }
        std::shuffle(camera.order, camera.order + planes, rng);
        for (int i = 0; i < n; ++i) {
            if (rng() % 100 >= density)
                skip[i / 32] |= 1u << (i % 32);
            for (int k = 0; k < 3; ++k) {
                boxes[i].min[k] = sample(odd);
                boxes[i].max[k] = boxes[i].min[k] + 1;
                ranges[i].min[k] = sample(odd);
                ranges[i].max[k] = ranges[i].min[k] + 2;
            }
            ranges[i].near_squared = odd ? sample(true) : 0;
            ranges[i].far_squared = odd ? sample(true) * 30 : 220;
        }
        t = {&camera,
             boxes.data(),
             ranged ? ranges.data() : nullptr,
             odd ? sample(true) : 1000,
             n,
             skip.data(),
             {0, 0, 0},
             1};
        if (odd) {
            for (auto &x : t.point)
                x = sample(true);
            t.scale = sample(true) / 16;
        }
    }
};

static void check(const ObjectTests &t, int cap, int initial) {
    std::vector<int32_t> a(t.count + 10, -1), b = a;
    ObjectList x{a.data(), cap, initial}, y{b.data(), cap, initial};
    test_objects(t, &x);
    test_objects_wide(t, &y);
    if (x.count != y.count || a != b) {
        std::fprintf(stderr, "Mismatch n=%d planes=%d capacity=%d counts=%d/%d\n", t.count, t.camera->plane_count, cap,
                     x.count, y.count);
        std::exit(1);
    }
}

int main() {
    {
        for (int i = 0; i < 40000; ++i) {
            int n = rng() % 401;
            const unsigned density = rng() % 101;
            Scene s(n, rng() % 23, i % 4 != 0, i % 3 == 0, density);
            const int initial = rng() % 4;
            check(s.t, rng() % (n + 5), initial);
        }
        Scene s(8, 0, true, false, 100);
        for (unsigned m = 0; m < 256; ++m) {
            s.skip[0] = m;
            for (int i = 0; i < 8; ++i) {
                s.ranges[i] = {{1, 2, 3}, 14, {1, 2, 3}, 15};
                if (i % 3 == 1)
                    s.ranges[i].far_squared = 14;
                if (i % 3 == 2)
                    s.ranges[i].near_squared = 15;
            }
            for (int cap = 0; cap <= 8; ++cap)
                check(s.t, cap, 0);
        }
        s.skip[0] = 0xf8;
        s.ranges[7].min[1] = std::numeric_limits<float>::signaling_NaN();
        const unsigned saved = _mm_getcsr();
        _mm_setcsr(saved & ~_MM_EXCEPT_INVALID);
        check(s.t, 8, 0);
        if (_mm_getcsr() & _MM_EXCEPT_INVALID) {
            std::fputs("skipped signaling NaN raised invalid\n", stderr);
            return 1;
        }
        // Zeroing only the skipped range would square a huge distance and
        // then multiply infinity by a scale that underflowed to zero.
        s.t.point[0] = 1.e30f;
        s.t.scale = 1.e-30f;
        for (int i = 0; i < 3; ++i)
            s.ranges[i] = {{1.e30f, 0, 0}, 0, {1.e30f, 0, 0}, 15};
        _mm_setcsr(saved & ~_MM_EXCEPT_MASK);
        check(s.t, 8, 0);
        if (_mm_getcsr() & (_MM_EXCEPT_OVERFLOW | _MM_EXCEPT_INVALID)) {
            std::fputs("skipped distance overflowed\n", stderr);
            return 1;
        }
        _mm_setcsr(saved);
        std::puts("40000 randomized queries and 2304 mask/capacity cases passed");
    }
    // One box touches the camera boundary. The other seven are strictly outside.
    // When the touching box is skipped, no active box needs a plane test.
    auto saved_rng = rng;
    for (int axis = 0; axis < 3; ++axis) {
        for (int side : {-1, 1}) {
            Scene s(8, 6, false, false, 100);
            for (auto &plane : s.camera.test_planes)
                plane[3] = 1000;
            for (auto &b : s.boxes)
                b.min[axis] = b.max[axis] = side * 101.f;
            for (int i = 0; i < 8; ++i) {
                auto &b = s.boxes[i];
                (side < 0 ? b.max : b.min)[axis] = side * 100.f;
                for (unsigned mask = 0; mask < 256; ++mask) {
                    s.skip[0] = mask;
                    check(s.t, 8, 0);
                }
                b.min[axis] = b.max[axis] = side * 101.f;
            }
        }
    }
    rng = saved_rng;
    std::puts("12288 camera boundary and skip cases passed");
#ifdef COMPARE_BASELINE
    // Alternate both loops to reduce bias from clock changes. Ratio is the
    // median of paired samples, not a ratio of the two printed medians.
    for (int layout : {0, 1, 2, 3}) {
        for (bool ranged : {false, true})
            for (unsigned density : {10u, 50u, 100u}) {
                Scene s(4096, 6, ranged, false, density);
                // Move whole clusters or alternate individual boxes beyond the camera's X bound.
                for (int i = 0; i < s.t.count; ++i) {
                    if (layout == 2 || (layout == 1 && (i / 32) % 2) || (layout == 3 && i % 2)) {
                        s.boxes[i].min[0] += 200;
                        s.boxes[i].max[0] += 200;
                    }
                }
                check(s.t, s.t.count, 0);
                std::vector<int32_t> out(s.t.count);
                ObjectList list{out.data(), s.t.count, 0};
                double times[3][51];
                for (int i = 0; i < 51; i++) {
                    for (int k = 0; k < 2; k++) {
                        int v = (i + k) % 2;
                        auto fn = v ? umbra::test_objects_wide : umbra::baseline;
                        const auto start = std::clock();
                        for (int j = 0; j < 80; j++) {
                            list.count = 0;
                            fn(s.t, &list);
                            asm volatile("" : : "r"(out.data()) : "memory");
                        }
                        times[v][i] = 1e6 * double(std::clock() - start) / CLOCKS_PER_SEC / 80;
                    }
                    times[2][i] = times[1][i] / times[0][i];
                }
                for (auto &a : times)
                    std::sort(a, a + 51);
                std::printf("layout=%d ranges=%d density=%u hits=%d baseline=%.2fus candidate=%.2fus time_ratio=%.3f\n", layout, ranged,
                            density, list.count, times[0][25], times[1][25], times[2][25]);
            }
    }
#endif
    return 0;
}
