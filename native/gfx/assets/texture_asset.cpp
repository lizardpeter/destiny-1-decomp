// The game's texture assets (texture_asset.h).
#include "texture_asset.h"

#include <algorithm>
#include <cstring>

#include "../formats.h"

namespace d1::assets {
namespace {

// The header's bits (the console GPU's image resource: AMD, "Sea Islands Series 3D/Compute", image resource
// definition), by 32-bit word.
struct Header {
    uint32_t w[8];
    uint32_t bits(int word, int at, int count) const { return w[word] >> at & ((1u << count) - 1); }
};
enum HeaderType : uint32_t { k3D = 10, kCube = 11, k1DArray = 12, k2DArray = 13 };

VkImageViewType shape_of(uint32_t type) {
    switch (type) {
    case k3D: return VK_IMAGE_VIEW_TYPE_3D;
    case kCube: return VK_IMAGE_VIEW_TYPE_CUBE;
    case k1DArray: case k2DArray: return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    default: return VK_IMAGE_VIEW_TYPE_2D;
    }
}

void set_format(TextureDesc& d, uint32_t data, uint32_t number, uint32_t swizzle) {
    const fmt::FormatInfo info = fmt::data_format(data);
    d.format = fmt::vk_format(data, number);
    d.element_bytes = info.bpp % 8 || info.bpp == 96 ? 0 : info.bpp / 8;
    d.blocks = info.block;
    d.sampled = number == 4 ? Sampled::Uint : number == 5 ? Sampled::Sint : Sampled::Float;
    d.swizzle = fmt::swizzle(swizzle);
}

template <class T> T field(const void* object, size_t at) {
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(object) + at, sizeof v);
    return v;
}

bool all_zero(const uint8_t* p, uint64_t n) {
    uint64_t any = 0, i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t v;
        std::memcpy(&v, p + i, 8);
        any |= v;
    }
    for (; i < n; ++i) any |= p[i];
    return any == 0;
}
// (a few spread samples say quickly that a level has data; only one whose samples are all zero is read whole)
bool level_empty(const uint8_t* p, uint64_t n) {
    constexpr uint64_t kSamples = 32, kSpan = 64;
    if (n > 4096)
        for (uint64_t k = 0; k < kSamples; ++k)
            if (!all_zero(p + (n - kSpan) * k / (kSamples - 1), kSpan)) return false;
    return all_zero(p, n);
}
// The first level with no data (all zero) while level 0 has some, or surface.levels.
uint32_t first_missing_level(const TextureDesc& desc, const tiling::Surface& sf, const uint8_t* stored) {
    if (sf.levels < 2 || desc.volume() || level_empty(stored + sf.mips[0].offset, sf.mips[0].size)) return sf.levels;
    for (uint32_t lv = 1; lv < sf.levels; ++lv)
        if (level_empty(stored + sf.mips[lv].offset, sf.mips[lv].size)) return lv;
    return sf.levels;
}

// Levels first.. from the level above: the 256x256 environment cube maps have only level 0 in the package.
// 2x2 averages for 8-bit RGBA, every other block for BCn (point-sampled, but the right colours), every other
// texel otherwise.
void make_missing_levels(const TextureDesc& desc, uint32_t first, const LinearLevels& at, uint8_t* out) {
    const uint32_t bytes = desc.element_bytes;
    const bool average = !desc.blocks && bytes == 4;
    for (uint32_t lv = first; lv < desc.levels; ++lv) {
        const uint32_t sw = desc.elements(std::max(1u, desc.width >> (lv - 1))), sh = desc.elements(std::max(1u, desc.height >> (lv - 1)));
        const uint32_t dw = desc.elements(std::max(1u, desc.width >> lv)), dh = desc.elements(std::max(1u, desc.height >> lv));
        for (uint32_t layer = 0; layer < desc.layers; ++layer) {
            const uint8_t* const src = out + at.offset[lv - 1] + uint64_t(layer) * sw * sh * bytes;
            uint8_t* const dst = out + at.offset[lv] + uint64_t(layer) * dw * dh * bytes;
            for (uint32_t y = 0; y < dh; ++y)
                for (uint32_t x = 0; x < dw; ++x) {
                    const uint32_t x0 = std::min(2 * x, sw - 1), y0 = std::min(2 * y, sh - 1);
                    const uint8_t* const a = src + (uint64_t(y0) * sw + x0) * bytes;
                    uint8_t* const d = dst + (uint64_t(y) * dw + x) * bytes;
                    if (!average) { std::memcpy(d, a, bytes); continue; }
                    const uint32_t x1 = std::min(x0 + 1, sw - 1), y1 = std::min(y0 + 1, sh - 1);
                    const uint8_t *b = src + (uint64_t(y0) * sw + x1) * 4, *c = src + (uint64_t(y1) * sw + x0) * 4,
                                  *e = src + (uint64_t(y1) * sw + x1) * 4;
                    for (int k = 0; k < 4; ++k) d[k] = uint8_t((a[k] + b[k] + c[k] + e[k] + 2) / 4);
                }
        }
    }
}

}  // namespace

TextureAsset read_texture_asset(const void* object) {
    Header h;
    std::memcpy(h.w, object, sizeof h.w);
    TextureAsset a;
    TextureDesc& d = a.desc;
    set_format(d, h.bits(1, 20, 6), h.bits(1, 26, 4), h.bits(3, 0, 12));
    d.shape = shape_of(h.bits(3, 28, 4));
    d.width = h.bits(2, 0, 14) + 1, d.height = h.bits(2, 14, 14) + 1;
    const uint32_t depth = h.bits(4, 0, 13) + 1, last_layer = h.bits(5, 13, 13);
    d.depth = d.volume() ? depth : 1;
    d.layers = d.shape == VK_IMAGE_VIEW_TYPE_2D_ARRAY ? last_layer + 1 : d.cube() ? std::max(6u, (last_layer + 1) / 6 * 6) : 1;
    d.levels = std::min(h.bits(3, 16, 4) + 1, tiling::kMaxMips);
    a.storage = {h.bits(3, 20, 5), h.bits(4, 13, 14) + 1, depth, h.bits(3, 25, 1) != 0};
    // (the object goes on past the header with the authored size)
    a.full_width = field<uint16_t>(object, 0x28), a.full_height = field<uint16_t>(object, 0x2A), a.full_depth = field<uint16_t>(object, 0x2C);
    a.full_levels = field<uint8_t>(object, 0x31);
    a.streamed = field<uint8_t>(object, 0x34) != 0 && a.full_levels > 1;
    a.block_rounded = field<uint8_t>(object, 0x35) != 0;
    return a;
}

bool made_texture(uint32_t format, uint32_t width, uint32_t height, uint32_t levels, TextureAsset& a) {
    a = {};
    set_format(a.desc, format & 63, format >> 8 & 15, format >> 12 & 0xFFF);
    a.desc.width = width, a.desc.height = height, a.desc.levels = levels;
    a.full_width = uint16_t(width), a.full_height = uint16_t(height), a.full_levels = uint8_t(levels);
    return a.desc.format != VK_FORMAT_UNDEFINED && a.desc.element_bytes;
}

// (as the engine lays out the chain at 007d4480)
void set_resident_mips(TextureAsset& a, bool top) {
    TextureDesc& d = a.desc;
    uint32_t w = a.full_width, h = a.full_height, depth = a.full_depth, levels = a.full_levels;
    if (!top) {
        w = std::max(1u, w >> 1), h = std::max(1u, h >> 1), depth = std::max(1u, depth >> 1);
        if (a.block_rounded) w = (w + 3) & ~3u, h = (h + 3) & ~3u;
        levels = levels ? levels - 1 : 0;
    }
    d.width = w, d.height = h, d.levels = std::clamp(levels, 1u, tiling::kMaxMips);
    a.storage.slices = d.volume() ? std::max(1u, depth) : 1;
    if (d.volume()) d.depth = a.storage.slices;
    a.storage.pitch = 0;
}

bool stored_layout(const TextureDesc& d, const TextureStorage& s, tiling::Surface& sf) {
    if (d.format == VK_FORMAT_UNDEFINED || !d.element_bytes || !d.width || !d.height || d.width > 16384 || d.height > 16384) return false;
    sf = {};
    sf.tile_mode = s.tile_mode, sf.bpp = d.element_bytes * 8, sf.block = d.blocks, sf.pow2 = s.padded;
    sf.width = d.width, sf.height = d.height, sf.pitch = s.pitch, sf.depth = d.depth;
    sf.layers = d.layers, sf.levels = d.levels;
    sf.stored_layers = d.cube() ? s.slices * 6 : d.shape == VK_IMAGE_VIEW_TYPE_2D_ARRAY ? s.slices : 1;
    tiling::layout(sf);
    return sf.total_size != 0;
}

LinearLevels linear_levels(const TextureDesc& d) {
    LinearLevels l;
    l.offset.resize(d.levels), l.size.resize(d.levels);
    for (uint32_t lv = 0; lv < d.levels; ++lv) {
        l.size[lv] = uint64_t(d.elements(std::max(1u, d.width >> lv))) * d.elements(std::max(1u, d.height >> lv)) * d.element_bytes *
                     (d.volume() ? std::max(1u, d.depth >> lv) : d.layers);
        l.offset[lv] = l.total;
        l.total += (l.size[lv] + 15) & ~15ull;
    }
    return l;
}

bool unpack_texture(const TextureDesc& d, const tiling::Surface& sf, const LinearLevels& levels, const uint8_t* stored, uint8_t* out) {
    const uint32_t missing = first_missing_level(d, sf, stored);
    for (uint32_t lv = 0; lv < missing; ++lv) tiling::detile(sf, lv, stored, out + levels.offset[lv]);
    if (missing < d.levels) make_missing_levels(d, missing, levels, out);
    return missing < d.levels;
}

}  // namespace d1::assets
