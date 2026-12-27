#pragma once
#include "texture.h"
#include "../assets/tiling.h"
#include <istream>
#include <unordered_map>

namespace d1::dx12 {
// Precomputed by tools/packages/dx12_textures.py from package files.
// Runtime callbacks only receive a native layout and immutable tile bytes.
struct PackageTexture {
    Surface initial, full;
    uint32_t tile, pitch, flags;
    static constexpr uint32_t pow2 = 1, streamed = 2, rounded = 4, cube = 8;
    uint32_t volume_depth() const { return flags >> 8; }
    Surface low() const {
        if (!(flags & streamed) || full.mips < 2) throw std::invalid_argument("no lower mip chain");
        auto half = [&](uint32_t n) {
            n = n < 4 ? 1 : n / 2;
            return flags & rounded ? (n + 3) & ~3u : n;
        };
        return {full.format, half(full.width), half(full.height), full.mips - 1};
    }
    tiling::Surface layout(const Surface& s, bool original) const {
        if (!s.bytes() || tile > 31 || (flags & 0xf0) ||
            ((flags & cube) && (volume_depth() || s.width != s.height)) || volume_depth() > 2048 ||
            (volume_depth() && ((flags & streamed) || (s.blocks() && (s.code() != 39 || s.type())) || s.width > 2048 || s.height > 2048)) || (original && (pitch < s.width || pitch > 16384)))
            throw std::invalid_argument("invalid DX12 package texture layout");
        tiling::Surface raw{};
        raw.tile_mode = tile;
        raw.width = s.width;
        raw.height = s.height;
        raw.layers = flags & cube ? 6 : 1;
        raw.depth = std::max(1u, volume_depth());
        raw.pitch = original ? pitch : 0;
        raw.bpp = 8 * s.unit();
        raw.block = s.blocks();
        raw.pow2 = flags & pow2;
        raw.levels = s.mips;
        tiling::layout(raw);
        if (!raw.total_size || raw.total_size > UINT32_MAX) throw std::invalid_argument("bad tiled size");
        return raw;
    }
    // BC5 stores two independent BC4 channels. Expand unsigned volumes
    // into RG8 slices so the shader can use a genuine Texture3D view.
    static std::vector<uint8_t> expand_bc5(Surface& s, uint32_t depth, const std::vector<uint8_t>& blocks) {
        if (s.code() != 39 || s.type() || !s.bytes() || !depth || depth > 2048)
            throw std::invalid_argument("bad DX12 BC5 volume");
        auto channel = [](const uint8_t* b, uint8_t* out, unsigned stride, unsigned w, unsigned h) {
            uint8_t palette[8]{b[0], b[1], 0, 0, 0, 0, 0, 255};
            const unsigned n = b[0] > b[1] ? 7 : 5;
            for (unsigned k = 1; k < n; ++k)
                palette[k + 1] = uint8_t(((n - k) * b[0] + k * b[1] + n / 2) / n);
            uint64_t selectors = 0;
            for (unsigned k = 0; k < 6; ++k) selectors |= uint64_t(b[2+k]) << (8*k);
            for (unsigned y = 0; y < std::min(4u, h); ++y)
                for (unsigned x = 0; x < std::min(4u, w); ++x)
                    out[(y*stride+x)*2] = palette[(selectors >> (3*(4*y+x))) & 7];
        };
        std::vector<uint8_t> result;
        size_t offset = 0;
        for (uint32_t i = 0; i < s.mips; ++i) {
            const unsigned w = std::max(1u, s.width >> i), h = std::max(1u, s.height >> i);
            for (unsigned z = 0; z < std::max(1u, depth >> i); ++z) {
                const auto base = result.size();
                if (blocks.size() - offset < size_t(s.pitch(i)) * s.rows(i)) throw std::invalid_argument("short BC5 slice");
                result.resize(base + size_t(w)*h*2);
                for (unsigned y = 0; y < h; y += 4)
                    for (unsigned x = 0; x < w; x += 4) {
                        auto* out = result.data() + base + (y*w+x)*2;
                        channel(blocks.data()+offset, out, w, w-x, h-y);
                        channel(blocks.data()+offset+8, out+1, w, w-x, h-y);
                        offset += 16;
                    }
            }
        }
        if (offset != blocks.size()) throw std::invalid_argument("trailing BC5 data");
        s.format = (s.format & ~63u) | 3u;
        return result;
    }
    static std::vector<uint8_t> unpack(const Surface& s, const tiling::Surface& raw,
                                       const uint8_t* src, uint64_t bytes) {
        if ((raw.layers != 1 && raw.layers != 6) || (raw.layers == 6 && raw.depth != 1) || !src || bytes < raw.total_size || raw.levels != s.mips)
            throw std::invalid_argument("truncated DX12 package texture");
        uint64_t total = 0;
        for (unsigned i = 0; i < s.mips; ++i)
            total += uint64_t(s.pitch(i)) * s.rows(i) * std::max(1u, raw.depth >> i) * raw.layers;
        if (total > raw.total_size) throw std::invalid_argument("undersized tiled volume");
        std::vector<uint8_t> result(total);
        auto* out = result.data();
        for (unsigned i = 0; i < s.mips; ++i) {
            tiling::detile(raw, i, src, out);
            out += size_t(s.pitch(i)) * s.rows(i) * std::max(1u, raw.depth >> i) * raw.layers;
        }
        return result;
    }
};
static_assert(sizeof(PackageTexture) == 44);

class TextureIndex {
    std::unordered_map<uint32_t, PackageTexture> records;
public:
    void load(std::istream& input) {
        uint32_t header[3]{};
        if (!input.read(reinterpret_cast<char*>(header), sizeof header) ||
            header[0] != 0x58543144 || header[1] != 1 || !header[2] || header[2] > 4194304)
            throw std::invalid_argument("bad D1TX index");
        decltype(records) next;
        for (uint32_t i = 0; i < header[2]; ++i) {
            uint32_t key;
            PackageTexture t;
            if (!input.read(reinterpret_cast<char*>(&key), sizeof key) ||
                !input.read(reinterpret_cast<char*>(&t), sizeof t) || key == UINT32_MAX ||
                !next.emplace(key, t).second || t.full.format != t.initial.format)
                throw std::invalid_argument("invalid D1TX entry");
            t.layout(t.initial, true);
            if (t.flags & PackageTexture::streamed) {
                t.layout(t.full, false);
                t.layout(t.low(), false);
            }
        }
        if (input.peek() != std::char_traits<char>::eof()) throw std::invalid_argument("trailing D1TX data");
        records.swap(next);
    }
    void associate(uint32_t handle, uint32_t file) {
        const auto layout = records.at(file);
        records.insert_or_assign(handle, layout);
    }
    const PackageTexture& at(uint32_t handle) const { return records.at(handle); }
};
}
