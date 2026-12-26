#include "external_libraries/umbra/portal_coverage.h"

#include <array>
#include <bit>
#include <chrono>
#include <cstring>
#include <immintrin.h>
#include <random>
#include <sys/mman.h>
#include <unistd.h>

namespace {
using namespace umbra;

template<class F> struct Variants {
    F* fn[3]{};

    explicit Variants(uint64_t va) {
        fn[0] = d1::game_function<F>(va);
        for (auto* e = d1::reconstructed_functions(); e; e = e->next)
            if (e->va == va) {
                F*& slot = fn[1 + e->enhanced];
                if (slot) __builtin_trap();
                slot = reinterpret_cast<F*>(const_cast<void*>(e->fn));
            }
        if (!fn[1] || !fn[2]) __builtin_trap();
    }
};

using Merge = Variants<decltype(merge_coverage)>;
using Any = Variants<decltype(coverage_any)>;
using Depth = Variants<decltype(coverage_depth)>;

Coverage crop(std::mt19937& rng, const Coverage& bounds, uint32_t* words) {
    Coverage c = bounds;
    c.words = words;
    c.x0 += rng() % c.stride();
    c.y0 += rng() % (c.y1 - c.y0);
    c.x1 -= rng() % c.stride();
    c.y1 -= rng() % (c.y1 - c.y0);
    return c;
}

PixelRect pixels(const Coverage& c) {
    return {8 * c.x0, 4 * c.y0, 8 * c.x1, 4 * c.y1};
}

PixelRect rectangle(std::mt19937& rng, const Coverage& c) {
    auto r = pixels(c);
    r.x0 += rng() % (r.x1 - r.x0);
    r.y0 += rng() % (r.y1 - r.y0);
    r.x1 -= rng() % (r.x1 - r.x0);
    r.y1 -= rng() % (r.y1 - r.y0);
    return r;
}

struct QueryResult {
    bool covered, depth;
    unsigned csr;
    bool operator==(const QueryResult&) const = default;
};

struct Queries {
    Any any{0x00f60370};
    Depth depth{0x00f604d0};

    QueryResult run(int v, const Coverage& c, const PixelRect& r, const DepthGrid& grid, float threshold) const {
        const unsigned saved = _mm_getcsr();
        _mm_setcsr(saved & ~63u);
        QueryResult out{any.fn[v](&c, &r), depth.fn[v](&c, &r, &grid, threshold), _mm_getcsr()};
        _mm_setcsr(saved);
        return out;
    }
};

constexpr Coverage full{0, 0, 8, 16, {}, nullptr};
constexpr uint32_t special[] = {0, 0x80000000, 1, 0x80000001, 0x007fffff, 0x7f800000, 0xff800000,
                                0x7fc12345, 0xff812345, 0x3f800000, 0x3f7fffff, 0x3f800001};
}  // namespace

extern "C" unsigned verify_merge(unsigned cases) {
    const Merge merge(0x00f602c0);
    std::mt19937 rng(602);
    for (unsigned i = 0; i < cases; ++i) {
        std::array<uint32_t, 304> input, original;
        for (auto& w : input) w = rng();
        Coverage dst = i % 3 ? full : crop(rng, full, nullptr);
        Coverage src = i % 4 ? crop(rng, dst, nullptr) : dst;
        if (i % 17 == 16) src.y1 = src.y0;
        const int start = 16 + rng() % 8;
        int from = 160 + rng() % 8;
        if (i % 5 == 0) from = start + int(rng() % 17) - 8;
        if (i % 5 == 1) from = start;
        if (i % 5 == 2)
            for (int k = 0; k < 128; ++k) input[start + k] = ~0u;
        bool changed = false;
        for (int v = 0; v < 3; ++v) {
            auto data = input;
            dst.words = data.data() + start;
            src.words = data.data() + from;
            auto a = dst, b = src;
            const bool result = merge.fn[v](&a, &b);
            if (std::memcmp(&a, &dst, sizeof a) || std::memcmp(&b, &src, sizeof b)) return i + 1;
            if (!v) {
                changed = result;
                original = data;
            } else if (changed != result || original != data) return i + 1;
        }
    }
    return 0;
}

// For every screen pixel put exactly one set bit and equal depth there.
// Include then exclude that pixel, then move only its depth below threshold.
extern "C" unsigned verify_edges() {
    const Queries query;
    DepthTile tiles[256]{};
    const DepthGrid grid{{}, tiles, 0};
    uint32_t words[128]{};
    Coverage c = full;
    c.words = words;
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            auto& word = words[c.index(x / 8, y / 4)];
            word = 1u << ((x & 4) * 4 + (y & 3) * 4 + (x & 3));
            auto& z = tiles[y / 4 * 16 + x / 4].z[(y & 3) * 4 + (x & 3)];
            const int other_x = x ^ 1, other_y = y ^ 1;
            const PixelRect single{x, y, x + 1, y + 1};
            const PixelRect miss_x{other_x, y, other_x + 1, y + 1}, miss_y{x, other_y, x + 1, other_y + 1};
            for (int v = 0; v < 3; ++v) {
                z = 1;
                const auto a = query.run(v, c, single, grid, 1);
                const auto b = query.run(v, c, miss_x, grid, 1);
                const auto e = query.run(v, c, miss_y, grid, 1);
                z = 0;
                const auto d = query.run(v, c, single, grid, 1);
                if (!a.covered || !a.depth || b.covered || b.depth || e.covered || e.depth || !d.covered || d.depth)
                    return y * 64 + x + 1;
            }
            word = 0;
        }
    }
    return 0;
}

extern "C" unsigned verify_queries(unsigned cases, unsigned* hits) {
    const Queries query;
    std::mt19937 rng(604);
    alignas(32) DepthTile tiles[257];
    alignas(32) uint32_t words[136];
    for (unsigned i = 0; i < cases; ++i) {
        if (!(i % 32)) {
            for (auto& tile : tiles)
                for (auto& z : tile.z)
                    z = std::bit_cast<float>(uint32_t(rng() % 4 ? rng() : special[rng() % std::size(special)]));
        }
        const DepthGrid grid{{}, tiles + (i & 1), 0};
        Coverage c = i % 2 ? full : crop(rng, full, nullptr);
        c.words = words + (rng() & 7);
        for (auto& word : words)
            word = i % 5 == 0 ? 0 : i % 5 == 1 ? ~0u : i % 5 == 2 ? rng() : (rng() % 8 ? 0 : 1u << (rng() & 31));
        const PixelRect rect = i % 3 ? rectangle(rng, c) : pixels(c);
        const float threshold = std::bit_cast<float>(uint32_t(i % 3 ? special[(i / 3) % std::size(special)] : rng()));
        const auto result = query.run(0, c, rect, grid, threshold);
        hits[0] += result.covered;
        hits[1] += result.depth;
        for (int v = 1; v < 3; ++v)
            if (result != query.run(v, c, rect, grid, threshold)) return i + 1;
    }
    return 0;
}

extern "C" unsigned verify_update(unsigned cases) {
    const Variants<decltype(update_depth)> update(0x00f60740);
    std::mt19937 rng(607);
    alignas(32) uint32_t words[132];
    alignas(32) DepthTile initial[258], result[258], original[258];
    for (unsigned i = 0; i < cases; ++i) {
        const auto sample = [&] {
            return std::bit_cast<float>(uint32_t(rng() % 2 ? rng() : special[rng() % std::size(special)]));
        };
        if (!(i % 16))
            for (auto& tile : initial)
                for (auto& z : tile.z) z = sample();
        for (unsigned j = 0; j < std::size(words); j += 4) {
            const unsigned kind = i % 4 == 0 ? rng() % 3 : i % 4 - 1;
            for (int k = 0; k < 4; ++k) words[j + k] = kind == 0 ? 0 : kind == 1 ? ~0u : rng();
        }
        Coverage c = i % 7 ? crop(rng, full, words) : full;
        c.words = words;
        const float maximum = sample(), value = i % 9 ? sample() : maximum;
        const DepthGrid initial_grid{{}, result + (i & 1), maximum};
        float expected = 0;
        unsigned expected_csr = 0;
        for (int v = 0; v < 3; ++v) {
            std::memcpy(result, initial, sizeof result);
            auto grid = initial_grid;
            const unsigned saved = _mm_getcsr();
            _mm_setcsr(saved & ~63u);
            update.fn[v](&c, &grid, value);
            const unsigned csr = _mm_getcsr();
            _mm_setcsr(saved);
            if (!v) expected_csr = csr;
            else if (csr != expected_csr) return i + 1;
            if (grid.tiles != initial_grid.tiles || std::memcmp(grid.unknown_00, initial_grid.unknown_00, 8))
                return i + 1;
            if (!v) {
                std::memcpy(original, result, sizeof result);
                expected = grid.maximum;
            } else if (std::memcmp(&expected, &grid.maximum, 4) || std::memcmp(original, result, sizeof result))
                return i + 1;
        }
    }
    return 0;
}

// Exact end-of-page allocations for all widths and heights. Run the four
// operations together, with only pixel (63,63) set. The original writer
// preloads four words ahead, so only its input needs readable padding.
extern "C" unsigned verify_boundaries() {
    const Merge merge(0x00f602c0);
    const Variants<decltype(update_depth)> update(0x00f60740);
    const Queries query;
    const size_t page = sysconf(_SC_PAGESIZE);
    const size_t bytes = 5 * page + 256 * sizeof(DepthTile);
    auto* base = static_cast<unsigned char*>(mmap(nullptr, bytes, PROT_READ | PROT_WRITE,
                                                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (base == MAP_FAILED) return ~0u;
    unsigned bad = 0;
    for (auto offset : {page, 3 * page, bytes - page})
        if (mprotect(base + offset, page, PROT_NONE)) bad = ~0u;
    for (int n = 0; !bad && n < 128; ++n) {
        const int width = 1 + n % 8, height = 1 + n / 8;
        const int count = width * height;
        auto* words = reinterpret_cast<uint32_t*>(base + page - 4 * count);
        Coverage src{uint8_t(8 - width), uint8_t(16 - height), 8, 16, {}, words};
        const PixelRect rect = pixels(src);
        Coverage dst = full;
        dst.words = reinterpret_cast<uint32_t*>(base + 3 * page - 512);
        DepthGrid grid{{}, reinterpret_cast<DepthTile*>(base + 4 * page), 0};
        std::memset(words, 0, 4 * count);
        words[count - 1] = 0x80000000u;
        alignas(16) uint32_t padded[132]{};
        std::memcpy(padded, words, 4 * count);
        Coverage copy = src;
        copy.words = padded;
        for (int v = 0; v < 3; ++v) {
            std::memset(dst.words, 0, 512);
            std::memset(grid.tiles, 0, 256 * sizeof(DepthTile));
            grid.maximum = 0;
            if (!merge.fn[v](&dst, &src) || merge.fn[v](&dst, &src)) bad = n + 1;
            update.fn[v](v ? &src : &copy, &grid, 0.5f);
            const auto a = query.run(v, src, rect, grid, 0.5f);
            const auto b = query.run(v, dst, rect, grid, 0.75f);
            if (!a.covered || !a.depth || !b.covered || b.depth || grid.tiles[255].z[15] != 0.5f)
                bad = n + 1;
        }
    }
    munmap(base, bytes);
    return bad;
}

// Leave the actual portal walk, stack unwind and coverage release mapped.
// A stack with its last entry at index zero goes straight to 00f5f771,
// where a remaining coverage buffer is written into the grid at depth 1.
extern "C" const void* update_entry(int version) {
    const Variants<decltype(update_depth)> update(0x00f60740);
    return reinterpret_cast<const void*>(update.fn[version]);
}

extern "C" unsigned verify_walk() {
    using Walk = void(unsigned char*);
    const auto walk = d1::game_function<Walk>(0x00f5e470);
    alignas(32) unsigned char context[0x9a00]{}, allocator[0x80a0]{}, options[0x40]{};
    alignas(32) DepthTile tiles[256];
    alignas(32) uint32_t words[132];
    const auto put = [](unsigned char* dst, auto value) { std::memcpy(dst, &value, sizeof(value)); };
    put(context + 0x10, options);
    put(context + 0xc0, allocator);
    put(options + 0x28, tiles);
    put(allocator + 0x8090, words);
    std::mt19937 rng(0xf5e470);
    for (int i = 0; i < 512; ++i) {
        const int width = 1 + i % 8, height = 1 + i / 8 % 16;
        const Coverage c{uint8_t(8 - width), uint8_t(16 - height), 8, 16, {}, words};
        for (auto& word : words) word = i < 128 ? ~0u : i < 256 ? 0 : rng();
        for (auto& tile : tiles)
            for (auto& z : tile.z) z = 0.25f;
        DepthGrid grid{{}, tiles, 0.25f};
        put(context + 0x110, grid);
        put(context + 0x1f0, 0);
        put(context + 0x2708, c);
        walk(context);
        std::memcpy(&grid, context + 0x110, sizeof grid);
        if (grid.maximum != 1 || grid.tiles != tiles) return i + 1;
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 8; ++x) {
                const uint32_t mask = y < c.y0 || x < c.x0 ? 0 : words[c.index(x, y)];
                for (int bit = 0; bit < 32; ++bit) {
                    const float z = tiles[16 * y + x * 2 + bit / 16].z[bit % 16];
                    if (z != (mask & (1u << bit) ? 1.0f : 0.25f)) return i + 1;
                }
            }
    }
    return 0;
}

// Cycle the call order. Restore the changed destinations outside the timer.
extern "C" int time_portal(int mode, int rounds, int repeats, uint64_t* times) {
    using Clock = std::chrono::steady_clock;
    constexpr int batch = 256;
    const Merge merge(0x00f602c0);
    const Queries query;
    const Variants<decltype(update_depth)> update(0x00f60740);
    std::mt19937 rng(731);
    alignas(32) uint32_t source[batch][132]{}, dest[batch][128];
    alignas(32) DepthTile tiles[256]{};
    DepthGrid grid{{}, tiles, 1};
    Coverage in[batch], out[batch];
    PixelRect rect[batch];
    for (int i = 0; i < batch; ++i) {
        in[i] = full;
        if (mode == 1) in[i] = {2, 1, 6, 15, {}, nullptr};
        if (mode == 2 || mode == 12) in[i] = crop(rng, full, source[i]);
        in[i].words = source[i];
        out[i] = full;
        out[i].words = dest[i];
        rect[i] = mode == 5 || mode == 8 ? rectangle(rng, full) : pixels(full);
        for (auto& word : source[i]) {
            if (mode == 4 || mode == 7 || mode == 10) word = ~0u;
            else if (mode == 5 || mode == 8) word = rng() % 32 ? 0 : 1u << (rng() & 31);
            else if (mode != 3 && mode != 6 && mode != 11) word = rng();
        }
    }
    int expected = -1;
    for (int round = 0; round < rounds; ++round) {
        for (int step = 0; step < 3; ++step) {
            const int v = (step + round) % 3;
            uint64_t ns = 0;
            int hits = 0;
            for (int rep = 0; rep < repeats; ++rep) {
                if (mode < 3) std::memset(dest, 0, sizeof dest);
                const auto start = Clock::now();
                if (mode < 3) {
                    for (int i = 0; i < batch; ++i) hits += merge.fn[v](out + i, in + i);
                } else if (mode < 6) {
                    for (int i = 0; i < batch; ++i) hits += query.any.fn[v](in + i, rect + i);
                } else if (mode < 9) {
                    for (int i = 0; i < batch; ++i) hits += query.depth.fn[v](in + i, rect + i, &grid, 0);
                } else {
                    for (int i = 0; i < batch; ++i) update.fn[v](in + i, &grid, 0.5f);
                }
                ns += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
            }
            if (expected < 0) expected = hits;
            if (hits != expected) return -1;
            times[v * rounds + round] = ns;
        }
    }
    return expected / repeats;
}
