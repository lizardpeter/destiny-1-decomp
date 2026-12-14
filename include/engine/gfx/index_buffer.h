// Index buffers the engine's own code creates from data it holds (a cube, a few quads, a strip pattern),
// as opposed to the index buffers resources bring (gfx_resource_bind, type 6). Names made up
// (records/names.tsv).
#pragma once
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// index_buffer_create (007d4150): a type-6 tag holding an IndexBufferData (include/engine/gfx/device_context.h)
// for count indices of index_size bytes (2: 16-bit, otherwise 32-bit), with its memory from
// index_buffer_alloc (007e57a0, which copies data when given). kind 1 copies data a second time through
// index_buffer_lock / index_buffer_unlock (007d2800 / 007d2870), count * index_size bytes. Returns the tag, or
// 0xFFFFFFFF when count is 0, the usage is refused (007d26f0: 6; the original then tests for 0x30, which 6
// never is) or no tag is left; a tag
// whose memory could not be allocated is released (000ce550) and the handle that leaves is returned.
// The wrappers: 007d4130 (kind 0) and 007d42c0 (kind 1), both with flags 2.
D1_GAME_ABI uint32_t index_buffer_create(int32_t kind, int32_t usage, int32_t index_size, int32_t count,
                                         const void* data, uint32_t flags);

}  // namespace d1::engine::gfx
