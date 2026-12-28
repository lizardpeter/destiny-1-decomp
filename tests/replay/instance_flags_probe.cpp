// A view's flags for a mesh's instances at 00844f90 against the faithful and enhanced implementations.
#include "engine/gfx/instance_flags.h"

#include <sys/mman.h>
#include <time.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

using namespace d1::engine::gfx;
namespace d1::engine::gfx {
extern MeshFilter mesh_visibility_enhanced;
}

namespace {
constexpr uint32_t kMost = 96;  // entries of four

// Stands in for 00845d50: what it is given, and a change to the flags.
struct Unused {
    const void* mesh;
    int32_t count, calls;
} unused;
D1_GAME_ABI void hide_unused(const Mesh* mesh, int32_t count, uint8_t* flags) {
    unused = {mesh, count, unused.calls + 1};
    for (int32_t i = 0; i < count; i += 5) flags[i] |= 0x80;
}

// The entries end at a protected page, so does what is read of the state.
struct Input {
    static constexpr size_t kPage = 4096, kBytes = 4 * kPage;
    uint8_t* pages = static_cast<uint8_t*>(
        mmap(nullptr, 2 * (kBytes + kPage), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    alignas(16) uint8_t view[sizeof(RenderView)], other[sizeof(RenderView)];
    alignas(16) float direction[4];
    alignas(16) uint8_t mesh[0x100];
    uint8_t table[65536];
    float far_distance;
    Input() {
        mprotect(pages + kBytes, kPage, PROT_NONE);
        mprotect(pages + 2 * kBytes + kPage, kPage, PROT_NONE);
    }
    uint8_t* batches(uint32_t n) { return pages + kBytes - n * sizeof(MeshBounds); }
    MeshVisibilityBit* state(uint32_t n) {
        return reinterpret_cast<MeshVisibilityBit*>(pages + 2 * kBytes + kPage) - n;
    }
};

float number(std::mt19937& rng, float low, float high) { return std::uniform_real_distribution<float>(low, high)(rng); }

// A direction whose product with one plane is exactly the value below which it counts as leaving, if there is one.
void meet_threshold(Input& in, int plane) {
    constexpr float kParallel = 1.0000000116860974e-07f;
    ViewPlanes planes;
    const auto* view = reinterpret_cast<const float*>(in.view);
    d1::game_function<MakeViewPlanes>(0x10726c0)(&planes, view + kViewPlaneMatrix / 4, view + kViewPlaneOrigin / 4,
                                                 in.view[offsetof(RenderView, matrices) + 3]);
    alignas(16) float p[4];
    _mm_store_ps(p, planes.plane[plane]);
    for (int axis = 0; axis < 3; ++axis) {
        float v = kParallel / p[axis];
        for (int i = 0; i < 4; ++i) v = std::nextafter(v, -INFINITY);
        for (int i = 0; i < 9; ++i, v = std::nextafter(v, INFINITY)) {
            if (v * p[axis] != kParallel) continue;
            for (int j = 0; j < 3; ++j) in.direction[j] = j == axis ? v : 0;
            return;
        }
    }
}

// kind 0, 1: a camera among its instances; 2: small whole numbers, so distances and times meet exactly;
// 3: any bits; 4: the edges of the format.
void fill(Input& in, std::mt19937& rng, uint32_t count, int kind) {
    const auto word = [&](float low, float high) -> float {
        constexpr uint32_t edges[] = {0, 0x80000000, 1, 0x80000001, 0x007fffff, 0x7f7fffff, 0xff7fffff, 0x7f800000,
                                      0xff800000, 0x7f800123, 0xff804000, 0xffc04321, 0x7fc00042, 0x3f800000};
        uint32_t bits = rng();
        float f;
        if (kind == 4) bits = edges[bits % 14];
        if (kind == 2) return float(int(bits % 9) - 4);
        if (kind < 2) return number(rng, low, high);
        std::memcpy(&f, &bits, 4);
        return f;
    };
    const auto put = [](void* base, size_t offset, const void* from, size_t size) {
        std::memcpy(static_cast<uint8_t*>(base) + offset, from, size);
    };
    for (auto* v : {in.view, in.other})
        for (size_t i = 0; i < sizeof(RenderView); i += 4) {
            const float f = word(-50, 50);
            std::memcpy(v + i, &f, 4);
        }
    const RenderView* other = rng() % 3 ? nullptr : reinterpret_cast<const RenderView*>(in.other);
    put(in.view, offsetof(RenderView, distance_view), &other, sizeof other);
    const uint8_t down = rng() & 1;
    put(in.view, offsetof(RenderView, matrices) + 3, &down, 1);
    if (kind < 2) {
        // rows of world to clip for a camera looking along a level direction
        const float a = number(rng, 0, 6.28f), c = std::cos(a), s = std::sin(a), e[3] = {number(rng, -50, 50),
                    number(rng, -50, 50), number(rng, 0, 5)}, zoom = number(rng, 0.7f, 2), n = 0.1f, f = 500;
        const float right[3] = {-s, c, 0}, up[3] = {0, 0, 1}, ahead[3] = {c, s, 0};
        const auto dot = [&](const float (&v)[3]) { return v[0] * e[0] + v[1] * e[1] + v[2] * e[2]; };
        const float k = down ? n / (n - f) : f / (f - n), m = down ? n * f / (f - n) : -n * f / (f - n);
        float rows[4][4];
        for (int i = 0; i < 3; ++i) {
            rows[i][0] = right[i] * zoom, rows[i][1] = up[i] * zoom * 1.78f;
            rows[i][2] = ahead[i] * k, rows[i][3] = ahead[i];
        }
        rows[3][0] = -dot(right) * zoom, rows[3][1] = -dot(up) * zoom * 1.78f;
        rows[3][2] = -dot(ahead) * k + m, rows[3][3] = -dot(ahead);
        const float scales[4] = {number(rng, 0.5f, 1), number(rng, 0.5f, 1.5f), number(rng, 0.5f, 1.5f), 1};
        put(in.view, kViewPlaneMatrix, rows, sizeof rows);
        put(in.view, kViewNear, &n, 4);
        put(in.view, kViewLodScale, scales, sizeof scales);
        for (auto* v : {in.view, in.other}) put(v, offsetof(RenderView, eye), e, sizeof e);
    }
    in.far_distance = word(20, 300);
    for (float& v : in.direction) v = word(-1, 1);
    if (kind == 1) in.direction[rng() % 3] = in.direction[rng() % 3] = 0;
    if (kind < 2 && rng() % 4 == 0) meet_threshold(in, rng() % 6);

    const float fade[3] = {kind < 2 ? 1 : word(0, 1), word(0.05f, 0.5f), word(0.05f, 0.5f)};
    put(&d1::image_global<uint8_t>(kMeshFade), 0, fade, sizeof fade);
    if (kind >= 2) d1::image_global<float>(kMeshSmallest) = word(0, 1);
    else d1::image_global<float>(kMeshSmallest) = number(rng, 0.001f, 0.05f);

    std::memset(in.mesh, 0, sizeof in.mesh);
    uint8_t* const batches = in.batches(count);
    Mesh* const mesh = reinterpret_cast<Mesh*>(in.mesh);
    mesh->flag_count = int32_t(count * 4 - (count ? rng() % 4 : 0));
    mesh->bounds.count = int64_t(count) | (rng() % 4 ? 0 : int64_t(7) << 32);  // the original reads the low half
    mesh->bounds.offset = batches - reinterpret_cast<const uint8_t*>(&mesh->bounds.offset) - 0x10;
    for (uint32_t i = 0; i < count; ++i) {
        float b[7][4];
        for (int j = 0; j < 4; ++j) {
            b[0][j] = word(-150, 150), b[1][j] = word(-150, 150), b[2][j] = word(-10, 30), b[3][j] = word(0.1f, 6);
            b[4][j] = word(20, 60), b[5][j] = word(60, 110), b[6][j] = word(110, 250);
        }
        std::memcpy(batches + i * sizeof(MeshBounds), b, sizeof b);
    }
    auto* const state = in.state(count * 4);
    for (uint32_t i = 0; i < count * 4; ++i) state[i] = {uint16_t(rng()), uint8_t(rng() | rng()), uint8_t(rng())};
}

struct Output {
    uint8_t flags[kMost * 4 + 64];
    Unused unused;
};

void run(InstanceFlags* fn, Input& in, uint32_t count, uint8_t used, Output& out) {
    std::memset(&out, 0x5a, sizeof out);
    unused = {};
    fn(in.far_distance, reinterpret_cast<const Mesh*>(in.mesh), used, reinterpret_cast<const RenderView*>(in.view),
       in.state(count * 4), in.table, reinterpret_cast<const __m128*>(in.direction), out.flags + 32);
    std::memcpy(&out.unused, &unused, sizeof unused);
}

Input& input() {
    static Input in;
    return in;
}

void jump(uint64_t va, const void* to) {
    uint8_t code[14] = {0xff, 0x25};
    std::memcpy(code + 6, &to, 8);
    std::memcpy(&d1::image_global<uint8_t>(va), code, sizeof code);
}
}  // namespace

extern "C" void prepare() { jump(0x845d50, reinterpret_cast<const void*>(&hide_unused)); }

// `seen`: how many instances had each flag bit, for the cases with a camera.
extern "C" unsigned check_flags(InstanceFlags* original, unsigned cases, uint32_t* seen) {
    std::mt19937 rng(0x844f90);
    Input& in = input();
    for (auto& b : in.table) b = uint8_t(rng());
    for (unsigned n = 0; n < cases; ++n) {
        const int kind = int(n % 5);
        const uint32_t count = n < 5 * (kMost + 1) ? n / 5 : rng() % (kMost + 1);
        fill(in, rng, count, kind);
        const uint8_t used = rng() & 1;
        Output expected, actual;
        run(original, in, count, used, expected);
        for (InstanceFlags* fn : {instance_flags, instance_flags_enhanced}) {
            run(fn, in, count, used, actual);
            if (!std::memcmp(&expected, &actual, sizeof actual)) continue;
            size_t at = 0;
            while (at < sizeof actual.flags && expected.flags[at] == actual.flags[at]) ++at;
            std::fprintf(stderr, "enhanced=%d kind %d, %u entries, instance %d: %02x, not %02x\n",
                         fn == instance_flags_enhanced, kind, count, int(at) - 32, actual.flags[at], expected.flags[at]);
            return n + 1;
        }
        if (kind < 2)
            for (uint32_t i = 0; i < count * 4; ++i)
                for (int b = 0; b < 8; ++b) seen[b] += expected.flags[32 + i] >> b & 1;
    }
    return 0;
}

extern "C" int time_flags(InstanceFlags* original, uint32_t count, int samples, int repeats, double* times) {
    jump(0x844d00, reinterpret_cast<const void*>(&mesh_visibility_enhanced));  // as installed, for both sides
    std::mt19937 rng(count);
    Input& in = input();
    Output out[2];
    for (int i = 0; i < samples; ++i) {
        fill(in, rng, count, 0);
        for (int pass = 0; pass < 2; ++pass) {
            const int side = (i + pass) & 1;
            InstanceFlags* const fn = side ? instance_flags_enhanced : original;
            run(fn, in, count, 0, out[side]);
            timespec a, b;
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a);
            for (int r = 0; r < repeats; ++r)
                fn(in.far_distance, reinterpret_cast<const Mesh*>(in.mesh), 0, reinterpret_cast<const RenderView*>(in.view),
                   in.state(count * 4), in.table, reinterpret_cast<const __m128*>(in.direction), out[side].flags + 32);
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b);
            times[side * samples + i] = ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / repeats;
        }
        if (std::memcmp(&out[0], &out[1], sizeof out[0])) return -1;
    }
    return 0;
}
