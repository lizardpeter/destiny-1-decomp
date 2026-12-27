// The engine's textures, buffers, shaders and render targets, as its resource calls make, move and end them.
#include "device.h"

namespace d1 {

namespace nr {

// engine resource handle -> buffer object (pool table at *0x1A238A0)
static uint64_t resolve_handle_safe(uint32_t h) {
    const uint64_t tbl = *reinterpret_cast<const uint64_t*>(eb<uint64_t>(0x1A238A0));
    const int32_t hs = int32_t(h) >> 13;
    const uint64_t pool = tbl + uint64_t(((uint32_t(hs) >> 18) | 0x3FF) & uint32_t(hs)) * 0x40;
    const uint64_t pbase = field<uint64_t>(pool, 0x10);
    const uint32_t esz = field<uint32_t>(pool, 0x30);
    const uint64_t pend=field<uint64_t>(pool,0x20);
    const uint64_t off_check=uint64_t(h&0x1FFF)*esz;
    if (!pbase || esz<16 || pend<pbase || off_check>pend-pbase || pend-pbase-off_check<16) return 0;
    const uint64_t off = uint64_t(h & 0x1FFF) * esz;
    const uint64_t mask = uint64_t(int64_t(field<int32_t>(pool, 0x34)));
    return (pbase + off) - (mask & field<uint64_t>(pbase + off, 8));
}

// The object a texture's handle names (the engine's own handle table), 0 when none.
static uint64_t texture_object(uint32_t handle) {
    if (handle == 0xFFFFFFFFu) return 0;
    const uint64_t o = resolve_handle_safe(handle);
    return o >= 0x10000 ? o : 0;
}

}  // namespace nr

namespace resev {

// A vertex (4) or index (6) buffer the engine bound, re-pointed or created: its native buffer, which the
// object holds (VertexBufferData / IndexBufferData::native_buffer).
static void bind_buffer(uint32_t type,uint32_t handle,uint64_t obj) {
    using namespace engine::gfx;
    const auto b=type==4?ng::binding::vertex_source(reinterpret_cast<const void*>(obj)):ng::binding::index_source(reinterpret_cast<const void*>(obj));
    uint32_t& ref=type==4?reinterpret_cast<VertexBufferData*>(obj)->native_buffer:reinterpret_cast<IndexBufferData*>(obj)->native_buffer;
    ref=ng::engine_buffer_bind(ref,obj,handle,b.base,b.size);
}

}  // namespace resev
uint32_t native_render_target_fill(uint32_t id) { return nb::fill_ref(id); }
uint32_t native_display_record(uint32_t index, uint32_t w, uint32_t h) { return ng::display_record(index, w, h); }

uint32_t native_render_target_binding(uint32_t id) {
    const uint32_t f = nb::fill_ref(id);
    return f == nb::kNoFill ? f : f | nb::slice(id) << nb::kSliceShift;
}
void native_render_target_slice(uint32_t id, uint32_t slice) { nb::set_slice(id, (slice & 0x7FF) + 1); }
void native_sampler_loaded(void* descriptor) { ng::sampler_loaded(descriptor); }
uint64_t native_texture_bytes(uint32_t format, uint32_t w, uint32_t h, uint32_t mips) { return ng::texture_bytes(format, w, h, mips); }
uint32_t native_render_target_filled(const NativeTargetFill& t) { return ng::target_filled(t); }
uint32_t native_render_target_view(const NativeTargetFill& t, NativeTargetSource source) { return ng::target_view(t, source); }
void native_render_target_written(uint32_t id, const void* rows, uint32_t pitch) { ng::target_written(id, static_cast<const uint8_t*>(rows), pitch); }

// A package pool is being destroyed (resource_pool_destroy, P0068): a capture copying from it finishes
// first; when it is gone its native resources end.
bool native_resource_pool_destroying(uint32_t) {
    auto gate = ng::resource_gate().change();
    return true;
}

void native_resource_pool_destroyed(uint32_t pool, bool) {
    auto gate = ng::resource_gate().change();
    ng::engine_textures_released(pool);
    ng::engine_buffers_released(pool);
    ng::engine_shaders_pool_released(pool);
}

void native_index_buffer_created(uint32_t handle) {
    if (const uint64_t obj = nr::resolve_handle_safe(handle); obj >= 0x10000) resev::bind_buffer(6, handle, obj);
}

void native_vertex_buffer_created(uint32_t handle) {
    if (const uint64_t obj = nr::resolve_handle_safe(handle); obj >= 0x10000) resev::bind_buffer(4, handle, obj);
}

void native_shader_built(void* obj, bool vs, const void* code, uint32_t code_bytes, const void* fetch, uint32_t fetch_bytes) {
    ng::engine_shader_built(obj, vs, code, code_bytes, fetch, fetch_bytes);
}

void native_texture_built(uint32_t handle, const uint8_t* blocks, uint32_t first_level, uint32_t levels) {
    const uint64_t o = nr::texture_object(handle);
    if (!o) return;
    auto transaction = ng::resource_gate().change();
    ng::engine_texture_built(reinterpret_cast<void*>(o), handle, blocks, first_level, levels);
}

bool native_texture_build_size(uint32_t handle, uint32_t* width, uint32_t* height) {
    const uint64_t o = nr::texture_object(handle);
    if (!o) return false;
    auto transaction = ng::resource_gate().change();
    return ng::engine_texture_size(reinterpret_cast<void*>(o), handle, width, height);
}

uint64_t native_texture_build_mip_bytes(uint32_t block_bytes, uint32_t width, uint32_t height, uint32_t level) {
    return ng::engine_texture_build_mip_bytes(block_bytes, width, height, level);
}

void* native_vertex_buffer_memory(void* object, uint32_t* buffer, uint64_t bytes) {
    return ng::active() ? ng::dynamic_buffer_memory(uint64_t(object), *buffer, bytes) : nullptr;
}
void native_buffer_free(uint32_t buffer, uint64_t object) { ng::buffer_free(buffer, object); }

// The engine's resource callbacks bound or re-pointed a texture, buffer or shader (resource_callbacks.cpp,
// P0073): the native resource takes the memory. A texture's high mips bound inside tag_resource_event's pair
// are taken at the mip apply that follows.
void native_texture_bound(void* object, uint32_t handle, uint64_t address, bool repoint) {
    auto transaction = ng::resource_gate().change();
    if (!object) return;
    if (!repoint && resev::t_mips_pair) resev::pending_mip_bind = std::move(transaction);
    else ng::engine_texture_bind(object, handle, address, repoint);
}

void native_buffer_bound(void* object, uint32_t handle, bool index, bool repoint) {
    resev::bind_buffer(index ? 6 : 4, handle, reinterpret_cast<uint64_t>(object));
}

void native_shader_bound(void* object, uint32_t handle, uint64_t address, bool vs, bool repoint) {
    if (!repoint || !ng::engine_shader_carried(object, vs)) ng::engine_shader_bound(object, handle, address, vs);
}

void native_texture_mips(void* object, uint32_t handle, uint64_t low, uint64_t high) {
    // (a draw never sees the change half made: the publication gate, held since a paired bind if there was one)
    auto transaction = resev::pending_mip_bind.owns_lock() ? std::move(resev::pending_mip_bind) : ng::resource_gate().change();
    ng::engine_texture_mips(object, handle, low, high);
}
bool native_texture_resident(const void* object) { return ng::engine_texture_resident(object); }
void native_resource_publish_begin() { resev::t_publish = ng::resource_gate().change(); }
void native_resource_publish_end() { resev::t_publish.unlock(); }
void native_texture_mips_pair_begin() { resev::t_mips_pair = true; }

void native_texture_mips_pair_end() {  // (and a bind the apply did not complete never strands the gate)
    if (resev::t_mips_pair = false; resev::pending_mip_bind.owns_lock()) resev::pending_mip_bind.unlock();
}

}  // namespace d1
