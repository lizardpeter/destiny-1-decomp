// The probe for verify_frustum_query.py: Umbra's frustum query (00f52c30) and its box test (01220cc0) against the
// originals. The query runs with the library's own callees on a made-up scene; for half of the cases what makes the
// camera ready (00f579b0, the end of 00f57de0) is replaced by one that fills in anything: NaN, any number of planes.
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "external_libraries/umbra/frustum_query.h"

using namespace umbra;
namespace umbra {
D1_GAME_ABI uint32_t query_frustum_enhanced(float, const Query*, uint32_t, const void*, const void*, const DistanceParameters*, int32_t, int32_t);
}

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint32_t below(uint32_t n) { return uint32_t(next() % n); }
float real(float lo, float hi) { return lo + (hi - lo) * float(below(1u << 24)) / float(1u << 24); }
float odd() {
    constexpr float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    const float values[] = {nan, -nan, inf, -inf, 0.0f, -0.0f, 3e38f, -3e38f, 1e-42f, -1e-42f, 1.0f, -1.0f};
    return values[below(12)];
}
// (one in `rare` is an odd value; none for 0)
float number(float lo, float hi, uint32_t rare) { return rare && below(rare) == 0 ? odd() : real(lo, hi); }

std::string g_report;
uint64_t fail(uint64_t c, const char* f, ...) {
    char b[400];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    return g_report = b, c + 1;
}

D1_GAME_ABI void* mem_copy(void* d, const void* s, size_t n) { return std::memcpy(d, s, n); }
D1_GAME_ABI void* mem_set(void* d, int v, size_t n) { return std::memset(d, v, n); }
uint64_t g_guard = 0x5151515151515151;
float g_float_limits[20];

void fill_camera(CullCamera& c, int32_t planes, uint32_t rare, bool any_mask) {
    c.plane_count = planes;
    for (int i = 0; i < kMostPlanes; ++i) {
        // (mostly in front, or a box would never pass all of them)
        const float n[3] = {real(-1, 1), real(-1, 1), real(-1, 1)};
        for (int k = 0; k < 4; ++k) {
            c.test_planes[i][k] = c.planes[i][k] = rare && below(rare) == 0 ? odd() : k == 3 ? real(-20, 160) : n[k];
            c.farther[i][k] = any_mask && below(8) == 0 ? uint32_t(next()) : (any_mask && below(8) == 0) != (0.0f < c.planes[i][k]) ? ~0u : 0;
        }
        c.order[i] = i;
    }
    for (int i = planes - 1; i > 0; --i) std::swap(c.order[i], c.order[below(uint32_t(i) + 1)]);
    const bool bounds = below(2);
    for (int k = 0; k < 4; ++k) {
        c.bounds_min[k] = k == 3 ? 1.0f : bounds ? number(-150, 0, rare) : -3e38f, c.bounds_max[k] = k == 3 ? 1.0f : bounds ? number(0, 150, rare) : 3e38f;
        if (k == 3 && rare && below(16) == 0) (below(2) ? c.bounds_min : c.bounds_max)[k] = odd();
    }
}
// A plane moved to go through the box's farthest corner, give or take the last bit: there the order the terms are added
// up in decides.
void touch(CullCamera& c, const float* lo, const float* hi) {
    const uint32_t i = below(kMostPlanes);
    float t[3];
    for (int k = 0; k < 3; ++k) t[k] = (c.farther[i][k] ? hi[k] : lo[k]) * c.test_planes[i][k];
    const float w = below(2) ? -((t[0] + t[1]) + t[2]) : -(t[0] + (t[1] + t[2]));
    c.planes[i][3] = c.test_planes[i][3] = w;
}
uint64_t g_fill_seed;
const std::vector<uint8_t>* g_tome;
D1_GAME_ABI void any_camera(CullCamera* c, const int32_t*) {
    const uint64_t was = g_seed;
    g_seed = g_fill_seed;
    // Consume random values in the same order on GCC and Clang.
    const int32_t planes = int32_t(below(kMostPlanes + 1));
    fill_camera(*c, planes, below(3) ? 0 : 40, false);
    const Tome& t = *reinterpret_cast<const Tome*>(g_tome->data());
    for (int i = 0; i < 8 && t.object_count; ++i) {
        const ObjectBox& b = reinterpret_cast<const ObjectBox*>(g_tome->data() + 0x100)[below(uint32_t(t.object_count))];
        touch(*c, b.min, b.max);
    }
    g_seed = was;
}

struct Scene {
    std::vector<uint8_t> tome, arena;
    alignas(64) uint8_t query[0x100];
    uint64_t allocator[4];
    std::vector<int32_t> found, candidates;
    ObjectList visible, wanted;
    uint64_t visibility[5];
    alignas(16) uint8_t camera[0x200];
    DistanceParameters parameters;

    void make(int32_t count, bool ranges, uint32_t rare, float spread) {
        tome.assign(0x100 + size_t(count) * 0x38 + 64, 0);
        Tome& t = *reinterpret_cast<Tome*>(tome.data());
        t.object_count = count, t.boxes_at = 0x100, t.ranges_at = ranges ? 0x100 + uint32_t(count) * 0x18 : 0;
        ObjectBox* boxes = reinterpret_cast<ObjectBox*>(tome.data() + 0x100);
        ObjectRange* limits = reinterpret_cast<ObjectRange*>(tome.data() + 0x100 + size_t(count) * 0x18);
        for (int32_t i = 0; i < count; ++i) {
            const float size = real(0.1f, 12);
            for (int k = 0; k < 3; ++k) {
                const float at = real(-spread, spread);
                boxes[i].min[k] = rare && below(rare) == 0 ? odd() : at - size, boxes[i].max[k] = rare && below(rare) == 0 ? odd() : at + size;
                if (ranges) limits[i].min[k] = number(at - size, at, rare), limits[i].max[k] = number(at, at + size, rare);
            }
            if (ranges) limits[i].near_squared = below(4) ? 0 : number(0, 900, rare), limits[i].far_squared = below(4) ? 3e38f : number(0, spread * spread, rare);
        }
        arena.resize(0x4000);
        std::memset(query, 0, sizeof query);
        const Tome* const at = &t;
        std::memcpy(query, &at, 8);
        const uint64_t* const a = allocator;
        std::memcpy(query + 0x98, &a, 8);
        const uint64_t start = (reinterpret_cast<uint64_t>(arena.data()) + 15) & ~15ull;
        allocator[0] = 0, allocator[1] = start, allocator[2] = reinterpret_cast<uint64_t>(arena.data() + arena.size()), allocator[3] = start;
        found.assign(size_t(count) + 8, -1);
        visible = {found.data(), count, 0};
        for (uint64_t& v : visibility) v = 0;
        visibility[0] = reinterpret_cast<uint64_t>(&visible);
    }
    // Only some of the objects are candidates.
    void some(int32_t of, uint32_t one_in) {
        candidates.clear();
        for (int32_t i = 0; i < of; ++i)
            if (below(one_in) == 0) candidates.push_back(i);
        wanted = {candidates.data(), int32_t(candidates.size()), int32_t(candidates.size())};
        visibility[3] = reinterpret_cast<uint64_t>(&wanted);
    }
    // A camera at the origin or near it that looks along (yaw, pitch); `ortho`: a shadow map's.
    void look(float yaw, float pitch, float zoom, bool ortho, uint32_t rare, int32_t more) {
        const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        const float right[3] = {sy, -cy, 0}, up[3] = {-cy * sp, -sy * sp, cp}, front[3] = {cy * cp, sy * cp, sp};
        float eye[3];
        for (float& e : eye) e = number(-20, 20, rare);
        const auto dot = [&](const float* a) { return a[0] * eye[0] + a[1] * eye[1] + a[2] * eye[2]; };
        float m[4][4]{};  // (rows for row vectors)
        for (int i = 0; i < 3; ++i) {
            m[i][0] = right[i] * zoom, m[i][1] = up[i] * zoom * 1.7777778f;
            m[i][2] = ortho ? front[i] / 400 : front[i] * 1.001f, m[i][3] = ortho ? 0 : front[i];
        }
        m[3][0] = -dot(right) * zoom, m[3][1] = -dot(up) * zoom * 1.7777778f;
        m[3][2] = ortho ? 0.5f - dot(front) / 400 : -dot(front) * 1.001f - 0.1f, m[3][3] = ortho ? 1 : -dot(front);
        if (rare && below(4) == 0) m[below(4)][below(4)] = odd();
        d1::game_function<D1_GAME_ABI void(void*)>(0x00f52160)(camera);
        d1::game_function<D1_GAME_ABI void(void*, const void*, const void*, int32_t, int32_t)>(0x00f52200)(camera, m, eye, 0, 0);
        std::memcpy(camera + 0x53 * 4, &more, 4);
        for (int32_t i = 0; i < more * 4; ++i) {
            const float v = i % 4 == 3 ? real(0, 200) : number(-1, 1, rare);
            std::memcpy(camera + 0x40 + i * 4, &v, 4);
        }
    }
};
using QueryCall = D1_GAME_ABI uint32_t (*)(float, const Query*, uint32_t, const void*, const void*, const DistanceParameters*, int32_t, int32_t);
using BoxCall = D1_GAME_ABI bool (*)(const CullCamera*, __m128, __m128);

void jump(uint64_t va, const void* to) {
    uint8_t code[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
    std::memcpy(code + 2, &to, 8);
    std::memcpy(&d1::image_global<uint8_t>(va), code, 12);
}
}  // namespace

extern "C" {
const char* probe_report() { return g_report.c_str(); }

// What the library imports: memcpy, memset, the stack guard, and libc's _Flt.
void probe_imports() {
    jump(0x012aa7c0, reinterpret_cast<const void*>(&mem_copy)), jump(0x012aa980, reinterpret_cast<const void*>(&mem_set));
    g_float_limits[12] = std::numeric_limits<float>::max();
    d1::image_global<const void*>(0x01a1f100) = &g_guard, d1::image_global<const void*>(0x01a1ffa8) = g_float_limits;
}

uint64_t probe_boxes(uint64_t seed, uint64_t cases, uint64_t* passed) {
    const BoxCall original = reinterpret_cast<BoxCall>(d1::kImageBase + 0x01220cc0);
    static CullCamera c;
    g_seed = seed, *passed = 0;
    for (uint64_t n = 0; n < cases; ++n) {
        const uint32_t rare = n % 3 ? 0 : 30;
        fill_camera(c, n % 50 == 49 ? -int32_t(below(5)) : int32_t(n % (kMostPlanes + 1)), rare, true);
        for (int i = 0; i < 4; ++i) {
            alignas(16) float lo[4], hi[4];
            for (int k = 0; k < 4; ++k) lo[k] = number(-100, 60, rare), hi[k] = below(16) ? lo[k] + number(0, 40, rare) : number(-100, 100, rare);
            if (below(4)) lo[3] = hi[3] = 1;
            if (below(2)) touch(c, lo, hi);
            const __m128 a = _mm_load_ps(lo), b = _mm_load_ps(hi);
            const bool want = original(&c, a, b);
            *passed += want;
            if (box_visible(&c, a, b) != want) return fail(n, "box_visible: %d planes, %d", c.plane_count, want);
        }
    }
    return 0;
}

uint64_t probe_queries(uint64_t seed, uint64_t cases, uint64_t* visible) {
    const QueryCall original = reinterpret_cast<QueryCall>(d1::kImageBase + 0x00f52c30);
    static Scene s;
    uint8_t code[12];
    std::memcpy(code, &d1::image_global<uint8_t>(0x00f579b0), sizeof code);
    g_seed = seed, *visible = 0;
    for (uint64_t n = 0; n < cases; ++n) {
        const uint32_t rare = below(3) ? 0 : 30;
        const int32_t count = below(8) ? int32_t(n % 41) : int32_t(below(400));
        s.make(count, below(2), rare, 100);
        if (below(3) == 0) s.some(count, 1 + below(20));
        if (below(8) == 0) s.visible.capacity = int32_t(below(uint32_t(count) + 1));
        if (below(50) == 0) s.visibility[0] = 0;
        if (below(50) == 0) reinterpret_cast<Tome*>(s.tome.data())->boxes_at = 0;
        if (below(100) == 0) std::memset(s.query, 0, 8);
        const float yaw = real(0, 6.28f);
        const float pitch = real(-1.5f, 1.5f);
        const float zoom = real(0.5f, 3);
        const bool ortho = below(3) == 0;
        s.look(yaw, pitch, zoom, ortho, rare, below(2) ? 0 : int32_t(below(17)));
        if (below(4) == 0) {
            const float eye[3] = {number(-50, 50, rare), number(-50, 50, rare), number(-50, 50, rare)};
            std::memcpy(s.camera + 0x140, eye, sizeof eye);
        }
        DistanceParameters* p = below(2) ? nullptr : &s.parameters;
        for (float& v : s.parameters.point) v = number(-50, 50, rare);
        s.parameters.scale = below(4) ? number(-0.2f, 1.5f, rare) : 0, s.parameters.has_point = uint8_t(below(2));
        const bool parts = below(4) == 0;
        const int32_t of = parts ? int32_t(below(18)) : 1, part = parts ? int32_t(below(18)) - 1 : 0;
        const uint32_t flags = below(8) ? 0 : 0x200;
        const float distance = below(2) ? 0 : real(0, 5);
        g_fill_seed = next(), g_tome = &s.tome;
        if (n & 1) jump(0x00f579b0, reinterpret_cast<const void*>(&any_camera));
        const auto run = [&](QueryCall f) {
            std::fill(s.found.begin(), s.found.end(), -1), s.visible.count = 77;
            const uint32_t r = f(distance, reinterpret_cast<const Query*>(s.query), flags, s.visibility, s.camera, p, part, of);
            std::vector<int32_t> out = s.found;
            out.push_back(s.visible.count), out.push_back(int32_t(r)), out.push_back(int32_t(s.allocator[3] - s.allocator[1]));
            return out;
        };
        const std::vector<int32_t> want = run(original), have = run(query_frustum), wide = run(query_frustum_enhanced);
        std::memcpy(&d1::image_global<uint8_t>(0x00f579b0), code, sizeof code);
        const size_t e = want.size();
        if (want[e - 3] != 77) *visible += uint32_t(want[e - 3]);
        if (have != want) return fail(n, "query_frustum: %d of %d objects for %d, returns %d for %d", have[e - 3], count, want[e - 3], have[e - 2], want[e - 2]);
        if (wide != want) return fail(n, "query_frustum, enhanced: %d of %d objects for %d, returns %d for %d", wide[e - 3], count, want[e - 3], wide[e - 2], want[e - 2]);
    }
    return 0;
}
}
