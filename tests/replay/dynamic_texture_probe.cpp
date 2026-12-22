// The probe for verify_dynamic_texture.py: the reconstruction (engine/gfx/dynamic_texture.cpp); the table is the
// image's own (026f2398), patterned by the test.
#include <cstdint>

#include "engine/gfx/dynamic_texture.h"

namespace d1 {  // the enhanced unlock's native call (P0089), counted
uint64_t g_written[4];
void native_render_target_written(uint32_t id, const void* rows, uint32_t pitch) {
    ++g_written[0], g_written[1] = id, g_written[2] = uint64_t(rows), g_written[3] = pitch;
}
namespace engine::gfx {
D1_GAME_ABI bool dynamic_texture_lock_enhanced(uint64_t, uint32_t, uint64_t*, uint32_t*);
D1_GAME_ABI void dynamic_texture_unlock_enhanced(uint64_t);
}  // namespace engine::gfx
}  // namespace d1

extern "C" {
uint8_t recon_lock(uint64_t index, uint32_t write, uint64_t* memory, uint32_t* pitch) { return d1::engine::gfx::dynamic_texture_lock(index, write, memory, pitch); }
uint8_t recon_record_lock(uint64_t record, uint32_t write, uint64_t* memory, uint32_t* pitch) {
    return d1::engine::gfx::dynamic_texture_record_lock(reinterpret_cast<d1::engine::gfx::DynamicTexture*>(record), write, memory, pitch);
}
uint8_t enhanced_lock(uint64_t index, uint32_t write, uint64_t* memory, uint32_t* pitch) { return d1::engine::gfx::dynamic_texture_lock_enhanced(index, write, memory, pitch); }
void enhanced_unlock(uint64_t index, uint64_t* written) {
    for (uint64_t& w : d1::g_written) w = 0;
    d1::engine::gfx::dynamic_texture_unlock_enhanced(index);
    for (int i = 0; i < 4; ++i) written[i] = d1::g_written[i];
}
void recon_unlock(uint64_t index) { d1::engine::gfx::dynamic_texture_unlock(index); }
void recon_record_unlock(uint64_t record) {
    d1::engine::gfx::dynamic_texture_record_unlock(reinterpret_cast<d1::engine::gfx::DynamicTexture*>(record));
}
}
