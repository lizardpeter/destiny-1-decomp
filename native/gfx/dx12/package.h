#pragma once
#include "texture.h"
#include "../tiling.h"
#include <istream>
#include <unordered_map>

namespace d1::dx12 {
// Precomputed by tools/packages/dx12_textures.py from package files.
// Runtime callbacks only receive a native layout and immutable tile bytes.
struct PackageTexture {
    Surface initial, full;
    uint32_t tile, pitch, flags;
    static constexpr uint32_t pow2 = 1, streamed = 2, rounded = 4;
    Surface low() const {
        if (!(flags & streamed) || full.mips < 2) throw std::invalid_argument("no lower mip chain");
        auto half = [&](uint32_t n) {
            n = n < 4 ? 1 : n / 2;
            return flags & rounded ? (n + 3) & ~3u : n;
        };
        return {full.format, half(full.width), half(full.height), full.mips - 1};
    }
    tiling::Surface layout(const Surface& s, bool original) const {
        if (!s.bytes() || tile > 31 || flags > 7 || (original && (pitch < s.width || pitch > 16384)))
            throw std::invalid_argument("invalid DX12 package texture layout");
        tiling::Surface raw{};
        raw.tile_mode = tile;
        raw.width = s.width;
        raw.height = s.height;
        raw.pitch = original ? pitch : 0;
        raw.bpp = 8 * s.unit();
        raw.block = s.blocks();
        raw.pow2 = flags & pow2;
        raw.levels = s.mips;
        tiling::layout(raw);
        if (!raw.total_size || raw.total_size > UINT32_MAX) throw std::invalid_argument("bad tiled size");
        return raw;
    }
    static std::vector<uint8_t> unpack(const Surface& s, const tiling::Surface& raw,
                                       const uint8_t* src, uint64_t bytes) {
        if (!src || bytes < raw.total_size || raw.levels != s.mips)
            throw std::invalid_argument("truncated DX12 package texture");
        std::vector<uint8_t> result(s.bytes());
        auto* out = result.data();
        for (unsigned i = 0; i < s.mips; ++i) {
            tiling::detile(raw, i, src, out);
            out += size_t(s.pitch(i)) * s.rows(i);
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
