// The probe for verify_small_heap.py: engine/memory/small_heap.cpp and the enhanced overrides (P0119). Mode "heap": a heap
// the original's code makes (000b5940) in an arena, and a random run of allocations, resizes and frees on it; the arena
// is compared after each step. Mode "piece": one resize or aligned allocation over random memory, with allocation and free
// as stand-ins, for the states a heap of the engine's never gets into (a block of memory of its own).
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "engine/memory/small_heap.h"

using namespace d1;
using namespace d1::engine::small_heap;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
std::string g_report;
int32_t g_errno;
int g_errors;
alignas(0x1000) uint8_t g_arena[0x60000 + 0x1000];
uint64_t hash(const void* p, size_t n) {  // (n a multiple of 8)
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; i += 8) {
        uint64_t v;
        std::memcpy(&v, static_cast<const uint8_t*>(p) + i, 8);
        h = (h ^ v) * 0x100000001B3ull, h ^= h >> 29;
    }
    return h;
}
ABI int32_t* s_errno() { return ++g_errors, &g_errno; }
ABI uint64_t s_ticks() { return 0x123456789abcdefull; }
std::vector<uint64_t> g_steps;
void step(uint64_t v) { g_steps.push_back(v); }
ABI void* s_alloc(Heap* h, uint64_t bytes) {
    step(1), step(uint64_t(h)), step(bytes);
    if (next() % 6 == 0) return nullptr;
    const uint64_t at = 0x4020 + (next() % 0x100) * 0x10;
    Chunk* const c = Chunk::of(g_arena + at);
    const uint64_t size = (bytes < 0x20000 ? padded(bytes) : 0x1000) + (next() % 4) * 0x10;
    c->head = size | (next() % 4 ? kInUse | (next() & 1) : 0);
    return g_arena + at;
}
ABI void s_free(Heap* h, void* p) { step(2), step(uint64_t(h)), step(uint64_t(p) - uint64_t(g_arena)); }

using Alloc = ABI void* (*)(Heap*, uint64_t);
using Resize = ABI void* (*)(Heap*, void*, uint64_t);
using Aligned = ABI void* (*)(Heap*, uint64_t, uint64_t);
struct Side { Alloc alloc; Resize resize; Aligned aligned; };
Side g_original;

uint64_t some_size() {
    switch (next() % 12) {
    case 0: return 0;
    case 1: return next() % 0x20;
    case 2: return 0xc8 + next() % 0x20;
    case 3: case 4: return 0x200 + next() % 0x1800;
    case 5: return 0x1000 + next() % 0x9000;
    case 6: return (next() % 8 + 1) * 0x200;
    case 7: return next() % 30 ? next() % 0x400 : 0x7fffffffff00ull + next() % 0x100;
    case 8: return next() % 40 ? next() % 0x100 : uint64_t(-1) - next() % 0x100;
    default: return next() % 0xe0;
    }
}
void heap_run(const Side& s, uint64_t seed, int count) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_steps.clear(), g_errno = 0, g_errors = 0;
    const uint64_t room = next() % 4 ? 0x8000 + next() % 0x30000 / 8 * 8 : 0x1000 + next() % 0x4000 / 8 * 8, shift = next() % 4 * 8;
    std::memset(g_arena, int(next() & 0xff), sizeof g_arena);
    if (next() % 4) std::memset(&image_global<uint8_t>(kNumbers), 0, sizeof(Numbers));
    auto* const h = game_function<ABI Heap*(void*, uint64_t, uint32_t)>(0x000b5940)(g_arena + shift, room, 0);
    if (!h) return;
    if (next() % 8 == 0) image_global<Numbers>(kNumbers).magic = 0;  // (as if no heap had been made)
    std::vector<uint8_t*> held;
    const uint32_t keep = 20 + uint32_t(next() % 200);
    for (int i = 0; i < count; ++i) {
        const uint64_t op = next() % 16, kind = next() % 40;
        // (now and then what is left at the top, or in the last piece, to the byte)
        const uint64_t n = (kind == 0 ? h->top_size : kind == 1 ? h->dv_size : 0) > 0x40 ? (kind ? h->dv_size : h->top_size) - 0x20 + next() % 3 * 0x10 - 0x10 : some_size();
        const size_t which = held.empty() ? 0 : next() % held.size();
        uint8_t* p = nullptr;
        if (held.size() > keep || (op < 5 && !held.empty())) {
            game_function<ABI void(Heap*, void*)>(0x000b6410)(h, held[which]);
            held[which] = held.back(), held.pop_back();
        } else if (op < 8) {
            p = static_cast<uint8_t*>(s.resize(h, held.empty() ? nullptr : held[which], n));
            if (p && !held.empty()) held[which] = p;
            else if (p) held.push_back(p);
        } else if (op < 10) {
            const uint64_t align = next() % 3 ? 8ull << next() % 10 : next() % 0x300;
            if ((p = static_cast<uint8_t*>(s.aligned(h, align, n)))) held.push_back(p);
        } else if ((p = static_cast<uint8_t*>(s.alloc(h, n)))) {
            held.push_back(p);
        }
        step(p ? uint64_t(p - g_arena) : 0), step(op);
        if (i % 16 == 15 || i + 1 == count) step(hash(g_arena, room + 0x40));
        else step(hash(h, sizeof(Heap) / 8 * 8));
    }
    step(hash(&image_global<uint8_t>(kNumbers), sizeof(Numbers)));
}
// Blocks of up to 24 MB in 90 MB: the last size classes. Only the heap's record and the blocks' own first bytes are compared.
void big_run(const Side& s, uint64_t seed) {
    constexpr uint64_t kRoom = 90 << 20;
    static auto* const arena = static_cast<uint8_t*>(mmap(nullptr, kRoom, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
    madvise(arena, kRoom, MADV_DONTNEED);  // (zero again)
    g_seed = seed * 0x9E3779B97F4A7C15ull + 3;
    for (int i = 0; i < 8; ++i) next();
    g_steps.clear(), g_errno = 0, g_errors = 0;
    auto* const h = game_function<ABI Heap*(void*, uint64_t, uint32_t)>(0x000b5940)(arena, kRoom, 0);
    std::vector<uint8_t*> held;
    for (int i = 0; i < 160; ++i) {
        const uint64_t limit = 0x80000ull << next() % 7;
        if (held.size() > 24 || (next() % 5 < 2 && !held.empty())) {
            const size_t which = next() % held.size();
            game_function<ABI void(Heap*, void*)>(0x000b6410)(h, held[which]);
            step(hash(Chunk::of(held[which]), 0x40));
            held[which] = held.back(), held.pop_back();
        } else if (auto* const p = static_cast<uint8_t*>(s.alloc(h, 0x40000 + next() % limit))) {
            held.push_back(p), step(uint64_t(p - arena)), step(hash(Chunk::of(p), 0x40));
        }
        step(hash(h, sizeof(Heap) / 8 * 8));
    }
}
void piece_run(const Side& s, uint64_t seed, int which) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 7;
    for (int i = 0; i < 8; ++i) next();
    g_steps.clear(), g_errno = 0, g_errors = 0;
    for (size_t i = 0; i < 0x8000; i += 8) { const uint64_t v = next(); std::memcpy(g_arena + i, &v, 8); }
    auto* const h = reinterpret_cast<Heap*>(g_arena);
    const uint64_t at = 0x2020 + (next() % 0x40) * 0x10, n = next() % 8 ? next() % 0x800 : uint64_t(-1) - next() % 0x100;
    Chunk* const c = Chunk::of(g_arena + at);
    const uint64_t size = next() % 3 ? (next() % 0x90 + 2) * 0x10 : padded(n % 0x1000) + (next() % 5) * 8;
    c->head = size | (next() % 2 ? kInUse | (next() & 1) : 0);
    if (next() % 3 == 0) h->top = c->at(size), h->top_size = next() % 3 ? next() % 0x800 : padded(n % 0x1000) - size + next() % 2 * 0x10;
    image_global<Numbers>(kNumbers).granularity = next() % 0x400 * 8;
    void* p;
    if (which) p = s.aligned(next() % 9 ? h : nullptr, next() % 4 ? 8ull << next() % 8 : next() % 0x200, n);
    else p = s.resize(h, next() % 9 ? g_arena + at : nullptr, n);
    step(p ? uint64_t(p) - uint64_t(g_arena) : 0), step(hash(g_arena, 0x8000)), step(uint64_t(g_errno)), step(uint64_t(g_errors));
}
}  // namespace

namespace d1::engine::small_heap {
ABI void* heap_alloc_enhanced(Heap*, uint64_t);
ABI void* heap_resize_enhanced(Heap*, void*, uint64_t);
ABI void* heap_alloc_aligned_enhanced(Heap*, uint64_t, uint64_t);
}  // namespace d1::engine::small_heap

extern "C" {
uint64_t probe_fn(int i) {
    void* const f[] = {(void*)s_errno, (void*)s_ticks, (void*)std::memcpy, (void*)std::memset, (void*)s_alloc, (void*)s_free};
    return reinterpret_cast<uint64_t>(f[i]);
}
void probe_originals(uint64_t a, uint64_t b, uint64_t c) {
    g_original = {reinterpret_cast<Alloc>(a), reinterpret_cast<Resize>(b), reinterpret_cast<Aligned>(c)};
}
// 0, or 1 + the first step that differs. mode 0 a heap, 1 a resize, 2 an aligned allocation, 3 a big heap; side 0 ours, 1 the PC's.
uint64_t probe_case(int mode, int side, uint64_t seed, int count, uint64_t* failed) {
    const Side ours[] = {{heap_alloc, heap_resize, heap_alloc_aligned}, {heap_alloc_enhanced, heap_resize_enhanced, heap_alloc_aligned_enhanced}};
    const auto run = [&](const Side& s) { mode == 3 ? big_run(s, seed) : mode ? piece_run(s, seed, mode - 1) : heap_run(s, seed, count); };
    run(g_original);
    const auto first = g_steps;
    const int errors = g_errors, number = g_errno;
    *failed += uint64_t(errors);
    run(ours[side]);
    size_t size = first.size();
    if (side == 1) {  // (the PC's sets no errno: in a piece's last two numbers, and it leaves the library's numbers alone)
        if (mode == 1 || mode == 2) size -= 2;
        else if (mode == 0 && !first.empty()) size -= 1;
    } else if (errors != g_errors || number != g_errno) {
        return 1;
    }
    if (g_steps.size() != first.size()) return 2;
    for (size_t i = 0; i < size; ++i)
        if (g_steps[i] != first[i]) return i + 1;
    return 0;
}
int probe_errors() { return g_errors; }
}
