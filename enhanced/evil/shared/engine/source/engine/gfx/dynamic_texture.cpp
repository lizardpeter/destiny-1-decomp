// dynamic_texture_unlock, enhanced (P0046): the faithful unlock, then the texture's GPU image is updated at
// this point, where the engine says its CPU write is complete (native_texture_written), described by the
// record's own T# with the base of the memory the lock handed out. Nothing watches, compares or copies the
// memory at a later draw or submission.
#include "engine/gfx/dynamic_texture.h"

#include <cstring>

#include "device_lists.h"

namespace d1::engine::gfx {

D1_GAME_ABI void dynamic_texture_unlock_enhanced(uint64_t index) {
    dynamic_texture_unlock(index);
    const auto* record = reinterpret_cast<const DynamicTexture*>(&image_global<uint8_t>(0x026f2398) + 0x18 + (index & 0xFFFFFFFF) * 0xE0);
    const uint64_t memory = record->memory[(record->flags & 8) ? 1 : 0];  // (the memory dynamic_texture_lock handed out)
    if (memory == 0) return;
    uint32_t t[8];
    std::memcpy(t, record->tsharp, sizeof t);
    t[0] = uint32_t(memory >> 8);                        // (the T#'s base: address >> 8, 40 bits)
    t[1] = (t[1] & ~0xFFu) | uint32_t(memory >> 40 & 0xFF);
    native_texture_written(t);
}
D1_ENHANCED(00818fa0, dynamic_texture_unlock_enhanced);

}  // namespace d1::engine::gfx
