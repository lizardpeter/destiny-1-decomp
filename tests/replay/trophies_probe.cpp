// The probe for verify_trophies.py: engine/platform/trophies.cpp and the enhanced overrides (P0097). Every call out is
// answered by a stand-in that logs it; the globals and the job are compared after each run.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/trophies.h"
#include "native_trophies.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[256];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
alignas(16) TrophyGlobals g_globals;
alignas(16) uint8_t g_job[0x40];
long at(const void* p) { return long(static_cast<const uint8_t*>(p) - reinterpret_cast<uint8_t*>(&g_globals)); }
long in(const void* p) { return long(static_cast<const uint8_t*>(p) - g_job); }
int32_t result() { return below(2) ? 0 : int32_t(next()) | 1; }

ABI void* s_arena(uint32_t a, uint32_t b, uint64_t size, uint32_t c, const char* name, void* arena) {
    put("arena %x %x %llx %x '%s' %d", a, b, (unsigned long long)size, c, name, arena == &image_global<uint8_t>(kTrophyArena));
    return &g_globals;
}
ABI void s_task(TrophyTask* t, uint32_t p, const char* name) { put("task %lx %x '%s'", at(t), p, name), t->functions = nullptr; }
ABI void s_task_end(TrophyTask* t) { put("task end %lx", at(t)); }
ABI void s_arena_end(uint32_t a) { put("arena end %x", a); }
ABI int32_t s_user(int32_t* u) { return put("user %d", *u), below(3) ? (*u = 77, 0) : -1; }
ABI int32_t s_create(int32_t* c, int32_t user, uint32_t label, uint64_t options) {
    return put("create %lx %d %x %llx", at(c), user, label, (unsigned long long)options), *c = 5, 0;
}
ABI int32_t s_handle(int32_t* h) { return put("handle %lx", at(h)), *h = 6, 0; }
ABI int32_t s_handle_end(int32_t h) { return put("handle end %x", h), 0; }
ABI int32_t s_context_end(int32_t c) { return put("context end %x", c), 0; }
ABI int32_t s_register(int32_t c, int32_t h, uint64_t options) { return put("register %x %x %llx", c, h, (unsigned long long)options), result(); }
ABI int32_t s_info(int32_t c, int32_t h, uint64_t* info, uint64_t* counts) {
    put("info %x %x %llx: %llx %llx %llx %llx", c, h, (unsigned long long)info, (unsigned long long)counts[0], (unsigned long long)counts[1],
        (unsigned long long)counts[2], (unsigned long long)counts[3]);
    return result();
}
ABI int32_t s_state(int32_t c, int32_t h, uint32_t* bits, uint32_t* count) {
    put("state %x %x %lx: %x %x %x %x, %x", c, h, in(bits), bits[0], bits[1], bits[2], bits[3], *count);
    for (int i = 0; i < 4; ++i) bits[i] = uint32_t(next());
    return *count = 9, result();
}
ABI int32_t s_unlock(int32_t c, int32_t h, int32_t id, int32_t* platinum) {
    return put("unlock %x %x %d %lx %x", c, h, id, in(platinum), *platinum), *platinum = int32_t(below(2)) - 1, result();
}

using Init = ABI void (*)(void*);
using Plain = ABI void (*)();
using Job = ABI uint8_t (*)(void*, int32_t*);
void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    for (uint8_t& b : g_job) b = uint8_t(next());
    for (size_t i = 0; i < sizeof g_globals; ++i) reinterpret_cast<uint8_t*>(&g_globals)[i] = uint8_t(next());
    image_global<TrophyGlobals*>(kTrophyGlobals) = which == 0 ? nullptr : &g_globals;
    image_global<uint32_t>(kTrophyArena) = uint32_t(next());
    int32_t error = 0x1234;
    int32_t* const e = below(3) ? &error : nullptr;
    if (which == 0) reinterpret_cast<Init>(f)(&error);
    else if (which == 1) reinterpret_cast<Plain>(f)();
    else put("= %d %x", reinterpret_cast<Job>(f)(g_job, e) & 0xff, error);
    uint64_t h = 1;
    if (which == 0) g_globals.interface = g_globals.interface == &error ? nullptr : &h;
    for (size_t i = 0; i < sizeof g_globals; ++i) h = (h ^ reinterpret_cast<uint8_t*>(&g_globals)[i]) * 0x100000001B3ull;
    for (uint8_t b : g_job) h = (h ^ b) * 0x100000001B3ull;
    put("after %llx, globals %d", (unsigned long long)h, image_global<TrophyGlobals*>(kTrophyGlobals) == &g_globals);
    put("given %d", e != nullptr);
}
}  // namespace

namespace d1 {
void native_trophies_earned(uint32_t (&earned)[4]) {
    put("PC earned %lx", in(earned));
    for (uint32_t i = 0; i < 4; ++i) earned[i] = 0x10 + i;
}
bool native_trophy_unlock(int32_t trophy, int32_t& platinum) {
    int32_t asked;
    std::memcpy(&asked, g_job + 0x20, 4);
    put("PC unlock %d %lx", trophy == asked, in(&platinum));
    return below(2);
}
namespace engine::platform {
ABI void trophies_init_enhanced(void*);
ABI void trophies_shutdown_enhanced();
ABI uint8_t trophies_register_enhanced(TrophyRegister*, int32_t*);
ABI uint8_t trophies_report_enhanced(TrophyReport*, int32_t*);
ABI uint8_t trophies_earned_enhanced(TrophyEnumerate*, int32_t*);
ABI uint8_t trophy_unlock_enhanced(TrophyUnlock*, int32_t*);
}  // namespace engine::platform
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {(void*)s_arena, (void*)s_task, (void*)s_task_end, (void*)s_arena_end, (void*)s_user, (void*)s_create, (void*)s_handle,
                              (void*)s_handle_end, (void*)s_context_end, (void*)s_register, (void*)s_info, (void*)s_state, (void*)s_unlock};
    return reinterpret_cast<uint64_t>(f[i]);
}
int probe_faithful(const uint64_t* original, int which, uint64_t seed) {
    static void* const ours[] = {(void*)trophies_init, (void*)trophies_shutdown, (void*)trophies_register, (void*)trophies_report,
                                 (void*)trophies_earned, (void*)trophy_unlock};
    run(which, seed, reinterpret_cast<void*>(original[which])), g_first = g_log;
    run(which, seed, ours[which]);
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed) {
    static void* const ours[] = {(void*)trophies_init_enhanced, (void*)trophies_shutdown_enhanced, (void*)trophies_register_enhanced,
                                 (void*)trophies_report_enhanced, (void*)trophies_earned_enhanced, (void*)trophy_unlock_enhanced};
    return run(which, seed, ours[which]), g_log.c_str();
}
uint32_t probe_word(int i) { return reinterpret_cast<uint32_t*>(g_job)[i]; }
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
