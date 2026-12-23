// The probe for verify_havok_thread.py: external_libraries/havok/platform_thread.cpp and the enhanced overrides (P0118).
// The console's calls, printf and perror and an inner allocator are stand-ins which log what they are given; for the
// overrides the PC's calls (host_sync.h) are. A stop for the debugger (int3) is logged too.
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "external_libraries/havok/platform_thread.h"
#include "host_sync.h"

using namespace d1;
using namespace d1::havok;
#define ABI D1_GAME_ABI
using u64 = uint64_t;

namespace {
u64 g_seed;
u64 next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
u64 below(u64 n) { return next() % n; }
std::string g_log, g_kept[2];
void L(const char* f, ...) {
    char b[1024];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
struct Objects {
    ThreadSafeAllocator allocator;
    Semaphore semaphore;
    CriticalSection section;
    Object inner, extended;
} g_o;
unsigned long long at(const void* p) { return u64(p) - u64(&g_o) < sizeof g_o ? 0x100 + (u64(p) - u64(&g_o)) : p != nullptr; }
int g_fails, g_busy;  // one call in so many fails (0: none); how often a try finds the lock taken
const char* g_kinds = "v";  // of the function that runs, as in kArguments
int32_t result() { return g_fails && !below(u64(g_fails)) ? int32_t(1 + below(90)) : 0; }

ABI int32_t s_kind_make(u64* a) { return L("attributes %llx", at(a)), *a = 0xA77, result(); }
ABI int32_t s_kind(const u64* a, int32_t k) { return L("kind %llx %d", (unsigned long long)*a, k), result(); }
ABI int32_t s_make(u64* m, const u64* a) { return L("mutex %llx %llx", at(m), (unsigned long long)(a ? *a : 0)), *m = 0x5000, result(); }
ABI int32_t s_end(u64* m) { return L("mutex end %llx", at(m)), *m = 0, result(); }
ABI int32_t s_try(u64* m) { return L("try %llx", at(m)), g_busy-- > 0 ? 16 : 0; }
ABI int32_t s_lock(u64* m) { return L("lock %llx", at(m)), result(); }
ABI int32_t s_unlock(u64* m) { return L("unlock %llx", at(m)), result(); }
ABI int32_t s_condition_kind(u64* a) { return L("condition attributes %llx", at(a)), *a = 0xB77, result(); }
ABI int32_t s_condition(u64* c, const u64* a) { return L("condition %llx %llx", at(c), (unsigned long long)*a), *c = 0x6000, result(); }
ABI int32_t s_condition_end(u64* c) { return L("condition end %llx", at(c)), *c = 0, result(); }
ABI int32_t s_wait(u64* c, u64* m) {
    L("wait %llx %llx", at(c), at(m));
    if (const int32_t r = result()) return r;
    if (below(2)) ++g_o.semaphore.count;  // (what the thread that wakes it does; or it wakes for nothing)
    return 0;
}
ABI int32_t s_signal(u64* c) { return L("signal %llx", at(c)), result(); }
ABI int32_t s_printf(const char* f, const char* file, uint32_t line, const char* function) { return L("print '%s' '%s' %u '%s'", f, file, line, function), 0; }
ABI void s_perror(const char* t) { L("perror '%s'", t); }
void on_break(int) { L("break"); }

template <u64 kSlot>
ABI u64 s_asked(Object* o, u64 a, u64 b, u64 c) {
    const u64 given[3] = {a, b, c};
    L("asked %s %llx", o == &g_o.inner ? "inner" : o == &g_o.extended ? "extended" : "?", (unsigned long long)kSlot * 8);
    for (size_t i = 0; i + 1 < std::strlen(g_kinds); ++i) L("asked: %llx", (unsigned long long)(g_kinds[i] == 'q' ? given[i] : uint32_t(given[i])));
    return next();
}
ABI Object* s_extended(Object* o) { return L("extended of %llx", at(o)), &g_o.extended; }
template <size_t... I>
void fill(u64* t, std::index_sequence<I...>) { ((t[I] = u64(&s_asked<I>)), ...); }
u64 g_inner_table[13], g_extended_table[13];

HostSemaphore* g_host = reinterpret_cast<HostSemaphore*>(0x7000);
HostMutex* const kMutex = reinterpret_cast<HostMutex*>(0x5000);
}  // namespace

namespace d1 {
HostMutex* host_mutex_create(HostMutexKind k, const char* name) { return L("PC mutex %d %d", k == kMutexRecursive, name && *name), kMutex; }
HostMutex* host_mutex_at(HostMutex** slot) { return *slot; }
void host_mutex_destroy(HostMutex** slot) { L("PC mutex end %llx", (unsigned long long)*slot), *slot = nullptr; }
int host_mutex_lock(HostMutex* m) { return L("PC lock %llx", (unsigned long long)m), 0; }
int host_mutex_trylock(HostMutex* m) { return L("PC try %llx", (unsigned long long)m), g_busy-- > 0 ? 16 : 0; }
int host_mutex_unlock(HostMutex* m) { return L("PC unlock %llx", (unsigned long long)m), 0; }
HostSemaphore* host_semaphore_create(int initial, int most, const char* name) { return L("PC semaphore %d %d %d", initial, most, name && *name), g_host; }
int host_semaphore_destroy(HostSemaphore* s) { return L("PC semaphore end %d", s == g_host), 0; }
int host_semaphore_wait(HostSemaphore* s, int n, uint32_t* t) { return L("PC wait %d %d %d", s == g_host, n, t != nullptr), 0; }
void host_semaphore_fill(HostSemaphore* s, int n) { L("PC fill %d %d", s == g_host, n); }
}  // namespace d1

namespace {
const u64 kFunctions[] = {0x010137b0, 0x00c40900, 0x00c40a20, 0x00c40ab0, 0x00c40bb0, 0x010136d0, 0x01013740, 0x0021aa20, 0x0021aaa0,
                          0x0021aaf0, 0x0021abc0, 0x0021aca0, 0x0021ad70, 0x0021ae50, 0x0021af40, 0x0021b020, 0x0021b100, 0x0021b1c0,
                          0x0021b2a0, 0x0021b390, 0x0021b470, 0x0021b550, 0x0021b630, 0x0021b710, 0x0021b7f0, 0x0021b930, 0x0021ba20};
// the arguments each of the allocator's functions has after itself (d: 32 bits, q: 64) and its result (v: none, b: a byte)
const char* const kArguments[] = {"dq", "qdv", "qq", "qdv", "qdqq", "qddv", "qddv", "qv", "qdd", "v", "v", "dv", "qd", "q", "db", "qqd", "ddv", "qdd"};
struct Outcome {
    u64 value;
    Objects objects;
};
Outcome run(int which, u64 seed, u64 f, int fails, bool host) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear(), g_fails = fails;
    g_inner_table[12] = u64(&s_extended);
    for (size_t i = 0; i < sizeof g_o; ++i) reinterpret_cast<uint8_t*>(&g_o)[i] = uint8_t(next());
    g_o.inner.table = g_inner_table, g_o.extended.table = g_extended_table;
    g_o.allocator.inner = &g_o.inner, g_o.allocator.lock.mutex = 0x5000;
    g_o.allocator.lock.spins = uint32_t(below(5));
    g_busy = int(below(6));
    const int32_t most = below(8) ? int32_t(below(1000)) + 1 : int32_t(below(3)) - 1, some = int32_t(below(5)) - 1;
    g_o.semaphore.most = most, g_o.semaphore.count = below(4) ? int32_t(below(4)) : most - int32_t(below(3));
    if (host) g_o.semaphore.mutex = u64(g_host);
    if (which == 1) g_o.semaphore.count = g_o.semaphore.most = -77;  // (both for it to write)
    u64 value = 0;
    if (which == 0) reinterpret_cast<ABI void (*)(CriticalSection*, uint32_t)>(f)(&g_o.section, uint32_t(most));
    else if (which == 1) reinterpret_cast<ABI void (*)(Semaphore*, int32_t, int32_t)>(f)(&g_o.semaphore, below(6) ? int32_t(below(uint32_t(most > 0 ? most : 1))) : most + some, most);
    else if (which < 4) reinterpret_cast<ABI void (*)(Semaphore*)>(f)(&g_o.semaphore);
    else if (which == 4) reinterpret_cast<ABI void (*)(Semaphore*, int32_t)>(f)(&g_o.semaphore, some);
    else if (which == 6) reinterpret_cast<ABI void (*)(const u64**)>(f)(&g_o.allocator.extended);
    else {
        u64 a[3] = {};
        const char* const kinds = g_kinds = which < 9 ? "v" : kArguments[which - 9];
        const size_t n = std::strlen(kinds) - 1;
        for (size_t i = 0; i < n; ++i) a[i] = kinds[i] == 'q' ? next() << 3 : uint32_t(next());
        value = reinterpret_cast<ABI u64 (*)(ThreadSafeAllocator*, u64, u64, u64)>(f)(&g_o.allocator, a[0], a[1], a[2]);
        const char gives = kinds[n];
        value = gives == 'v' ? 0 : gives == 'b' ? uint8_t(value) : gives == 'd' ? uint32_t(value) : value;
    }
    return {value, g_o};
}
u64 find(int which, bool enhanced) {
    for (auto* f = reconstructed_functions(); f; f = f->next)
        if (f->va == kFunctions[which] && f->enhanced == enhanced) return u64(f->fn);
    return 0;
}
// The log in words the console's calls and the PC's share: what is asked of the inner allocator as it is, of a lock only what
// is done with it. A call of the console's in an override's log is kept as it is, so that it is seen.
std::string shared(bool of_console) {
    std::string out;
    for (size_t i = 0, e; i < g_log.size(); i = e + 1) {
        e = g_log.find('\n', i);
        std::string line = g_log.substr(i, e - i);
        const bool pc = line.rfind("PC ", 0) == 0;
        if (pc) line = line.substr(3);
        if (line.rfind("asked", 0) && line.rfind("extended", 0)) {
            line = line.rfind("mutex end", 0) ? line.substr(0, line.find(' ')) : "mutex end";
            if (!pc && !of_console) line = "the console's " + line;
        }
        out += line + '\n';
    }
    return out;
}
const void* const kStandIns[] = {(void*)s_kind_make, (void*)s_kind, (void*)s_make, (void*)s_end, (void*)s_try, (void*)s_lock, (void*)s_unlock,
                                 (void*)s_condition_kind, (void*)s_condition, (void*)s_condition_end, (void*)s_wait, (void*)s_signal, (void*)s_printf, (void*)s_perror};
}  // namespace

extern "C" {
u64 probe_fn(int i) { return u64(kStandIns[i]); }
void probe_start() {
    fill(g_inner_table, std::make_index_sequence<13>()), fill(g_extended_table, std::make_index_sequence<13>());
    struct sigaction s = {};
    s.sa_handler = on_break;
    sigaction(SIGTRAP, &s, nullptr);
}
const char* probe_log(int i) { return g_kept[i].c_str(); }
int probe_faithful(int which, u64 seed, u64 original) {
    const int fails = seed % 3 ? 3 : 0;
    const Outcome theirs = run(which, seed, original, fails, false);
    g_kept[0] = g_log;
    const Outcome ours = run(which, seed, find(which, false), fails, false);
    g_kept[1] = g_log;
    return theirs.value != ours.value || std::memcmp(&theirs.objects, &ours.objects, sizeof ours.objects) || g_kept[0] != g_kept[1];
}
// The allocator's functions (5 on) mean the same: the lock tried as often, held around the same questions, the same answer.
int probe_allocator(int which, u64 seed, u64 original) {
    const Outcome theirs = run(which, seed, original, 0, false);
    g_kept[0] = shared(true);
    const Outcome ours = run(which, seed, find(which, true), 0, false);
    g_kept[1] = shared(false);
    return theirs.value != ours.value || std::memcmp(&theirs.objects, &ours.objects, sizeof ours.objects) || g_kept[0] != g_kept[1];
}
// What an override of the others does, and its object before and after: count, most, the PC's handle, the condition.
const char* probe_enhanced(int which, u64 seed) {
    static std::string out;
    const Outcome o = run(which, seed, find(which, true), 0, true);
    char b[256];
    std::snprintf(b, sizeof b, "%d %d %llx %llx %llx %u|", o.objects.semaphore.count, o.objects.semaphore.most, (unsigned long long)o.objects.semaphore.mutex,
                  (unsigned long long)o.objects.semaphore.condition, (unsigned long long)o.objects.section.mutex, o.objects.section.spins);
    return (out = b + g_log).c_str();
}
}
