// The probe for verify_render_target_records.py: the reconstruction (engine/gfx/render_target_records.cpp)
// and a recorder for every callee of the record fills (00819f20, 0081a330) and releases (008183e0,
// 00818620). Recorders log their calls (pointers relative to the image) and return values that depend
// only on the case's seed; the ones that build a target or a T# write to it, as the originals do.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/render_target_records.h"
#include "device_lists.h"

namespace {
uint64_t g_log[1024];
uint32_t g_log_n;
uint64_t g_seed, g_image;

void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 1024) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) { return uint64_t(p) - g_image; }
uint64_t mix(uint64_t a, uint64_t b = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
void scribble(uint32_t* p, int words, uint64_t tag) {
    for (int i = 0; i < words; ++i) p[i] = uint32_t(mix(tag, i));
}

#define R D1_GAME_ABI
R void r81a0e0(uint16_t w, uint16_t h, uint16_t s, uint32_t code, uint32_t* cb, uint64_t addr, uint32_t flags) {
    log({1, w, h, s, code, rel(cb), addr, flags});
    scribble(cb, 11, 1);
}
R void r819f80(uint16_t w, uint16_t h, uint32_t code, uint32_t* db, uint64_t addr) {
    log({2, w, h, code, rel(db), addr});
    scribble(db, 12, 2);
}
R uint32_t rf7e4b0(uint32_t* db) { log({3, rel(db)}); return uint32_t(mix(3)); }
R void rf83530(uint32_t* t, uint32_t w, uint32_t h, uint32_t a, uint32_t b, uint32_t code, uint32_t surface, uint32_t c, uint32_t d) {
    log({4, rel(t), w, h, a, b, code, surface, c, d});
    scribble(t, 8, 4);
}
R uint32_t r079280(uint32_t* db) { log({5, rel(db)}); return uint32_t(mix(5)); }
R void rf841b0(uint32_t* t, uint64_t base) { log({6, rel(t), base}); t[0] ^= uint32_t(base); }
R void rf84200(uint32_t* t, uint32_t* db, uint32_t z) { log({7, rel(t), rel(db), z}); scribble(t, 8, 7); }
R int32_t r263ef0(uint32_t* cb) { log({8, rel(cb)}); return mix(8) % 3 ? int32_t(mix(9) % 5) : 0; }
R void rf83e80(uint32_t* t, uint32_t* cb, uint32_t z) { log({9, rel(t), rel(cb), z}); scribble(t, 8, 9); }
R void rf839e0(uint32_t* t, uint32_t v) { log({10, rel(t), v}); t[3] ^= v; }
R void r81a480(uint16_t w, uint16_t h, uint16_t s, uint32_t code, uint32_t* t, uint64_t addr, uint32_t flags) {
    log({11, w, h, s, code, rel(t), addr, flags});
    scribble(t, 8, 11);
}
R void r81c5a0(void* table, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) { log({12, rel(table), a, b, c, d, e}); }
R void r81a2b0(uint32_t* rec) { log({13, rel(rec)}); rec[0] ^= uint32_t(mix(13)) & 0x20000; }
R void r7e1510(uint64_t a, uint32_t* t) { log({14, a, rel(t)}); }
R void r81a5a0(uint32_t* rec) { log({15, rel(rec)}); rec[0] &= ~0x20000u; }
R void r81b830(void* table, uint32_t id) { log({16, rel(table), id}); }
R void r81bba0(void* table, uint32_t id) { log({17, rel(table), id}); }
R uint32_t r81be00(void* table, uint32_t key, const void* desc) {
    log({18, rel(table), key, uint64_t(desc)});
    return mix(18) % 4 ? uint32_t(mix(19) % 390) : 0;
}
R uint32_t r81b920(void* table, uint32_t a, uint32_t b, const void* desc) {
    log({19, rel(table), a, b, uint64_t(desc)});
    return mix(20) % 4 ? uint32_t(mix(21) % 390) : 0;
}
R void r81bfe0(void* table, uint32_t id) { log({20, rel(table), id}); }
R void r819f20(void* rec, const void* fmt) { log({21, rel(rec), uint64_t(fmt)}); }
R void r81a330(void* rec, const void* fmt) { log({22, rel(rec), uint64_t(fmt)}); }
R void r818890(uint32_t id) { log({23, id}); }
R uint32_t rf82690(const uint32_t* cb) { log({25, uint64_t(cb)}); return uint32_t(mix(25)); }
R uint32_t r057e60(const uint32_t* cb) { log({26, uint64_t(cb)}); return cb[0]; }
R void rf826f0(uint32_t* rt, const uint32_t* t, uint32_t z) { log({27, rel(t), z}); scribble(rt, 11, 27); }
R void rc2e290(uint32_t* rt, uint64_t base) { log({28, base}); rt[0] = uint32_t(base); }
R void r7e0040(void* device, const uint32_t* cb, const uint32_t* rt) {
    log({29, uint64_t(device), rel(cb)});
    for (int i = 0; i < 11; ++i) log({rt[i]});
}
R int32_t r_guard(uint8_t* g) { log({30, rel(g)}); return mix(30) % 8 != 0; }
R void r_guard_done(uint8_t* g) { log({31, rel(g)}); *g = 1; }
R uint32_t rf7e540(const uint32_t* t) { log({32, t[0]}); return uint32_t(mix(32)) & 0x3FFF; }
R uint32_t rf7d730(const uint32_t* f) { log({33, *f}); return uint32_t(mix(33)) & 0x7F; }
R uint32_t rf82b00(const uint32_t* t) { log({34, t[0]}); return uint32_t(mix(34)); }
R uint32_t rf82ad0(const uint32_t* t) { log({35, t[0]}); return uint32_t(mix(35)) & 0x3FFF; }
R uint64_t r_colour(uint16_t w, uint16_t h, uint16_t s, uint32_t code, uint32_t* t, uint64_t at, uint32_t flags) {
    log({36, w, h, s, code, at, flags}), scribble(t, 11, 36);
    return mix(36);
}
R uint64_t r_depth(uint16_t w, uint16_t h, uint32_t code, uint32_t* t, uint64_t at) { log({37, w, h, code, at}), scribble(t, 12, 37); return mix(37); }
R void r8199c0(void* set) { log({24, rel(set)}); static_cast<uint32_t*>(set)[1] ^= uint32_t(mix(24)); }
// (the region's set-up: its allocations, a slot's halves and quarters and the first records)
R uint64_t r_heap(uint64_t bytes, uint32_t id) { log({40, bytes, id}); return mix(40, bytes) & 0x7FFFFFFFFF; }
R uint64_t r_heap_b(uint64_t bytes, uint32_t id) { log({41, bytes, id}); return mix(41, bytes) & 0x7FFFFFFFFF; }
R uint64_t r_memory(uint16_t w, uint16_t h, uint16_t s, uint32_t kind, uint16_t flags, uint32_t* pitch) {
    log({42, w, h, s, kind, flags, pitch != nullptr});
    return mix(42, uint64_t(w) << 32 | uint64_t(h) << 16 | kind) & 0xFFFFFF;
}
R void r_slot_init(uint8_t* slot, const void* size, uint32_t type) { log({43, rel(slot), rel(size), type}); std::memset(slot, 0, 0xB8); }
R void r_slot(uint8_t* table, int32_t slot) { log({44, rel(table), uint64_t(slot)}); *reinterpret_cast<uint32_t*>(table + 0x155D8) += uint32_t(mix(44, slot)) & 0xFFFFFF; }
R void r_record(void* rec, uint32_t id, const void* desc, uint32_t n) { log({45, rel(rec), id, uint64_t(desc), n}); }
R uint64_t r_view(uint32_t id, const void* f) { log({46, id, uint64_t(f)}); return id; }
R uint64_t r_fill(uint32_t id, const void* f) { log({47, id, uint64_t(f)}); return id; }
#undef R
}  // namespace

namespace d1 {  // the enhanced overrides' native calls (P0089, P0090), logged 100 on
uint32_t reference() { return mix(100) % 4 ? uint32_t(mix(101)) & 0xFFFFF : ~0u; }
uint32_t native_render_target_filled(const NativeTargetFill& t) {
    log({100, t.id, t.width, t.height, t.slices, t.depth, t.format, t.memory});
    return reference();
}
uint32_t native_render_target_view(const NativeTargetFill& t, NativeTargetSource source) {
    log({101, t.id, t.width, t.height, t.slices, t.depth, t.format, t.memory, uint64_t(source)});
    return reference();
}
uint32_t native_display_record(uint32_t index, uint32_t w, uint32_t h) { log({102, index, w, h}); return reference(); }
void native_render_target_slice(uint32_t id, uint32_t slice) { log({103, id, slice}); }
void native_render_target_read_back(uint64_t device, uint32_t src, uint64_t memory, uint32_t pitch) { log({104, device, src, memory, pitch}); }
uint32_t g_screen[2];
void native_display_size(uint32_t& w, uint32_t& h) { w = g_screen[0], h = g_screen[1]; }
uint32_t native_render_target_binding(uint32_t) { return ~0u; }
uint32_t native_render_target_fill(uint32_t) { return ~0u; }
namespace engine::gfx {
D1_GAME_ABI void render_target_fill_enhanced(RenderTargetRecord*, const RenderTargetFormat*);
D1_GAME_ABI void render_target_fill_tsharp_enhanced(RenderTargetRecord*, const RenderTargetFormat*);
D1_GAME_ABI void render_target_select_slice_enhanced(RenderTargetRecord*, uint32_t);
D1_GAME_ABI uint64_t render_target_memory_enhanced(uint16_t, uint16_t, uint16_t, uint32_t, uint16_t, uint32_t*);
D1_GAME_ABI void render_target_display_enhanced(uint8_t*, const RenderTargetRegs*);
D1_GAME_ABI void render_target_read_back_enhanced(GfxDevice*, const RenderTargetRecord*);
D1_GAME_ABI void surface_region_create_enhanced(uint8_t*);
D1_GAME_ABI void surface_slot_place_enhanced(uint8_t*, int32_t);
D1_GAME_ABI void surface_table_init_enhanced(uint8_t*);
D1_GAME_ABI void scene_size_enhanced(uint16_t*);
D1_GAME_ABI bool view_size_limit_enhanced(uint16_t*, uint16_t*);
}  // namespace engine::gfx
}  // namespace d1

extern "C" {
uint64_t surface_hook(int i) {
    const void* fns[] = {(const void*)&r_heap, (const void*)&r_heap_b, (const void*)&r_memory, (const void*)&r_slot_init,
                         (const void*)&r_slot, (const void*)&r_record, (const void*)&r_view, (const void*)&r_fill};
    return uint64_t(fns[i]);
}
const void* surface_memory() { return (const void*)&d1::engine::gfx::render_target_memory_enhanced; }
const void* surface_slot_enhanced() { return (const void*)&d1::engine::gfx::surface_slot_place_enhanced; }
int view_limit(int enhanced, uint16_t* w, uint16_t* h) { return (enhanced ? d1::engine::gfx::view_size_limit_enhanced : d1::engine::gfx::view_size_limit)(w, h); }
void surface_screen(uint32_t w, uint32_t h) { d1::g_screen[0] = w, d1::g_screen[1] = h; }
void surface_call(int enhanced, int which, void* p, int32_t slot) {
    using namespace d1::engine::gfx;
    auto* t = static_cast<uint8_t*>(p);
    if (which == 0) (enhanced ? surface_region_create_enhanced : surface_region_create)(t);
    if (which == 1) (enhanced ? surface_slot_place_enhanced : surface_slot_place)(t, slot);
    if (which == 2) (enhanced ? surface_table_init_enhanced : surface_table_init)(t);
    if (which == 3) (enhanced ? scene_size_enhanced : scene_size)(static_cast<uint16_t*>(p));
}
uint32_t probe_reference() { return d1::reference(); }
void enhanced_fill(int which, void* rec, const void* arg) {
    using namespace d1::engine::gfx;
    auto* r = static_cast<RenderTargetRecord*>(rec);
    if (which == 0) render_target_fill_enhanced(r, static_cast<const RenderTargetFormat*>(arg));
    if (which == 1) render_target_fill_tsharp_enhanced(r, static_cast<const RenderTargetFormat*>(arg));
    if (which == 2) render_target_select_slice_enhanced(r, uint32_t(uint64_t(arg)));
    if (which == 3) render_target_read_back_enhanced(reinterpret_cast<GfxDevice*>(uint64_t(arg)), r);
}
void probe_display_device(void* device, void* globals, uint32_t w, uint32_t h, int32_t index) {
    auto* d = static_cast<d1::engine::gfx::GfxDevice*>(device);
    d->globals = static_cast<d1::engine::gfx::GfxGlobals*>(globals);
    d->display_width = w, d->display_height = h, d->globals->display_buffer = index;
}
void enhanced_display(void* table) { d1::engine::gfx::render_target_display_enhanced(static_cast<uint8_t*>(table), nullptr); }
uint64_t target_memory(int enhanced, uint32_t w, uint32_t h, uint32_t slices, uint32_t kind, uint32_t flags, uint32_t* pitch) {
    using namespace d1::engine::gfx;
    return (enhanced ? render_target_memory_enhanced : render_target_memory)(uint16_t(w), uint16_t(h), uint16_t(slices), kind, uint16_t(flags), pitch);
}
void recon_display(void* table, const void* target) {
    d1::engine::gfx::render_target_display(static_cast<uint8_t*>(table), static_cast<const d1::engine::gfx::RenderTargetRegs*>(target));
}
void recon_read_back(void* device, const void* rec) {
    d1::engine::gfx::render_target_read_back(static_cast<d1::engine::gfx::GfxDevice*>(device), static_cast<const d1::engine::gfx::RenderTargetRecord*>(rec));
}
uint64_t probe_hook(int i) {
    const void* fns[] = {(const void*)&r81a0e0, (const void*)&r819f80, (const void*)&rf7e4b0, (const void*)&rf83530,
                         (const void*)&r079280, (const void*)&rf841b0, (const void*)&rf84200, (const void*)&r263ef0,
                         (const void*)&rf83e80, (const void*)&rf839e0, (const void*)&r81a480, (const void*)&r81c5a0,
                         (const void*)&r81a2b0, (const void*)&r7e1510, (const void*)&r81a5a0, (const void*)&r81b830,
                         (const void*)&r81bba0, (const void*)&r81be00, (const void*)&r81b920, (const void*)&r81bfe0,
                         (const void*)&r819f20, (const void*)&r81a330, (const void*)&r818890, (const void*)&r8199c0,
                         (const void*)&rf82690, (const void*)&r057e60, (const void*)&rf826f0, (const void*)&rc2e290,
                         (const void*)&r7e0040,
                         (const void*)&r_guard, (const void*)&r_guard_done, (const void*)&rf7e540, (const void*)&rf7d730,
                         (const void*)&rf82b00, (const void*)&rf82ad0, (const void*)&r_colour, (const void*)&r_depth};
    return uint64_t(fns[i]);
}
void probe_case(uint64_t seed, uint64_t image) {
    g_seed = seed, g_image = image, g_log_n = 0;
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
void recon_fill(void* rec, const void* fmt) {
    d1::engine::gfx::render_target_fill(static_cast<d1::engine::gfx::RenderTargetRecord*>(rec),
                                        static_cast<const d1::engine::gfx::RenderTargetFormat*>(fmt));
}
void recon_fill_tsharp(void* rec, const void* fmt) {
    d1::engine::gfx::render_target_fill_tsharp(static_cast<d1::engine::gfx::RenderTargetRecord*>(rec),
                                               static_cast<const d1::engine::gfx::RenderTargetFormat*>(fmt));
}
uint64_t recon_release(uint32_t id) { return d1::engine::gfx::render_target_release(id); }
uint64_t recon_release_b(uint32_t id) { return d1::engine::gfx::render_target_release_b(id); }
void recon_release_c(uint32_t id) { d1::engine::gfx::render_target_release_c(id); }
uint64_t recon_copy(uint32_t id) { return uint64_t(d1::engine::gfx::render_target_copy_tsharp(id)); }
uint64_t recon_copy_in(void* table, uint32_t id) { return uint64_t(d1::engine::gfx::render_target_copy_tsharp_in(static_cast<uint8_t*>(table), id)); }
void recon_set(void* table, void* set, uint32_t d, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3) {
    d1::engine::gfx::render_target_set_from_records(static_cast<uint8_t*>(table), static_cast<d1::engine::gfx::RenderTargetSet*>(set), d, c0, c1, c2, c3);
}
uint32_t recon_allocate(uint32_t key, const void* desc) {
    return d1::engine::gfx::render_target_allocate(key, static_cast<const d1::engine::gfx::RenderTargetDescriptor*>(desc));
}
uint32_t recon_allocate_b(uint32_t a, uint32_t b, const void* desc) {
    return d1::engine::gfx::render_target_allocate_b(a, b, static_cast<const d1::engine::gfx::RenderTargetDescriptor*>(desc));
}
}
