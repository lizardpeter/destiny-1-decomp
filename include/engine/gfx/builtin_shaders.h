// The engine's built-in shaders: vertex and pixel shaders it builds at start-up from shader binaries embedded in
// the executable (the full-screen pass, clears, copies, UI and debug drawing). Names made up
// (records/names.tsv); the file path is a proposal.
#pragma once
#include <cstdint>

#include "d1/image.h"
#include "engine/gfx/device_context.h"

namespace d1::engine::gfx {

// An embedded shader binary: the shader's header at +0x34 (its first word's top byte the usage slot count),
// the program at +0x34 + the word at +0x3c, the program's size from the header's first word and the short at +0x38.
struct ShaderBlob {
    const uint32_t* header;  // +0x00
    const uint8_t* code;     // +0x08
    uint32_t code_bytes;     // +0x10
};
// 00f8e910 (console SDK library): the parts of an embedded shader binary.
D1_GAME_ABI void shader_blob_parse(ShaderBlob* out, const uint8_t* blob);
// 007e4fd0: a vertex shader object (0x18 bytes, then the header at +0x14) and its memory (the program, then the
// generated fetch shader): +0 the fetch shader's VGPR field, +4 the fetch shader's offset, +8 its address, the
// header's program address at +0x1c/+0x20. None when an allocation fails.
D1_GAME_ABI void* builtin_vertex_shader(const uint8_t* blob);
// 007e5120: a pixel shader object (the header, its program address at +8/+0xc) and its program's memory.
D1_GAME_ABI void* builtin_pixel_shader(const uint8_t* blob);
// 007e5220: the full-screen pass's shaders (device->globals->fullscreen_vs / fullscreen_ps).
D1_GAME_ABI void builtin_fullscreen_shaders(GfxDevice* device);
// (enhanced: native shaders, P0051)
D1_GAME_ABI void* builtin_pixel_shader_enhanced(const uint8_t* blob);

}  // namespace d1::engine::gfx
