// The probe for verify_vertex_buffer.py: the reconstruction (engine/gfx/vertex_buffer.cpp), a tag table in probe
// memory and recorders for the tag allocator (000cdf40), the tag's publish (000ce4b0) and release (000ce550),
// the GPU memory allocator (000b4a60) and memcpy. The object setup (007d6410) and memory setup (007e5750) run as the
// original's in vertex_buffer_create; vertex_buffer_lock and vertex_buffer_memory are also called on objects of their own.
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "engine/gfx/vertex_buffer.h"

namespace {
constexpr size_t kMem = 0x20000;
alignas(64) uint8_t g_mem[kMem];
uint64_t g_log[4096];
uint32_t g_log_n;
uint64_t g_seed;
uint32_t g_calls;
void log(std::initializer_list<uint64_t> v) {
    for (uint64_t x : v)
        if (g_log_n < 4096) g_log[g_log_n++] = x;
}
uint64_t rel(const void* p) { return p ? uint64_t(p) - uint64_t(g_mem) : ~0ull; }
uint64_t mix(uint64_t seed, uint64_t a) {
    uint64_t z = seed ^ (a * 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
// tag table: cell at 0x10, table at 0x40 (4 blocks of 0x40 bytes), block b's elements (0x50 bytes) at
// 0x400 + b * 0x1000; odd blocks subtract the element's +8 (a small generation, set below)
D1_GAME_ABI uint32_t tag_alloc(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f) {
    log({1, uint64_t(a), uint64_t(b), uint64_t(c), uint64_t(d), uint64_t(e), uint64_t(f)});
    const uint64_t r = mix(g_seed, 100 + g_calls++);
    if (r % 10 == 0) return 0xFFFFFFFF;
    return uint32_t((r >> 8) % 4) << 13 | uint32_t((r >> 16) % 0x30);
}
D1_GAME_ABI void tag_publish(uint32_t tag) { log({2, tag}); }
D1_GAME_ABI void tag_release(uint32_t* tag) {
    log({3, rel(tag) == ~0ull ? 0ull : 1ull, uint64_t(*tag)});
    *tag = uint32_t(mix(g_seed, 200 + g_calls++));
}
D1_GAME_ABI void* gpu_alloc(uint32_t size, uint32_t type) {
    log({4, size, type});
    if (mix(g_seed, 300 + g_calls++) % 8 == 0) return nullptr;
    return g_mem + 0x5000 + mix(g_seed, 301) % 0x400 * 4;
}
D1_GAME_ABI void* rmemcpy(void* d, const void* s, uint64_t n) {
    log({5, rel(d), rel(s), n});
    return d ? std::memmove(d, s, n) : d;  // (kind 1 copies through the lock even when the allocation failed)
}
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {reinterpret_cast<const void*>(&tag_alloc), reinterpret_cast<const void*>(&tag_publish),
                       reinterpret_cast<const void*>(&tag_release), reinterpret_cast<const void*>(&gpu_alloc),
                       reinterpret_cast<const void*>(&rmemcpy)};
    return uint64_t(f[i]);
}
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return kMem; }
uint64_t probe_tag_cell() { return uint64_t(g_mem + 0x10); }
// Patterned memory, the tag table, the arguments (kind, stride, count, data or null, flags) and an object to unlock.
void probe_case(uint64_t seed, int64_t* args) {
    g_seed = seed, g_log_n = 0, g_calls = 0;
    for (size_t i = 0; i < kMem; ++i) g_mem[i] = uint8_t(mix(seed, i >> 3) >> ((i & 7) * 8));
    const uint64_t table = uint64_t(g_mem + 0x40);
    std::memcpy(g_mem + 0x10, &table, 8);
    for (int b = 0; b < 4; ++b) {
        const uint64_t base = uint64_t(g_mem + 0x400 + b * 0x1000);
        const int32_t size = 0x50, mask = (b & 1) ? -1 : 0;
        std::memcpy(g_mem + 0x40 + b * 0x40 + 0x10, &base, 8);
        std::memcpy(g_mem + 0x40 + b * 0x40 + 0x30, &size, 4);
        std::memcpy(g_mem + 0x40 + b * 0x40 + 0x34, &mask, 4);
        for (int e = 0; e < 0x30; ++e) {
            const uint64_t gen = (b & 1) ? (mix(seed, 50 + e) % 2) * 0x50 : mix(seed, 60 + e);
            std::memcpy(g_mem + 0x400 + b * 0x1000 + e * 0x50 + 8, &gen, 8);
        }
    }
    args[0] = int64_t(mix(seed, 1) % 4 == 0 ? int32_t(mix(seed, 2)) : int32_t(mix(seed, 2) % 2));
    args[1] = mix(seed, 3) % 8 == 0 ? 0 : int32_t(mix(seed, 4) % 0x40 + 1);
    args[2] = mix(seed, 6) % 8 == 0 ? 0 : int32_t(mix(seed, 7) % 0x80 + 1);
    args[3] = mix(seed, 8) % 5 == 0 ? 0 : int64_t(g_mem + 0xC000 + mix(seed, 9) % 0x100);
    args[4] = int64_t(uint32_t(mix(seed, 10)));
    // an object for the unlock: its flag and lock word (0, 1 or other)
    g_mem[0x10000 + 0x1c] = uint8_t(mix(seed, 11));
    const int32_t lock = int32_t(mix(seed, 12) % 3 == 2 ? mix(seed, 13) : mix(seed, 12) % 3);
    std::memcpy(g_mem + 0x10000 + 0x34, &lock, 4);
    // an object for the lock (kind 1, 0 or other, lock word 0, 1 or other, a memory address) and one for the memory
    // setup (its size, sometimes 0, and kind)
    const int32_t kind = int32_t(mix(seed, 14) % 3 == 2 ? mix(seed, 15) : mix(seed, 14) % 3);
    std::memcpy(g_mem + 0x10100 + 0x0c, &kind, 4);
    const int32_t lock2 = int32_t(mix(seed, 16) % 4 == 3 ? mix(seed, 17) : mix(seed, 16) % 4 == 0 ? 1 : 0);
    std::memcpy(g_mem + 0x10100 + 0x34, &lock2, 4);
    const uint32_t size = mix(seed, 18) % 6 == 0 ? 0 : uint32_t(mix(seed, 19) % 0x200 + 1);
    std::memcpy(g_mem + 0x10200, &size, 4);
}
uint32_t probe_log(uint64_t* out) {
    std::memcpy(out, g_log, g_log_n * 8);
    return g_log_n;
}
uint32_t recon_create(const int64_t* a) {
    return d1::engine::gfx::vertex_buffer_create(int32_t(a[0]), int32_t(a[1]), int32_t(a[2]),
                                                 reinterpret_cast<const void*>(a[3]), uint32_t(a[4]));
}
uint64_t probe_unlock_object() { return uint64_t(g_mem + 0x10000); }
void recon_unlock() { d1::engine::gfx::vertex_buffer_unlock(g_mem + 0x10000); }
uint64_t probe_lock_object() { return uint64_t(g_mem + 0x10100); }
uint64_t probe_memory_object() { return uint64_t(g_mem + 0x10200); }
uint64_t recon_lock() { return uint64_t(d1::engine::gfx::vertex_buffer_lock(g_mem + 0x10100)); }
uint32_t recon_memory(const int64_t* a) {
    return d1::engine::gfx::vertex_buffer_memory(int32_t(a[0]), int32_t(a[1]), int32_t(a[2]),
                                                 reinterpret_cast<const void*>(a[3]), g_mem + 0x10200);
}
}
