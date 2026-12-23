// The probe for verify_program_start.py: engine/platform/program_start.cpp and the enhanced overrides (P0108). Every
// call out is answered by a stand-in that logs it ("sce ..." is the console's).
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/program_start.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[256];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
const void *g_scratch, *g_options;
uint32_t g_started;
int32_t g_mode;
const char* const g_arguments[] = {"eboot.bin", nullptr};

ABI void s_scratch(uint8_t* p) {
    put("scratch, arguments %x %d", image_global<uint32_t>(kArgumentCount), image_global<const void*>(kArguments) == g_arguments);
    std::memset(p, 0x5a, 0x100190);  // (all of it is the caller's to give)
    g_scratch = p;
}
ABI void s_nothing() { put("nothing"); }
ABI int32_t s_load(uint32_t id) { return put("sce load %x", id), int32_t(next()); }
ABI void s_options(uint32_t a, uint8_t* p) {
    put("options %x, arguments %x %d", a, image_global<uint32_t>(kArgumentCount), image_global<const void*>(kArguments) == g_arguments);
    for (int i = 0; i < 0x18; ++i) p[i] = uint8_t(0x70 + i);
    g_options = p;
}
ABI void s_configure(const uint8_t* p) {
    bool as_set = p == g_options;
    for (int i = 0; i < 0x18; ++i) as_set &= p[i] == 0x70 + i;
    put("configure %d", as_set);
}
ABI uint32_t s_start() { return put("start"), g_started; }
ABI uint64_t s_thread() { return put("thread"), 0x1234567890; }
ABI void s_priority(uint64_t t, uint32_t p) { put("priority %llx %u", (unsigned long long)t, p); }
ABI void s_affinity(uint64_t t, uint32_t p) { put("affinity %llx %u", (unsigned long long)t, p); }
ABI void s_before() { put("before the loop"); }
ABI void s_loop() { put("the loop"); }
ABI void s_end() { put("end"); }
ABI void s_scratch_end(const uint8_t* p) {
    bool as_set = p == g_scratch;
    for (int i = 0; i < 0x100190; i += 0x10) as_set &= p[i] == 0x5a;
    put("scratch end %d", as_set && p[0x10018f] == 0x5a);
}
ABI void s_dump() { put("dump, crashing %d", image_global<int32_t>(kCrashing)); }
ABI int32_t s_install(int32_t signal, const uint8_t* handler) { return put("sce install %d %llx", signal, (unsigned long long)(handler - &image_global<uint8_t>(0))), -1; }
ABI int32_t s_remove(int32_t signal) { return put("sce remove %d, crashing %d", signal, image_global<int32_t>(kCrashing)), 0; }
ABI int32_t s_mode() { return put("mode"), g_mode; }
ABI int32_t s_dump_mode(int32_t m) { return put("sce dump mode %d", m), 0; }

void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    image_global<int32_t>(kCrashing) = int32_t(next() % 3);
    image_global<uint32_t>(kArgumentCount) = 0;
    image_global<const void*>(kArguments) = nullptr;
    g_started = 0xabc00 | uint32_t(next() % 3);
    g_mode = int32_t(next() % 4) - 1;
    const auto count = int32_t(next());
    int32_t result = 0;
    if (which == 0) result = reinterpret_cast<ABI int32_t (*)(int32_t, const char* const*, int32_t)>(f)(count, g_arguments, 0);
    else reinterpret_cast<ABI void (*)()>(f)();
    put("= %d, crashing %d, arguments %x", result, image_global<int32_t>(kCrashing), image_global<uint32_t>(kArgumentCount));
}
}  // namespace

namespace d1::engine::platform {
ABI int32_t program_run_enhanced(int32_t, const char* const*);
ABI void crash_handlers_install_enhanced();
ABI void crash_handlers_remove_enhanced();
ABI void core_dump_configure_enhanced();
}  // namespace d1::engine::platform

extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {(void*)s_scratch, (void*)s_nothing, (void*)s_load, (void*)s_options, (void*)s_configure, (void*)s_start,
                              (void*)s_thread, (void*)s_priority, (void*)s_affinity, (void*)s_before, (void*)s_loop, (void*)s_end,
                              (void*)s_scratch_end, (void*)s_dump, (void*)s_install, (void*)s_remove, (void*)s_mode, (void*)s_dump_mode};
    return reinterpret_cast<uint64_t>(f[i]);
}
int probe_faithful(const uint64_t* original, int which, uint64_t seed) {
    static void* const ours[] = {(void*)program_run, (void*)crash_handlers_install, (void*)crash_handlers_remove, (void*)core_dump_configure};
    run(which, seed, reinterpret_cast<void*>(original[which])), g_first = g_log;
    run(which, seed, ours[which]);
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed) {
    static void* const ours[] = {(void*)program_run_enhanced, (void*)crash_handlers_install_enhanced, (void*)crash_handlers_remove_enhanced,
                                 (void*)core_dump_configure_enhanced};
    return run(which, seed, ours[which]), g_log.c_str();
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
