// The vertex fetch shader generator the engine links from the console SDK's graphics utility library: from a
// vertex shader's header (its input usage table and registers) it writes the GCN program that loads each vertex
// attribute into the VGPRs the vertex shader expects. The engine runs it for the vertex shaders it builds from
// embedded binaries (007e4fd0). Names made up (records/names.tsv); the file path is a proposal.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// What the generator works from (0x40 bytes, zeroed by its callers first).
struct FetchShaderBuild {
    uint16_t size;              // +0x00 the program's bytes
    uint16_t flags;             // +0x02 bit 0: the instance id is in VGPR 2 instead of 1
    uint32_t first_vgpr;        // +0x04 the first VGPR the attributes are loaded into
    uint32_t per_batch;         // +0x08 loads issued before each wait
    uint32_t vgpr_count;        // +0x0c the vertex shader's VGPR count field after the loads (and its 0x3000000 bits)
    const uint32_t* step;       // +0x10 per input: 0 vertex index, 1-3 instance step registers (none: vertex index)
    uint8_t inputs;             // +0x18 the vertex shader's input count
    uint8_t vertex_base_sgpr;   // +0x19 (0: none) s_add the vertex offset
    uint8_t instance_base_sgpr; // +0x1a (0: none) s_add the instance offset
    uint8_t unknown_1b;
    uint32_t slots;             // +0x1c usage slots in the header
    const uint8_t* input_table; // +0x20 4 bytes per input: semantic, destination VGPR, VGPR count
    const uint8_t* slot_table;  // +0x28 4 bytes per usage slot: type, api slot, start register
    uint32_t remap_count;       // +0x30
    const uint32_t* remap;      // +0x38 semantic -> vertex buffer slot (none: the semantic is the slot)
};
static_assert(sizeof(FetchShaderBuild) == 0x40 && offsetof(FetchShaderBuild, step) == 0x10 &&
              offsetof(FetchShaderBuild, inputs) == 0x18 && offsetof(FetchShaderBuild, slots) == 0x1c &&
              offsetof(FetchShaderBuild, remap) == 0x38);

// 00f82fe0: the build's sizes and registers from the vertex shader's registers (regs: its header + 8).
D1_GAME_ABI void fetch_shader_plan(FetchShaderBuild* b, const uint32_t* regs, int32_t inputs, const uint32_t* step,
                                   uint8_t vertex_base_sgpr, uint8_t instance_base_sgpr);
// 00f83180: writes the program (b->size bytes) to out.
D1_GAME_ABI void fetch_shader_write(uint32_t* out, const FetchShaderBuild* b);
// 00f8e960: the program's size for a vertex shader header.
D1_GAME_ABI uint64_t fetch_shader_size(const uint32_t* vs_header);
// 00f8e9d0: writes the program for a vertex shader header to out; the shader object's +0 gets the VGPR field.
D1_GAME_ABI void fetch_shader_generate(uint32_t* out, uint32_t* object, const uint32_t* vs_header, const uint32_t* step);

}  // namespace d1::engine::gfx
