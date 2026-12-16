// texture_build, enhanced (P0047, P0050): the engine's texture builder composes the texture's mips in its
// staging copy exactly as the faithful function does, and the composed mips become the native texture's
// contents as they are (native_texture_built). Nothing is tiled into the engine's memory, and no console
// descriptor is read for the mips' places: they lie one after another in the staging copy, linear.
#include "engine/gfx/texture_builder.h"

#include <cstring>

#include "device_lists.h"

namespace d1::engine::gfx {

namespace {
uint8_t* tag_object(uint32_t tag) {
    const int32_t hi = int32_t(tag) >> 13;
    const uint64_t block = uint64_t((uint32_t(hi) >> 18 | 0x3FF) & uint32_t(hi)) << 6;
    const uint8_t* table = *image_global<const uint8_t* const*>(0x01a238a0);
    uint8_t* base;
    int32_t size, mask;
    std::memcpy(&base, table + block + 0x10, 8);
    std::memcpy(&size, table + block + 0x30, 4);
    std::memcpy(&mask, table + block + 0x34, 4);
    const uint64_t at = uint64_t(uint32_t((tag & 0x1FFF) * uint32_t(size)));
    uint64_t gen;
    std::memcpy(&gen, base + at + 8, 8);
    return base + at - (uint64_t(int64_t(mask)) & gen);
}
uint32_t low_mip_handle(uint32_t tag) { return game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x000de470)(tag); }
template <class T> T at(const uint8_t* p, uint64_t off) { T v; std::memcpy(&v, p + off, sizeof v); return v; }
// the asset's data format (its description's word 1 bits 20-25, as the console library's getter 00f846b0 reads it)
uint32_t asset_format(const uint8_t* tex) { return at<uint32_t>(tex, 4) >> 20 & 0x3F; }
}  // namespace

D1_GAME_ABI void texture_build_enhanced(int32_t owner, uint8_t* staging, uint32_t texture, const TextureBuildPart* parts,
                                        int32_t count, int32_t first_mip) {
    game_function<D1_GAME_ABI void(int32_t, uint32_t)>(0x000e3d30)(owner, texture);
    const uint32_t mips = uint32_t(5 - first_mip);
    uint32_t built_w = 0, built_h = 0;  // (the texture's size, as its native texture has it)
    const bool native = native_texture_build_size(texture, &built_w, &built_h);
    uint32_t block_bytes = 0;
    if (count != 0) {
        uint64_t i = 0;
        do {
            const TextureBuildPart& p = parts[i];
            uint32_t dwords;  // per block
            const uint32_t* fill;
            if (p.format == 2) dwords = 2, fill = &image_global<const uint32_t>(0x0165fc44);
            else if (p.format == 1) dwords = 4, fill = &image_global<const uint32_t>(0x0165fc50);
            else if (p.format == 0) dwords = 2, fill = &image_global<const uint32_t>(0x0165fc3c);
            else dwords = 0, fill = nullptr;
            if (dwords) block_bytes = dwords * 4;
            const uint8_t* source = nullptr;
            if (p.source != 0xFFFFFFFF) {
                const uint32_t low = low_mip_handle(p.source);
                if (low != 0xFFFFFFFF) {
                    const uint8_t* memory = tag_object(low);
                    const uint32_t expected = (p.format == 2 || p.format == 0) ? 0x23 : p.format == 1 ? 0x27 : 0;
                    const uint8_t* tex = tag_object(p.source);
                    if (at<uint16_t>(tex, 0x28) != p.width || at<uint16_t>(tex, 0x2a) != p.height) memory = nullptr;
                    if (tex[0x30] != dwords * 2) memory = nullptr;
                    if (asset_format(tex) != expected) memory = nullptr;
                    source = memory;
                    if (tex[0x31] != 5) source = nullptr;
                }
            }
            uint32_t offset = 0;  // into the source's memory: past the mips before first_mip
            for (uint32_t m = 0; m != uint32_t(first_mip); ++m)
                offset += ((p.width >> (m & 31)) * dwords >> 2) * (p.height >> (m & 31));
            if (first_mip != 5 && dwords) {
                uint64_t mip_offset = 0;  // (the staging copy: mip after mip, linear blocks of the texture's width)
                uint32_t m = 0;
                do {
                    const uint32_t s = (m + uint32_t(first_mip)) & 31;
                    const uint32_t h = p.height >> s, y = p.y >> s, x = p.x >> s, pitch = p.pitch >> s, w = p.width >> s;
                    uint8_t* const out = staging + mip_offset;
                    if (source == nullptr) {
                        if (h != 0) {
                            const uint32_t row = pitch * dwords >> 2;
                            uint8_t* at_row = out + (uint64_t(y * row >> 2) + uint64_t(x * dwords >> 2)) * 4;
                            uint32_t r = 0;
                            do {
                                uint8_t* q = at_row;
                                for (uint32_t c = 0; c < w; c += 4, q += uint64_t(dwords) * 4)
                                    std::memcpy(q, fill, uint64_t(dwords) * 4);
                                at_row += uint64_t(row << 2);
                                r += 4;
                            } while (r < h);
                        }
                    } else {
                        const uint32_t row_bytes = w * dwords;
                        const uint32_t row_dwords = row_bytes >> 2;
                        const uint32_t next = row_dwords * h + offset;
                        if (h != 0 && row_dwords != 0) {
                            const uint8_t* from = source + offset;
                            const uint32_t row = pitch * dwords >> 2;
                            uint8_t* to = out + (uint64_t(y * row >> 2) + uint64_t(x * dwords >> 2)) * 4;
                            uint32_t r = 0;
                            do {
                                std::memcpy(to, from, uint64_t(row_dwords) * 4);
                                to += uint64_t(row << 2);
                                from += row_bytes & ~3u;
                                r += 4;
                            } while (r < h);
                        }
                        offset = next;
                    }
                    mip_offset += native_texture_build_mip_bytes(dwords * 4, built_w, built_h, s);
                    ++m;
                } while (m < mips);
            }
            ++i;
        } while (uint32_t(i) != uint32_t(count));
    }
    if (first_mip != 5 && block_bytes && native) native_texture_built(texture, staging, uint32_t(first_mip), mips);
    game_function<D1_GAME_ABI void(int32_t, uint32_t)>(0x000e3d50)(owner, texture);
}
D1_ENHANCED(007d4e20, texture_build_enhanced);

}  // namespace d1::engine::gfx
