// Differential test of 00c975c0 and P0157, using the original on exactly the same output addresses.
#include <ctime>
#include <cstdio>
#include <cstring>
#include <random>

#include "external_libraries/havok/transform_chain.h"

using namespace d1::havok::collision;

namespace {
constexpr size_t kDepth = 4;  // 00c97470 has 0x80 bytes for bodies, 0x2c0 for motions per chain.
struct Sample {
    Shape shapes[kDepth + 1];
    Motion start;
    Body parent;
    void fill(std::mt19937& rng, size_t depth, unsigned mode) {
        auto floats = [&] {
            uint32_t bits[4];
            constexpr uint32_t edge[] = {0u, 0x80000000u, 1u, 0x80800000u, 0x7f800000u, 0xff800000u,
                                         0x7fc05555u, 0xffc01234u, 0x7f801212u, 0xff80000au, 0x3f800000u};
            for (auto& v : bits) {
                v = rng();
                if (mode == 2) v = edge[v % (sizeof edge / sizeof *edge)];
                if (!mode) v = (v & 0x807fffffu) | ((118u + rng() % 18u) << 23);
            }
            __m128 lane;
            std::memcpy(&lane, bits, 16);
            return lane;
        };
        for (size_t i = 0; i <= depth; ++i) {
            auto& s = shapes[i];
            s.type = i == depth ? uint8_t(rng() % 255) : kTransform;
            if (i == depth && s.type >= kTransform) ++s.type;
            s.child = i == depth ? nullptr : &shapes[i + 1];
            s.rotation = floats();
            s.position = floats();
            for (auto& v : s.basis) v = floats();
        }
        for (auto& v : start.basis) v = floats();
        start.position = floats();
        for (auto& v : start.rotation) v = floats();
        for (auto& v : start.unknown_40) v = floats();
        start.center = floats();
        start.unknown_90 = floats();
        start.unknown_a0 = float(rng());
        parent = {shapes, uint32_t(rng()), {}, &start, nullptr};
    }
};
struct Output {
    Motion motions[kDepth + 1];
    Body bodies[kDepth + 1];
    uint8_t flag;
};
}

extern "C" int compare_chain(Chain* reference, unsigned cases, bool wide) {
    Chain* fn = wide ? unwrap_transforms_paired : unwrap_transforms;
    std::mt19937 rng(0xc975c0);
    Sample sample{};
    Output out;
    struct Restore {
        uint32_t mode = _mm_getcsr();
        ~Restore() { _mm_setcsr(mode); }
    } restore;
    for (unsigned i = 0; i < cases; ++i) {
        constexpr unsigned flush = _MM_FLUSH_ZERO_MASK | _MM_DENORMALS_ZERO_MASK;
        _mm_setcsr((restore.mode & ~flush) | (i % 2 ? flush : 0));
        sample.fill(rng, i % (kDepth + 1), i % 3);
        std::memset(&out, 0xa5, sizeof out);
        const Body* result = reference(&sample.parent, out.bodies, out.motions, 4, &out.flag);
        unsigned char expected[sizeof out];
        std::memcpy(expected, &out, sizeof out);
        std::memset(&out, 0xa5, sizeof out);
        const Body* got = fn(&sample.parent, out.bodies, out.motions, 4, &out.flag);
        if (got != result) return -1;
        if (std::memcmp(expected, &out, sizeof out)) {
            auto* bytes = reinterpret_cast<unsigned char*>(&out);
            size_t j = 0;
            while (bytes[j] == expected[j]) ++j;
            std::fprintf(stderr, "case %u offset %zx: expected %02x, got %02x\n", i, j, expected[j], bytes[j]);
            return int(i + 1);
        }
    }
    return 0;
}

extern "C" double time_chain(Chain* reference, unsigned depth, unsigned rounds) {
    std::mt19937 rng(0x350);
    Sample inputs[16]{};
    for (auto& input : inputs) input.fill(rng, depth, 0);
    Output out;
    Chain* fn = reference ? reference : unwrap_transforms_paired;
    const auto start = std::clock();
    for (unsigned i = 0; i < rounds; ++i)
        fn(&inputs[i % 16].parent, out.bodies, out.motions, 4, &out.flag);
    return double(std::clock() - start) * 1e9 / CLOCKS_PER_SEC / rounds;
}
