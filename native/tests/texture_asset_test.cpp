// Texture assets (gfx/assets/texture_asset.h): a header's fields, the chain without the top mip, and the
// stored bytes as plain rows, levels the package has no data for included.
#include "assets/texture_asset.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

using namespace d1;
using namespace d1::assets;

#define CHECK(x) do { if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

struct Object {
    std::array<uint32_t, 20> w{};
    void bits(int word, int at, int count, uint32_t v) { w[word] = (w[word] & ~(((1u << count) - 1) << at)) | v << at; }
    template <class T> void field(size_t at, T v) { std::memcpy(reinterpret_cast<uint8_t*>(w.data()) + at, &v, sizeof v); }
};

static Object texture(uint32_t data, uint32_t number, uint32_t type, uint32_t width, uint32_t height, uint32_t depth, uint32_t layers, uint32_t levels) {
    Object o;
    o.bits(1, 20, 6, data), o.bits(1, 26, 4, number);
    o.bits(2, 0, 14, width - 1), o.bits(2, 14, 14, height - 1);
    o.bits(3, 0, 12, 4 | 5 << 3 | 6 << 6 | 7 << 9), o.bits(3, 16, 4, levels - 1), o.bits(3, 20, 5, 8), o.bits(3, 28, 4, type);
    o.bits(4, 0, 13, depth - 1), o.bits(4, 13, 14, width - 1), o.bits(5, 13, 13, layers - 1);
    o.field<uint16_t>(0x28, uint16_t(width)), o.field<uint16_t>(0x2A, uint16_t(height)), o.field<uint16_t>(0x2C, uint16_t(depth));
    o.field<uint8_t>(0x31, uint8_t(levels));
    return o;
}

int main() {
    // a streamed BC1 texture: 1024x512, 11 levels
    Object o = texture(35, 9, 9, 1024, 512, 1, 1, 11);
    o.field<uint8_t>(0x34, 1), o.field<uint8_t>(0x35, 1);
    TextureAsset a = read_texture_asset(o.w.data());
    CHECK(a.desc.format == VK_FORMAT_BC1_RGBA_SRGB_BLOCK && a.desc.element_bytes == 8 && a.desc.blocks && a.desc.sampled == Sampled::Float);
    CHECK(a.desc.width == 1024 && a.desc.height == 512 && a.desc.depth == 1 && a.desc.layers == 1 && a.desc.levels == 11 && a.streamed);
    CHECK(a.desc.swizzle.r == VK_COMPONENT_SWIZZLE_R && a.desc.swizzle.a == VK_COMPONENT_SWIZZLE_A && a.desc.elements(5) == 2);
    CHECK(a.storage.tile_mode == 8 && a.storage.pitch == 1024 && !a.storage.padded);
    set_resident_mips(a, false);
    CHECK(a.desc.width == 512 && a.desc.height == 256 && a.desc.levels == 10 && a.full_width == 1024 && a.storage.pitch == 0);
    set_resident_mips(a, true);
    CHECK(a.desc.width == 1024 && a.desc.height == 512 && a.desc.levels == 11);

    // odd sizes without the top mip: whole blocks where the object says so, never 0
    std::mt19937 rng(0xD10133);
    for (int i = 0; i < 100000; ++i) {
        const uint32_t kind = i % 3, w = 1 + rng() % 16384, h = 1 + rng() % 16384, d = 1 + rng() % 2048, levels = 1 + rng() % 15;
        const bool rounded = rng() & 1;
        Object x = texture(10, 0, kind == 0 ? 9 : kind == 1 ? 10 : 11, w, h, d, 6, levels);
        x.field<uint8_t>(0x35, rounded);
        TextureAsset t = read_texture_asset(x.w.data());
        CHECK(t.desc.volume() == (kind == 1) && t.desc.cube() == (kind == 2) && t.desc.depth == (kind == 1 ? d : 1) && t.desc.layers == (kind == 2 ? 6 : 1));
        set_resident_mips(t, false);
        auto half = [&](uint32_t n, bool round) { n = n <= 3 ? 1 : n / 2; return round ? (n + 3) / 4 * 4 : n; };
        CHECK(t.desc.width == half(w, rounded) && t.desc.height == half(h, rounded) && t.desc.depth == (kind == 1 ? half(d, false) : 1));
        CHECK(t.desc.levels == (levels > 1 ? levels - 1 : 1));
    }

    // integer textures, and what is no texture
    CHECK(read_texture_asset(texture(4, 4, 9, 8, 8, 1, 1, 1).w.data()).desc.sampled == Sampled::Uint);
    CHECK(read_texture_asset(texture(4, 5, 9, 8, 8, 1, 1, 1).w.data()).desc.sampled == Sampled::Sint);
    tiling::Surface sf;
    const TextureAsset none = read_texture_asset(texture(0, 0, 9, 8, 8, 1, 1, 1).w.data());
    CHECK(!stored_layout(none.desc, none.storage, sf));
    TextureAsset made;
    CHECK(made_texture(1 | 0 << 8 | (4 | 4 << 3 | 4 << 6 | 4 << 9) << 12, 512, 256, 1, made) && made.desc.format == VK_FORMAT_R8_UNORM && made.full_width == 512);
    CHECK(!made_texture(0, 512, 256, 1, made));

    // stored bytes to rows: tile a picture, read it back; a level left empty is the average of the one above
    const TextureAsset p = read_texture_asset(texture(10, 0, 9, 64, 32, 1, 1, 3).w.data());
    CHECK(stored_layout(p.desc, p.storage, sf));
    const LinearLevels at = linear_levels(p.desc);
    CHECK(at.offset.size() == 3 && at.size[0] == 64 * 32 * 4 && at.size[2] == 16 * 8 * 4);
    std::vector<uint8_t> picture(at.total), stored(sf.total_size), out(at.total);
    for (auto& b : picture) b = uint8_t(1 + rng() % 255);
    for (uint32_t lv = 0; lv < 2; ++lv) tiling::tile(sf, lv, picture.data() + at.offset[lv], stored.data());
    CHECK(unpack_texture(p.desc, sf, at, stored.data(), out.data()));
    CHECK(!std::memcmp(out.data(), picture.data(), at.offset[2]));
    const uint8_t* l1 = picture.data() + at.offset[1];
    CHECK(out[at.offset[2]] == (l1[0] + l1[4] + l1[32 * 4] + l1[32 * 4 + 4] + 2) / 4);
    tiling::tile(sf, 2, picture.data() + at.offset[2], stored.data());
    CHECK(!unpack_texture(p.desc, sf, at, stored.data(), out.data()));
    CHECK(!std::memcmp(out.data(), picture.data(), at.offset[2] + at.size[2]));
    std::puts("texture assets passed");
}
