// The engine's render-target records: a table at 026f2398 (header 0x18 bytes) of 0xE0-byte records,
// one per render target the engine allocates in its render-target region (0x81A8F0). A record holds
// the target's size and format, its address, its colour (CB) or depth (DB) register block and the T#
// its users sample (they bind the record's own T#, record +0xB4). Names made up (records/names.tsv);
// fields not yet understood are padding.
#pragma once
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
    uint8_t unknown_14[0x40 - 0x14];
    uint64_t address;            // +0x40 the target's memory
    uint8_t unknown_48[0x54 - 0x48];
    uint32_t depth_target[12];   // +0x54 the depth target's register block (Gnm DepthRenderTarget)
    uint16_t depth_stencil;      // +0x84 nonzero: the depth target has a stencil the T# can read
    uint8_t unknown_86[2];
    uint32_t color_target[11];   // +0x88 the colour target's register block (Gnm RenderTarget)
    uint32_t tsharp[8];          // +0xB4 the T# its users sample
    uint8_t unknown_d4[0xE0 - 0xD4];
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

constexpr uint64_t kRenderTargetTable = 0x026f2398;    // the table (records at +0x18)
constexpr uint64_t kRenderTargetRecords = 0x026f23b0;  // record 0

inline RenderTargetRecord* render_target_record(uint32_t id) {
    return &image_global<RenderTargetRecord>(kRenderTargetRecords + uint64_t(id) * sizeof(RenderTargetRecord));
}

D1_GAME_ABI void render_target_fill(RenderTargetRecord* rec, const RenderTargetFormat* format);
D1_GAME_ABI void render_target_fill_tsharp(RenderTargetRecord* rec, const RenderTargetFormat* format);
D1_GAME_ABI uint64_t render_target_release(uint32_t id);
D1_GAME_ABI uint64_t render_target_release_b(uint32_t id);

}  // namespace d1::engine::gfx
