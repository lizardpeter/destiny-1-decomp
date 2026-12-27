// The game's format codes (its assets and its engine name formats by the console GPU's data and number format)
// -> sizes and Vulkan formats.
#pragma once
#include <cstdint>

#include "vk/vk.h"

namespace d1::fmt {

struct FormatInfo {
    uint32_t bpp = 0;     // bits per element (texel, or 4x4 block)
    bool block = false;   // BCn
    uint8_t comps = 0;
};

// data format: IMG_DATA_FORMAT_*
FormatInfo data_format(uint32_t dfmt);
// Vulkan format for a sampled image / render target; VK_FORMAT_UNDEFINED when unsupported.
// nfmt: IMG_NUM_FORMAT_* (0 UNORM, 1 SNORM, 2 USCALED, 3 SSCALED, 4 UINT, 5 SINT, 7 FLOAT, 9 SRGB)
VkFormat vk_format(uint32_t dfmt, uint32_t nfmt);
VkFormat vertex_format(uint32_t dfmt, uint32_t nfmt);  // a vertex attribute's
VkFormat unorm_of(VkFormat f);  // the format an sRGB one's bytes are copied as (undefined: any other)
uint32_t texel_bytes(VkFormat f);  // (an uncompressed colour format the CPU writes; 0: any other)
// A channel order, 3 bits each for r g b a (0 zero, 1 one, 4 r, 5 g, 6 b, 7 a).
VkComponentMapping swizzle(uint32_t code);
// CB_COLOR_INFO FORMAT (COLOR_*) / NUMBER_TYPE -> the same data-format numbering
uint32_t color_to_data_format(uint32_t color_format);

}  // namespace d1::fmt
