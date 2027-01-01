// The probe for verify_mesh_draw.py: mesh_draw (00845f10) against the original, and its enhanced override (P0148, P0158).
// Meshes, their tags and the flags are the probe's; the integrated pass also runs the actual visibility filters.
#include <climits>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "engine/gfx/mesh_visibility.h"

#include "backend/latch_row.h"
#include "device_lists.h"
#include "engine/gfx/device_context.h"
#include "engine/gfx/mesh_draw.h"

using namespace d1::engine::gfx;
namespace d1::engine::gfx {
D1_GAME_ABI uint64_t mesh_draw_enhanced(const Mesh*, RenderContext*, uint64_t, const uint8_t*, uint32_t, const void*, const void*, const uint8_t*,
                                        uint32_t, uint8_t);
}

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint32_t below(uint32_t n) { return uint32_t(next() % n); }

// The separate timing harness disables recording and hashing while it times the draw loop.
bool g_record = true;
std::string g_log, g_report;
// In the integrated pass, save a small batch of device traces with the
// original filters, then replay the same meshes with the PC filters.
int g_filter_phase;
std::vector<std::string> g_traces;
MeshVisibilityBit g_bits[2048];
uint8_t g_visible[65536], g_occluders[65536];
alignas(64) uint8_t g_transform[64], g_constants[64];
bool g_pending;  // (a constant buffer handed out, its contents not written yet)
uint64_t g_case;
uint32_t sum(const void* p, size_t n) {
    if (!g_record) return 0;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 16777619u;
    return h;
}
void settle() {
    char b[16];
    if (g_pending) g_pending = false, std::snprintf(b, sizeof b, "%08x;", sum(g_constants, 64)), g_log += b;
}
void note(const char* f, ...) {
    if (!g_record) return;
    settle();
    char b[200];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b;
}

// ---- tags: element i of pool 0 lies at i * 0x10, and says how far before it its data is
alignas(16) uint8_t g_elements[0x2000 * 0x10];
alignas(16) uint8_t g_pools[0x400 * 0x40];
const uint8_t* g_pool_pointer = g_pools;
int32_t g_tags;
int32_t make_tag(const void* data) {
    const int32_t h = g_tags++;
    const uint64_t distance = uint64_t(g_elements + h * 0x10) - uint64_t(data);
    std::memcpy(g_elements + h * 0x10 + 8, &distance, 8);
    return h;
}
alignas(16) uint8_t g_data[1 << 20];
size_t g_used;
template <class T>
T* make(size_t n) {
    g_used = (g_used + 63) & ~size_t(63);
    T* p = reinterpret_cast<T*>(g_data + g_used);
    g_used += n * sizeof(T);
    return p;
}
void point(TagArray& a, const void* data, int64_t n) { a.count = n, a.offset = data ? int64_t(data) - int64_t(&a.offset) - 0x10 : 0; }

// The known prefix ends at 0x15d0. mesh_draw also reads 0x15d1 and clears 0x15d4.
struct MeshContext : RenderContext { uint8_t tail[8]; } g_context;
alignas(16) uint8_t g_device[0x3000];
uint8_t g_renderer[0x20000];
int32_t g_scope;
#ifdef D1_DX12
const uint8_t* bound_material;
int patch_calls, stale_topologies;
bool dx12_run;
#endif

// ---- recorders
#define R D1_GAME_ABI
#define DEV(d) int((uint8_t*)(d) - g_device)
R void* r82b940(RenderContext* c, uint32_t id, uint64_t n) { note("block %d %u %llu;", c == &g_context, id, (unsigned long long)n); return g_transform; }
R void r82b900(RenderContext*, const uint32_t* v) { note("scope %u;", *v); }
R void* r_copy(void* d, const void* s, size_t n) { return std::memcpy(d, s, n); }
void change(uint8_t* of, int count, uint32_t by) {  // (what is seen changes the flags)
    for (int i = 0; i < count && i < 600; ++i)
        if ((i * 7 + by + g_case) % 5 == 0) of[i] |= 0x80;
        else if ((i + by) % 11 == 0) of[i] = uint8_t(of[i] & 0x7f);
}
R void r844d00(const Mesh* mesh, const void* a, const void* b, uint32_t mask, uint8_t* of) { note("seen %p %p %x %08x;", a, b, mask, 0); change(of, mesh->flag_count, 1); }
R void r844e40(const Mesh* mesh, const void* a, const void* b, uint32_t mask, uint8_t* of) { note("occluded %p %p %x;", a, b, mask); change(of, mesh->flag_count, 2); }
R uint64_t r82e420(int32_t layout) { note("layout %d;", layout); return uint64_t(layout) + 0x100; }
R void r7deb70(void* d, uint64_t layout, uint32_t z) { note("set layout %d %llx %u;", DEV(d), (unsigned long long)layout, z); }
R uint64_t r82b850(RenderContext*, const uint8_t* s) {
#ifdef D1_DX12
    bound_material = s;
#endif
    note("shaders %d %08x;", int(s - g_data), sum(g_transform, 64)); return 0xabcdef00u | ((s[1] + g_case) % 9 != 0); }
R uint64_t r82b8a0(RenderContext*, const uint8_t* s) {
#ifdef D1_DX12
    bound_material = s;
#endif
    note("resources %d %08x;", int(s - g_data), sum(g_transform, 64)); return 0xabcdef00u | ((s[1] + g_case) % 7 != 0); }
R void r7dee30(void* d, int32_t h) { note("indices %d %d;", DEV(d), h); }
R void r7dec20(void* d, int32_t h, uint32_t s, uint32_t o, uint32_t n) { note("stream %d %d %u %u %u;", DEV(d), h, s & 0xffff, o, n); }
R void r7e0f70(void* d, uint32_t v) { note("stencil %d %u;", DEV(d), v & 0xff); }
R void r7e10e0(void* d, uint32_t v, uint32_t m) { note("reference %d %u %u;", DEV(d), v & 0xff, m & 0xff); }
R void* r82cb90(int32_t i) { return i == 9 && g_scope != -1 ? const_cast<uint8_t*>(g_elements + g_scope * 0x10 - *reinterpret_cast<uint64_t*>(g_elements + g_scope * 0x10 + 8)) : nullptr; }
R void r81fe10(RenderContext*, const uint8_t* scope, void* d) { note("constants %d 2 %u 64;", DEV(d), *reinterpret_cast<const uint32_t*>(scope + 0x120)), note("%08x;", sum(g_transform, 64)); }
R void r7e15d0(void* d, uint32_t prim, uint64_t z, uint32_t first, uint32_t count, uint32_t a, uint32_t b, uint32_t e) {
#ifdef D1_DX12
    // A skipped extra stream can leave the reference using the previous
    // topology with a new material. Count those separately. The DX12 trace
    // must select the currently bound material without any adjustment.
    if (!dx12_run) {
        const bool patch = (bound_material[8] & 0xfe) == 4;
        if (patch != (prim == 0x12)) {
            ++stale_topologies;
            prim = patch ? 0x12 : 3;
            if (patch && !g_renderer[0x191f4]) return;
        }
    } else if (prim != 0x12 && (bound_material[8] & 0xfe) == 4) note("missing patch draw;");
#endif
    a = b = 0;  // (the original indexed draw ignores these two mesh LOD arguments)
    note("draw %d %u %llu %u %u %u %u %u %08x;", DEV(d), prim, (unsigned long long)z, first, count, a, b, e, sum(g_transform, 64));
}
R void r7de460(void* d, uint32_t a, uint32_t b) { note("back %d %u %u;", DEV(d), a, b); }
R void r82b930(RenderContext*) { note("scope end;"); }
R void r82ba20(RenderContext*, uint32_t id, uint64_t n) { note("block end %u %llu;", id, (unsigned long long)n); }
uint64_t g_guard = 0x5151515151515151;
}  // namespace
#ifdef D1_DX12
extern "C" int probe_stale_topologies() { return stale_topologies; }
extern "C" int probe_patch_draws() { return patch_calls; }
namespace d1 {
void native_draw_indexed_patch(uint64_t d, uint32_t tag, uint32_t first, uint32_t count) {
    const auto* element = g_elements + (tag & 0x1fff) * 0x10;
    const auto* material = reinterpret_cast<const uint8_t*>(uint64_t(element) - *reinterpret_cast<const uint64_t*>(element + 8));
    if (material != bound_material || (material[8] & 0xfe) != 4 || !g_renderer[0x191f4])
        note("incorrect patch material %d %d type %d %d enabled %u;", int(material - g_data), int(bound_material - g_data), material[8], bound_material[8], g_renderer[0x191f4]);
    ++patch_calls;
    r7e15d0(reinterpret_cast<void*>(d), 0x12, 0, first, count, 0, 0, 0);
}
}
#endif
namespace d1 {
uint64_t native_alloc_constants(uint64_t d, uint32_t stage, uint32_t slot, uint32_t bytes) {
    note("constants %d %u %u %u;", DEV(d), stage, slot, bytes);
    return g_pending = true, uint64_t(g_constants);
}
// Draws handed over together (P0236): what each is by itself.
uint32_t together_calls, together_draws;
void native_draw_indexed_matrices(uint64_t d, uint32_t prim, int32_t first, uint32_t count, uint32_t slot, const void* const* matrix, uint32_t n, uint64_t) {
    ++together_calls, together_draws += n;
    for (uint32_t i = 0; i < n; ++i) {
        std::memcpy(g_transform, matrix[i], 64);
        std::memcpy(reinterpret_cast<void*>(native_alloc_constants(d, 2, slot, 64)), matrix[i], 64);
        r7e15d0(reinterpret_cast<void*>(d), prim, 0, uint32_t(first), count, 0, 0, 0);
    }
}
}  // namespace d1

extern "C" {
uint32_t probe_together(uint32_t* draws) { return *draws = d1::together_draws, d1::together_calls; }
uint64_t probe_override(uint64_t va) {
    for (auto* f = d1::reconstructed_head(); f; f = f->next)
        if (f->va == va && f->enhanced) return uint64_t(f->fn);
    return 0;
}
void probe_filter_phase(int phase) {
    g_filter_phase = phase;
    if (phase != 2) g_traces.clear();
}
uint64_t probe_fn(int i) {
    const void* f[] = {(void*)&r82b940, (void*)&r82b900, (void*)&r_copy,  (void*)&r844d00, (void*)&r844e40, (void*)&r82e420, (void*)&r7deb70,
                       (void*)&r82b850, (void*)&r82b8a0, (void*)&r7dee30, (void*)&r7dec20, (void*)&r7e0f70, (void*)&r7e10e0, (void*)&r82cb90,
                       (void*)&r81fe10, (void*)&r7e15d0, (void*)&r7de460, (void*)&r82b930, (void*)&r82ba20, (void*)&g_guard};
    return uint64_t(f[i]);
}
const char* probe_report() { return g_report.c_str(); }

uint64_t probe_run(uint64_t original, uint64_t seed, uint64_t cases, uint64_t* draws) {
    g_seed = seed;
    const uint8_t* elements = g_elements;
    const uint32_t stride = 0x10;
    const int32_t all = -1;
    std::memcpy(g_pools + 0x10, &elements, 8), std::memcpy(g_pools + 0x30, &stride, 4), std::memcpy(g_pools + 0x34, &all, 4);
    d1::image_global<const uint8_t* const*>(0x01a238a0) = &g_pool_pointer;
    static uint8_t objects[64 * 0x40];
    d1::image_global<const uint8_t*>(0x02709938) = objects, d1::image_global<uint32_t>(0x02709940) = 0x40;
    if (g_filter_phase) {
        for (auto& b : g_visible) b = uint8_t(next());
        for (auto& b : g_occluders) b = uint8_t(next());
    }
    for (g_case = 0; g_case < cases; ++g_case) {
        g_tags = 0, g_used = 0;
        for (auto& x : objects) x = uint8_t(next());
        for (int i = 0; i < 64; ++i) if (below(3) == 0) std::memset(objects + i * 0x40 + 8, 0xff, 4);
        g_context.device = reinterpret_cast<GfxDevice*>(g_device);
#ifdef D1_DX12
        g_context.device->flag_26 = 1;
#endif
        for (size_t i : {0x25b8, 0x25e8}) g_device[i] = uint8_t(next());
        uint8_t* const c = reinterpret_cast<uint8_t*>(&g_context);
        c[0x15d1] = uint8_t(next()), g_renderer[0x191f4] = uint8_t(below(2));
        const void* occluders = below(2) ? (g_filter_phase ? g_occluders : g_renderer) : nullptr;
        std::memcpy(g_renderer + 0x1fba8, &occluders, 8);
        uint8_t* const scope = make<uint8_t>(0x130);
        for (int i = 0; i < 0x130; ++i) scope[i] = uint8_t(next());
        g_scope = below(12) ? make_tag(scope) : -1;
        (&d1::image_global<int32_t>(0x02707ef0))[9] = g_scope;

        Mesh& mesh = *make<Mesh>(1);
        std::memset(static_cast<void*>(&mesh), 0, sizeof mesh);
        const uint32_t instances = 1 + below(below(4) ? 60 : 1900);
        mesh.flag_count = int32_t(instances);
        mesh.extra = below(2);
        float* const transforms = make<float>(16 * 700);
        for (int i = 0; i < 16 * 700; ++i) transforms[i] = float(below(1000));
        mesh.transforms = make_tag(transforms);
        const uint32_t pass = below(3) == 0 ? 0 : below(4) == 0 ? 0xc : below(16);
        for (int i = 0; i < 5; ++i) mesh.pass[i].pass = int8_t(20 + i);
        const int which = int(below(6));  // (5: none)
        if (which < 5) mesh.pass[which].pass = int8_t(pass);
        auto& made = mesh.pass[which % 5];
        const int tags = int(below(4));
        int32_t* const list = make<int32_t>(4);
        point(made.parts, list, tags);
        for (int t = 0; t < tags; ++t) {
            MeshParts& p = *make<MeshParts>(1);
            const int parts = int(below(below(3) ? 12 : 300));
            auto* const material = make<MeshMaterial>(4);
            auto* const stream = make<MeshStream>(6);
            auto* const part = make<MeshPart>(size_t(parts) + 1);
            for (int i = 0; i < 4; ++i) {
                uint8_t* const shaders = make<uint8_t>(16);
                shaders[1] = uint8_t(next()), shaders[8] = uint8_t(1 + below(6));
                material[i].layout = int8_t(below(256)), material[i].shaders = below(9) ? make_tag(shaders) : -1;
            }
            for (int i = 0; i < 6; ++i) {
                uint8_t* const buffer = make<uint8_t>(0x40);
                for (int k = 0; k < 0x40; ++k) buffer[k] = uint8_t(next());
                stream[i].vertices[0] = make_tag(buffer), stream[i].vertices[1] = below(2) ? make_tag(buffer) : -1, stream[i].indices = make_tag(buffer);
                stream[i].kind = uint8_t(below(10)), stream[i].first = below(100000), stream[i].count = below(3000);
            }
            uint32_t m = 0, s = 0;
            for (int i = 0; i < parts; ++i) {
                if (below(4) == 0) m = below(4);
                if (below(3) == 0) s = below(6);
                MeshPart& q = part[i];
                q.instances = uint16_t(below(10) ? 1 + below(8) : below(200));
                if (q.instances > instances) q.instances = uint16_t(instances);
                q.flags = uint16_t(below(instances - q.instances + (q.instances ? 1 : 0)));
                q.material = uint16_t(m), q.layout = uint16_t(m & 1), q.stream = uint16_t(s), q.transform = uint16_t(below(400));
                q.material_lod = uint16_t(next()), q.unknown_0e = uint16_t(next());
                q.extra = below(3) ? INT32_MIN : int32_t(below(4000)) - 2000, q.extra_stride = int32_t(below(100));
            }
            point(p.materials, material, 4), point(p.streams, stream, 6), point(p.parts, parts ? part : nullptr, parts);
            list[t] = make_tag(&p);
        }
        uint8_t* const flags = make<uint8_t>(2048);
        const uint32_t hidden = below(3);
        for (int i = 0; i < 2048; ++i) flags[i] = uint8_t(below(4) < hidden ? 0x1f : (next() & 0xe0) | below(14));
        const uint32_t object = below(64) | below(8) << 13;
        const uint8_t occlusion = uint8_t(below(2));
        // (off: 007e15d0 draws nothing; its calls are the same. DX12's patches look at it where they are drawn)
        [[maybe_unused]] const bool draws_on = below(8) != 0;
#ifdef D1_DX12
        reinterpret_cast<GfxDevice*>(g_device)->flag_26 = true;
#else
        reinterpret_cast<GfxDevice*>(g_device)->flag_26 = draws_on;
#endif

        const void* state = flags + 1;
        const void* visible = flags + 2;
        if (g_filter_phase) {
            for (uint32_t i = 0; i < instances; ++i)
                g_bits[i] = {uint16_t(next()), uint8_t(1u << below(8)), 0};
            state = g_bits;
            visible = g_visible;
        }
        const auto run = [&](auto f) {
#ifdef D1_DX12
            dx12_run = f == mesh_draw_enhanced;
#endif
            g_log.clear(), g_pending = false, std::memset(g_transform, 0, 64), c[0x15d4] = 0x77;
            const uint64_t r = f(&mesh, &g_context, 0, flags, pass, state, visible, g_renderer, object, occlusion);
            note("= %llu %d", (unsigned long long)r, c[0x15d4]);
            return g_log;
        };
        const std::string a = run(reinterpret_cast<R uint64_t (*)(const Mesh*, RenderContext*, uint64_t, const uint8_t*, uint32_t, const void*, const void*,
                                                                   const uint8_t*, uint32_t, uint8_t)>(original));
        if (g_filter_phase == 1) g_traces.push_back(a);
        if (g_filter_phase == 2 && (g_case >= g_traces.size() || g_traces[g_case] != a)) {
            g_report = "device trace changed after installing the enhanced mesh filters";
            return g_case + 1;
        }
        for (int e = 0; e < 2; ++e) {
            const std::string b = run(e ? mesh_draw_enhanced : mesh_draw);
            if (a == b) continue;
            size_t at = 0;
            while (at < a.size() && at < b.size() && a[at] == b[at]) ++at;
            at = at > 60 ? at - 60 : 0;
            g_report = std::string(e ? "enhanced: " : "faithful: ") + a.substr(at, 220) + "  /  " + b.substr(at, 220);
            return g_case + 1;
        }
        for (size_t i = a.find("draw "); i != std::string::npos; i = a.find("draw ", i + 1)) ++*draws;
    }
    return 0;
}
}
