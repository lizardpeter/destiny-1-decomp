#pragma once
// Shared enhanced entry points. Registration stays in device_context.cpp.
// A backend implements the device_lists.h calls at link time.
#include "engine/gfx/device_context.h"
#include "device_lists.h"

namespace d1::engine::gfx {
inline D1_GAME_ABI void draw_indexed_enhanced(GfxDevice* device, uint32_t prim, uint64_t, int32_t first_index, uint32_t count) {
    if (device->flag_26 == 0) return;
    native_draw_indexed(uint64_t(device), prim, first_index, count, 1, uint64_t(__builtin_return_address(0)));
}

inline D1_GAME_ABI void draw_indexed_instanced_enhanced(GfxDevice* device, uint32_t prim, uint32_t count, uint64_t,
                                                 uint32_t instances, uint64_t, int32_t first_index) {
    if (device->flag_26 == 0) return;
    native_draw_indexed(uint64_t(device), prim, first_index, count, instances ? instances : 1,
                        uint64_t(__builtin_return_address(0)));
}

inline D1_GAME_ABI void draw_instanced_enhanced(GfxDevice* device, uint32_t prim, uint32_t count, uint64_t, uint32_t instances) {
    native_draw(uint64_t(device), prim, count, instances, uint64_t(__builtin_return_address(0)));
}

inline D1_GAME_ABI void draw_enhanced(GfxDevice* device, uint32_t prim, uint32_t count) {
    native_draw(uint64_t(device), prim, count, 1, uint64_t(__builtin_return_address(0)));
}

inline D1_GAME_ABI void* alloc_constant_buffer_enhanced(GfxDevice* device, uint32_t stage, uint32_t slot, uint32_t bytes) {
    return reinterpret_cast<void*>(native_alloc_constants(uint64_t(device), stage, slot, bytes));
}

inline D1_GAME_ABI void set_ps_enhanced(GfxDevice* device, const void* ps) { device->ps = ps, native_ctx_shaders(uint64_t(device), device->vs, ps); }

inline D1_GAME_ABI void set_vs_enhanced(GfxDevice* device, const VsWrapper* vs) { device->vs = vs, native_ctx_shaders(uint64_t(device), vs, device->ps); }

inline D1_GAME_ABI void set_viewport_scissor_enhanced(GfxDevice* device, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float zmin,
                                               float zmax) {
    device->viewport_xywh[0] = x, device->viewport_xywh[1] = y, device->viewport_xywh[2] = w, device->viewport_xywh[3] = h;
    device->viewport_z[0] = zmin, device->viewport_z[1] = zmax;
    device->scissor[0] = x, device->scissor[1] = y, device->scissor[2] = w, device->scissor[3] = h;
    native_ctx_viewport(uint64_t(device), device->viewport_xywh, zmin, zmax);
}

inline D1_GAME_ABI void set_viewport_enhanced(GfxDevice* device, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float zmin, float zmax) {
    device->viewport_xywh[0] = x, device->viewport_xywh[1] = y, device->viewport_xywh[2] = w, device->viewport_xywh[3] = h;
    device->viewport_z[0] = zmin, device->viewport_z[1] = zmax;
    native_ctx_viewport(uint64_t(device), device->viewport_xywh, zmin, zmax);
}

inline D1_GAME_ABI void set_vertex_layout_enhanced(GfxDevice* device, const VertexLayout* layout) {
    if (layout == nullptr || device->layout == layout) return;
    device->layout = layout;
    for (int i = 0; i < 32; i++) {
        device->stream_handle[i] = 0xFFFFFFFF;
        device->stream_offset[i] = 0xFFFFFFFF;
    }
    native_ctx_layout(uint64_t(device), layout);
}

inline D1_GAME_ABI VertexLayout* vertex_layout_create_enhanced(const VertexLayout::Element* elements, int32_t count, const uint32_t* strides) {
    return static_cast<VertexLayout*>(native_vertex_layout_create(elements, count, strides));
}

inline D1_GAME_ABI void vertex_layout_destroy_enhanced(VertexLayout* layout) { native_vertex_layout_destroy(layout); }
}  // namespace d1::engine::gfx
