// The native backend's per-device draw state: what the engine's device setters (enhanced device layer)
// set, handed over at the setter (native_ctx_* in device_lists.h), and what draws read. One per engine
// device (the main one and the workers).
#pragma once
#include <cstdint>

#include "../render_api.h"
#include "../../src/native_fixed_state.h"

namespace d1::nb {

struct alignas(64) ContextState {
    // (first what every draw reads, together)
    uint8_t draws_on = 0;
    int index = -1;                     // the device layer's number for it (src/device/lists.cpp: nd::index_of)
    uint64_t gen = 0, desc_gen = 0;     // ng::material_generation / nb::generation its resources were taken at
    // What setters changed since the last draw (ng::kBind*), and of streams (engine streams) and textures (bit
    // stage * 16 + slot) which: worked out into the state once, by the next draw. The engine sets a material slot by
    // slot, and often sets state again before anything is drawn with it.
    unsigned due = 0;
    uint32_t due_streams = 0, due_textures = 0;
    ng::Bound bound;                    // what its setters set, in native form
    void changed(unsigned what, uint32_t slots = ~0u);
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
    uint32_t index_handle = 0xFFFFFFFFu;
    uint64_t index_object = 0;
    ContextState() {
        for (auto& r : bound.tex_ref) for (auto& x : r) x = ~0u;
    }
};

ContextState& context(uint64_t device);
}  // namespace d1::nb
