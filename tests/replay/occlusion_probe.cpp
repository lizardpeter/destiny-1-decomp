// Replay against the original tests with a real 64x64 depth buffer.
#include "external_libraries/umbra/occlusion.h"
#include "external_libraries/umbra/portal_coverage.h"
#include <cstring>
#include <bit>
#include <cstdio>
#include <ctime>
#include <random>

namespace {
using namespace umbra::occlusion;
template<class F> F* target(unsigned va, int mode) {
    if (!mode) return d1::game_function<F>(va);
    for (auto* e = d1::reconstructed_functions(); e; e = e->next)
        if (e->va == va && e->enhanced == (mode == 2))
            return reinterpret_cast<F*>(const_cast<void*>(e->fn));
    return nullptr;
}
struct Storage {
    unsigned char prefix[16];
    Buffer b;
};
Storage store;
auto& buf = store.b;
float& pixel(int x, int y) { return buf.tiles[16 * (y / 4) + x / 4].z[4 * (y % 4) + x % 4]; }
std::mt19937 rng(1973);
float random_value(bool raw) {
    if (raw) {
        constexpr unsigned edge[] = {0, 0x80000000, 1, 0x807fffff, 0x7f800000, 0xff800000,
                                     0x7fc00001, 0xff800011, 0x3f800000, 0x7f7fffff};
        return std::bit_cast<float>(rng() % 2 ? edge[rng() % 10] : unsigned(rng()));
    }
    return (int(rng() % 4097) - 2048) / 2048.f;
}
void setup(int count) {
    buf = {};
    buf.active = 1;
    auto& c = buf.camera;
    for (int i = 0; i < 4; ++i) c.to_clip[i][i] = c.clip_columns[i][i] = 1;
    c.clip_bounds[2] = c.clip_bounds[3] = 64;
    c.plane_count = count;
    for (int i = 0; i < umbra::kMostPlanes; ++i) {
        c.order[i] = i;
        c.test_planes[i][i % 3] = (i / 3) % 2 ? -1 : 1;
        c.test_planes[i][3] = 1;
        for (int j = 0; j < 4; ++j) c.farther[i][j] = c.test_planes[i][j] > 0 ? ~0u : 0;
    }
    c.farther[0][2] = ~0u;
}
constexpr unsigned scan_va[] = {0x01220eb0, 0x012210e0};
constexpr unsigned box_va[] = {0x00f543c0, 0x00f54670};
constexpr unsigned gate_va = 0x00f587b0, query_va = 0x00f52740;

bool scans(int* lo, int* hi, float z) {
    for (auto va : scan_va) {
        const auto saved = _mm_getcsr();
        _mm_setcsr(saved & ~0x3fu);
        const auto ref = target<Scan>(va, 0)(&buf, lo, hi, z);
        const auto expected = _mm_getcsr();
        for (int m : {1, 2}) {
            _mm_setcsr(saved & ~0x3fu);
            const auto got = target<Scan>(va, m)(&buf, lo, hi, z);
            const auto after = _mm_getcsr();
            _mm_setcsr(saved);
            if (ref == got && expected == after) continue;
            std::fprintf(stderr, "scan %x mode %d (%d,%d)-(%d,%d) z=%a expected %d/%x got %d/%x\n",
                         va, m, lo[0], lo[1], hi[0], hi[1], z, ref, expected, got, after);
            return false;
        }
    }
    return true;
}
}  // namespace

extern "C" int verify_occlusion(unsigned cases) {
    rng.seed(60740);
    // Feed overlapping portal writes into the six occlusion functions. Use
    // both sparse masks and whole words to exercise the two writer paths.
    using Update = D1_GAME_ABI void(const umbra::Coverage*, umbra::DepthGrid*, float);
    for (int pass = 0; pass < 128; ++pass) {
        setup(6);
        Buffer reference = buf, faithful = buf;
        Buffer* buffers[] = {&reference, &faithful, &buf};
        umbra::DepthGrid grids[3]{};
        for (int m = 0; m < 3; ++m) grids[m].tiles = buffers[m]->tiles;
        for (int step = 0; step < 4; ++step) {
            uint32_t words[128];
            for (auto& word : words) word = step == 0 ? (rng() % 2 ? ~0u : 0) : rng();
            umbra::Coverage coverage{uint8_t(rng() % 4), uint8_t(rng() % 8), 8, 16, {}, words};
            for (int m = 0; m < 3; ++m) {
                target<Update>(0x00f60740, m)(&coverage, &grids[m], .125f * (1 + (step ^ 1)));
                if (grids[m].maximum != grids[0].maximum ||
                    std::memcmp(buffers[m]->tiles, reference.tiles, sizeof reference.tiles)) return -5;
            }
            for (int j = 0; j < 64; ++j) {
                float lo[] = {random_value(false), random_value(false), (1 + rng() % 5) * .125f};
                float hi[] = {lo[0] + .05f, lo[1] + .05f, lo[2]};
                const auto result = target<Query>(query_va, 0)(&reference, lo, hi, 1);
                for (int m : {1, 2})
                    if (target<Query>(query_va, m)(buffers[m], lo, hi, 1) != result) return -6;
            }
        }
    }
    rng.seed(1973);
    for (int all : {0, 1}) {
        setup(6);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) pixel(x, y) = float(all);
        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                pixel(x, y) = 1.f - all;
                for (int offset = -1; offset <= 1; ++offset) {
                    int lo[] = {x + offset, y - offset}, hi[] = {lo[0] + 1, lo[1] + 1};
                    if (!scans(lo, hi, .5f)) return -1;
                }
                int lo[] = {-1, -1}, hi[] = {65, 65};
                if (!scans(lo, hi, .5f)) return -2;
                pixel(x, y) = float(all);
            }
        }
    }
    // Project one subpixel box per pixel. The only decisive sample lies
    // inside that pixel or in one of its four immediate neighbours.
    constexpr int offsets[][2] = {{0, 0}, {-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (int all : {0, 1}) {
        setup(0);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) pixel(x, y) = float(all);
        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                float lo[] = {(x + .25f) / 32 - 1, (y + .25f) / 32 - 1, .5f};
                float hi[] = {lo[0] + 1.f / 64, lo[1] + 1.f / 64, .5f};
                for (auto [dx, dy] : offsets) {
                    if (unsigned(x + dx) >= 64 || unsigned(y + dy) >= 64) continue;
                    auto& hot = pixel(x + dx, y + dy);
                    hot = 1.f - all;
                    for (int m : {0, 1, 2}) {
                        const bool hit = target<Test>(box_va[all], m)(&buf, lo, hi);
                        const bool expected = all ? (dx || dy) : (!dx && !dy);
                        if (hit != expected) {
                            std::fprintf(stderr, "projected pixel %d,%d delta %d,%d mode %d all=%d\n",
                                         x, y, dx, dy, m, all);
                            return -3;
                        }
                    }
                    hot = float(all);
                }
                // Equality passes both tests. Just below the threshold fails both.
                for (unsigned bits : {0x3effffffu, 0x3f000000u}) {
                    pixel(x, y) = std::bit_cast<float>(bits);
                    for (int m : {0, 1, 2})
                        if (target<Test>(box_va[all], m)(&buf, lo, hi) != (bits == 0x3f000000u)) return -4;
                }
                pixel(x, y) = float(all);
            }
        }
    }
    for (unsigned i = 0; i < cases; ++i) {
        const bool raw = i % 7 == 2;
        if (!(i % 32)) {
            setup(6);
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x)
                    pixel(x, y) = i % 96 ? float(rng() % 257) / 256 : random_value(true);
        }
        int low[] = {int(rng() % 84) - 10, int(rng() % 84) - 10};
        int high[] = {int(rng() % 84) - 10, int(rng() % 84) - 10};
        if (raw) low[0] = int(rng()), high[1] = int(rng());
        if (!scans(low, high, random_value(raw))) return 1 + i;
        auto& c = buf.camera;
        buf.active = i % 13 != 0;
        c.plane_count = int(rng() % 23);
        Planes subset{int(rng() % 23), {}};
        for (int p = 0; p < 22; ++p) {
            subset.indices[p] = rng() % 22;
            c.order[p] = rng() % 22;
            for (int j = 0; j < 4; ++j) {
                c.test_planes[p][j] = (i % 4 && j == 3) ? 4 : random_value(raw);
                c.farther[p][j] = c.test_planes[p][j] > 0 ? ~0u : 0;
            }
        }
        for (int j = 0; j < 4; ++j) {
            c.expansion[j] = j == 3 ? 0 : .05f * random_value(raw);
            c.clip_bounds[j] = (j >= 2 ? 64 : 0) + int(rng() % 17) - 8;
            for (int k = 0; k < 4; ++k) {
                c.to_clip[k][j] = i % 3 ? float(j == k) : random_value(raw);
                c.clip_columns[j][k] = c.to_clip[k][j];
            }
            if (!(i % 17)) c.clip_columns[j][3] = 0;
        }
        float lo[3], hi[3];
        for (int j = 0; j < 3; ++j) {
            lo[j] = random_value(raw);
            hi[j] = lo[j] + float(rng() % 256) / 512;
        }
        const auto l = _mm_setr_ps(lo[0], lo[1], lo[2], 1), h = _mm_setr_ps(hi[0], hi[1], hi[2], 1);
        const auto* list = i % 2 ? &subset : nullptr;
        const auto controls = _mm_getcsr();
        _mm_setcsr((controls & ~_MM_ROUND_MASK) | ((i & 3) << 13));
        const bool inside = target<Gate>(gate_va, 0)(&c, list, l, h);
        const auto* base = reinterpret_cast<unsigned char*>(&store) + 16 - (i % 16);
        const unsigned flags = rng();
        const auto saved = _mm_getcsr();
        const unsigned mask = (i % 7) ? (1u << (6 + i % 7)) : 0u;
        const auto start = (saved & ~0x3fu) & ~mask;
        _mm_setcsr(start);
        const unsigned ref = target<Query>(query_va, 0)(base, lo, hi, flags);
        const unsigned expected = _mm_getcsr();
        _mm_setcsr(saved);
        for (int m : {1, 2}) {
            if (inside != target<Gate>(gate_va, m)(&c, list, l, h)) {
                std::fprintf(stderr, "planes mode %d expected %d\n", m, inside);
                return 1 + i;
            }
            for (auto va : box_va) {
                const bool hit = target<Test>(va, 0)(&buf, lo, hi);
                if (hit != target<Test>(va, m)(&buf, lo, hi)) {
                    std::fprintf(stderr, "box %x mode %d expected %d\n", va, m, hit);
                    return 1 + i;
                }
            }
            _mm_setcsr(start);
            const unsigned got = target<Query>(query_va, m)(base, lo, hi, flags);
            const auto after = _mm_getcsr();
            _mm_setcsr(saved);
            if (ref != got || expected != after) {
                std::fprintf(stderr, "query mode %d expected %u/%x got %u/%x\n", m, ref, expected, got, after);
                return 1 + i;
            }
        }
        _mm_setcsr(controls);
    }
    return 0;
}

extern "C" double time_occlusion(unsigned layout, int mode, unsigned repeats, unsigned* checksum) {
    rng.seed(233);
    setup(6);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) pixel(x, y) = layout == 3 ? .125f : layout == 4 ? 1.f : .625f;
    umbra::ObjectBox boxes[256];
    for (auto& box : boxes) {
        const float size = layout == 1 ? .025f : layout == 2 ? .25f : 1.45f;
        for (int j = 0; j < 2; ++j) {
            box.min[j] = .9f * random_value(false) - .5f * size;
            box.max[j] = box.min[j] + size;
        }
        box.min[2] = .5f + .3f * random_value(false);
        box.max[2] = box.min[2] + .1f;
    }
    auto* query = target<Query>(query_va, mode);
    auto* scan = target<Scan>(scan_va[layout & 1], mode);
    auto* gate = target<Gate>(gate_va, mode);
    int lo[] = {1, 1}, hi[] = {63, 63};
    unsigned hits = 0;
    timespec start, end;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &start);
    for (unsigned r = 0; r < repeats; ++r) {
        for (const auto& box : boxes) {
            if (layout == 5 || layout == 6)
                hits += scan(&buf, lo, hi, layout == 5 ? .25f : .9f);
            else if (layout == 7)
                hits += gate(&buf.camera, nullptr, _mm_setr_ps(box.min[0], box.min[1], box.min[2], 1),
                             _mm_setr_ps(box.max[0], box.max[1], box.max[2], 1));
            else
                hits += query(&buf, box.min, box.max, layout == 4);
        }
    }
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &end);
    *checksum = hits;
    return ((end.tv_sec - start.tv_sec) * 1e9 + (end.tv_nsec - start.tv_nsec)) / (256 * repeats);
}
