// The probe for verify_frame_memory.py: engine/gfx/frame_memory.cpp and the enhanced overrides (P0119). Every callee is a
// stand-in that logs what it is given (texts by what they say); the globals are compared after each run.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/gfx/frame_memory.h"
#include "os.h"

using namespace d1;
using namespace d1::engine::gfx;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[512];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
using ull = unsigned long long;
ull image(const void* p) { return reinterpret_cast<uint64_t>(p) - kImageBase; }
uint64_t address() { return 0x400000000ull + (next() & 0xffffff) * (next() % 3 ? 0x80 : 0x10000); }
ABI uint64_t s_alloc(uint64_t n, uint32_t id) {
    const uint64_t a = address();
    return put("alloc %llx %x = %llx", ull(n), id, ull(a)), a;
}
ABI void* s_memset(void* p, int32_t v, uint64_t n) { return put("clear %llx %x %llx", ull(p), v, ull(n)), p; }
void protect(uint64_t p, uint64_t n, bool writes) { put("protect %llx %llx writes %d", ull(p), ull(n), writes); }
// (only the two protections the engine asks for have a meaning here)
ABI int32_t s_mprotect(uint64_t p, uint64_t n, int32_t to) { return to == 1 || to == 0x33 ? protect(p, n, to == 0x33) : put("protection %x", to), 0; }
ABI void s_big() { put("big ring"); }
ABI void s_ring(void* r, uint32_t frames, uint64_t bytes, uint32_t n, uint32_t id, const char* name) {
    put("ring %llx %x %llx %x %x '%s' (%llx %llx)", image(r), frames, ull(bytes), n, id, name, ull(image_global<uint64_t>(kPacketRingBytes)),
        ull(image_global<uint64_t>(kVisibilityRingBytes)));
}
ABI int32_t s_job(void* body, const char* name, uint32_t flags) {
    const auto id = int32_t(next());
    return put("job %llx '%s' %x = %x", image(body), name, flags & 0xffff, id), id;
}
const struct { uint32_t va; void* fn; } kPatches[] = {{0xb48f0, (void*)s_alloc}, {0x12aa980, (void*)s_memset}, {0x12abb20, (void*)s_mprotect},
                                                    {0x835cc0, (void*)s_big}, {0x75940, (void*)s_ring}, {0xf97b0, (void*)s_job}};
void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + uint64_t(which);
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    auto* const globals = &image_global<uint8_t>(kGuardBefore);
    constexpr size_t kSize = kFrameJobs + 0x20 - kGuardBefore;
    for (size_t i = 0; i < kSize; ++i) globals[i] = uint8_t(next());
    for (const uint64_t slot : {kGuardBefore, kGuardAfter}) image_global<uint64_t>(slot) = next() % 4 ? address() : 0;
    const int32_t kind[2] = {int32_t(next() % 4), int32_t(next())};
    if (which == 0) put("= %x", reinterpret_cast<ABI uint8_t (*)(uint32_t, uint32_t, const int32_t*)>(f)(uint32_t(next()), uint32_t(next()), kind));
    else reinterpret_cast<ABI void (*)()>(f)();
    uint64_t h = 0;
    for (size_t i = 0; i < kSize; ++i) h = (h ^ globals[i]) * 0x100000001B3ull;
    put("globals %llx", ull(h));
}
}  // namespace

namespace d1 {
namespace os {
bool protect(void* p, uint64_t n, int access) { return ::protect(reinterpret_cast<uint64_t>(p), n, access & kWrite), (access & kRead) != 0; }
}  // namespace os
namespace engine::gfx {
ABI uint8_t frame_memory_init_enhanced(uint32_t, uint32_t, const int32_t*);
ABI void frame_guards_lift_enhanced();
}  // namespace engine::gfx
}  // namespace d1

extern "C" {
uint32_t probe_patch(int i, uint64_t* fn) {
    if (i >= int(sizeof kPatches / sizeof *kPatches)) return 0;
    return *fn = reinterpret_cast<uint64_t>(kPatches[i].fn), kPatches[i].va;
}
int probe_case(uint64_t original, int which, int side, uint64_t seed) {
    static void* const ours[] = {(void*)frame_memory_init, (void*)frame_guards_lift, (void*)frame_memory_init_enhanced, (void*)frame_guards_lift_enhanced};
    run(which, seed, reinterpret_cast<void*>(original)), g_first = g_log;
    run(which, seed, ours[which + 2 * side]);
    return g_first != g_log;
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
