// Mip memory handed to the graphics layer's mip callback (include/engine/tag/resource_mip_handles.h).
#include "engine/tag/resource_mip_handles.h"

#include "engine/tag/tag_handle.h"

namespace d1::engine::tag {

namespace {
uint64_t memory_of(uint32_t handle) { return handle == 0xFFFFFFFF ? 0 : uint64_t(tag_data(int32_t(handle))); }
using MipCallback = D1_GAME_ABI void(uint64_t, uint64_t, uint64_t);
}  // namespace

D1_GAME_ABI void resource_apply_mip_handles(uint64_t resource, uint32_t low, uint32_t high) {
    const uint64_t high_memory = memory_of(high), low_memory = memory_of(low);
    image_global<MipCallback*>(0x0254ee80)(resource, low_memory, high_memory);
}
D1_FAITHFUL(000e01e0, resource_apply_mip_handles);

D1_GAME_ABI void resource_notify_mip_memory_links(uint64_t tag, uint32_t low, uint32_t high) {
    uint64_t memory[2];
    memory[0] = memory_of(high);
    memory[1] = memory_of(low);
    using Link = D1_GAME_ABI void(uint64_t, const uint64_t*);
    game_function<D1_GAME_ABI void(uint64_t, Link*, uint64_t*)>(0x000de860)(
        tag, game_function<Link>(0x000e01c0), memory);
}
D1_FAITHFUL(000e00d0, resource_notify_mip_memory_links);

D1_GAME_ABI void resource_invoke_mip_callback(uint64_t resource, const uint64_t* memory) {
    image_global<MipCallback*>(0x0254ee80)(resource, memory[1], memory[0]);
}
D1_FAITHFUL(000e01c0, resource_invoke_mip_callback);

}  // namespace d1::engine::tag
