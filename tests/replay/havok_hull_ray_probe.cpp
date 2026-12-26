// Replay through +38 and through the actual GSK wrapper, solver and support dispatch.
#include "external_libraries/havok/hull_ray.h"
#include <bit>
#include <ctime>
#include <cstdio>
#include <cstring>
#include <random>

void* d1::guest_thread_pointer() { return __builtin_thread_pointer(); }
using namespace d1::havok::collision;

namespace {
constexpr int kMax = 256;
struct Body { uint8_t unknown_00[16]; const __m128* basis; };
struct Collector {
    using Report = void(Collector*, const Body*, const RayHit*);
    Report** table;
    float limit;
    RayHit* hit;
    int calls;
};
void report(Collector* c, const Body*, const RayHit* hit) {
    ++c->calls;
    c->hit->normal = hit->normal;
    c->hit->fraction = hit->fraction;
    c->hit->keys[0] = hit->keys[0];
}
struct Calls {
    HullRayCast* ray;
    GskSupport* support;
    void (*collector)(const ConvexVertices*, const HullRay*, const Body*, Collector*);
};
struct Scratch {
    uint8_t unknown_00[16];
    int32_t capacity;
    uint8_t* next;
    uint8_t* end;
    uint8_t* boundary;
};
static_assert(offsetof(Scratch, next) == 0x18 && offsetof(Scratch, boundary) == 0x28);
static_assert(offsetof(Collector, limit) == 8 && offsetof(Body, basis) == 16);

using hull_ray::Monitor;
using hull_ray::Event;
struct Result {
    RayHit hit;
    Event events[3];
    int result, marks;
};
struct Scene {
    ConvexVertices hull{};
    HullRay ray{};
    __m128 planes[kMax]{};
    VertexGroup groups[kMax / 4]{};
    HullRayCast* table[7]{};
    Collector::Report* callback = report;
    __m128 basis[3]{_mm_setr_ps(0, 1, 0, 0), _mm_setr_ps(-1, 0, 0, 0), _mm_setr_ps(0, 0, 1, 0)};
    Body body{{}, basis};
    alignas(128) uint8_t memory[kMax * 16]{};
    Scratch scratch{{}, int(sizeof memory), memory, memory + sizeof memory, nullptr};
    Scratch* scratch_slot = &scratch;
    Monitor monitor{};
    Monitor* monitor_slot = &monitor;
    float limit = 1;

    Scene() {
        auto* vptr = table;
        std::memcpy(hull.unknown_00, &vptr, sizeof vptr);
        hull.groups = groups;
        hull.radius = 0.02f;
        const auto base = uintptr_t(d1::guest_thread_pointer());
        d1::image_global<int64_t>(0x01a1f290) = uintptr_t(&monitor_slot) - base;
        d1::image_global<int64_t>(0x01a1f268) = uintptr_t(&scratch_slot) - base;
    }

    void init(int n) {
        hull.planes = planes;
        hull.plane_count = n;
        hull.vertex_count = n;
        hull.count = (n + 3) / 4;
        ray = {_mm_setr_ps(-3, 0.3f, 0.2f, 0), _mm_setr_ps(3, 0.3f, 0.2f, 0)};
        limit = 1;
        for (int i = 0; i < n; ++i) {
            __m128 p = _mm_setr_ps(0, 0, 0, -1);
            p[(i / 2) % 3] = i & 1 ? 1 : -1;
            planes[i] = p;
        }
        for (int i = 0; i < hull.count; ++i) {
            groups[i] = {_mm_setr_ps(-1, 1, -1, 1), _mm_setr_ps(-1, -1, 1, 1), _mm_set1_ps(i & 1 ? 1 : -1)};
        }
    }

    void choose(const Calls& c) {
        table[6] = c.ray;
        d1::image_global<GskSupport*>(0x019f5d90) = c.support;
    }

    void run(const Calls& c, Result& out, bool parent, int level, int room) {
        choose(c);
        std::memset(&out, 0x5a, sizeof out);
        out.hit.fraction = limit;
        out.hit.level = level;
        monitor.next = out.events;
        monitor.limit = out.events + room;
        if (parent) {
            Collector sink{&callback, limit, &out.hit, 0};
            c.collector(&hull, &ray, &body, &sink);
            out.result = sink.calls;
        } else {
            out.result = c.ray(&hull, &ray, &out.hit);
        }
        out.marks = int(monitor.next - out.events);
        for (int i = 0; i < out.marks; ++i) out.events[i].cycles = 0;
    }
};

Calls replacement(const Calls& c, bool fast) {
    return {fast ? cast_hull_ray_paired : cast_hull_ray, fast ? gsk_ray_support_paired : gsk_ray_support,
            c.collector};
}

__m128 random_vec(std::mt19937& rng, bool raw) {
    __m128 v;
    for (int i = 0; i < 4; ++i)
        v[i] = raw ? std::bit_cast<float>(uint32_t(rng())) : float(int(rng() % 65) - 32) * 0.125f;
    return v;
}
struct SupportData {
    __m128 points[kMax], dir, results[3];
    void run(GskSupport* support, int n, int mode) {
        GskPoints shape{points, n};
        support(nullptr, &shape, &dir, nullptr, nullptr, mode == 1 ? points : results,
                mode == 2 ? &dir : results + 1, mode == 3 ? points + 1 : results + 2);
    }
};
}  // namespace

extern "C" int check_hull_ray(const Calls* old, int cases) {
    Scene s;
    std::mt19937 rng(208);
    int hits = 0, gsk_hits = 0;
    unsigned registered = 0;
    for (auto* f = d1::reconstructed_functions(); f; f = f->next) {
        const auto c = replacement(*old, f->enhanced);
        if (f->va == 0xc69610 && f->fn == reinterpret_cast<const void*>(c.ray)) registered |= 1u << f->enhanced;
        if (f->va == 0x11e1a40 && f->fn == reinterpret_cast<const void*>(c.support)) registered |= 4u << f->enhanced;
    }
    if (registered != 15) return 5;
    for (int i = 0; i < cases; ++i) {
        const int n = i % 89 == 0 ? kMax : 4 + (rng() % 65);
        s.init(n);
        const bool raw = i % 7 == 0;
        switch (i % 8) {
        case 0:
            s.ray.from = random_vec(rng, raw);
            s.ray.to = random_vec(rng, raw);
            break;
        case 1:
            s.ray.from[1] = s.ray.to[1] = 1;
            break;
        case 2:
            s.ray.from = _mm_set1_ps(-3);
            s.ray.to = _mm_set1_ps(0);
            break;
        case 3:
            s.ray.to = s.ray.from;
            break;
        case 4:
            for (int j = 0; j < n; ++j) s.planes[j] = random_vec(rng, raw);
            break;
        case 5:
            s.limit = random_vec(rng, raw)[0];
            break;
        case 6:
            s.hull.plane_count = 0;
            if (i & 8) s.ray.from[2] = s.ray.to[2] = 3;
            if (i & 16) {
                for (int g = 0; g < s.hull.count; ++g)
                    s.groups[g] = {random_vec(rng, false), random_vec(rng, false), random_vec(rng, false)};
                s.hull.radius = float(i % 19) * 0.002f;
            } else {
                s.hull.radius = 0.02f;
            }
            break;
        default:
            for (int j = 0; j < n; ++j) {
                s.planes[j] = random_vec(rng, raw);
                s.planes[j][3] = -4;
            }
            s.ray.to = _mm_setzero_ps();
            break;
        }
        if (i % 29 == 0) {
            // Short nonzero plane lists expect a readable prefix in the PS4 tail-first scan.
            s.hull.plane_count = 1 + i % 3;
            s.hull.planes = s.planes + 4 - s.hull.plane_count;
        } else if (i % 19 == 0) {
            // Identical distances but different plane bits expose tie-breaking mistakes.
            for (int j = 0; j < n; ++j)
                s.planes[j] = _mm_mul_ps(_mm_setr_ps(-1, 0, 0, -1), _mm_set1_ps(float(1 << (j % 8))));
        }
        for (bool parent : {false, true}) {
            Result expected, actual;
            s.run(*old, expected, parent, i % 8, i % 3);
            if (expected.result) {
                ++hits;
                if (!s.hull.plane_count) ++gsk_hits;
            }
            for (bool fast : {false, true}) {
                s.run(replacement(*old, fast), actual, parent, i % 8, i % 3);
                if (std::memcmp(&expected, &actual, sizeof expected) || s.scratch.next != s.memory) {
                    std::fprintf(stderr, "ray %d planes=%d parent=%d fast=%d hit %d/%d fraction %a/%a\n",
                                 i, s.hull.plane_count, parent, fast, expected.result, actual.result,
                                 expected.hit.fraction, actual.hit.fraction);
                    return 1;
                }
            }
        }

        const int count = i % 23 == 0 ? kMax : 1 + (rng() % 73);
        SupportData input{}, expected{}, actual{};
        input.dir = random_vec(rng, raw);
        for (int j = 0; j < (count + 3) / 4 * 4; ++j) input.points[j] = random_vec(rng, raw);
        if (i % 17 == 0) input.dir = _mm_setzero_ps();
        expected = input;
        const int mode = (i % 11) % 4;
        expected.run(old->support, count, mode);
        for (bool fast : {false, true}) {
            actual = input;
            actual.run(replacement(*old, fast).support, count, mode);
            if (std::memcmp(&expected, &actual, sizeof expected)) {
                std::fprintf(stderr, "support case %d n=%d fast=%d\n", i, count, fast);
                return 2;
            }
        }
    }
    return hits && gsk_hits ? 0 : 4;
}

static int64_t thread_ns() {
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return int64_t(t.tv_sec) * 1000000000LL + t.tv_nsec;
}

extern "C" double time_hull_ray(const Calls* old, int mode, int n, bool fast, int repeats, uint64_t* sum) {
    auto calls = fast ? replacement(*old, true) : *old;
    Scene s;
    s.init(n);
    s.choose(calls);
    if (mode == 2) s.hull.plane_count = 0;
    if (mode == 4) s.ray.from[0] = s.ray.to[0] = 2;
    Event event{};
    s.monitor.next = s.monitor.limit = &event;
    RayHit hit{};
    Collector sink{&s.callback, 1, &hit, 0};
    __m128 points[kMax], result[3];
    using Expand = D1_GAME_ABI void(const VertexGroup*, int32_t, __m128*);
    d1::game_function<Expand>(0x00fdaf70)(s.groups, n, points);
    GskPoints shape{points, n};
    uint64_t total = 0;
    const auto start = thread_ns();
    for (int i = 0; i < repeats; ++i) {
        if (mode == 3) {
            calls.support(nullptr, &shape, &s.ray.from, nullptr, nullptr, result, result + 1, result + 2);
            total += std::bit_cast<uint32_t>(result[0][3]);
        } else if (mode == 0 || mode == 4) {
            hit.fraction = 1;
            total += calls.ray(&s.hull, &s.ray, &hit) + std::bit_cast<uint32_t>(hit.fraction);
        } else {
            calls.collector(&s.hull, &s.ray, &s.body, &sink);
            total += std::bit_cast<uint32_t>(hit.fraction);
        }
    }
    const auto elapsed = thread_ns() - start;
    *sum = total + sink.calls;
    return double(elapsed) / repeats;
}
