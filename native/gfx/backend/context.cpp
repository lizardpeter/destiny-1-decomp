// The native backend's per-device draw state (context.h), and the setters' pushes (device_lists.h).
#include "context.h"
#include "render_targets.h"
#include "../../src/device_lists.h"
#include "../nrender.h"

#include <cstring>
#include <mutex>
#include <unordered_map>

namespace d1::ng {
// A texture the engine made itself (its object a description alone, its bytes written where it names): made
// native now, from the bytes there, and the object marked with its id as an asset's is (engine_textures.inc).
void engine_texture_made(void* obj, uint32_t handle);
void engine_texture_write(const void* obj, const uint8_t* src, uint32_t stride, uint32_t row_bytes, uint32_t rows);
}  // namespace d1::ng

namespace d1::nb {
namespace {
// The native texture an engine texture object carries (engine_textures.inc: word 0 the id, word 1's
// base-high byte 0xD1), 0 for any other object (render targets' T#s, the engine's CPU-written textures).
uint32_t engine_texture_id(const void* obj) {
    uint32_t w[2];
    std::memcpy(w, obj, 8);
    return (w[1] & 0xFF) == 0xD1 ? w[0] : 0;
}
// The render-target fill a record's T# (or a copy of it) names: word 7, 0xD2 << 24 | fill << 8 | id
// (render_targets.h); kNoFill for any other T#.
uint32_t record_ref(const void* tsharp) {
    uint32_t w7;
    std::memcpy(&w7, static_cast<const uint8_t*>(tsharp) + 28, 4);
    return (w7 >> 24) == 0xD2 && (w7 & 0xFF) < kRecords ? w7 & 0xFFFFF : kNoFill;
}
}  // namespace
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
    auto& ds = context(device);
    ds.vs = static_cast<const uint8_t*>(vs), ds.ps = static_cast<const uint8_t*>(ps);
}
void native_ctx_layout(uint64_t device, const void* layout) {
    auto& c = context(device);
    c.layout = uint64_t(layout), c.streams_dirty = true;
}
void native_ctx_streams_reset(uint64_t device, uint32_t offset) {
    auto& ds = context(device);
    for (int i = 0; i < 32; ++i) ds.stream_handle[i] = 0xFFFFFFFFu, ds.stream_offset[i] = offset;
    ds.streams_dirty = true;
}
void native_ctx_texture(uint64_t device, uint32_t stage, uint32_t slot, const void* texture) {
    if (stage >= 7 || slot >= 16) return;
    auto& c = context(device);
    c.tex[stage][slot] = uint64_t(texture);
    c.tex_id[stage][slot] = uint64_t(texture) >= 0x10000 ? nb::engine_texture_id(texture) : 0;
    c.tex_ref[stage][slot] = c.tex_id[stage][slot] || uint64_t(texture) < 0x10000 ? nb::kNoFill : nb::record_ref(texture);
    c.tex_dirty[stage] |= uint16_t(1u << slot);
}
void native_ctx_sampler(uint64_t device, uint32_t stage, uint32_t slot, const void* sampler) {
    if (stage >= 7 || slot >= 16) return;
    auto& c = context(device);
    c.smp[stage][slot] = uint64_t(sampler);
    c.smp_pair[stage][slot] = uint64_t(sampler) >= 0x10000 ? ng::engine_sampler(static_cast<uint32_t*>(const_cast<void*>(sampler))) : 0;
}
void native_ctx_textures_clear(uint64_t device) {
    auto& ds = context(device);
    std::memset(ds.tex, 0, sizeof ds.tex), std::memset(ds.smp, 0, sizeof ds.smp), std::memset(ds.smp_pair, 0, sizeof ds.smp_pair);
    std::memset(ds.tex_id, 0, sizeof ds.tex_id), std::memset(ds.tex_ref, 0xFF, sizeof ds.tex_ref);
    std::memset(ds.tex_dirty, 0xFF, sizeof ds.tex_dirty);
}
void native_ctx_viewport(uint64_t device, const uint32_t* xywh, float zmin, float zmax) {
    auto& ds = context(device);
    for (int i = 0; i < 4; ++i) ds.vp[i] = int32_t(xywh[i]);
    ds.vz[0] = zmin, ds.vz[1] = zmax;
}
void native_ctx_raster(uint64_t device, uint32_t preset) { context(device).raster = preset; }
void native_ctx_draws_on(uint64_t device, uint8_t on) { context(device).draws_on = on; }
void native_ctx_context(uint64_t device, const void* c) { context(device).engine_context = uint64_t(c); }
void native_engine_texture_made(void* object, uint32_t handle) { ng::engine_texture_made(object, handle); }
void native_engine_texture_write(const void* object, const uint8_t* src, uint32_t stride, uint32_t row_bytes, uint32_t rows) {
    ng::engine_texture_write(object, src, stride, row_bytes, rows);
}
void native_ctx_streams(uint64_t device, const uint32_t* handles, const uint32_t* offsets) {
    auto& ds = context(device);
    std::memcpy(ds.stream_handle, handles, sizeof ds.stream_handle), std::memcpy(ds.stream_offset, offsets, sizeof ds.stream_offset);
    ds.streams_dirty = true;
}
void native_ctx_resources(uint64_t device, const void* textures, const void* samplers) {
    auto& ds = context(device);
    std::memcpy(ds.tex, textures, sizeof ds.tex), std::memcpy(ds.smp, samplers, sizeof ds.smp);
    std::memset(ds.tex_dirty, 0xFF, sizeof ds.tex_dirty);
    for (int st = 0; st < 7; ++st)
        for (int i = 0; i < 16; ++i)
            ds.tex_id[st][i] = ds.tex[st][i] >= 0x10000 ? nb::engine_texture_id(reinterpret_cast<const void*>(ds.tex[st][i])) : 0,
            ds.tex_ref[st][i] = ds.tex_id[st][i] || ds.tex[st][i] < 0x10000 ? nb::kNoFill : nb::record_ref(reinterpret_cast<const void*>(ds.tex[st][i]));
    for (int st = 0; st < 7; ++st)
        for (int i = 0; i < 16; ++i)
            ds.smp_pair[st][i] = ds.smp[st][i] >= 0x10000 ? ng::engine_sampler(reinterpret_cast<uint32_t*>(ds.smp[st][i])) : 0;
}
void native_ctx_index(uint64_t device, uint32_t handle, const void* object) {
    auto& ds = context(device);
    ds.index_handle = handle, ds.index_object = uint64_t(object);
}

}  // namespace d1
