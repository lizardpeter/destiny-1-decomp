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
    std::ifstream fixture(argv[1], std::ios::binary);
    std::string data{std::istreambuf_iterator<char>(fixture), {}};
    for (auto bad : {data.substr(0, 11), data.substr(0, data.size()-1), data+"x"}) {
        std::istringstream in(bad);
        try { index.load(in); return 5; } catch (const std::invalid_argument&) {}
    }
    if (index.at(77).full.width != 8) return 6;
    std::puts("DX12 package index, tiled RGBA/BC1/BC7 mip chains and rejected truncation passed");
}
