// vertex_buffer_create, vertex_buffer_memory and vertex_buffer_lock, enhanced (P0045, P0048).
//
// A buffer the engine fills once (kind 0) is an engine resource with its own device-local allocation, filled
// with the bytes it was created with (native_vertex_buffer_created). A buffer the engine writes (kind 1, the
// only kind vertex_buffer_lock locks) lives in memory the GPU reads where the engine writes it, as a PC game's
// dynamic vertex buffer does: its memory comes from the renderer at its creation instead of the engine heap,
// and each lock that starts a write hands it new memory (the object keeps its native buffer's id, P0065) (the old allocation retires once the GPU has read it),
// as a PC driver renames a buffer mapped for a discarding write. Every engine writer rewrites from the start
// what it draws after a lock (docs/native-port-plan.md, "Engine-written vertex buffers"). Nothing copies or
// uploads their contents, and the unlock is the original's.
#include "engine/gfx/vertex_buffer.h"

#include <cstring>

#include "device_lists.h"
#ifdef D1_DX12
#include "engine/tag/tag_object.h"
#endif
#include "engine/gfx/device_context.h"

namespace d1::engine::gfx {

D1_GAME_ABI uint32_t vertex_buffer_create_enhanced(int32_t kind, int32_t stride, int32_t count, const void* data,
                                                   uint32_t flags) {
    const uint32_t tag = vertex_buffer_create(kind, stride, count, data, flags);
#ifdef D1_DX12
    // Publish the object at creation. Writable vertex buffers already
    // received their mapped allocation from vertex_buffer_memory.
    if (tag != 0xFFFFFFFF && kind != 1) native_buffer_bound(tag_object(tag), tag, false, false);
#else
    if (tag != 0xFFFFFFFF) native_vertex_buffer_created(tag);
#endif
    return tag;
}
D1_ENHANCED(007d3fc0, vertex_buffer_create_enhanced);

// (called from vertex_buffer_create, after the object's setup: kind is the object's kind)
D1_GAME_ABI bool vertex_buffer_memory_enhanced(int32_t kind, int32_t stride, int32_t count, const void* data, void* vb) {
    auto* v = static_cast<VertexBufferData*>(vb);
    v->native_buffer = 0;  // (the object's storage may have held another object)
    void* mem = v->kind == 1 ? native_vertex_buffer_memory(vb, &v->native_buffer, v->bytes) : nullptr;
    if (!mem) return vertex_buffer_memory(kind, stride, count, data, vb);
    v->address = uint64_t(mem);
    if (data) std::memcpy(mem, data, v->bytes);
    return true;
}
D1_ENHANCED(007e5750, vertex_buffer_memory_enhanced);

D1_GAME_ABI void* vertex_buffer_lock_enhanced(void* vb) {
    auto* v = static_cast<VertexBufferData*>(vb);
    // (the condition under which the original starts a write; 007d2a50 is kind == 1)
    if (__atomic_load_n(&v->lock, __ATOMIC_SEQ_CST) == 0 && v->kind == 1 && v->native_buffer)
        if (void* mem = native_vertex_buffer_memory(vb, &v->native_buffer, v->bytes)) v->address = uint64_t(mem);
    return vertex_buffer_lock(vb);
}
D1_ENHANCED(007d64b0, vertex_buffer_lock_enhanced);

}  // namespace d1::engine::gfx
