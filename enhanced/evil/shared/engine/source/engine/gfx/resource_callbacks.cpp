// The resource bind and re-point callbacks' PC overrides (P0073; the faithful functions:
// src/evil/shared/engine/source/engine/gfx/resource_callbacks.cpp).
//
// A texture's or shader's memory makes the native texture or shader: no T# base and no program address words
// are written. A vertex or index buffer keeps the engine's own fields (its setters, as the faithful leaves)
// and is a native buffer held by its object; the field writes and the native buffer are published together
// (draw capture never sees one without the other). The other kinds (V#s, geometry and other shaders, 16, 18)
// keep the faithful leaves. The mip callback, the release and the residency test go to the native texture.
#include "engine/gfx/resource_callbacks.h"

#include "button_pictures.h"
#include "device_lists.h"
#include "engine/tag/tag_handle.h"

namespace d1::engine::gfx {

namespace {
uint8_t* object_of(uint32_t handle) { return const_cast<uint8_t*>(tag_data(int32_t(handle))); }
using Leaf = D1_GAME_ABI bool(uint32_t, uint64_t);
bool leaf(uint64_t va, uint32_t handle, uint64_t address) { return game_function<Leaf>(va)(handle, address); }
void check_address(uint64_t address) { game_function<D1_GAME_ABI void(uint64_t)>(0x007d59f0)(address); }
// The faithful shader leaves' checks, then the native shader.
bool shader_bound(uint32_t handle, uint64_t address, bool vs, bool repoint) {
    uint8_t* s = object_of(handle);
    if (s == nullptr || address == 0) return false;
    check_address(address);
    native_shader_bound(s, handle, address, vs, repoint);
    return true;
}
}  // namespace

// As the faithful re-point callback, but a shader's re-point is told apart from its first bind (the faithful
// leaves are the same for both).
D1_GAME_ABI bool gfx_resource_rebind_enhanced(uint32_t type, uint32_t handle, uint64_t address) {
    switch (type) {
    case 1: case 2: case 3: return leaf(0x007d4840, handle, address);
    case 4: return leaf(0x007d4720, handle, address);
    case 6: return leaf(0x007d47b0, handle, address);
    case 7: return leaf(0x007d4da0, handle, address);
    case 8: return shader_bound(handle, address, false, true);  // P0073
    case 9: return shader_bound(handle, address, true, true);   // P0073
    case 10: return leaf(0x007d4aa0, handle, address);
    case 11: return leaf(0x007d4970, handle, address);
    case 12: case 13: return leaf(0x007d49f0, handle, address);
    case 16: return leaf(0x00001f70, handle, address);
    case 18:
        game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x00073d50)(object_of(handle), address);
        return true;
    default: return false;
    }
}
D1_ENHANCED(007d3160, gfx_resource_rebind_enhanced);

// (a handle of -1 names no texture: the original resolves it anyway, B0220)
D1_GAME_ABI bool texture_bind_enhanced(uint32_t handle, uint64_t address) {
    native_texture_bound(handle == 0xFFFFFFFF ? nullptr : object_of(handle), handle, button_pictures::bound(handle, address), false);  // (P0241)
    return true;
}
D1_ENHANCED(007d4d40, texture_bind_enhanced);

D1_GAME_ABI bool texture_rebind_enhanced(uint32_t handle, uint64_t address) {
    uint8_t* t = object_of(handle);
    if (t == nullptr || address == 0) return false;
    check_address(address);
    native_texture_bound(t, handle, address, true);
    return true;
}
D1_ENHANCED(007d4840, texture_rebind_enhanced);

D1_GAME_ABI bool vertex_buffer_bind_enhanced(uint32_t handle, uint64_t address) {
    if (handle == 0xFFFFFFFF || address == 0) return false;
    uint8_t* vb = object_of(handle);
    native_resource_publish_begin();
    game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x007d64a0)(vb, address);
    const uint32_t bytes = *reinterpret_cast<const uint32_t*>(vb), stride = *reinterpret_cast<const uint32_t*>(vb + 4);
    game_function<D1_GAME_ABI void(uint8_t*, uint32_t, uint64_t)>(0x00162b80)(vb, bytes / stride, bytes % stride);
    native_buffer_bound(vb, handle, false, false);  // P0073
    native_resource_publish_end();
    return true;
}
D1_ENHANCED(007d4c30, vertex_buffer_bind_enhanced);

D1_GAME_ABI bool vertex_buffer_rebind_enhanced(uint32_t handle, uint64_t address) {
    if (handle == 0xFFFFFFFF || address == 0) return false;
    uint8_t* vb = object_of(handle);
    check_address(address);
    native_resource_publish_begin();
    game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x007d64a0)(vb, address);
    native_buffer_bound(vb, handle, false, true);  // P0073
    native_resource_publish_end();
    return true;
}
D1_ENHANCED(007d4720, vertex_buffer_rebind_enhanced);

D1_GAME_ABI bool index_buffer_bind_enhanced(uint32_t handle, uint64_t address) {
    if (handle == 0xFFFFFFFF || address == 0) return false;
    uint8_t* ib = object_of(handle);
    const int64_t bytes = *reinterpret_cast<const int64_t*>(ib + 8);
    const uint32_t width = (ib[1] & 1u) * 2 + 2;
    native_resource_publish_begin();
    game_function<D1_GAME_ABI void(uint8_t*, uint32_t, uint64_t, uint32_t)>(0x007d27d0)(
        ib, uint32_t(bytes / int64_t(width)), address, width);
    native_buffer_bound(ib, handle, true, false);  // P0073
    native_resource_publish_end();
    return true;
}
D1_ENHANCED(007d4cb0, index_buffer_bind_enhanced);

D1_GAME_ABI bool index_buffer_rebind_enhanced(uint32_t handle, uint64_t address) {
    if (handle == 0xFFFFFFFF || address == 0) return false;
    uint8_t* ib = object_of(handle);
    check_address(address);
    native_resource_publish_begin();
    game_function<D1_GAME_ABI void(uint8_t*, uint64_t)>(0x000781e0)(ib, address);
    native_buffer_bound(ib, handle, true, true);  // P0073
    native_resource_publish_end();
    return true;
}
D1_ENHANCED(007d47b0, index_buffer_rebind_enhanced);

// First binds of shaders (the bind callback's leaves; their re-points go through the enhanced re-point
// callback above).
D1_GAME_ABI bool pixel_shader_bind_enhanced(uint32_t handle, uint64_t address) { return shader_bound(handle, address, false, false); }
D1_ENHANCED(007d4b90, pixel_shader_bind_enhanced);

D1_GAME_ABI bool vertex_shader_bind_enhanced(uint32_t handle, uint64_t address) { return shader_bound(handle, address, true, false); }
D1_ENHANCED(007d48c0, vertex_shader_bind_enhanced);

// The mip callback: the native texture takes its resident mips (the low chain at low, or every mip at high); no
// T# is built.
D1_GAME_ABI void gfx_texture_set_resident_mips_enhanced(uint32_t handle, uint64_t low, uint64_t high) {
    if (uint8_t* t = object_of(handle)) native_texture_mips(t, handle, low, high);
}
D1_ENHANCED(007d4480, gfx_texture_set_resident_mips_enhanced);

// A streamed texture with every mip bound drops to its low chain, which stays where it is (the native texture
// knows its mips; the T# the faithful function reads them from is not built).
D1_GAME_ABI void texture_release_enhanced(uint32_t handle) {
    uint8_t* t = object_of(handle);
    if (t != nullptr && t[0x34] != 0 && native_texture_resident(t)) native_texture_mips(t, handle, 0, 0);
    button_pictures::released(handle);
}
D1_ENHANCED(007d43e0, texture_release_enhanced);

D1_GAME_ABI bool texture_resident_enhanced(uint32_t handle) {
    const uint8_t* t = object_of(handle);
    return t != nullptr && native_texture_resident(t);
}
D1_ENHANCED(007d5520, texture_resident_enhanced);

}  // namespace d1::engine::gfx

