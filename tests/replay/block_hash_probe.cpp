// SHA-1 of package blocks at 00085180 and 00084fb0, against the executable's own.
#include "engine/io/block_hash.h"

#include <sys/mman.h>
#include <time.h>

#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

using namespace d1::engine::io;

namespace {

using Blocks = void(const uint8_t*, size_t, uint32_t*);

double cpu_ns() {
    timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return t.tv_sec * 1e9 + t.tv_nsec;
}

// Data that ends at a protected page.
struct Guarded {
    static constexpr size_t kSize = 1 << 20, kPage = 4096;
    uint8_t* base = static_cast<uint8_t*>(
        mmap(nullptr, kSize + kPage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    Guarded() { mprotect(base + kSize, kPage, PROT_NONE); }
    ~Guarded() { munmap(base, kSize + kPage); }
    uint8_t* last(size_t n) { return base + kSize - n; }
};

struct Slot {
    uint8_t before[32];
    BlockHash hash;
    uint8_t after[32];
};

}  // namespace

extern "C" int sha_available() { return cpu_has_sha(); }

// The faithful hash calls the block function at its address, so it runs on the executable's.
extern "C" unsigned check_hash(HashBlock* block, HashData* data, unsigned cases) {
    std::mt19937 rng(0x84fb0);
    Guarded memory;
    for (size_t i = 0; i < memory.kSize; i += 4) {
        const uint32_t v = rng();
        std::memcpy(memory.base + i, &v, 4);
    }
    for (unsigned i = 0; i < cases; ++i) {
        // whole blocks from any state
        const unsigned count = rng() % 9;
        const uint8_t* p = memory.last(count * 64 + (i & 1 ? 0 : rng() % 64));
        uint32_t start[5], expected[5], state[5];
        for (auto& v : start) v = rng() % 8 ? rng() : rng() % 2 ? 0 : ~0u;
        std::memcpy(expected, start, sizeof start);
        for (unsigned j = 0; j < count; ++j) block(p + 64 * j, expected);
        std::memcpy(state, start, sizeof start);
        for (unsigned j = 0; j < count; ++j) hash_block(p + 64 * j, state);
        if (std::memcmp(expected, state, sizeof state)) return std::fprintf(stderr, "faithful block\n"), i + 1;
        for (Blocks* fn : {hash_blocks_avx2, hash_blocks_sha}) {
            if (fn == hash_blocks_sha && !cpu_has_sha()) continue;
            std::memcpy(state, start, sizeof start);
            fn(p, count, state);
            if (std::memcmp(expected, state, sizeof state))
                return std::fprintf(stderr, "%s, %u blocks\n", fn == hash_blocks_sha ? "sha" : "avx2", count), i + 1;
        }

        // every short length, then lengths to a whole read buffer
        const uint32_t size = i < 1024 ? i : i % 64 ? rng() % 8192 : rng() % (256 * 1024 + 1);
        Slot input;
        std::memset(&input, 0xa5, sizeof input);
        input.hash.data = i % 97 == 5 ? nullptr : memory.last(size);
        Slot reference = input;
        data(&reference.hash, size);
        for (HashData* fn : {hash_data, hash_data_enhanced}) {
            Slot actual = input;
            fn(&actual.hash, size);
            if (std::memcmp(&reference, &actual, sizeof actual))
                return std::fprintf(stderr, "%u bytes, enhanced=%d\n", size, fn == hash_data_enhanced), i + 1;
        }
    }
    return 0;
}

// Sides: 0 the executable, 1 AVX2, 2 the SHA instructions. Whole blocks only.
extern "C" int time_hash(HashBlock* block, unsigned size, int samples, int repeats, double* times) {
    std::mt19937 rng(size);
    std::vector<uint8_t> bytes(size);
    for (auto& b : bytes) b = uint8_t(rng());
    const int sides = cpu_has_sha() ? 3 : 2;
    for (int i = 0; i < samples; ++i) {
        uint32_t expected[5];
        for (int pass = 0; pass < sides; ++pass) {
            const int side = (i + pass) % sides;
            uint32_t state[5];
            std::memcpy(state, kHashInitial, sizeof state);
            const double start = cpu_ns();
            for (int r = 0; r < repeats; ++r) {
                if (side == 0) for (unsigned at = 0; at < size; at += 64) block(bytes.data() + at, state);
                else (side == 1 ? hash_blocks_avx2 : hash_blocks_sha)(bytes.data(), size / 64, state);
            }
            times[side * samples + i] = (cpu_ns() - start) / repeats;
            if (!pass) std::memcpy(expected, state, sizeof state);
            else if (std::memcmp(expected, state, sizeof state)) return -1;
        }
    }
    return sides;
}
