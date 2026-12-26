// The probe for verify_object_draw.py: omaha/objects/object_draw.cpp against the original, and its enhanced overrides
// (P0137: the world drawn between its last two ticks), driven frame by frame.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "engine/frame/between_ticks.h"
#include "omaha/objects/object_draw.h"

namespace d1::omaha {
D1_GAME_ABI float* object_matrix_enhanced(float*, uint32_t);
D1_GAME_ABI void component_root_enhanced(const ComponentRef*, uint8_t, Transform*);
D1_GAME_ABI bool component_bones_enhanced(const ComponentRef*, const BoneRange*, uint8_t, Transform*);
D1_GAME_ABI SkinnedExtract* skinned_extract_make_enhanced(const RenderObject*, void*, uint8_t*, bool);
}
using namespace d1;
using namespace d1::omaha;
#define ABI D1_GAME_ABI

namespace {
uint32_t g_ticks = 100;
float g_behind;
}  // namespace
namespace d1::engine {
float ticks_behind() { return g_behind; }
uint32_t ticks_run() { return g_ticks; }
}  // namespace d1::engine

namespace {
uint64_t g_seed = 3;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
float real(float lo, float hi) { return lo + (hi - lo) * float(below(1u << 20)) / float(1u << 20); }

Transform g_place;
uint32_t g_asked;
ABI Transform* place(Transform* out, uint32_t object) { return g_asked = object, *out = g_place, out; }

// the frame's memory: two allocations, either of which may not fit
alignas(16) uint8_t g_memory[0x400];
uint32_t g_used[2], g_size[2];
int g_allocations;
struct Allocation { uint8_t* base; uint32_t size, used; };
std::string g_log;
ABI void allocate(Allocation* out, void* memory, uint64_t size, uint32_t a, uint32_t b, uint32_t c, uint64_t d) {
    char s[120];
    std::snprintf(s, sizeof s, "%p %llx %x %x %x %llx;", memory, (unsigned long long)size, a, b, c, (unsigned long long)d);
    g_log += s;
    const int i = g_allocations++ & 1;
    *out = {g_memory + i * 0x200, g_size[i], g_used[i]};
}

// a component: its type's functions, direct or in its virtual table
struct Seen { const void* self; const void* range; uint32_t which; void* out; } g_seen;
uint64_t g_answer;
ABI uint64_t root_fn(const void* self, uint32_t which, Transform* out) {
    g_seen = {self, nullptr, which, out};
    if (out) *out = g_place;
    return g_answer;
}
Transform g_bones[256];
ABI uint64_t bones_fn(const void* self, const BoneRange* range, uint32_t which, Transform* out) {
    g_seen = {self, range, which, out};
    if (out && uint8_t(g_answer)) for (int i = 0; i < range->count; ++i) out[i] = g_bones[range->first + i];
    return g_answer;
}
alignas(8) uint8_t g_type[0x400], g_self[0x200];
const void* g_vtable[8] = {};
ComponentRef make_component(bool is_virtual) {
    const int64_t functions = 0x20;
    std::memcpy(g_type + 0x18, &functions, 8);
    const auto set = [&](uint32_t slot, const void* fn, int64_t part, uint64_t index) {
        const uint64_t f = is_virtual ? 1 + index * 8 : reinterpret_cast<uint64_t>(fn);
        g_vtable[index] = fn;
        std::memcpy(g_type + functions + slot, &f, 8), std::memcpy(g_type + functions + slot + 8, &part, 8);
        const void* const table = g_vtable;
        std::memcpy(g_self + part, &table, 8);
    };
    set(0x1f8, reinterpret_cast<const void*>(&root_fn), 0x40, 2);
    set(0x120, reinterpret_cast<const void*>(&bones_fn), 0x80, 5);
    return {g_type, g_self};
}

std::string g_report;
bool fail(const char* what, double a, double b) {
    char s[200];
    std::snprintf(s, sizeof s, "%s: %.9g / %.9g (tick %u)", what, a, b, g_ticks);
    g_report = s;
    return false;
}

Transform random_place() {
    Transform t;
    for (float& v : t.rotation) v = real(-1, 1);
    for (float& v : t.position) v = real(-900, 900);
    t.scale = real(0.1f, 3);
    if (below(20) == 0) for (float& v : t.rotation) v *= 1e-3f;
    if (below(50) == 0) for (float& v : t.rotation) v = 0;
    return t;
}

// ---- the enhanced side: an object turning about z, walking along x, its bones waving
double g_time;     // in ticks
Transform at(double tick, float speed) {
    const double angle = tick * 0.1;
    return {{0, 0, float(std::sin(angle / 2)), float(std::cos(angle / 2))}, {float(100 + tick * speed), 7, -3}, 1.0f};
}
Transform bone_at(double tick, int i) {
    return {{float(std::sin(tick * 0.05 + i)), 0, 0, float(std::cos(tick * 0.05 + i))}, {float(i), float(tick * 0.02), 0}, 1.0f};
}
float apart(const Transform& a, const Transform& b) {
    float d = 0, dot = 0;
    for (int i = 0; i < 3; ++i) d = std::fmax(d, std::fabs(a.position[i] - b.position[i]));
    for (int i = 0; i < 4; ++i) dot += a.rotation[i] * b.rotation[i];
    return std::fmax(d, 1.0f - std::fabs(dot));
}
alignas(16) uint8_t g_frame[0x1000];
struct Drawn { Transform root, bone[40], first_person_root, other; float matrix[16]; };
float g_speed = 0.3f;
bool draw(double time, Drawn& d, uint32_t object = 9, uint32_t handle = 5) {
    const uint32_t ticks = uint32_t(int64_t(std::floor(time)) - int64_t(std::floor(g_time)));
    g_time = time, g_ticks += ticks;
    g_behind = 1.0f - float(time - std::floor(time));
    const double tick = std::floor(time);
    g_place = at(tick, g_speed);
    for (int i = 0; i < 40; ++i) g_bones[i] = bone_at(tick, i);
    g_answer = 1, g_allocations = 0, g_used[0] = g_used[1] = 0, g_size[0] = g_size[1] = 0x200;
    const RenderObject render{handle, object, {}, 3};
    ComponentRef component = make_component(false);
    static Transform bones[40];
    // asked for by the simulation, before anything is extracted: never touched
    component_root_enhanced(&component, 0, &d.other);
    if (std::memcmp(&d.other, &g_place, sizeof g_place)) return fail("the simulation's answer changed", 0, 0);
    SkinnedExtract* const r = skinned_extract_make_enhanced(&render, g_memory, g_frame, false);
    r->bones = 40, r->bone = bones;
    component_root_enhanced(&component, 0, &r->root);
    d.root = r->root;
    for (const BoneRange range : {BoneRange{0, 0, 25, 1}, BoneRange{1, 25, 15, 1}})
        if (!component_bones_enhanced(&component, &range, 0, bones + range.first)) return fail("no bones", 0, 0);
    std::memcpy(d.bone, bones, sizeof bones);
    component_root_enhanced(&component, 3, &r->root);
    if (std::memcmp(&r->root, &g_place, sizeof g_place)) return fail("the first-person root changed", 0, 0);
    component_root_enhanced(&component, 0, &d.other);
    if (std::memcmp(&d.other, &g_place, sizeof g_place)) return fail("the simulation's answer changed", 1, 0);
    object_matrix_enhanced(d.matrix, object);
    return true;
}
bool shows(const Drawn& d, double tick, const char* what, float speed = -1) {
    const Transform want = at(tick, speed < 0 ? g_speed : speed);
    if (const float e = apart(d.root, want); !(e < 2e-3f)) return fail(what, d.root.position[0], want.position[0]);
    for (int i = 0; i < 40; ++i)
        if (const float e = apart(d.bone[i], bone_at(tick, i)); !(e < 2e-3f)) return fail("a bone", i, e);
    alignas(16) float matrix[16];
    transform_matrix(matrix, want);
    for (int i = 0; i < 16; ++i)
        if (!(std::fabs(matrix[i] - d.matrix[i]) < 3e-3f)) return fail("a rigid object", d.matrix[i], matrix[i]);
    return true;
}
bool exact(const Drawn& d, const char* what) {
    alignas(16) float matrix[16];
    transform_matrix(matrix, g_place);
    if (std::memcmp(&d.root, &g_place, sizeof g_place) || std::memcmp(d.bone, g_bones, sizeof d.bone) ||
        std::memcmp(matrix, d.matrix, sizeof matrix))
        return fail(what, d.root.position[0], g_place.position[0]);
    return true;
}
}  // namespace

extern "C" {
uint64_t probe_place() { return uint64_t(&place); }
uint64_t probe_allocate() { return uint64_t(&allocate); }
const char* probe_report() { return g_report.c_str(); }

uint64_t probe_faithful(const uint64_t* original, uint64_t cases) {
    for (uint64_t c = 0; c < cases; ++c) {
        // the matrix
        g_place = random_place();
        if (below(9) == 0) reinterpret_cast<uint32_t*>(&g_place)[below(8)] = uint32_t(next());
        alignas(16) float a[16], b[16];
        const uint32_t object = uint32_t(next());
        const auto matrix = reinterpret_cast<ABI float* (*)(float*, uint32_t)>(original[0]);
        if (matrix(a, object) != a || g_asked != object) return fail("asked", 0, 0), c + 1;
        g_asked = 0;
        if (object_matrix(b, object) != b || g_asked != object) return fail("asked", 1, 0), c + 1;
        if (std::memcmp(a, b, sizeof a))
            for (int i = 0; i < 16; ++i) if (std::memcmp(a + i, b + i, 4) && !(std::isnan(a[i]) && std::isnan(b[i]))) return fail("matrix", a[i], b[i]), c + 1;
        // the component's functions
        const ComponentRef component = make_component(below(2));
        const uint8_t which = uint8_t(next());
        const BoneRange range{0, 0, 0, 0};
        Transform out;
        g_answer = next();
        reinterpret_cast<ABI void (*)(const ComponentRef*, uint32_t, Transform*)>(original[1])(&component, uint32_t(next()) << 8 | which, &out);
        const Seen r = g_seen;
        component_root(&component, which, &out);
        if (std::memcmp(&r, &g_seen, sizeof r)) return fail("component_root", r.which, g_seen.which), c + 1;
        const uint8_t any = reinterpret_cast<ABI uint8_t (*)(const ComponentRef*, const BoneRange*, uint32_t, Transform*)>(original[2])(
            &component, &range, uint32_t(next()) << 8 | which, &out);
        const Seen q = g_seen;
        g_answer = (g_answer & ~0xffull) | (uint8_t(g_answer) != 0);
        const bool ours = component_bones(&component, &range, which, &out);
        if (std::memcmp(&q, &g_seen, sizeof q) || ours != (any != 0)) return fail("component_bones", q.which, g_seen.which), c + 1;
        // the record
        const RenderObject render{uint32_t(next()), uint32_t(next()), {}, int32_t(below(40)) - 8};
        const bool more = below(2);
        g_used[0] = uint32_t(below(12)) * 0x10, g_used[1] = uint32_t(below(12)) * 0x10;
        g_size[0] = g_used[0] + 0x80 + uint32_t(below(2)) * 0x20, g_size[1] = g_used[1] + 0x50 + uint32_t(below(2)) * 0x20;
        static uint8_t memory[2][sizeof g_memory], frame[2][sizeof g_frame];
        std::string log[2];
        const void* at[2];
        for (int side = 0; side < 2; ++side) {
            std::memset(g_memory, 0xcd, sizeof g_memory), std::memset(g_frame, 0xab, sizeof g_frame);
            g_allocations = 0, g_log.clear();
            at[side] = side ? skinned_extract_make(&render, g_memory + 8, g_frame, more)
                            : reinterpret_cast<ABI SkinnedExtract* (*)(const RenderObject*, void*, uint8_t*, uint32_t)>(original[3])(
                                  &render, g_memory + 8, g_frame, uint32_t(next()) << 8 | uint32_t(more));
            log[side] = g_log;
            std::memcpy(memory[side], g_memory, sizeof g_memory), std::memcpy(frame[side], g_frame, sizeof g_frame);
        }
        if (at[0] != at[1] || log[0] != log[1] || std::memcmp(memory[0], memory[1], sizeof g_memory) ||
            std::memcmp(frame[0], frame[1], sizeof g_frame))
            return fail("skinned_extract_make", 0, 0), c + 1;
        // enhanced: no memory for one or the other
        g_size[below(more ? 2 : 1)] = 8, g_allocations = 0;
        if (skinned_extract_make_enhanced(&render, g_memory + 8, g_frame, more) ||
            reinterpret_cast<void**>(g_frame + 0x658)[render.skinned_index]) return fail("no memory", 0, 0), c + 1;
    }
    return 0;
}

uint64_t probe_enhanced() {
    static Drawn d;
    uint64_t frames = 0;
    double t = 1000;
    g_time = t;
    if (!draw(t += 1, d) || !exact(d, "the first tick")) return 0;
    // more frames than ticks, as many, fewer
    for (const double ratio : {144.0 / 30, 2.0, 240.0 / 30, 1000.0 / 30, 40.0 / 30, 33.0 / 30, 1.0, 29.0 / 30, 90.0 / 120, 0.5,
                               1.0 / 3, 0.2}) {
        for (int i = 0; i < int(2 * ratio) + 4; ++i, ++frames) if (!draw(t += 1 / ratio, d)) return 0;
        for (int i = 0; i < 300; ++i, ++frames)
            if (!draw(t += 1 / ratio, d) || !shows(d, t - 1, "not one tick behind the frame")) return 0;
        // a teleport: there at once, all of it, until the tick after
        const float speed = g_speed;
        t = std::floor(t) + 1, g_speed = 0.4f;  // (100 units and more, at these ticks)
        if (!draw(t, d) || !exact(d, "a teleport is slid over") || !draw(t += 0.5, d) || !exact(d, "a teleport is slid over")) return 0;
        if (!draw(t += 0.75, d) || !shows(d, t - 1, "after a teleport")) return 0;
        g_speed = speed, t = std::floor(t) + 1;
        if (!draw(t, d) || !draw(t += 1.25, d) || !shows(d, t - 1, "after a teleport back")) return 0;
        // another object in its place
        t = std::floor(t) + 1;
        if (!draw(t, d, 9 + 0x2000, 5 + 0x4000) || !exact(d, "another object is slid to")) return 0;
        if (!draw(t += 1.5, d, 9 + 0x2000, 5 + 0x4000) || !shows(d, t - 1, "the other object")) return 0;
        if (!draw(t += 0.1, d) || !exact(d, "and back")) return 0;
        // not drawn for a tick or more
        if (!draw(t += 1, d) || !shows(d, t - 1, "seen again")) return 0;
        g_ticks += 13, t += 13, g_time = t;
        if (!draw(t, d) || !exact(d, "not drawn for some ticks")) return 0;
    }
    return frames;
}

// Two independent render handles see identical poses. Give one a whole range
// and the other one bone per call, so that every lane has a scalar reference.
// Include untouched bones in the comparison to catch stores past the range.
uint64_t probe_bones() {
    Transform poses[2][256] = {};
    const ComponentRef component = make_component(true);
    g_answer = 1, g_used[0] = 0, g_size[0] = 0x200;
    g_ticks = 0xfffffff0u;
    g_seed = 156;
    uint64_t checked = 0;
    int first = 0, count = 0;
    for (int c = 0; c < 20000; ++c) {
        // Draw a range for several frames, then replace it with an overlapping
        // or disjoint one. Cross tick wrap and both sides of the 12-tick gap.
        if (c % 5 == 0) {
            first = int(below(128));
            count = int(below(257 - first));
            if (count == 256) ++first, --count;
            if (c % 50 == 0) first = 1, count = 255;
        }
        if (c % 5 == 1 || c % 5 == 3) ++g_ticks;
        if (c % 5 == 0) g_ticks += uint32_t(below(15));
        g_behind = c % 19 == 0 ? 0.0f : c % 7 == 0 ? 1.0f : real(0.0f, 1.0f);
        for (int j = first; j < first + count; ++j) {
            Transform& p = g_bones[j];
            p = random_place();
            for (float& v : p.position) v *= 0.001f;
            if (j % 11 == 0) p.position[0] = c % 2 ? 30.0f : 0.0f;
            if (j % 11 == 1) p.position[0] = c % 2 ? 8.0f : 0.0f, p.position[1] = p.position[2] = 0.0f;
            if (j % 11 == 2) p.rotation[1] = NAN;
            if (j % 11 == 3) p.position[2] = INFINITY;
            if (j % 11 == 4) for (float& v : p.rotation) v *= 1e-4f;
        }
        for (uint32_t side = 0; side < 2; ++side) {
            const RenderObject render{12 + side, uint32_t(c / 303), {}, 1};
            g_allocations = 0, g_log.clear();
            SkinnedExtract* r = skinned_extract_make_enhanced(&render, g_memory, g_frame, false);
            if (!r) return fail("no bone record", c, side), 0;
            r->bones = 256, r->bone = poses[side];
            const int step = side ? 1 : count;
            for (int j = first; j < first + count; j += step) {
                const BoneRange range{0, uint8_t(j), uint8_t(step), 0};
                if (!component_bones_enhanced(&component, &range, 0, r->bone + j)) return fail("no pose", c, side), 0;
            }
        }
        for (int i = 0; i < 256; ++i)
            if (std::memcmp(poses[0] + i, poses[1] + i, sizeof(Transform))) return fail("bone batch / index", c, i), 0;
        checked += count;
    }
    return checked;
}
}
