#include "../gfx/dx12/package.h"
#include <fstream>
#include <sstream>
#include <cstdio>
using namespace d1::dx12;

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    std::ifstream input(argv[1], std::ios::binary);
    TextureIndex index;
    index.load(input);
    index.associate(77, 0x80800001);
    const auto& t = index.at(77);
    if (t.initial.width != 8 || t.initial.height != 8 || t.full.format != 0xfac00a ||
        t.low().width != 4 || t.low().mips != 3 || t.tile != 13) return 2;
    for (auto surface : {t.full, t.low(), Surface{0xfac023, 32, 16, 6}, Surface{0xfac029, 64, 64, 7}}) {
        for (uint32_t tile : {8, 13, 14}) {
            auto copy = t;
            copy.tile = tile;
            auto raw = copy.layout(surface, false);
            std::vector<uint8_t> bytes(surface.bytes()), tiled(raw.total_size);
            for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = uint8_t(i * 17 + (i >> 8));
            size_t offset = 0;
            for (unsigned level = 0; level < surface.mips; ++level) {
                d1::tiling::tile(raw, level, bytes.data() + offset, tiled.data());
                offset += surface.pitch(level) * surface.rows(level);
            }
            if (PackageTexture::unpack(surface, raw, tiled.data(), tiled.size()) != bytes) return 3;
            try {
                PackageTexture::unpack(surface, raw, tiled.data(), tiled.size() - 1);
                return 4;
            } catch (const std::invalid_argument&) {}
        }
    }
    // All six faces persist at every mip, unlike a shrinking volume.
    auto cube = t;
    cube.flags |= PackageTexture::cube;
    Surface face{0xfac023, 64, 64, 7};
    auto raw = cube.layout(face, false);
    if (raw.layers != 6 || raw.depth != 1) return 21;
    std::vector<uint8_t> cubeBytes(face.bytes() * 6), tiles(raw.total_size);
    size_t cursor = 0;
    for (unsigned level = 0; level < face.mips; ++level) {
        size_t n = face.pitch(level) * face.rows(level);
        for (unsigned slice = 0; slice < 6; ++slice)
            std::fill_n(cubeBytes.data() + cursor + slice * n, n, uint8_t(7*slice + level));
        d1::tiling::tile(raw, level, cubeBytes.data() + cursor, tiles.data());
        cursor += 6*n;
    }
    if (PackageTexture::unpack(face, raw, tiles.data(), tiles.size()) != cubeBytes) return 22;
    // Two slices, both BC4 interpolation modes and different channel indices.
    Surface bc5{0xfac027, 4, 4, 1};
    std::vector<uint8_t> blocks(32);
    blocks[0] = 210;
    blocks[2] = 2;
    blocks[8] = 1;
    blocks[9] = 5;
    blocks[10] = 7;
    blocks[16] = 42;
    blocks[24] = 11;
    auto rg = PackageTexture::expand_bc5(bc5, 2, blocks);
    if (bc5.code() != 3 || rg.size() != 64 || rg[0] != 180 || rg[1] != 255 ||
        rg[2] != 210 || rg[3] != 1 || rg[32] != 42 || rg[33] != 11) return 20;
    std::ifstream fixture(argv[1], std::ios::binary);
    std::string data{std::istreambuf_iterator<char>(fixture), {}};
    for (auto bad : {data.substr(0, 11), data.substr(0, data.size()-1), data+"x"}) {
        std::istringstream in(bad);
        try { index.load(in); return 5; } catch (const std::invalid_argument&) {}
    }
    if (index.at(77).full.width != 8) return 6;
    std::puts("DX12 package index, tiled RGBA/BC1/BC7 mip chains and rejected truncation passed");
}
