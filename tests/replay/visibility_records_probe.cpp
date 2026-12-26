// Differential replay for 0083d2c0. Keep the real item lists, mask updates,
// bounds test and camera lookup in the loop, including rejected insertions.
#include "engine/gfx/visibility_records.h"
#include "external_libraries/umbra/occlusion.h"
#include <algorithm>
#include <bit>
#include <ctime>
#include <cstdio>
#include <random>
#include <vector>

namespace {
using namespace d1::engine::gfx;
using namespace d1::engine::gfx::visibility;

template<class F> F* implementation(uint64_t va, bool enhanced) {
    for (auto* e = d1::reconstructed_functions(); e; e = e->next)
        if (e->va == va && e->enhanced == enhanced)
            return reinterpret_cast<F*>(const_cast<void*>(e->fn));
    return nullptr;
}

struct Event { uint32_t kind, xyz[6]; };
struct Trace {
    Event events[128];
    unsigned used;
};
Trace trace;
alignas(16) uint8_t occlusion[0x600];

D1_GAME_ABI uint32_t record_box(const void* query, const float* low, const float* high, uint32_t flags) {
    auto& e = trace.events[trace.used++];
    e.kind = query == occlusion && !flags ? 1 : 99;
    std::memcpy(e.xyz, low, 12);
    std::memcpy(e.xyz + 3, high, 12);
    return (e.xyz[0] >> 31) ? 0 : 3;
}
D1_GAME_ABI uint32_t record_channel(uint32_t index) {
    trace.events[trace.used++].kind = index == 2 ? 2 : index == 18 ? 18 : 99;
    return 0;
}

D1_GAME_ABI bool live_entry(const uint8_t*) { return true; }
D1_GAME_ABI void extra_counts(const SceneRecords* scene, const RenderPlanes* planes, uint32_t mode,
                              uint32_t* a, uint32_t* b) {
    auto& e = trace.events[trace.used++];
    e.kind = 3;
    e.xyz[0] = mode;
    e.xyz[1] = scene->spans[2].count;
    std::memcpy(e.xyz + 2, planes->planes, 16);
    *a = 17;
    *b = 23;
}

template<class T> void put(uint8_t* dst, T value) { std::memcpy(dst, &value, sizeof value); }

struct alignas(16) Output {
    List lists[2];
    uint8_t body[0x140 - 2 * sizeof(List)];
    uint8_t groups[4096];
    uint8_t guard[16];
    uint8_t* bytes() { return reinterpret_cast<uint8_t*>(this); }
};
static_assert(offsetof(Output, groups) == 0x140);
struct Scene {
    alignas(16) uint8_t view[0x460]{}, camera[0x500]{}, other[0x500]{};
    uint8_t objects[128][32]{};
    std::vector<Record> data;
    struct alignas(16) Slot { uint8_t bytes[16]; };
    std::vector<Slot> items;
    Records records{};
    PackedRenderPlanes planes{};
    Output out{};
    uint32_t layers, channels;
    __m128 direction;
    explicit Scene(int n) : data(n), items(n*3+2) {
        put(view + 0x458, camera);
        d1::image_global<const uint8_t*>(0x026e6028) = reinterpret_cast<const uint8_t*>(objects);
        d1::image_global<uint32_t>(0x026e6030) = sizeof objects[0];
        records = {0, data.data(), unsigned(n), ~0u};
        out.lists[1] = {n, 0, reinterpret_cast<uint8_t*>(items.data()+1), 0};
    }
    void fill(std::mt19937& rng, unsigned trial, int layout = -1) {
        const bool raw = layout < 0 && trial % 5 == 0;
        auto sample = [&]() {
            return raw ? std::bit_cast<float>(uint32_t(rng())) : float(int(rng() % 1025)-512)/32;
        };
        auto vec = [&]() {
            const float a = sample(), b = sample(), c = sample(), d = sample();
            return _mm_setr_ps(a,b,c,d);
        };
        for (auto& p : planes.groups) {
            p = {_mm_setr_ps(1,-1,0,0), _mm_setr_ps(0,0,1,-1), _mm_setzero_ps(), _mm_set1_ps(9)};
            if (raw) p = {vec(),vec(),vec(),vec()};
        }
        direction = vec();
        if (layout >= 0) direction = _mm_setr_ps(0.2f,0.1f,-0.3f,0);
        const auto w = _mm_setr_epi32(0,0,0,-1);
        d1::image_global<__m128>(0x01ac62b0) = raw ? vec() : _mm_castsi128_ps(w);
        channels = layout < 0 ? (trial % 3 ? uint32_t(rng()) : 0) : (layout == 3 ? 1 : 0);
        layers = layout < 0 ? (trial % 17 ? uint32_t(rng()) : 0xfff80000) : 1;
        put(camera + 0x4e8, trial & 1 ? other : nullptr);
        put(camera + 0xd0, vec());
        put(other + 0xd0, vec());
        put(view + 0x444, 1u << 8);
        put(view + 0x448, 12.f);
        for (auto& obj : objects) {
            for (auto& x : obj) x = rng();
            obj[4] = rng() % 4 ? 2 : 8;
        }
        records.count = layout < 0 ? rng() % (data.size()+1) : data.size();
        for (auto& r : data) {
            r.bounds = {vec(), vec()};
            if (!raw) {
                r.bounds.sphere[3] = 2.f;
                r.bounds.extents = _mm_set1_ps(1.f);
            }
            if (layout == 0) r.bounds.sphere = _mm_setr_ps(1,2,3,2);
            if (layout == 1) r.bounds.sphere[0] = 50;
            r.id = layout < 0 && rng()%8 == 0 ? UINT32_MAX : (rng() & ~0x1fffU) | (rng() % 128);
            r.layers = layout < 0 ? rng() : layout == 4 ? (rng()%8 == 0) : 1;
            r.group = rng()%4096;
            r.bits = rng();
            r.channels = layout == 3 ? (rng()%8 == 0) : rng();
            r.displacement = sample();
        }
    }
    uint32_t run(Filter* fn, unsigned mode) {
        return fn(0x100 | (mode>>3), 0x200 | ((mode>>2)&1), 0x400 | ((mode>>1)&1),
                  &records, &direction, channels, &layers, &planes, mode&1 ? occlusion : nullptr, view, out.bytes());
    }
};
}  // namespace

extern "C" const void* filter_target(unsigned va) {
    if (va == 0x00832ab0) return reinterpret_cast<const void*>(implementation<decltype(packed_bounds_visible)>(va, true));
    if (va == 0x0083d2c0) return reinterpret_cast<const void*>(implementation<Filter>(va, true));
    if (va == 0x0083be90) return reinterpret_cast<const void*>(&extra_counts);
    if (va == 0x008387f0) return reinterpret_cast<const void*>(&live_entry);
    if (va == 0x00f52740) return reinterpret_cast<const void*>(&record_box);
    if (va == 0x007c9830) return reinterpret_cast<const void*>(&record_channel);
    if (va == 0x00837380) return reinterpret_cast<const void*>(implementation<Append>(va, true));
    return nullptr;
}

extern "C" int verify_filters(unsigned cases, unsigned phase) {
    // Keep the image entry an indirect call under GCC optimization.
    Filter* volatile original = d1::game_function<Filter>(0x0083d2c0);
    auto* faithful = implementation<Filter>(0x0083d2c0, false);
    auto* enhanced = implementation<Filter>(0x0083d2c0, true);
    if (!faithful || !enhanced) return -1;
    Scene s(48);
    std::mt19937 rng(188 + phase);
    unsigned hits = 0, boxes = 0, notices = 0;
    auto expected_items = s.items;
    for (unsigned i = 0; i < cases; ++i) {
        unsigned mode = (i % 29 == 28) ? 16 : i % 16;
        s.fill(rng, i);
        std::memset(s.out.body, 0xff, sizeof s.out.body);
        std::memset(s.out.groups, 0, sizeof s.out.groups);
        s.out.lists[1].capacity = rng() % 49;
        s.out.lists[1].count = s.out.lists[1].capacity ? rng()%2 : 0;
        // Force exact batch, tail, invalid-handle and short-list boundaries
        // with arbitrary float bits. Otherwise the masks rarely admit all
        // eight records of a nonfinite scene in the same trial.
        if (i % 8 == 0) {
            mode = (i / 8) & 7;
            s.channels = 0;
            s.layers = 1;
            s.records.count = 7 + (i / 8) % 11;
            s.out.lists[1].capacity = 7 + (i / 88) % 12;
            for (unsigned j = 0; j < s.records.count; ++j) {
                auto& r = s.data[j];
                r.layers = 1;
                r.id = j;
                if ((i / 8) % 9 == j && (i / 72) % 4 == 1) r.id = UINT32_MAX;
                if (j == 3 && (i / 72) % 4 == 2) r.layers = 0;
            }
        }
        const auto before = s.out;
        auto run = [&](Filter* fn) {
            trace = {};
            s.out = before;
            std::memset(s.items.data(), 0x55, s.items.size()*16);
            return s.run(fn, mode);
        };
        const auto n = run(original);
        const auto expected = s.out;
        const auto calls = trace;
        expected_items = s.items;
        hits += n;
        for (unsigned k = 0; k < calls.used; ++k) {
            if (calls.events[k].kind == 1) ++boxes;
            else if (calls.events[k].kind == 2) ++notices;
            else return -2;
        }
        for (auto* fn : {faithful, enhanced}) {
            auto got = run(fn);
            if (got != n || std::memcmp(&s.out, &expected, sizeof expected) ||
                std::memcmp(s.items.data(), expected_items.data(), s.items.size()*16) ||
                std::memcmp(&trace, &calls, sizeof trace)) {
                std::fprintf(stderr,"case %u mode %u %s: hits %u/%u calls %u/%u\n", i, mode,
                             fn == faithful ? "faithful" : "enhanced", got, n, trace.used, calls.used);
                return i + 1;
            }
        }
    }
    if (cases >= 1000 && (!hits || (phase == 2 && (!boxes || !notices)))) return -3;
    return 0;
}

extern "C" int time_filters(unsigned mode, int layout, unsigned samples, unsigned repeats, double* ns) {
    std::mt19937 rng(188);
    Scene s(1024);
    Filter* f[] = {d1::game_function<Filter>(0x0083d2c0), implementation<Filter>(0x0083d2c0, true)};
    unsigned hits = 0;
    for (unsigned i = 0; i < samples; ++i) {
        s.fill(rng, i, layout);
        for (unsigned j = 0; j < 2; ++j) {
            const auto v = (i+j)&1;
            const auto start = std::clock();
            for (unsigned k = 0; k < repeats; ++k) {
                s.out.lists[1].count = 0;
                hits += s.run(f[v], mode);
            }
            ns[v*samples+i] = 1e9 * (std::clock()-start) /
                (double(CLOCKS_PER_SEC) * s.records.count * repeats);
        }
    }
    return hits;
}

extern "C" int verify_walks(unsigned cases, unsigned phase) {
    auto* faithful = implementation<Walk>(0x0083ceb0, false);
    if (!faithful) return -1;
    Scene s(48);
    SceneRecords scene{};
    std::mt19937 rng(0x83ceb0 + phase);
    auto expected_items = s.items;
    for (unsigned i = 0; i < cases; ++i) {
        s.fill(rng, i);
        scene.entry = (i & 1) ? -1 : 0;
        // 008387f0 rejects an invalid handle before consulting the pool.
        put(scene.entries + 4, UINT32_MAX);
        scene.skip_planes = i % 13 == 0;
        for (unsigned j = 0; j < 3; ++j) {
            scene.spans[j] = {0, s.data.data() + j*16, uint32_t(rng()%17), 0};
        }
        Job job{};
        auto* buf = reinterpret_cast<uint8_t*>(&job);
        std::memcpy(buf + offsetof(Job, view), s.view, sizeof s.view);
        job.direction = s.direction;
        for (unsigned j = 0; j < 6; ++j) job.planes.planes[j] = s.data[j].bounds.sphere;
        job.flags = rng() & (phase == 2 ? 39u : 37u);
        job.kind = 3;
        job.layers = s.layers;
        job.channels = s.channels;
        job.occlusion = occlusion;
        job.extra = 71;
        job.lists[1] = s.out.lists[1];
        job.lists[1].capacity = rng() % 49;
        const auto before = job;
        auto run = [&](Walk* fn) {
            trace = {};
            job = before;
            std::memset(s.items.data(), 0x55, s.items.size()*16);
            fn(&scene, &job, nullptr);
        };
        Walk* volatile original = d1::game_function<Walk>(0x0083ceb0);
        run(original);
        const auto expected = job;
        const auto calls = trace;
        expected_items = s.items;
        run(faithful);
        if (std::memcmp(&job, &expected, sizeof job) || std::memcmp(&trace, &calls, sizeof trace) ||
            std::memcmp(s.items.data(), expected_items.data(), s.items.size()*16)) {
            std::fprintf(stderr,"walk %u flags %x: counts %u/%u events %u/%u\n",
                         i, before.flags, job.passed, expected.passed, trace.used, calls.used);
            return i+1;
        }
    }
    return 0;
}

namespace {
// The image calls the filter through its own entry point. Change that
// binding between batches, never during a timed sweep or a job.
struct JobFixture {
    static constexpr unsigned stride = 256;
    Scene s{3*stride};
    SceneRecords scene{};
    Job initial{}, job{}, expected{};
    std::vector<Scene::Slot> expected_items;
    void prepare(unsigned seed, int layout) {
        std::mt19937 rng(seed);
        s.fill(rng, seed, layout);
        scene.entry = -1;
        for (unsigned j = 0; j < 3; ++j)
            scene.spans[j] = {0, s.data.data()+stride*j, stride, 0};
        initial = Job{};
        auto* buf = reinterpret_cast<uint8_t*>(&initial);
        std::memcpy(buf + offsetof(Job, view), s.view, sizeof s.view);
        initial.direction = s.direction;
        for (unsigned j = 0; j < 6; ++j) {
            auto& plane = initial.planes.planes[j];
            plane = _mm_setr_ps(0, 0, 0, 9);
            plane[j/2] = j & 1 ? -1.f : 1.f;
        }
        if (layout >= 5) {
            // Entry zero resolves through a one-element pool in 008387f0.
            static uint8_t object[32]{}, pool[64]{};
            static auto* descriptor = pool;
            put(pool + 0x10, object);
            put(pool + 0x30, uint32_t(sizeof object));
            d1::image_global<uint8_t**>(0x01a238a0) = &descriptor;
            scene.entry = 0;
            static umbra::occlusion::Buffer depth;
            depth.active = 1;
            auto& camera = depth.camera;
            camera.clip_bounds[2] = camera.clip_bounds[3] = 64;
            for (int k = 0; k < 4; ++k)
                camera.to_clip[k][k] = camera.clip_columns[k][k] = k < 2 ? .1f : 1.f;
            camera.farther[0][2] = ~0u;
            for (auto& tile : depth.tiles)
                for (float& z : tile.z) z = layout == 5 ? 1.f : layout == 6 ? .05f : .5f;
            for (auto& record : s.data) {
                record.displacement *= .01f;
                record.bounds.sphere[0] *= .5f;
                record.bounds.sphere[1] *= .5f;
                record.bounds.sphere[2] = .25f + (rng() % 512) / 1024.f;
                record.bounds.extents = _mm_set1_ps(.125f);
            }
            initial.occlusion = &depth;
        }
        initial.flags = 0;
        initial.layers = s.layers;
        initial.channels = s.channels;
        initial.lists[1] = s.out.lists[1];
    }
    void reset() {
        job = initial;
        std::memset(s.items.data(), 0x55, s.items.size()*16);
    }
};
JobFixture& fixture() {
    static JobFixture f;
    return f;
}
}  // namespace

extern "C" const void* active_query() {
    return reinterpret_cast<const void*>(implementation<Occlusion>(0x00f52740, true));
}

extern "C" unsigned prepare_job(unsigned seed, int layout) {
    auto& f = fixture();
    f.prepare(seed, layout);
    f.reset();
    d1::game_function<Walk>(0x0083ceb0)(&f.scene, &f.job, nullptr);
    f.expected = f.job;
    f.expected_items = f.s.items;
    return f.job.passed;
}

extern "C" double measure_job(bool enhanced, unsigned repeats) {
    auto& f = fixture();
    auto* walk = enhanced ? implementation<Walk>(0x0083ceb0, false) : d1::game_function<Walk>(0x0083ceb0);
    f.reset();
    walk(&f.scene, &f.job, nullptr);
    if (std::memcmp(&f.job, &f.expected, sizeof f.job) ||
        std::memcmp(f.s.items.data(), f.expected_items.data(), f.s.items.size()*16)) return -1;
    if (!repeats) return 0;
    const auto start = std::clock();
    for (unsigned k = 0; k < repeats; ++k) {
        f.job.lists[1].count = 0;
        walk(&f.scene, &f.job, nullptr);
    }
    return 1e6 * (std::clock() - start) / (CLOCKS_PER_SEC * double(repeats));
}
