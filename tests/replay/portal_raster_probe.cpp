#include "external_libraries/umbra/portal_raster.h"
#include "external_libraries/umbra/occlusion.h"
#include <ctime>

#include <array>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <sys/mman.h>
#include <unistd.h>

namespace {
using namespace umbra;
using Raster = decltype(raster_portal);
struct Calls {
    Raster* fn[3]{d1::game_function<Raster>(0x00f615f0), nullptr, nullptr};
    Calls() {
        for (auto* e = d1::reconstructed_functions(); e; e = e->next) {
            if (e->va != 0x00f615f0) continue;
            Raster*& slot = fn[1 + e->enhanced];
            if (slot) __builtin_trap();
            slot = reinterpret_cast<Raster*>(const_cast<void*>(e->fn));
        }
        if (!fn[1] || !fn[2]) __builtin_trap();
    }
};

struct Portal {
    PixelRect rect;
    PortalQuad quad;
    PortalDirections directions;
};

Portal rectangle(float x0, float y0, float x1, float y1) {
    return {{0,0,64,64}, {{x0,x0,x1,x1}, {y0,y1,y1,y0}, {1,1,1,1}, {}}, {}};
}

using Random = std::mt19937;

PixelRect bounds(Random& rng, unsigned i) {
    // Include both sides of the two area thresholds and long single strips.
    constexpr int sizes[][2] = {{1,1}, {1,16}, {16,1}, {5,2}, {4,3}, {8,5}, {7,6}, {16,16}};
    int w = 1 + rng() % 16, h = 1 + rng() % 16;
    if (i % 3 == 0) {
        w = sizes[(i / 3) % 8][0];
        h = sizes[(i / 3) % 8][1];
    }
    const int x = rng() % (17 - w), y = rng() % (17 - h);
    const int ax = rng() % 4, ay = rng() % 4;
    const int bx = rng() % (w == 1 ? 4 - ax : 4), by = rng() % (h == 1 ? 4 - ay : 4);
    return {x*4 + ax, y*4 + ay, (x+w)*4 - bx, (y+h)*4 - by};
}

Coverage crop(Random& rng, const PixelRect& r, uint32_t* p) {
    const int x0 = r.x0 / 8, y0 = r.y0 / 4, x1 = (r.x1 + 7) / 8, y1 = (r.y1 + 3) / 4;
    return {uint8_t(rng() % (1 + x0)), uint8_t(rng() % (1 + y0)),
            uint8_t(x1 + rng() % (9 - x1)), uint8_t(y1 + rng() % (17 - y1)), {}, p};
}

Portal sample(Random& rng, unsigned i) {
    const auto coord = [&] { return (int(rng() % 4097) - 2048) / 1024.f; };
    Portal p = rectangle(-2, -2, 2, 2);
    const unsigned mode = i % 13;
    if (mode == 1) p = rectangle(1.1f, 1.2f, 1.8f, 1.9f);
    if (mode == 2) p = rectangle(0, 0, 0, 0);
    if (mode == 3) p = rectangle(-0.75f, -0.5f, 0.25f, 0.5f);
    if (mode >= 4) {
        const float a = coord(), b = coord(), c = coord(), d = coord();
        p = rectangle(std::min(a, b), std::min(c, d), std::max(a, b), std::max(c, d));
        if (mode >= 6) {
            constexpr uint32_t special[] = {0, 0x80000000, 1, 0x80000001, 0x007fffff, 0x00800000,
                0x7f800000, 0xff800000, 0x7fc11111, 0xff812345, 0x7f7fffff, 0xff7fffff};
            const auto noise = [&] {
                if (mode == 12) return std::bit_cast<float>(uint32_t(rng() % 2 ? rng() : special[rng() % std::size(special)]));
                if (mode == 11) return std::bit_cast<float>(uint32_t(rng()));
                return coord() * 0.25f;
            };
            for (int k = 0; k < 4; ++k) {
                p.quad.x[k] += noise();
                p.quad.y[k] += noise();
                p.quad.w[k] = mode >= 10 ? noise() : 1 + noise();
                p.quad.displacement[k] = noise();
                p.directions.x[k] = coord();
                p.directions.y[k] = coord();
                p.directions.w[k] = coord();
            }
        }
    }
    p.rect = bounds(rng, i);
    return p;
}
}  // namespace

extern "C" unsigned init_portal_raster() {
    static uint64_t guard = 0xf615f0;
    static float limits[20]{};
    d1::image_global<const void*>(0x01a1f100) = &guard;
    d1::image_global<const void*>(0x01a1ffa8) = limits;
    const auto original = d1::game_function<decltype(init_raster_constants)>(0x00f626a0);
    auto* block = &d1::image_global<uint8_t>(0x0294e4b0);
    uint8_t saved[0x90], expected[0x90];
    std::memcpy(saved, block, sizeof saved);
    Random rng(0xf626a0);
    for (int i = 0; i < 256; ++i) {
        for (auto& x : limits) x = std::bit_cast<float>(uint32_t(rng()));
        std::memset(block, 0xa5, sizeof saved);
        original();
        std::memcpy(expected, block, sizeof saved);
        std::memset(block, 0xa5, sizeof saved);
        init_raster_constants();
        if (std::memcmp(block, expected, sizeof saved)) return i + 1;
    }
    std::memcpy(block, saved, sizeof saved);
    limits[8] = std::numeric_limits<float>::epsilon();
    original();
    return 0;
}

// Put both masks at the start and end of protected pages. With the whole
// screen inside the portal we can predict every stored bit independently,
// including the full-word rounding in accepted 16 x 16 groups.
extern "C" unsigned verify_guarded_raster() {
    const Calls calls;
    const size_t page = sysconf(_SC_PAGESIZE);
    auto* base = static_cast<uint8_t*>(mmap(nullptr, 5 * page, PROT_READ | PROT_WRITE,
                                            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (base == MAP_FAILED) return ~0u;
    unsigned bad = 0;
    for (int i : {0, 2, 4})
        if (mprotect(base + i * page, page, PROT_NONE)) bad = ~0u;
    const Portal p = rectangle(-2, -2, 2, 2);
    for (int n = 0; !bad && n < 512; ++n) {
        const int w = 1 + n % 16, h = 1 + n / 16 % 16;
        const int stride = (w + 1) / 2, bytes = 4 * stride * h;
        auto* src = base + (n < 256 ? page : 2 * page - bytes);
        auto* dst = src + 2 * page;
        const PixelRect rect{64 - w * 4, 64 - h * 4, 64, 64};
        Coverage from{uint8_t(8 - stride), uint8_t(16 - h), 8, 16, {}, reinterpret_cast<uint32_t*>(src)};
        Coverage to = from;
        to.words = reinterpret_cast<uint32_t*>(dst);
        std::memset(src, 0xff, bytes);
        for (auto fn : calls.fn) {
            std::memset(dst, 0, bytes);
            if (!fn(&to, &rect, &p.quad, &p.directions, &from) || fn(&to, &rect, &p.quad, &p.directions, &from))
                bad = n + 1;
            for (int j = 0; j < stride * h; ++j) {
                const bool partial = (w & 1) && !(j % stride) && w*h <= 40;
                if (to.words[j] != (partial ? 0xffff0000u : ~0u) || from.words[j] != ~0u) bad = n + 1;
            }
        }
    }
    munmap(base, 5 * page);
    return bad;
}

// A pixel-aligned portal covers exactly one pixel. Send each position
// through all three traversal paths and through the mapped depth writer
// and both mapped rectangle queries.
extern "C" unsigned verify_pixels() {
    const Calls calls;
    const auto any = d1::game_function<decltype(coverage_any)>(0x00f60370);
    const auto write = d1::game_function<decltype(update_depth)>(0x00f60740);
    const auto depth = d1::game_function<decltype(coverage_depth)>(0x00f604d0);
    alignas(32) uint32_t input[128], output[132]{};
    for (auto& w : input) w = ~0u;
    Coverage src{0,0,8,16,{},input}, dst{0,0,8,16,{},output};
    for (int i = 0; i < 4096; ++i) {
        const int x = i % 64, y = i / 64;
        const Portal p = rectangle((x - 32) / 32.f, (y - 32) / 32.f, (x - 31) / 32.f, (y - 31) / 32.f);
        const PixelRect point{x, y, x+1, y+1}, neighbor{x^1, y, (x^1)+1, y+1};
        const int u = x & ~15, v = y & ~15;
        const PixelRect group{u, v, u+16, v+16};
        const int index = (y / 4) * 8 + (x / 8);
        const uint32_t bit = 1u << ((x & 4) * 4 + (y & 3) * 4 + (x & 3));
        for (auto fn : calls.fn) {
            for (const PixelRect* rect : {&point, &group, &p.rect}) {
                std::memset(output, 0, sizeof output);
                if (!fn(&dst, rect, &p.quad, &p.directions, &src)) return i + 1;
                for (int j = 0; j < 128; ++j)
                    if (output[j] != (index == j ? bit : 0u)) return i + 1;
            }
            DepthTile tiles[256]{};
            DepthGrid grid{{}, tiles, 0};
            write(&dst, &grid, 1);
            if (!any(&dst, &point) || any(&dst, &neighbor) || !depth(&src, &point, &grid, 1) ||
                depth(&src, &neighbor, &grid, 1)) return i + 1;
        }
    }
    return 0;
}

extern "C" unsigned verify_raster(unsigned cases, unsigned* hits) {
    const Calls calls;
    Random rng(0xf615f0);
    for (unsigned i = 0; i < cases; ++i) {
        auto p = sample(rng, i);
        std::array<uint32_t, 304> initial, original;
        for (auto& w : initial) w = rng();
        const int from = 16 + rng() % 8;
        const int to = i % 7 ? 160 + int(rng() % 8) : from + int(rng() % 17) - 8;
        for (int j = 0; j < 128; ++j) {
            if (i % 5 == 0) initial[from + j] = ~0u;
            if (i % 5 == 1) initial[from + j] = 0;
            if (i % 5 == 2) initial[from + j] = rng() % 8 ? 0 : rng();
            if (i % 11 == 0) initial[to + j] = ~0u;
            if (i % 11 == 1) initial[to + j] = 0;
        }
        Coverage src = crop(rng, p.rect, nullptr), dst = crop(rng, p.rect, nullptr);
        bool expected = false;
        unsigned status = 0;
        for (int v = 0; v < 3; ++v) {
            auto data = initial;
            src.words = data.data() + from;
            dst.words = data.data() + to;
            auto a = dst, b = src;
            const unsigned saved = _mm_getcsr();
            _mm_setcsr(saved & ~63u);
            const bool result = calls.fn[v](&a, &p.rect, &p.quad, &p.directions, &b);
            const unsigned csr = _mm_getcsr();
            _mm_setcsr(saved);
            if (!v) {
                expected = result;
                original = data;
                status = csr;
                *hits += result;
            }
            if (result != expected || original != data || status != csr ||
                std::memcmp(&dst, &a, sizeof a) || std::memcmp(&src, &b, sizeof b)) {
                std::fprintf(stderr, "raster %u mode %u build %d rect %d %d %d %d, result %d/%d status %x/%x words %d\n",
                             i, i % 13, v, p.rect.x0, p.rect.y0, p.rect.x1, p.rect.y1, expected, result,
                             status, csr, original == data);
                return i + 1;
            }
        }
    }
    return 0;
}

extern "C" int time_raster(int mode, int rounds, int repeats, uint64_t* times) {
    using Clock = std::chrono::steady_clock;
    constexpr int batch = 128;
    Portal portals[batch];
    alignas(32) uint32_t sources[batch][128], targets[batch][128];
    Coverage src[batch], dst[batch];
    const Calls calls;
    Random rng(0xf615f0);
    for (int i = 0; i < batch; ++i) {
        Portal& p = portals[i];
        p = rectangle(-0.7f, -0.6f, 0.65f, 0.9f);
        if (mode == 0) p.rect = {8, 12, 12, 16};
        if (mode == 1) p.rect = {0, 28, 64, 32};
        if (mode == 2) p.rect = {7, 17, 24, 24};
        if (mode == 3 || mode == 4) p.rect = {4, 12, 20, 32};
        if (mode == 5) p.rect = {4, 12, 32, 36};
        if (mode == 6) p = rectangle(-2, -2, 2, 2);
        if (mode == 7) p = rectangle(1.25f, 1.5f, 1.75f, 2);
        if (mode == 9) p = sample(rng, 6 + i % 4);
        src[i] = {0,0,8,16,{},sources[i]};
        dst[i] = {0,0,8,16,{},targets[i]};
        for (auto& w : sources[i]) w = mode == 4 && rng() % 8 ? 0 : rng();
    }
    int expected = -1;
    for (int round = 0; round < rounds; ++round) {
        for (int step = 0; step < 3; ++step) {
            const int v = (round + step) % 3;
            uint64_t ns = 0;
            int hits = 0;
            for (int rep = 0; rep < repeats; ++rep) {
                std::memset(targets, 0, sizeof targets);
                const auto start = Clock::now();
                for (int i = 0; i < batch; ++i) {
                    const Portal& p = portals[i];
                    hits += calls.fn[v](dst + i, &p.rect, &p.quad, &p.directions, src + i);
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

namespace {
// Compose the existing depth writer and box classifier with each raster
// implementation. This fixture holds the camera and object set constant.
struct Pipeline {
    using Query = occlusion::Query;
    using Update = decltype(update_depth);
    Raster* raster;
    Update* update;
    Query* query;
    template<class F> static F* get(unsigned va, bool wide) {
        if (!wide) return d1::game_function<F>(va);
        for (auto* f = d1::reconstructed_functions(); f; f = f->next)
            if (f->va == va && f->enhanced) return reinterpret_cast<F*>(const_cast<void*>(f->fn));
        __builtin_trap();
    }
    explicit Pipeline(int mode) : raster(get<Raster>(0x00f615f0, mode == 2)),
        update(get<Update>(0x00f60740, mode != 0)), query(get<Query>(0x00f52740, mode != 0)) {}
};
struct Pass {
    Portal portals[4];
    uint32_t source[128];
    ObjectBox boxes[32];
};
struct Output {
    occlusion::Buffer buffer;
    uint32_t masks[4][128];
    uint32_t changes[4];
    uint32_t visibility[32];
    float maximum;
    void run(const Pipeline& path, const Pass& input) {
        std::memset(masks, 0, sizeof masks);
        std::memset(buffer.tiles, 0, sizeof buffer.tiles);
        DepthGrid grid{{}, buffer.tiles, 0};
        for (int i = 0; i < 4; ++i) {
            auto& portal = input.portals[i];
            Coverage source{0, 0, 8, 16, {}, const_cast<uint32_t*>(input.source)};
            Coverage destination{0, 0, 8, 16, {}, masks[i]};
            changes[i] = path.raster(&destination, &portal.rect, &portal.quad, &portal.directions, &source);
            if (changes[i]) path.update(&destination, &grid, (i+1) * .1875f);
        }
        maximum = grid.maximum;
        for (int i = 0; i < 32; ++i)
            visibility[i] = path.query(&buffer, input.boxes[i].min, input.boxes[i].max, 0);
    }
    bool same(const Output& b) const {
        return maximum == b.maximum && !std::memcmp(masks, b.masks, sizeof masks)
            && !std::memcmp(changes, b.changes, sizeof changes)
            && !std::memcmp(buffer.tiles, b.buffer.tiles, sizeof buffer.tiles)
            && !std::memcmp(visibility, b.visibility, sizeof visibility);
    }
};
}  // namespace

extern "C" int portal_pipeline(int rounds, double* ns) {
    Pipeline paths[] = {Pipeline(0), Pipeline(1), Pipeline(2)};
    Output a{}, b{};
    for (auto* output : {&a, &b}) {
        output->buffer.active = 1;
        auto& c = output->buffer.camera;
        for (int j = 0; j < 4; ++j) c.to_clip[j][j] = c.clip_columns[j][j] = 1;
        c.clip_bounds[2] = c.clip_bounds[3] = 64;
        c.farther[0][2] = ~0u;
    }
    Random rng(0x615f0);
    std::array<Pass, 64> passes{};
    unsigned hits = 0;
    for (int i = 0; i < int(passes.size()); ++i) {
        auto& pass = passes[i];
        for (auto& bits : pass.source) bits = i % 2 ? rng() : ~0u;
        for (int k = 0; k < 4; ++k) {
            const float x = float(rng() % 96) / 64 - 1, y = float(rng() % 96) / 64 - 1;
            pass.portals[k] = rectangle(x, y, x + .75f, y + .75f);
            if (i % 3) pass.portals[k].rect = bounds(rng, 4*i+k);
        }
        for (auto& box : pass.boxes) {
            for (int j = 0; j < 3; ++j) {
                box.min[j] = j == 2 ? float(1 + rng() % 8) / 8 : float(rng() % 120) / 64 - 1;
                box.max[j] = box.min[j] + .0625f;
            }
        }
        a.run(paths[0], pass);
        for (auto visible : a.visibility) hits += visible;
        for (int mode : {1, 2}) {
            b.run(paths[mode], pass);
            if (!a.same(b)) return -1 - i;
        }
    }
    if (!hits || hits == 32 * passes.size()) return -100;
    for (int i = 0; i < rounds; ++i) {
        for (int j = 0; j < 3; ++j) {
            const int mode = (i + j) % 3;
            timespec start, end;
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &start);
            for (int repeat = 0; repeat < 4; ++repeat)
                for (auto& pass : passes) b.run(paths[mode], pass);
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &end);
            ns[mode * rounds + i] = ((end.tv_sec-start.tv_sec) * 1e9 + (end.tv_nsec-start.tv_nsec)) / (4 * passes.size());
        }
    }
    return hits;
}
