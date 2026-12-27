// The game's texture assets, read once as they load: a texture's header in the packages (words in the
// console GPU's format, as the shaders' code is) becomes a description a PC renderer uses, and its stored
// bytes, tiled for the console, become plain rows. Nothing past this file knows how a package stores a texture.
#pragma once
#include <cstdint>
#include <vector>

#include "tiling.h"
#include "../vk/vk.h"

namespace d1::assets {

enum class Sampled : uint8_t { Float, Uint, Sint };  // what a shader reads from it

struct TextureDesc {
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t element_bytes = 0;  // of a texel, or of a 4x4 block
    bool blocks = false;         // BCn
    Sampled sampled = Sampled::Float;
    VkImageViewType shape = VK_IMAGE_VIEW_TYPE_2D;
    uint32_t width = 0, height = 0, depth = 1, layers = 1, levels = 1;
    VkComponentMapping swizzle{};

    bool volume() const { return shape == VK_IMAGE_VIEW_TYPE_3D; }
    bool cube() const { return shape == VK_IMAGE_VIEW_TYPE_CUBE; }
    uint32_t elements(uint32_t texels) const { return blocks ? (texels + 3) / 4 : texels; }
};

// How a package stores a texture's bytes.
struct TextureStorage {
    uint32_t tile_mode = 0, pitch = 0;  // (pitch in texels; 0: from the width)
    uint32_t slices = 1;                // stored for an array, cubes for a cube map
    bool padded = false;                // its mips padded to powers of two
};

struct TextureAsset {
    TextureDesc desc;        // the mips in memory now: all of them, or a streamed texture's without the top one
    TextureStorage storage;
    // as authored, every mip there
    uint16_t full_width = 0, full_height = 0, full_depth = 1;
    uint8_t full_levels = 0;
    bool streamed = false;   // its top mip comes and goes
    bool block_rounded = false;  // the chain without the top mip starts at whole 4x4 blocks
};

// The asset in an engine texture object (resource types 1 to 3), as its package stores it.
TextureAsset read_texture_asset(const void* object);
// A texture the engine makes itself. format: the engine's code (data format | number format << 8 | swizzle << 12).
// False if no GPU format is that.
bool made_texture(uint32_t format, uint32_t width, uint32_t height, uint32_t levels, TextureAsset& out);
// The engine loaded a streamed texture's whole chain, or the chain without its top mip.
void set_resident_mips(TextureAsset& asset, bool top);

// The layout of its stored bytes (surface.total_size of them); false if this is no texture that can be read.
bool stored_layout(const TextureDesc& desc, const TextureStorage& storage, tiling::Surface& surface);

// Level offsets into plain rows: every level the description has, each at a 16-byte boundary.
struct LinearLevels {
    std::vector<uint64_t> offset, size;
    uint64_t total = 0;
};
LinearLevels linear_levels(const TextureDesc& desc);
// The stored bytes as plain rows (out: levels.total bytes). Levels the package holds no data for, which the console
// made on its GPU, are made from the level above; true if there were any.
bool unpack_texture(const TextureDesc& desc, const tiling::Surface& surface, const LinearLevels& levels, const uint8_t* stored, uint8_t* out);

}  // namespace d1::assets
