// The engine's dynamic textures: textures in the render-target table (026f2398, records 0xE0 bytes apart)
// whose memory the CPU writes between dynamic_texture_lock (00818f80) and dynamic_texture_unlock. Names made up
// (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// A record of the table as the lock and unlock see it (at 026f23b0 + index * 0xE0).
struct DynamicTexture {
    uint32_t flags;          // +0x00 bit 3: the second memory (+0x48) is current; byte +2 bit 2: locked for a CPU write
    uint8_t unknown_04[0x3c];
    uint64_t memory[2];      // +0x40 the texture's memory (+0x48 when flags bit 3)
    uint8_t unknown_50[0x64];
    uint32_t tsharp[8];      // +0xb4 the T# the engine samples it through (render_target_copy_tsharp)
    uint8_t unknown_d4[4];
    uint32_t pitch;          // +0xd8 bytes per row the lock reports
};
static_assert(offsetof(DynamicTexture, memory) == 0x40 && offsetof(DynamicTexture, tsharp) == 0xb4 && offsetof(DynamicTexture, pitch) == 0xd8);

// dynamic_texture_lock (00818f80): the texture's memory and row pitch for the CPU; false when it has none. write:
// the callers' intent (1 they write it, 0 they read what the GPU left there), which the original ignores.
D1_GAME_ABI bool dynamic_texture_lock(uint64_t index, uint32_t write, uint64_t* memory, uint32_t* pitch);
// 0081a600: the record's lock.
D1_GAME_ABI bool dynamic_texture_record_lock(DynamicTexture* record, uint32_t write, uint64_t* memory, uint32_t* pitch);
// dynamic_texture_unlock (00818fa0): the CPU write that dynamic_texture_lock began is over: clears the record's
// locked bit (0081a640, byte +2 bit 2). index: its low 32 bits.
D1_GAME_ABI void dynamic_texture_unlock(uint64_t index);
// 0081a640: the record's unlock.
D1_GAME_ABI void dynamic_texture_record_unlock(DynamicTexture* record);

}  // namespace d1::engine::gfx
