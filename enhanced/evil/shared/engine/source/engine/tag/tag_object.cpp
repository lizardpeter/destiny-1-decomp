// tag_object_free, enhanced (P0065): a vertex buffer the engine writes (tag type 4 holding a native buffer,
// VertexBufferData::native_buffer) gives its native buffer back where the engine frees its object, then the
// object is freed as the original does. Nothing polls for dead buffers.
#include "engine/tag/tag_object.h"

#include "device_lists.h"
#include "engine/gfx/device_context.h"

namespace d1::engine {

D1_GAME_ABI void tag_object_free_enhanced(uint64_t object, uint32_t header) {
    if ((header >> 24) == 4 && object) {
        auto* v = reinterpret_cast<gfx::VertexBufferData*>(object);
        if (v->native_mark == gfx::kNativeBufferMark) native_vertex_buffer_free(v->native_buffer), v->native_mark = 0;
    }
    tag_object_free(object, header);
}
D1_ENHANCED(000cd9e0, tag_object_free_enhanced);

}  // namespace d1::engine
