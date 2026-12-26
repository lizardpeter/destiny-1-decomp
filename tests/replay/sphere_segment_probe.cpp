// Replay the point-to-object segment test with a synthetic object table.
#include "omaha/objects/sphere_segment.h"

#include <chrono>
#include <cstdio>
#include <cstring>

using namespace d1;
using namespace d1::omaha;
using Query = decltype(segment_exits_sphere)*;
namespace {

constexpr int32_t handle = 0x12800003;
struct Fixture {
    const uint8_t*& base = image_global<const uint8_t*>(0x02692228);
    uint32_t& stride = image_global<uint32_t>(0x02692230);
    const uint8_t* saved = base;
    uint32_t old_stride = stride;
    struct Entry { ObjectWithBounds object; uint8_t extra[0x40]; } objects[4] = {};
    __m128& target = objects[3].object.sphere;
    __m128 point, spheres[64];
    int32_t count;
    SphereList list{spheres, &count, 64};

    Fixture() {
        base = reinterpret_cast<const uint8_t*>(objects);
        stride = sizeof(Entry);
    }
    ~Fixture() { base = saved, stride = old_stride; }
};

Query entry(bool enhanced) {
    Query result = nullptr;
    for (auto* f = reconstructed_functions(); f; f = f->next) {
        if (f->va != 0x0064e890 || f->enhanced != enhanced) continue;
        if (result) return nullptr;
        result = reinterpret_cast<Query>(const_cast<void*>(f->fn));
    }
    return result;
}
uint64_t seed;
unsigned below(unsigned n) {
    seed = seed * 6364136223846793005ull + 1442695040888963407ull;
    return unsigned(seed >> 32) % n;
}
float coord() { return float(int(below(2001)) - 1000) * .01f; }
__m128 random_point() {
    const float x = coord(), y = coord(), z = coord();
    return _mm_setr_ps(x, y, z, 1.0f);
}
void odd(__m128& v) {
    const uint32_t words[] = {0, 0x80000000, 1, 0xff800000, 0x7f800000, 0x7f7fffff, 0xff812345, 0x7fc01234};
    const unsigned lane = below(4), index = below(8);
    std::memcpy(reinterpret_cast<uint8_t*>(&v) + 4 * lane, &words[index], 4);
}
char report[160];

}  // namespace

extern "C" const char* probe_segment(Query original, unsigned cases, uint32_t* hits) {
    const Query faithful = entry(false), enhanced = entry(true);
    if (!faithful || !enhanced) return "missing or duplicate registration";
    Fixture f;
    seed = 163;
    *hits = 0;
    for (unsigned c = 0; c < cases; ++c) {
        f.point = random_point();
        f.target = random_point();
        f.count = c % 3 ? int(below(65)) : int(c % 10);
        if (c % 19 == 0) f.count = -1;
        if (c % 17 == 0) f.target = f.point;
        if (c % 11 == 0) odd(f.target);
        if (c % 13 == 0) odd(f.point);
        for (int i = 0; i < f.count; ++i) {
            f.spheres[i] = random_point();
            f.spheres[i][3] = coord() * .25f;
            if (c % 5 == 0 && !below(4)) odd(f.spheres[i]);
        }
        if (f.count > 0 && c % 4 == 0) {
            // One candidate among misses. Tangents, both endpoints, a segment
            // ending inside, a point inside, and either side of a tangent.
            f.point = _mm_setr_ps(0, 0, 0, 1);
            f.target = _mm_setr_ps(1, 0, 0, 1);
            for (int i = 0; i < f.count; ++i) f.spheres[i] = _mm_setr_ps(4, 5, 6, 1);
            const __m128 special[] = {
                _mm_setr_ps(.5f, .25f, 0, .25f), _mm_setr_ps(-1, 0, 0, 1), _mm_setr_ps(.75f, 0, 0, .25f),
                _mm_setr_ps(1, 0, 0, .5f), _mm_setr_ps(0, 0, 0, .5f), _mm_setr_ps(.5f, .25001f, 0, .25f),
                _mm_setr_ps(.5f, .2501f, 0, .25f)};
            f.spheres[below(f.count)] = special[below(7)];
        }
        const int32_t id = c % 43 ? handle : -1;
        const auto* list = id == -1 ? nullptr : &f.list;
        const auto* point = f.count <= 0 ? nullptr : &f.point;
        const bool want = original(point, id, list);
        *hits += want;
        const bool a = faithful(point, id, list), b = enhanced(point, id, list);
        if (a != want || b != want) {
            std::snprintf(report, sizeof report, "case %u, %d spheres: original %d faithful %d enhanced %d", c, f.count, want, a, b);
            return report;
        }
    }
    return nullptr;
}

extern "C" bool time_segment(Query original, int count, int hit, int samples, int repeats, uint64_t* times) {
    const Query enhanced = entry(true);
    if (!enhanced) return false;
    Fixture f;
    seed = 163;
    f.point = _mm_setr_ps(0, 0, 0, 1);
    f.target = _mm_setr_ps(10, 0, 0, 1);
    f.count = count;
    for (int sample = 0; sample < samples; ++sample) {
        for (int i = 0; i < count; ++i) {
            const float x = coord(), z = coord();
            f.spheres[i] = _mm_setr_ps(x, 5.0f, z, 0.5f);
        }
        if (hit >= 0) f.spheres[hit] = _mm_setr_ps(5, 0, 0, .5f);
        for (int order = 0; order < 2; ++order) {
            const int old = order ^ (sample & 1);
            const auto query = old ? original : enhanced;
            if (query(&f.point, handle, &f.list) != (hit >= 0)) return false;
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < repeats; ++i) query(&f.point, handle, &f.list);
            times[old * samples + sample] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start).count();
        }
    }
    return true;
}
