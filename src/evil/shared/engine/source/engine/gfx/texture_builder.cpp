// The texture builder (include/engine/gfx/texture_builder.h). The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/texture_builder.h"

#include <cstring>

namespace d1::engine::gfx {

namespace {
// The object a tag names (as device_context.cpp's resolve_tag, which the original inlines).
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
void mip_place(void* texture, uint32_t mip, uint64_t* offset, uint64_t* size) {
    game_function<D1_GAME_ABI void(void*, uint32_t, uint64_t*, uint64_t*)>(0x007d6220)(texture, mip, offset, size);
}
template <class T> T at(const uint8_t* p, uint64_t off) { T v; std::memcpy(&v, p + off, sizeof v); return v; }
}  // namespace

D1_GAME_ABI void texture_build(int32_t owner, uint8_t* staging, uint32_t texture, const TextureBuildPart* parts,
                               int32_t count, int32_t first_mip) {
    game_function<D1_GAME_ABI void(int32_t, uint32_t)>(0x000e3d30)(owner, texture);
    const uint32_t mips = uint32_t(5 - first_mip);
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
            const uint8_t* source = nullptr;
            if (p.source != 0xFFFFFFFF) {
                const uint32_t low = low_mip_handle(p.source);
                if (low != 0xFFFFFFFF) {
                    const uint8_t* memory = tag_object(low);
                    const uint32_t expected = (p.format == 2 || p.format == 0) ? 0x23 : p.format == 1 ? 0x27 : 0;
                    const uint8_t* tex = tag_object(p.source);
                    if (at<uint16_t>(tex, 0x28) != p.width || at<uint16_t>(tex, 0x2a) != p.height) memory = nullptr;
                    if (tex[0x30] != dwords * 2) memory = nullptr;
                    if (game_function<D1_GAME_ABI uint8_t(const void*)>(0x00f846b0)(tex) != expected) memory = nullptr;
                    source = memory;
                    if (tex[0x31] != 5) source = nullptr;
                }
            }
            uint32_t offset = 0;  // into the source's memory: past the mips before first_mip
            for (uint32_t m = 0; m != uint32_t(first_mip); ++m)
                offset += ((p.width >> (m & 31)) * dwords >> 2) * (p.height >> (m & 31));
            if (first_mip != 5) {
                uint32_t m = 0;
                do {
                    uint64_t mip_offset, mip_size;
                    mip_place(tag_object(texture), m, &mip_offset, &mip_size);
                    const uint32_t s = (m + uint32_t(first_mip)) & 31;
                    const uint32_t h = p.height >> s, y = p.y >> s, x = p.x >> s, pitch = p.pitch >> s, w = p.width >> s;
                    uint8_t* const out = staging + mip_offset;
                    if (source == nullptr) {
                        if (h != 0) {
                            const uint32_t row = pitch * dwords >> 2;
                            uint8_t* at_row = out + (uint64_t(y * row >> 2) + uint64_t(x * dwords >> 2)) * 4;
                            uint32_t r = 0;
                            do {
                                if (w != 0) {
                                    uint32_t c = 0;
                                    if (dwords != 0) {
                                        uint8_t* q = at_row;
                                        do {
                                            uint32_t k = 0;
                                            do {
                                                std::memcpy(q + uint64_t(k) * 4, fill + k, 4);
                                                ++k;
                                            } while (k != dwords);
                                            q += uint64_t(dwords) * 4;
                                            c += 4;
                                        } while (c < w);
                                    } else {
                                        do c += 4; while (c < w);
                                    }
                                }
                                at_row += uint64_t(row << 2);
                                r += 4;
                            } while (r < h);
                        }
                    } else {
                        const uint32_t row_bytes = w * dwords;
                        const uint32_t row_dwords = row_bytes >> 2;
                        const uint32_t next = row_dwords * h + offset;
                        if (h != 0) {
                            if (row_dwords == 0) {
                                uint32_t r = 0;
                                do r += 4; while (r < h);
                            } else {
                                const uint8_t* from = source + offset;
                                const uint32_t row = pitch * dwords >> 2;
                                uint8_t* to = out + (uint64_t(y * row >> 2) + uint64_t(x * dwords >> 2)) * 4;
                                uint32_t r = 0;
                                do {
                                    uint32_t k = 0;
                                    do {
                                        std::memcpy(to + uint64_t(k) * 4, from + uint64_t(k) * 4, 4);
                                        ++k;
                                    } while (k < row_dwords);
                                    to += uint64_t(row << 2);
                                    from += row_bytes & ~3u;
                                    r += 4;
                                } while (r < h);
                            }
                        }
                        offset = next;
                    }
                    ++m;
                } while (m < mips);
            }
            ++i;
        } while (uint32_t(i) != uint32_t(count));
    }
    uint8_t* const built = tag_object(texture);
    const uint32_t low = low_mip_handle(texture);
    if (first_mip != 5) {
        uint8_t* const memory = tag_object(low);
        uint32_t m = 0;
        do {
            alignas(8) uint8_t tiling[0x28];
            game_function<D1_GAME_ABI bool(void*, void*, uint32_t, int32_t)>(0x007d61e0)(built, tiling, m, 0);
            uint64_t mip_offset, mip_size;
            mip_place(built, m, &mip_offset, &mip_size);
            game_function<D1_GAME_ABI uint64_t(void*, const void*, const void*)>(0x00f8a330)(memory + mip_offset, staging + mip_offset, tiling);
            ++m;
        } while (m < mips);
    }
    game_function<D1_GAME_ABI void(int32_t, uint32_t)>(0x000e3d50)(owner, texture);
}
D1_FAITHFUL(007d4e20, texture_build);

}  // namespace d1::engine::gfx
