// tag_object_free, enhanced (P0065, P0067): a vertex or index buffer (tag types 4 and 6) gives its native
// buffer back where the engine frees its object (the renderer checks the reference against the object),
// then the object is freed as the original does. Nothing polls for dead buffers. A texture the engine made
// (type 1: tag_texture_create, P0086) ends its native texture the same way.
#include "engine/tag/tag_object.h"

#include "device_lists.h"
#include "engine/gfx/device_context.h"

namespace d1::engine {

D1_GAME_ABI void tag_object_free_enhanced(uint64_t object, uint32_t header) {
    if (object && (header >> 24) == 4) native_buffer_free(reinterpret_cast<gfx::VertexBufferData*>(object)->native_buffer, object);
    if (object && (header >> 24) == 6) native_buffer_free(reinterpret_cast<gfx::IndexBufferData*>(object)->native_buffer, object);
    if (object && (header >> 24) == 1) native_engine_texture_freed(reinterpret_cast<const void*>(object));
    tag_object_free(object, header);
}
D1_ENHANCED(000cd9e0, tag_object_free_enhanced);

}  // namespace d1::engine
