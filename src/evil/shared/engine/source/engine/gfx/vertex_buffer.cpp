// Vertex buffers the engine's code creates (include/engine/gfx/vertex_buffer.h). The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/vertex_buffer.h"
#include "engine/tag/tag_object.h"

#include "engine/gfx/device_context.h"

#include <cstring>

namespace d1::engine::gfx {

D1_GAME_ABI uint32_t vertex_buffer_create(int32_t kind, int32_t stride, int32_t count, const void* data, uint32_t flags) {
    uint32_t tag = 0xFFFFFFFF;
    if (stride == 0 || count == 0) return tag;
    tag = game_function<D1_GAME_ABI uint32_t(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t)>(0x000cdf40)(4, 0, 0, 0, 1, 1);
    if (tag == 0xFFFFFFFF) return tag;
    uint8_t* vb = tag_object(tag);
    game_function<D1_GAME_ABI void(void*, int32_t, uint32_t, int32_t, const void*, int32_t, int32_t)>(0x007d6410)(
        vb, kind, flags, kind == 1, data, stride, count);
    if (game_function<D1_GAME_ABI bool(int32_t, int32_t, int32_t, const void*, void*)>(0x007e5750)(kind, stride, count, data, vb))
        game_function<D1_GAME_ABI void(uint32_t)>(0x000ce4b0)(tag);
    else
        game_function<D1_GAME_ABI void(uint32_t*)>(0x000ce550)(&tag);
    return tag;
}
D1_FAITHFUL(007d3fc0, vertex_buffer_create);

D1_GAME_ABI bool vertex_buffer_memory(int32_t, int32_t, int32_t, const void* data, void* vb) {
    auto* v = static_cast<VertexBufferData*>(vb);
    void* mem = game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b4a60)(v->bytes, 0xe);
    v->address = uint64_t(mem);
    if (mem && data && v->bytes)  // (the original reads the size again)
        game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(mem, data, v->bytes);
    return true;
}
D1_FAITHFUL(007e5750, vertex_buffer_memory);

D1_GAME_ABI void* vertex_buffer_lock(void* vb) {
    auto* v = static_cast<VertexBufferData*>(vb);
    uint64_t mem = v->address;
    if (__atomic_load_n(&v->lock, __ATOMIC_SEQ_CST) == 0 &&
        game_function<D1_GAME_ABI bool(const int32_t*)>(0x007d2a50)(&v->kind)) {
        v->locked = 1;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        __atomic_exchange_n(&v->lock, 1, __ATOMIC_SEQ_CST);  // (the original's compare-exchange loop stores 1 whatever was there)
        mem = v->address;
    }
    return reinterpret_cast<void*>(mem);
}
D1_FAITHFUL(007d64b0, vertex_buffer_lock);

D1_GAME_ABI void vertex_buffer_unlock(void* vb) {
    auto* v = static_cast<VertexBufferData*>(vb);
    v->locked = 0;
    if (__atomic_load_n(&v->lock, __ATOMIC_SEQ_CST) == 1) __atomic_store_n(&v->lock, 0, __ATOMIC_SEQ_CST);
}
D1_FAITHFUL(007d6510, vertex_buffer_unlock);

}  // namespace d1::engine::gfx
