// The native backend's per-device draw state (context.h), and the setters' pushes (device_lists.h).
#include "context.h"
#include "render_targets.h"
#include "samplers.h"
#include "vertex_layouts.h"
#include "../../src/device_lists.h"
#include "../render_api.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <unordered_map>

namespace d1 { void log(const char* fmt, ...); }
namespace d1::ng {
// A texture the engine made itself (its object a description alone, its bytes written where it names): made
// native now, from the bytes there, and the object marked with its id as an asset's is (renderer/textures.cpp).
void engine_texture_write(const void* obj, const uint8_t* src, uint32_t stride, uint32_t row_bytes, uint32_t rows);
bool engine_texture_create(void* obj, uint32_t handle, uint32_t format, uint32_t width, uint32_t height, uint32_t mips);
}  // namespace d1::ng

namespace d1::nb {
namespace {
// The native texture an engine texture object carries (renderer/textures.cpp: word 0 the id, word 1's
// base-high byte 0xD1), 0 for any other object (render targets, the engine's CPU-written textures).
uint32_t engine_texture_id(const void* obj) {
    uint32_t w[2];
    std::memcpy(w, obj, 8);
    return (w[1] & 0xFF) == 0xD1 ? w[0] : 0;
}
// The render-target fill that a target record's sampled part (or a copy of it) names: word 7, 0xD2 << 24 | fill << 8 | id
// (render_targets.h); kNoFill for any other object.
uint32_t record_ref(const void* tsharp) {
    uint32_t w7;
    std::memcpy(&w7, static_cast<const uint8_t*>(tsharp) + 28, 4);
    return (w7 >> 24) == 0xD2 && (w7 & 0xFF) < kRecords ? w7 & 0xFFFFF : kNoFill;
}
}  // namespace
void ContextState::changed(unsigned what, uint32_t slots) {
    due |= what;
    if (what & ng::kBindStreams) due_streams |= slots;
    if (what & ng::kBindTextures) due_textures |= slots;
    if (what & ng::kBindShaders) due_textures = ~0u;  // (the slots its programs read)
}
ContextState& context(uint64_t device) {
    thread_local uint64_t last_dev = 0;
    thread_local ContextState* last = nullptr;
    if (device == last_dev && last) return *last;
    static std::mutex m;
    static std::unordered_map<uint64_t, ContextState*> all;
    std::lock_guard lk(m);
    auto& c = all[device];
    if (!c) c = new ContextState;
    last_dev = device, last = c;
    return *c;
}
}  // namespace d1::nb

namespace d1 {
using nb::context;
void native_ctx_shaders(uint64_t device, const void* vs, const void* ps) {
    auto& c = context(device);
    auto& d = c.bound;
    if (d.vs == vs && d.ps == ps) return;
    d.vs = static_cast<const uint8_t*>(vs), d.ps = static_cast<const uint8_t*>(ps);
    c.changed(ng::kBindShaders);
}
void* native_vertex_layout_create(const void* elements, int32_t count, const uint32_t* strides) {
    return nb::make_vertex_layout(elements, count, strides);
}
void native_vertex_layout_destroy(void* layout) { nb::free_vertex_layout(static_cast<nb::VertexLayout*>(layout)); }
void native_ctx_layout(uint64_t device, const void* layout) {
    auto& c = context(device);
    c.layout = uint64_t(layout), c.changed(ng::kBindStreams);  // (the engine's setter skips the one it has)
}
}  // namespace d1
namespace d1::nb {
namespace {
// The draw's stage for an engine stage (GNM 2: vertex, 1: pixel; -1: one no draw reads).
int draw_stage(uint32_t stage) { return stage == 2 ? 0 : stage == 1 ? 1 : -1; }
// A texture slot as the engine bound it: an engine texture (the native texture's id its object carries),
// a render-target fill (the fill it names, read through the view the fill was made with), an object
// naming nothing native (bound, read as the placeholder: a blocker at the resolve), or nothing. False: the
// slot names what it named.
bool set_texture(ContextState& c, uint32_t stage, uint32_t slot, uint64_t obj) {
    const int s = draw_stage(stage);
    if (s < 0) return false;
    auto& d = c.bound;
    const uint16_t bit = uint16_t(1u << slot);
    const uint32_t id = obj >= 0x10000 ? engine_texture_id(reinterpret_cast<const void*>(obj)) : 0;
    const uint32_t ref = id || obj < 0x10000 ? kNoFill : record_ref(reinterpret_cast<const void*>(obj));
    if (d.tex_native[s][slot] == id && d.tex_ref[s][slot] == ref && bool(d.tex_mask[s] & bit) == (obj >= 0x10000)) return false;
    d.tex_native[s][slot] = id, d.tex_ref[s][slot] = ref;
    d.tex_mask[s] = obj >= 0x10000 ? d.tex_mask[s] | bit : d.tex_mask[s] & uint16_t(~bit);
    d.tex_rtv[s][slot] = ref != kNoFill ? view(ref & 0xFF, ref >> 8) : 0;
    d.tex_target[s][slot] = ref != kNoFill ? image_of(ref) : 0;
    return true;
}
bool set_sampler(ContextState& c, uint32_t stage, uint32_t slot, uint64_t obj) {
    const int s = draw_stage(stage);
    if (s < 0) return false;
    auto& d = c.bound;
    const auto* const sampler = obj >= 0x10000 ? reinterpret_cast<const uint32_t*>(obj) : nullptr;
    if (sampler && sampler[3] != kNativeSampler) {
        static std::atomic<uint32_t> told{0};
        if (told++ < 8) log("native renderer: BLOCKER: a sampler set that was not made when it loaded (%#llx)", (unsigned long long)obj);
        return false;
    }
    const uint32_t pair = sampler ? sampler[0] : 0;
    if (d.smp_lin[s][slot] == uint16_t(pair) && d.smp_near[s][slot] == uint16_t(pair >> 16)) return false;
    d.smp_lin[s][slot] = uint16_t(pair), d.smp_near[s][slot] = uint16_t(pair >> 16);
    return true;
}
}  // namespace
}  // namespace d1::nb
namespace d1 {
using nb::context;
void native_ctx_texture(uint64_t device, uint32_t stage, uint32_t slot, const void* texture) {
    if (stage >= 7 || slot >= 16) return;
    if (auto& c = context(device); nb::set_texture(c, stage, slot, uint64_t(texture)))
        c.changed(ng::kBindTextures, 1u << (nb::draw_stage(stage) * 16 + slot));
}
void native_ctx_sampler(uint64_t device, uint32_t stage, uint32_t slot, const void* sampler) {
    if (stage >= 7 || slot >= 16) return;
    if (auto& c = context(device); nb::set_sampler(c, stage, slot, uint64_t(sampler)))
        c.changed(ng::kBindTextures, 1u << (nb::draw_stage(stage) * 16 + slot));
}
void native_ctx_textures_clear(uint64_t device) {
    auto& c = context(device);
    bool changed = false;
    for (uint32_t st : {1u, 2u})
        for (uint32_t i = 0; i < 16; ++i) changed |= nb::set_texture(c, st, i, 0), changed |= nb::set_sampler(c, st, i, 0);
    if (changed) c.changed(ng::kBindTextures);
}
void native_ctx_viewport(uint64_t device, const uint32_t* xywh, float zmin, float zmax) {
    auto& c = context(device);
    auto& d = c.bound;
    const int32_t vp[4] = {int32_t(xywh[0]), int32_t(xywh[1]), int32_t(xywh[2]), int32_t(xywh[3])};
    if (!std::memcmp(d.vp, vp, sizeof vp) && d.znear == zmin && d.zfar == zmax) return;
    std::memcpy(d.vp, vp, sizeof vp), d.znear = zmin, d.zfar = zmax;
    c.changed(ng::kBindViewport);
}
void native_ctx_raster(uint64_t device, uint32_t preset) {
    if (auto& c = context(device); c.raster != preset) c.raster = preset, c.changed(ng::kBindFixed);
}
void native_ctx_fixed(uint64_t device, const NativeFixedState* state) {
    if (auto& c = context(device); std::memcmp(&c.fixed, state, sizeof *state) != 0) c.fixed = *state, c.changed(ng::kBindFixed);
}
void native_ctx_depth_bounds(uint64_t device, float lo, float hi) {
    auto& c = context(device);
    if (c.bound.depth_bounds[0] == lo && c.bound.depth_bounds[1] == hi) return;
    c.bound.depth_bounds[0] = lo, c.bound.depth_bounds[1] = hi;
    c.changed(ng::kBindFixed);
}
void native_ctx_draws_on(uint64_t device, uint8_t on) { context(device).draws_on = on; }
void native_ctx_context(uint64_t device, const void* c) { context(device).engine_context = uint64_t(c); }
bool native_engine_texture_described(const void* object) { return nb::engine_texture_id(object) != 0; }
bool native_texture_named(const void* object) { return nb::engine_texture_id(object) != 0 || nb::record_ref(object) != nb::kNoFill; }
bool native_render_target_bound(uint32_t reference) { return nb::image_of(nb::fill_ref_of(reference) & 0xFFFFF) != 0; }
bool native_engine_texture_create(void* object, uint32_t handle, uint32_t format, uint32_t width, uint32_t height,
                                  uint32_t mips) {
    return ng::engine_texture_create(object, handle, format, width, height, mips);
}
void native_engine_texture_freed(const void* object) { ng::engine_textures_released(0, object); }
void native_engine_texture_write(const void* object, const uint8_t* src, uint32_t stride, uint32_t row_bytes, uint32_t rows) {
    ng::engine_texture_write(object, src, stride, row_bytes, rows);
}
void native_ctx_resources(uint64_t device, const void* textures, const void* samplers) {
    auto& c = context(device);
    const auto* t = static_cast<const uint64_t*>(textures);
    const auto* sm = static_cast<const uint64_t*>(samplers);
    bool changed = false;
    for (uint32_t st : {1u, 2u}) {  // (the stages a draw has)
        const int s = nb::draw_stage(st);
        for (uint32_t i = 0; i < 16; ++i) {
            if (t[st * 16 + i] >= 0x10000 || c.bound.tex_mask[s] >> i & 1) changed |= nb::set_texture(c, st, i, t[st * 16 + i]);
            if (sm[st * 16 + i] || c.bound.smp_lin[s][i] || c.bound.smp_near[s][i]) changed |= nb::set_sampler(c, st, i, sm[st * 16 + i]);
        }
    }
    if (changed) c.changed(ng::kBindTextures);
}
void native_ctx_index(uint64_t device, uint32_t handle, const void* object) {
    auto& ds = context(device);
    if (ds.index_handle == handle && ds.index_object == uint64_t(object)) return;
    ds.index_handle = handle, ds.index_object = uint64_t(object);
    ds.changed(ng::kBindIndex);
}

}  // namespace d1
