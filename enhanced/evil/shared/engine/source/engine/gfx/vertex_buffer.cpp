// vertex_buffer_create and vertex_buffer_unlock, enhanced (P0045). The faithful functions, then the renderer
// is told at the engine's own points: a created buffer becomes an engine resource with its own allocation,
// filled once with the bytes it was created with (native_vertex_buffer_created); a write through the
// buffer's lock, which is the engine's only way to change it, replaces that allocation's contents when the
// engine ends the write (native_vertex_buffer_written). Nothing watches, compares or copies their memory
// at a draw.
#include "engine/gfx/vertex_buffer.h"

#include "device_lists.h"

namespace d1::engine::gfx {

D1_GAME_ABI uint32_t vertex_buffer_create_enhanced(int32_t kind, int32_t stride, int32_t count, const void* data,
                                                   uint32_t flags) {
    const uint32_t tag = vertex_buffer_create(kind, stride, count, data, flags);
    if (tag != 0xFFFFFFFF) native_vertex_buffer_created(tag);
    return tag;
}
D1_ENHANCED(007d3fc0, vertex_buffer_create_enhanced);

D1_GAME_ABI void vertex_buffer_unlock_enhanced(void* vb) {
    vertex_buffer_unlock(vb);
    native_vertex_buffer_written(vb);
}
D1_ENHANCED(007d6510, vertex_buffer_unlock_enhanced);

}  // namespace d1::engine::gfx
