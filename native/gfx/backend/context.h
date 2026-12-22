// The native backend's per-device draw state: what the engine's device setters (enhanced device layer)
// set, handed over at the setter (native_ctx_* in device_lists.h), and what draws read. One per engine
// device (the main one and the workers).
#pragma once
#include <cstdint>

#include "../nrender.h"
#include "../../src/native_fixed_state.h"

namespace d1::nb {

struct ContextState {
    // The context's draw: what its setters set, written and bound on the context's list at their calls
    // (ng::recording_bind); a draw call adds only what is its own (ng::Draw, capture_live).
    ng::Draw draw;
    uint64_t gen = 0, desc_gen = 0;     // ng::material_generation / nb::generation the draw's resources were taken at
    d1::NativeFixedState fixed{};       // the fixed-function setters' native state (native_fixed_state.h)
    uint64_t layout = 0;                // the vertex layout bound
    // per stream: the vertex buffer the engine's set_vertex_stream bound (the object, its handle, the byte
    // offset and the vertices it gave the stream); kept across layout changes, as the bound buffers are
    struct Stream {
        const void* buffer = nullptr;
        uint32_t handle = 0xFFFFFFFFu, offset = 0, vertices = 0;
    } stream[32];
    uint64_t engine_context = 0;        // the engine context recording now (the device's; 0: none)
    uint32_t raster = 0;                // the polygon-offset preset
    uint8_t draws_on = 0;
    uint32_t index_handle = 0xFFFFFFFFu;
    uint64_t index_object = 0;
    ContextState() {
        for (auto& r : draw.tex_ref) for (auto& x : r) x = ~0u;
    }
};

ContextState& context(uint64_t device);
// What a setter changed (ng::kBind*; slots: streams: bit per engine stream; textures: bit stage * 16 + slot; ~0u:
// all): worked out into the draw and bound on the context's list (set by native_gfx).
extern void (*changed)(uint64_t device, unsigned what, uint32_t slots);

}  // namespace d1::nb
