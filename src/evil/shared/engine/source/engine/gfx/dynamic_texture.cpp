// The engine's dynamic textures (include/engine/gfx/dynamic_texture.h). The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/dynamic_texture.h"

namespace d1::engine::gfx {

D1_GAME_ABI bool dynamic_texture_record_lock(DynamicTexture* record, uint32_t, uint64_t* memory, uint32_t* pitch) {
    *memory = record->memory[(record->flags & 8) ? 1 : 0];
    *pitch = record->pitch;
    if (*memory == 0) return false;
    reinterpret_cast<uint8_t*>(record)[2] |= 4;
    return true;
}
D1_FAITHFUL(0081a600, dynamic_texture_record_lock);

D1_GAME_ABI bool dynamic_texture_lock(uint64_t index, uint32_t write, uint64_t* memory, uint32_t* pitch) {
    auto* record = reinterpret_cast<DynamicTexture*>(&image_global<uint8_t>(0x026f2398) + 0x18 + (index & 0xFFFFFFFF) * 0xE0);
    return game_function<D1_GAME_ABI bool(DynamicTexture*, uint32_t, uint64_t*, uint32_t*)>(0x0081a600)(record, write, memory, pitch);
}
D1_FAITHFUL(00818f80, dynamic_texture_lock);

D1_GAME_ABI void dynamic_texture_record_unlock(DynamicTexture* record) {
    reinterpret_cast<uint8_t*>(record)[2] &= 0xFB;
}
D1_FAITHFUL(0081a640, dynamic_texture_record_unlock);

D1_GAME_ABI void dynamic_texture_unlock(uint64_t index) {
    auto* record = reinterpret_cast<DynamicTexture*>(&image_global<uint8_t>(0x026f2398) + 0x18 + (index & 0xFFFFFFFF) * 0xE0);
    game_function<D1_GAME_ABI void(DynamicTexture*)>(0x0081a640)(record);
}
D1_FAITHFUL(00818fa0, dynamic_texture_unlock);

}  // namespace d1::engine::gfx
