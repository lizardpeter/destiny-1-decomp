// Compare the whole input/output arena, including partially overlapping spans.
#include "evil/shared/engine/source/engine/math/affine_types.h"
#include "d1/image.h"
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <random>
#include <ctime>

using namespace d1::affine;
using Fn = D1_GAME_ABI void(const Transform*, const Transform*, Transform*);
namespace {
Fn* registered() {
    for (auto* f = d1::reconstructed_head(); f; f = f->next)
        if (f->va == 0xa7d00 && f->enhanced) return reinterpret_cast<Fn*>(const_cast<void*>(f->fn));
    return nullptr;
}

struct alignas(32) Arena {
    uint32_t data[64];
    Transform* at(unsigned index) { return reinterpret_cast<Transform*>(data + index); }
};
char failure[160];
}

extern "C" const char* check_compose(Fn* original, unsigned cases) {
    auto* ours = registered();
    if (!ours) return "missing registration";
    std::mt19937 rng(0xa7d00);
    for (unsigned i = 0; i < cases; ++i) {
        Arena x, y;
        for (auto& word : x.data) {
            word = rng();
            if (i % 4 == 1) word |= 0x7fc00000u;
            if (i % 4 == 2) word = (word & 0x807fffffu) | 0x3f000000u;
            if (i % 4 == 3) word &= 0x80000001u;
        }
        y = x;
        const unsigned a = rng() % 52, b = rng() % 52;
        const unsigned dest = i % 3 == 0 ? a : i % 3 == 1 ? b : rng() % 52;
        original(x.at(a), x.at(b), x.at(dest));
        ours(y.at(a), y.at(b), y.at(dest));
        if (std::memcmp(&x, &y, sizeof x)) {
            for (int k = 0; k < 64; ++k) if (x.data[k] != y.data[k]) {
                std::snprintf(failure, sizeof failure, "case %u inputs %u,%u output %u word %d: %08x vs %08x",
                              i, a, b, dest, k, x.data[k], y.data[k]);
                return failure;
            }
        }
    }
    return nullptr;
}

extern "C" double time_compose(Fn* fn, bool in_place) {
    if (!fn) fn = registered();
    Transform a[128]{}, b[128]{}, out[128]{};
    for (auto& t : a) {
        t.scale = 1;
        t.basis = {{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}};
        t.translation = {3, 4, 5};
    }
    std::memcpy(b, a, sizeof a);
    const auto start = std::clock();
    for (int i = 0; i < 50000; ++i) {
        int k = i & 127;
        fn(a + k, b + k, in_place ? a + k : out + k);
    }
    return double(std::clock() - start) * 1.e9 / CLOCKS_PER_SEC / 50000;
}
