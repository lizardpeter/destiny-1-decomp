// The engine's render-target records: a table at 026f2398 (header 0x18 bytes) of 96 0xE0-byte records,
// one per render target the engine allocates in its render-target region (0x81A8F0). A record holds
// the target's size and format, its address, its colour (CB) or depth (DB) register block and the T#
// its users sample (they bind the record's own T#, record +0xB4). Names made up (records/names.tsv);
// fields not yet understood are padding.
#pragma once
#include "engine/gfx/device_context.h"
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

struct RenderTargetRecord {
    uint32_t flags;              // +0x00 0x10000 has a colour/depth target, 0x20000 has a T#, 0x100000 depth
                                 //       (+0x02, its third byte: 1 target filled, 2 T# filled)
    uint16_t width;              // +0x04
    uint16_t height;             // +0x06
    uint16_t slices;             // +0x08 (a T# of an array: 2 or more)
    uint8_t unknown_0a[6];
    int32_t region_handle;       // +0x10 its allocation in the region (-1: none)
    uint32_t id;                 // +0x14 its number in the table
    uint8_t unknown_18[0x40 - 0x18];
    uint64_t address;            // +0x40 the target's memory
    uint64_t cpu_memory;         // +0x48 the memory the CPU reads the target back from (flags bit 3)
    uint8_t unknown_50[0x54 - 0x50];
    uint32_t depth_target[12];   // +0x54 the depth target's register block (Gnm DepthRenderTarget)
    uint16_t depth_stencil;      // +0x84 nonzero: the depth target has a stencil the T# can read
    uint8_t unknown_86[2];
    uint32_t color_target[11];   // +0x88 the colour target's register block (Gnm RenderTarget)
    uint32_t tsharp[8];          // +0xB4 the T# its users sample
    uint8_t unknown_d4[4];
    uint32_t pitch;              // +0xD8 bytes per row of its memory
    uint8_t unknown_dc[4];
};
static_assert(sizeof(RenderTargetRecord) == 0xE0);
static_assert(offsetof(RenderTargetRecord, address) == 0x40);
static_assert(offsetof(RenderTargetRecord, depth_target) == 0x54);
static_assert(offsetof(RenderTargetRecord, depth_stencil) == 0x84);
static_assert(offsetof(RenderTargetRecord, color_target) == 0x88);
static_assert(offsetof(RenderTargetRecord, tsharp) == 0xB4);

// The format a fill takes: the engine's format code and, for the T#, how to build it (1: from the
// depth target's surface).
struct RenderTargetFormat {
    uint32_t code;
    uint32_t kind;
};

// What the engine asks a record for (008187e0, 00818930): flags at +0x10 (0x10: a T# alone, no target),
// the target's format at +0x18 and the T#'s at +0x1C.
struct RenderTargetDescriptor {
    uint8_t unknown_00[0x10];
    uint8_t flags;
    uint8_t unknown_11[7];
    uint32_t formats[3];  // +0x18: the target's format {code, kind} at +0x18, the T#'s at +0x1C (they overlap)
    const RenderTargetFormat* target_format() const { return reinterpret_cast<const RenderTargetFormat*>(&formats[0]); }
    const RenderTargetFormat* tsharp_format() const { return reinterpret_cast<const RenderTargetFormat*>(&formats[1]); }
};
static_assert(offsetof(RenderTargetDescriptor, formats) == 0x18);
static_assert(offsetof(RenderTargetDescriptor, flags) == 0x10);

// The format code of each of the engine's kinds of target (00819d20).
constexpr uint32_t kRenderTargetFormats[13] = {0x204001, 0x22C003, 0xFAC00A, 0xFAC00A, 0xFAC90A, 0xF2E009, 0x22C705,
                                               0x204704, 0x204704, 0x204704, 0xFAC70C, 0x22C70B, 0xFAC70E};

constexpr uint64_t kRenderTargetTable = 0x026f2398;    // the table (records at +0x18)
constexpr uint64_t kRenderTargetRecords = 0x026f23b0;  // record 0

inline RenderTargetRecord* render_target_record(uint32_t id) {
    return &image_global<RenderTargetRecord>(kRenderTargetRecords + uint64_t(id) * sizeof(RenderTargetRecord));
}

D1_GAME_ABI void render_target_fill(RenderTargetRecord* rec, const RenderTargetFormat* format);
D1_GAME_ABI uint64_t render_target_memory(uint16_t w, uint16_t h, uint16_t slices, uint32_t kind, uint16_t flags, uint32_t* pitch);
D1_GAME_ABI void render_target_display(uint8_t* table, const RenderTargetRegs* target);
D1_GAME_ABI void render_target_read_back(GfxDevice* device, const RenderTargetRecord* rec);
D1_GAME_ABI void render_target_fill_tsharp(RenderTargetRecord* rec, const RenderTargetFormat* format);
// render_target_select_slice (0081a2a0): the record's colour target renders slice `slice` alone (its
// register block's view word: first and last slice both `slice`, 00f82410), until its next fill sets
// every slice again. 00818a10 calls it by record id.
D1_GAME_ABI void render_target_select_slice(RenderTargetRecord* rec, uint32_t slice);
D1_GAME_ABI uint64_t render_target_release(uint32_t id);
D1_GAME_ABI uint64_t render_target_release_b(uint32_t id);
D1_GAME_ABI void render_target_release_c(uint32_t id);
// The T# copies (table +0x65CC, 0x20 bytes each): a snapshot of a record's T# its users bind.
constexpr uint64_t kRenderTargetTsharpCopies = kRenderTargetTable + 0x65CC;
D1_GAME_ABI uint32_t* render_target_copy_tsharp_in(uint8_t* table, uint32_t id);
D1_GAME_ABI uint32_t* render_target_copy_tsharp(uint32_t id);
D1_GAME_ABI uint32_t render_target_allocate(uint32_t key, const RenderTargetDescriptor* desc);
// 0081b130 (through 00818a50): the target set for a depth record and up to four colour records (id 0:
// none): each record's block, T# and id, and the size of the last one given (none: 008199c0 clears it).
D1_GAME_ABI void render_target_set_from_records(uint8_t* table, RenderTargetSet* set, uint32_t depth, uint32_t c0,
                                                uint32_t c1, uint32_t c2, uint32_t c3);
D1_GAME_ABI uint32_t render_target_allocate_b(uint32_t a, uint32_t b, const RenderTargetDescriptor* desc);

// The region the engine places its targets in (names made up): 20 slots of fixed sizes first, then the memory of the
// targets it makes and drops each frame, then the table's first records.
constexpr uint32_t kSurfaceSlots = 20;
constexpr uint32_t kFrameSurfaceBytes = 0xF00000;       // for the targets of a frame
constexpr uint32_t kSurfaceRegionBytes = 0x1C200000;    // the region
struct SurfaceSlotSize {     // 018dea40, one per slot
    uint32_t type;           // +0x00
    uint32_t lends;          // +0x04 1: a frame target with no memory left may lie in it while nobody has it
    uint32_t split;          // +0x08 in 1, 2 or 4 parts, one above the other (015d165c)
    uint32_t unknown_0c;
    uint32_t kind;           // +0x10 of target (kRenderTargetFormats)
    uint32_t width, height;  // +0x14 in all its parts
};
static_assert(sizeof(SurfaceSlotSize) == 0x1C);
inline const SurfaceSlotSize& surface_slot_size(uint32_t slot) { return image_global<const SurfaceSlotSize>(0x018dea40 + slot * 0x1CULL); }

// 0081a8f0: the region's memory, and that of the targets the CPU reads.
D1_GAME_ABI void surface_region_create(uint8_t* table);
void surface_region_create_sized(uint8_t* table, uint32_t bytes);
// 0081ab80: lays slot `slot` out at the region's end, with its halves (parts 1, 2) and quarters (3 to 6).
D1_GAME_ABI void surface_slot_place(uint8_t* table, int32_t slot);
void surface_slot_place_sized(uint8_t* table, int32_t slot, uint32_t width, uint32_t height);  // (shared with the enhanced one)
// 0081a980: the slots, the frame's memory after them and the first 20 records.
D1_GAME_ABI void surface_table_init(uint8_t* table);
void surface_table_init_sized(uint8_t* table, uint32_t frame_bytes);
// 007ed1c0: the size the 3D scene is drawn at (width, height, 1), within 320x240 and 1920x1080.
D1_GAME_ABI void scene_size(uint16_t* size);
// 0082fbf0: a render view's size held to 2048 x 2048; whether it was larger.
D1_GAME_ABI bool view_size_limit(uint16_t* width, uint16_t* height);

// What a record's blocks and T# hold natively (enhanced): no console words, only the fill they name (0xD2 << 24 |
// fill reference), which the engine carries along wherever it copies them; and the reference in a block (~0u: none).
constexpr uint32_t native_target_mark(uint32_t reference) { return 0xD2000000u | (reference & 0xFFFFF); }
inline uint32_t native_target_of(const void* block) {
    const uint32_t w = *static_cast<const uint32_t*>(block);
    return (w >> 24) == 0xD2 ? w & 0xFFFFF : ~0u;
}

}  // namespace d1::engine::gfx
