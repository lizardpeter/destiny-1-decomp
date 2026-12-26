// index_buffer_create, enhanced (P0044): the faithful creation, then the buffer becomes an engine resource
// at the point the engine finishes it (native_index_buffer_created): the renderer gives it its own
// allocation, filled once with these bytes, and draws bind that by the object, as they do the index buffers
// resources bring. The engine never writes these buffers again (index_buffer_lock, the only way to, is
// called only here), so nothing watches, compares or copies their memory at a draw.
#include "engine/gfx/index_buffer.h"

#include "device_lists.h"
#ifdef D1_DX12
#include "engine/tag/tag_object.h"
#endif

namespace d1::engine::gfx {

D1_GAME_ABI uint32_t index_buffer_create_enhanced(int32_t kind, int32_t usage, int32_t index_size, int32_t count,
                                                  const void* data, uint32_t flags) {
    const uint32_t tag = index_buffer_create(kind, usage, index_size, count, data, flags);
#ifdef D1_DX12
    if (tag != 0xFFFFFFFF) native_buffer_bound(tag_object(tag), tag, true, false);
#else
    if (tag != 0xFFFFFFFF) native_index_buffer_created(tag);
#endif
    return tag;
}
D1_ENHANCED(007d4150, index_buffer_create_enhanced);

}  // namespace d1::engine::gfx
