// Dynamic textures, enhanced (P0046, P0089): the lock keeps what its caller wants the memory for, and the unlock
// after a write hands the rows to the texture's native image at that point, where the engine says its CPU write is
// complete. After a read (what the GPU left there: render_target_read_back) nothing goes to the GPU. Nothing
// watches, compares or copies the memory at a later draw or submission.
#include "engine/gfx/dynamic_texture.h"

#include <atomic>

#include "device_lists.h"

namespace d1::engine::gfx {
namespace {
constexpr uint32_t kRecords = 96;
std::atomic<bool> g_writing[kRecords];
}  // namespace

D1_GAME_ABI bool dynamic_texture_lock_enhanced(uint64_t index, uint32_t write, uint64_t* memory, uint32_t* pitch) {
    const bool locked = dynamic_texture_lock(index, write, memory, pitch);
    if (const uint32_t id = uint32_t(index); id < kRecords) g_writing[id] = locked && (write & 0xFF) != 0;
    return locked;
}
D1_ENHANCED(00818f80, dynamic_texture_lock_enhanced);

D1_GAME_ABI void dynamic_texture_unlock_enhanced(uint64_t index) {
    dynamic_texture_unlock(index);
    const uint32_t id = uint32_t(index);
    if (id >= kRecords || !g_writing[id].exchange(false)) return;
    const auto* record = reinterpret_cast<const DynamicTexture*>(&image_global<uint8_t>(0x026f2398) + 0x18 + uint64_t(id) * 0xE0);
    const uint64_t memory = record->memory[(record->flags & 8) ? 1 : 0];  // (the memory dynamic_texture_lock handed out)
    if (memory != 0) native_render_target_written(id, reinterpret_cast<const void*>(memory), record->pitch);
}
D1_ENHANCED(00818fa0, dynamic_texture_unlock_enhanced);

}  // namespace d1::engine::gfx
