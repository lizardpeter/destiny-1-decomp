// The texture builder: composes a texture from blocks of other textures (or fill blocks) in a staging copy,
// then tiles each mip of the staging copy into the texture's memory. Called through the resource callback
// table (0254ee60). Names made up (records/names.tsv).
#pragma once
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::gfx {

// One source region: a texture (by tag) whose blocks are copied to (x, y) of the built texture, or fill
// blocks when the texture is absent or does not match. Sizes in texels; blocks are 4x4 texels.
struct TextureBuildPart {
    uint8_t unknown_00[8];
    uint32_t source;        // +0x08 the source texture's tag, 0xFFFFFFFF: none
    uint32_t width;         // +0x0c the region's width (and the source's, for its blocks to be used)
    uint32_t height;        // +0x10
    uint32_t pitch;         // +0x14 the built texture's width
    uint8_t unknown_18[4];
    uint32_t x;             // +0x1c where the region goes in the built texture
    uint32_t y;             // +0x20
    uint32_t format;        // +0x24 0 and 2: 8-byte blocks (fill 0165fc3c / 0165fc44), 1: 16-byte blocks (0165fc50)
};
static_assert(sizeof(TextureBuildPart) == 0x28);

// texture_build (007d4e20): marks the texture (tag) as being built (000e3d30), composes the parts into the
// staging copy, mip first_mip to 4 (each mip's place from 007d6220), then tiles mips 0 to 4 - first_mip
// from the staging copy into the memory of the texture's low-mip handle (000de470) with the tiling of each
// mip (007d61e0, 00f8a330), and ends the build (000e3d50). A part's blocks come from its source's low-mip
// memory when the source has the part's size, two bytes per block dword (+0x30), the expected format
// (00f846b0: 0x23 or 0x27) and 5 mips (+0x31); otherwise each block is the fill block.
D1_GAME_ABI void texture_build(int32_t owner, uint8_t* staging, uint32_t texture, const TextureBuildPart* parts,
                               int32_t count, int32_t first_mip);

}  // namespace d1::engine::gfx
