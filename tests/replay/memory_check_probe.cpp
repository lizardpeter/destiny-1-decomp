// The probe for verify_memory_check.py: the reconstructions of memory_report_refresh (00058490),
// crc32_lanes_update_checked (002aec30) and hash_update_checked (002aed70), in engine/memory/memory_check.cpp,
// and their enhanced overrides; stand-ins for the console kernel's virtual and protection queries and for the
// hash they feed (0006d960), their answers drawn from the case's seed and every call logged; and for the PC's
// memory answers the enhanced overrides ask for (host_memory.h).
#include <algorithm>
#include <cstdint>
#include <cstring>

#include "engine/memory/memory_check.h"

using d1::engine::Crc32Lanes;

namespace d1::engine {
D1_GAME_ABI void memory_report_refresh_enhanced();
D1_GAME_ABI int32_t crc32_lanes_update_checked_enhanced(Crc32Lanes*, const uint8_t*, int64_t);
D1_GAME_ABI int32_t hash_update_checked_enhanced(void*, const uint8_t*, int64_t);
D1_GAME_ABI int32_t module_code_range_enhanced(const char*, const char*, uint64_t*, uint64_t*);
}  // namespace d1::engine

namespace {
uint64_t g_seed, g_log;
int g_mode;  // 0: answers at random; 1: every range readable; 2: the first query fails
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
void log(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
uint64_t g_module_bytes, g_committed;
bool g_hash_ok;  // (the hash's answer for the case: not drawn after the queries, which the enhanced side does not make)
int g_queries;

struct Info {
    uint64_t start, end, offset;
    int32_t prot, type;
    uint8_t kind;
    char name[32];
    uint8_t rest[7];
};
static_assert(sizeof(Info) == 0x48);
const char* const kNames[] = {"libc.prx", "libkernel.PRX", "x.prx", "prx", "main", "", "a.sprx", "heap.prxz",
                              "0123456789abcdefghijklmnopqrstuvprx", "gpu_prx"};
alignas(16) uint8_t g_lanes[0x40];
alignas(16) uint8_t g_buf[512];
}  // namespace

// the console kernel (the executable's import stubs are patched to these)
D1_GAME_ABI int32_t k_vquery(uint64_t addr, int flags, Info* info, uint64_t size) {
    log(1), log(addr), log(uint64_t(flags)), log(size);
    if (g_mode == 2 || (g_mode == 0 && next() % 7 == 0) || ++g_queries > 40) return int32_t(0x80020016);
    std::memset(info, 0x5A, sizeof *info);
    info->start = addr + (next() & 0xFFFF0000);
    info->end = info->start + 0x10000 + (next() & 0x7FFF0000);
    info->offset = next(), info->prot = int32_t(next() & 7), info->type = int32_t(next() & 3);
    info->kind = uint8_t(next());
    const char* n = kNames[next() % 10];
    std::memset(info->name, next() % 2 ? 0 : 'z', 32);  // (sometimes no NUL in the 32 bytes)
    std::memcpy(info->name, n, std::min<size_t>(std::strlen(n) + 1, 32));
    return 0;
}
D1_GAME_ABI int32_t k_qprot(const uint8_t* addr, void** start, const uint8_t** end, uint8_t* prot) {
    log(2), log(uint64_t(addr));
    if (++g_queries > 40) return int32_t(0x80020016);
    if (g_mode == 2 || (g_mode == 0 && next() % 9 == 0)) return int32_t(0x80020016);
    *start = reinterpret_cast<void*>(0x1234);
    *end = addr + 1 + next() % 96;  // (where the next range starts)
    prot[0] = g_mode == 1 ? uint8_t(1 | (next() & 6)) : uint8_t(next() % 5 ? 1 | (next() & 6) : next() & 6);
    prot[1] = prot[2] = prot[3] = 0xEE;
    return 0;
}
D1_GAME_ABI bool k_hash(void* context, const uint8_t* p, int64_t n) {
    log(3), log(uint64_t(context)), log(uint64_t(p)), log(uint64_t(n));
    return g_hash_ok;
}

// The console's modules: up to six, told in a random order of answers.
const char* const kModules[] = {"eboot.bin", "libc.prx", "", "eboot.bi", "eboot.bin2", "x"};
D1_GAME_ABI int32_t k_modules(int32_t* list, uint64_t room, uint64_t* count) {
    log(5), log(room);
    *count = next() % 7;
    for (uint64_t i = 0; i < *count; ++i) list[i] = int32_t(next());
    return next() % 8 ? 0 : int32_t(0x80020016);
}
D1_GAME_ABI int32_t k_module(int32_t module, uint8_t* info) {
    log(6), log(uint64_t(module));
    for (int i = 0; i < 0x160; ++i) log(info[i]);
    if (next() % 6 == 0) return int32_t(0x80020003);
    std::strcpy(reinterpret_cast<char*>(info) + 8, kModules[next() % 6]);
    for (int i = 0x108; i < 0x148; ++i) info[i] = uint8_t(next());
    const uint32_t segments = uint32_t(next() % 3);
    std::memcpy(info + 0x148, &segments, 4);
    return 0;
}
D1_GAME_ABI int32_t k_strcmp(const char* a, const char* b) { return std::strcmp(a, b); }
D1_GAME_ABI uint64_t k_strlen(const char* a) { return std::strlen(a); }

// the PC's memory answers (host_memory.h), for the enhanced overrides
namespace d1 {
bool native_readable(const void* p, uint64_t size) { log(4), log(uint64_t(p)), log(size); return g_mode == 1; }
uint64_t native_committed_bytes() { return g_committed; }
uint64_t native_module_bytes() { return g_module_bytes; }
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    const void* f[] = {(void*)&k_vquery, (void*)&k_qprot, (void*)&k_hash, (void*)&k_modules, (void*)&k_module, (void*)&k_strcmp, (void*)&k_strlen};
    return uint64_t(f[i]);
}
uint64_t probe_lanes() { return uint64_t(g_lanes); }
uint64_t probe_buf() { return uint64_t(g_buf); }
uint64_t probe_log() { return g_log; }
// A case: the seed for the stand-ins' answers, the CRC lanes and the bytes filled at random.
void probe_case(uint64_t seed, int mode, uint64_t module_bytes, uint64_t committed) {
    g_seed = seed, g_log = 0, g_mode = mode, g_queries = 0, g_hash_ok = seed % 3 != 0;
    g_module_bytes = module_bytes, g_committed = committed;
    for (auto& b : g_lanes) b = uint8_t(next());
    auto* c = reinterpret_cast<Crc32Lanes*>(g_lanes);
    c->lanes = next() % 3 ? int32_t(1 + next() % 4) : 1;
    c->stride = int32_t(1 + next() % 9);
    for (auto& b : g_buf) b = uint8_t(next());
}
// module_code_range: side 0 the original's code, 1 ours, 2 the PC's; its result, the two numbers and the calls into `out`.
void probe_module(uint64_t original, int side, uint64_t seed, int name, uint64_t* out) {
    using namespace d1::engine;
    g_seed = seed, g_log = 0;
    uint64_t start = 0xaaaa, bytes = 0xbbbb;
    auto* const f = side == 0 ? reinterpret_cast<decltype(&module_code_range)>(original) : side == 1 ? &module_code_range : &module_code_range_enhanced;
    out[0] = uint32_t(f(kModules[name], ".text", &start, &bytes)), out[1] = start, out[2] = bytes, out[3] = g_log;
}
uint64_t recon(int which, uint64_t a, int64_t n) {
    using namespace d1::engine;
    auto* c = reinterpret_cast<Crc32Lanes*>(g_lanes);
    const auto* p = reinterpret_cast<const uint8_t*>(a);
    switch (which) {
    case 0: return memory_report_refresh(), 0;
    case 1: return uint32_t(crc32_lanes_update_checked(c, p, n));
    case 2: return uint32_t(hash_update_checked(reinterpret_cast<void*>(0x4000), p, n));
    case 3: return memory_report_refresh_enhanced(), 0;
    case 4: return uint32_t(crc32_lanes_update_checked_enhanced(c, p, n));
    case 5: return uint32_t(hash_update_checked_enhanced(reinterpret_cast<void*>(0x4000), p, n));
    }
    return 0;
}
}
