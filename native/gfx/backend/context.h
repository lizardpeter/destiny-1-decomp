// The native backend's per-device draw state: what the engine's device setters (enhanced device layer)
// set, handed over at the setter (native_ctx_* in device_lists.h), and what draws read. One per engine
// device (the main one and the workers).
#pragma once
#include <cstdint>

#include "../nrender.h"

namespace d1::nb {

struct ContextState {
    // The context's draw: what draw() records, written by the setters at their calls (shaders, textures,
    // samplers, viewport); a draw call adds only what is its own (ng::Draw, capture_live).
    ng::Draw draw;
    unsigned material_dirty = ng::kMaterialAll;  // the parts of the draw's material resolve_material redoes next
    uint64_t layout = 0;                // the vertex layout bound
    uint32_t stream_handle[32];         // per stream: the vertex buffer's handle (~0: none) and byte offset,
    uint32_t stream_offset[32] = {};    //   as the engine's binding cache keeps them
    bool streams_dirty = true;          // the layout or a stream changed since the last draw took them
    uint64_t engine_context = 0;        // the engine context recording now (the device's; 0: none)
    uint32_t raster = 0;                // the polygon-offset preset
    uint8_t draws_on = 0;
    uint32_t index_handle = 0xFFFFFFFFu;
    uint64_t index_object = 0;
    ContextState() {
        for (auto& h : stream_handle) h = 0xFFFFFFFFu;
        for (auto& r : draw.tex_ref) for (auto& x : r) x = ~0u;
    }
};

ContextState& context(uint64_t device);

}  // namespace d1::nb
