// The native backend's per-device draw state: what the engine's device setters (enhanced device layer)
// set, handed over at the setter (native_ctx_* in device_lists.h), and what draws read. One per engine
// device (the main one and the workers).
#pragma once
#include <cstdint>

namespace d1::nb {

struct ContextState {
    const uint8_t* vs = reinterpret_cast<const uint8_t*>(1), *ps = reinterpret_cast<const uint8_t*>(1);  // (1: none)
    uint64_t layout = 0;                // the vertex layout bound
    uint32_t stream_handle[32];         // per stream: the vertex buffer's handle (~0: none) and byte offset,
    uint32_t stream_offset[32] = {};    //   as the engine's binding cache keeps them
    uint64_t engine_context = 0;                 // the engine context recording now (the device's; 0: none)
    uint64_t tex[7][16] = {}, smp[7][16] = {};  // per stage and slot: the texture object or T#, the S#
    uint32_t tex_id[7][16] = {};                 // per stage and slot: the engine texture's native id (0: none)
    uint32_t tex_ref[7][16] = {};                // per stage and slot: the render-target fill a record's T# names (fill << 8 | id; ~0: none)
    uint32_t smp_pair[7][16] = {};               // per stage and slot: the native samplers (lin | near << 16; 0: none)
    int32_t vp[4] = {};
    float vz[2] = {0.0f, 1.0f};
    uint32_t raster = 0;                // the polygon-offset preset
    uint8_t draws_on = 0;
    uint32_t index_handle = 0xFFFFFFFFu;
    // what the setters changed since the context's last draw took it (capture_live)
    uint16_t tex_dirty[7] = {0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF};
    bool streams_dirty = true;
    uint64_t index_object = 0;
    ContextState() {
        for (auto& h : stream_handle) h = 0xFFFFFFFFu;
        for (auto& r : tex_ref) for (auto& x : r) x = ~0u;
    }
};

// The state of the engine device at this address (made on first use; never freed: five devices).
ContextState& context(uint64_t device);

}  // namespace d1::nb
