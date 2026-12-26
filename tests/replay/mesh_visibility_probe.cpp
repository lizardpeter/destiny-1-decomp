// The original mesh flag helpers against the faithful and enhanced implementations.
#include "engine/gfx/mesh_visibility.h"

#include <chrono>
#include <cstring>
#include <random>
#include <sys/mman.h>
#include <unistd.h>

using namespace d1::engine::gfx;
namespace d1::engine::gfx {
extern MeshFilter mesh_visibility_enhanced, mesh_occlusion_enhanced;
}

namespace {
constexpr int maximum = 2048;
struct Data {
    uint8_t flags[maximum + 64];
    MeshVisibilityBit state[maximum + 1];
    uint8_t table[65536 + 64];
};
Data input{}, output[3];

void fill(std::mt19937& rng, int count, unsigned pattern) {
    for (int i = 0; i < 32; ++i) input.flags[i] = uint8_t(rng());
    for (int i = 0; i < count; ++i) {
        auto& s = input.state[i];
        s.index = pattern == 0 ? uint16_t(i / 8) : pattern == 1 ? uint16_t(rng() % 3) : uint16_t(rng());
        s.mask = pattern == 0 ? uint8_t(1u << (i & 7)) : uint8_t(rng());
        s.unknown = uint8_t(rng());
        input.flags[32 + i] = uint8_t(rng());
    }
}
}  // namespace

extern "C" unsigned verify_filter(MeshFilter* original, bool occlusion, unsigned cases) {
    std::mt19937 rng(161);
    Mesh mesh{};
    for (auto& b : input.table) b = uint8_t(rng());
    const uint32_t masks[] = {0xffffffffu, 0xffffff7fu, 0x9fu, 0xdfu, 0u};
    MeshFilter* functions[] = {original, occlusion ? mesh_occlusion : mesh_visibility,
                             occlusion ? mesh_occlusion_enhanced : mesh_visibility_enhanced};
    for (unsigned n = 0; n < cases; ++n) {
        const int count = n < 3 * (maximum + 4) ? int(n / 3) - 3 : int(rng() % (maximum + 1));
        mesh.flag_count = count;
        fill(rng, count, (n / 3) % 3);
        if (count > 1 && n % 7 == 0) input.state[count - 1].index = 65535;
        const uint32_t mask = n % 6 < 5 ? masks[n % 6] : uint32_t(rng());
        const unsigned offset = rng() % 31;
        const unsigned overlap = n < 3 * (maximum + 4) ? n % 3 : 0;
        for (int j = 0; j < 3; ++j) {
            auto& d = output[j];
            d = input;
            uint8_t* flags = d.flags + offset;
            if (overlap == 1) flags = d.table + offset;
            if (overlap == 2) flags = reinterpret_cast<uint8_t*>(d.state) + offset;
            functions[j](&mesh, d.state, d.table, mask, flags);
            if (j && std::memcmp(&d, &output[0], sizeof d)) return n + 1;
        }
    }
    return 0;
}

extern "C" void bench_filter(MeshFilter* original, bool occlusion, int count, unsigned pattern,
                              unsigned cases, unsigned repeats, uint64_t* samples) {
    std::mt19937 rng(161);
    Mesh mesh{};
    mesh.flag_count = count;
    for (auto& b : input.table) b = uint8_t(rng());
    MeshFilter* functions[] = {original, occlusion ? mesh_occlusion_enhanced : mesh_visibility_enhanced};
    for (unsigned n = 0; n < cases; ++n) {
        fill(rng, count, pattern);
        for (unsigned k = 0; k < 2; ++k) {
            const unsigned side = (n + k) & 1;
            auto& d = output[side];
            d = input;
            const auto run = [&] { functions[side](&mesh, d.state, d.table, occlusion ? 0x9fu : 0xffffff7fu, d.flags + 32); };
            run();
            const auto begin = std::chrono::steady_clock::now();
            for (unsigned r = 0; r < repeats; ++r) run();
            samples[side * cases + n] = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - begin).count();
        }
    }
}

// Leave exactly the accessed bytes before a guard page. The output comes
// first so the conservative overlap test cannot force the scalar path.
extern "C" unsigned guard_filter(MeshFilter* original, bool occlusion) {
    const size_t page = size_t(sysconf(_SC_PAGESIZE));
    const size_t pages = 6 + (65536 + page - 1) / page;
    auto* const base = static_cast<uint8_t*>(mmap(nullptr, pages * page, PROT_READ | PROT_WRITE,
                                                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (base == MAP_FAILED) return ~0u;
    unsigned result = 0;
    Mesh mesh{};
    MeshFilter* functions[] = {original, occlusion ? mesh_occlusion : mesh_visibility,
                               occlusion ? mesh_occlusion_enhanced : mesh_visibility_enhanced};
    for (size_t p : {size_t(1), size_t(3), size_t(4), pages - 1})
        if (mprotect(base + p * page, page, PROT_NONE)) result = ~0u;
    uint8_t expected[96];
    for (unsigned n = 1; !result && n <= sizeof expected; ++n) {
        mesh.flag_count = int32_t(n);
        uint8_t* const flags = base + page - n;
        auto* const state = reinterpret_cast<MeshVisibilityBit*>(base + 3 * page - (4 * n - 1));
        for (unsigned size : {1u, 2u, 3u, 4u, 7u, 31u, 255u, 65535u, 65536u}) {
            uint8_t* const table = base + (pages - 1) * page - size;
            for (unsigned i = 0; i < n; ++i) {
                state[i].index = uint16_t(i % 2 ? size - 1 : 0);
                state[i].mask = uint8_t(1u << (i & 7));
            }
            table[0] = 0x53;
            table[size - 1] = 0xb7;
            for (int j = 0; j < 3; ++j) {
                std::memset(flags, 0x42, n);
                functions[j](&mesh, state, table, 0x9f, flags);
                if (!j) std::memcpy(expected, flags, n);
                else if (std::memcmp(flags, expected, n)) result = n;
            }
        }
    }
    munmap(base, pages * page);
    return result;
}
