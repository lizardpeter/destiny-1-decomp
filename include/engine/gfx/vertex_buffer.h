// Vertex buffers the engine's own code creates (a cube, debug and UI geometry, particle and trail buffers it
// fills every frame), as opposed to the vertex buffers resources bring (gfx_resource_bind, type 4). Names
// made up (records/names.tsv).
#pragma once
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// vertex_buffer_create (007d3fc0): a type-4 tag holding a VertexBufferData (include/engine/gfx/device_context.h)
// for count vertices of stride bytes: object set up by 007d6410 (size stride * count at +0, address at +0x28,
// count at +0x30), memory from 007e5750 (which copies data when given). Returns the tag, or 0xFFFFFFFF when
// stride or count is 0 or no tag is left; a tag whose memory could not be allocated is released (000ce550)
// and the handle that leaves is returned. The wrappers: 007d3fa0 (kind 0) and 007d4100 (kind 1), flags 1.
D1_GAME_ABI uint32_t vertex_buffer_create(int32_t kind, int32_t stride, int32_t count, const void* data, uint32_t flags);

// vertex_buffer_memory (007e5750): the memory of a vertex buffer vertex_buffer_create just set up: *(uint32_t*)vb
// bytes from the engine heap (000b4a60, id 0xe) stored at +0x28, then data copied in when there is memory, data
// and a size. Always returns true. kind, stride and count arrive in the first three argument registers and are
// not read. Called only from vertex_buffer_create.
D1_GAME_ABI bool vertex_buffer_memory(int32_t kind, int32_t stride, int32_t count, const void* data, void* vb);

// vertex_buffer_lock (007d64b0): starts a write: returns the buffer's memory (+0x28). If the lock word (+0x34)
// is 0 and the buffer is the writable kind (007d2a50: +0xc is 1, the kind vertex_buffer_create was given),
// sets the locked flag (+0x1c) and the lock word to 1 first. Any other buffer returns its memory unchanged.
D1_GAME_ABI void* vertex_buffer_lock(void* vb);

// vertex_buffer_unlock (007d6510): ends a write through vertex_buffer_lock (007d64b0): clears the locked
// flag (+0x1c) and, if the lock word (+0x34) is 1, sets it to 0. The engine's only way to write such a
// buffer after creating it.
D1_GAME_ABI void vertex_buffer_unlock(void* vb);

}  // namespace d1::engine::gfx
