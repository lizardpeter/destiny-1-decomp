// P0158. Exercise the production mask builder with no game image or renderer.
// g++ -std=c++20 -O2 -Iinclude -Inative/gfx -Inative/src tests/replay/mesh_flags_test.cpp -o /tmp/mesh-flags
#include "../../enhanced/evil/shared/engine/source/engine/gfx/mesh_draw.cpp"
#include <cstdio>

namespace d1 {
uint64_t native_alloc_constants(uint64_t, uint32_t, uint32_t, uint32_t) { __builtin_trap(); }
void native_draw_indexed_matrices(uint64_t, uint32_t, int32_t, uint32_t, uint32_t, const void* const*, uint32_t, uint64_t) { __builtin_trap(); }
}

int main() {
    using namespace d1::engine::gfx;
    // The invalid-count guard must return before using any device or game memory.
    for (int n : {-1, INT32_MIN, int(kFlags) + 1, INT32_MAX}) {
        Mesh mesh{};
        mesh.flag_count = n;
        for (int pass : {0, 1}) {
            mesh.pass[0].pass = int8_t(pass);
            if (mesh_draw_enhanced(&mesh, nullptr, 0, nullptr, pass, nullptr, nullptr, nullptr, 0, 1) != 0) return 1;
        }
    }
    alignas(32) uint8_t flags[kFlags + 64];
    uint64_t bits[kFlags / 64 + 1];
    unsigned cases = 0;
    for (unsigned mask : {0x9f, 0xdf}) {
        for (unsigned count = 0; count <= kFlags; ++count) {
            for (unsigned pattern = 0; pattern < 8; ++pattern) {
                for (unsigned i = 0; i < count; ++i) {
                    switch (pattern) {
                    case 0: flags[i] = 0xff; break;
                    case 1: flags[i] = 0; break;
                    case 2: flags[i] = i + 1 == count ? 11 : 12; break;
                    default: flags[i] = uint8_t(17 * i + 11 * pattern + count); break;
                    }
                }
                std::memset(flags + count, 0xff, 64);
                std::memset(bits, 0x55, sizeof bits);
                const bool any = usable(flags, count, mask, bits);
                const unsigned words = (count + 63) / 64;
                bool expected = false;
                for (unsigned i = 0; i < words * 64; ++i) {
                    const bool visible = i < count && (flags[i] & mask) <= 11;
                    expected |= visible;
                    if (((bits[i / 64] >> (i % 64)) & 1) != visible) {
                        std::fprintf(stderr, "mask %x count %u pattern %u bit %u differs\n", mask, count, pattern, i);
                        return 1;
                    }
                }
                if (any != expected || bits[words] != 0x5555555555555555ull) {
                    std::fprintf(stderr, "mask %x count %u pattern %u summary or guard differs\n", mask, count, pattern);
                    return 1;
                }
                ++cases;
            }
        }
    }
    std::printf("mesh flags: %u cases passed\n", cases);
}
