// The probe for verify_demonware_thread.py: external_libraries/demonware/platform_thread.cpp and the enhanced overrides
// (P0117). The console's calls and DemonWare's log are stand-ins which log what they are given; for the overrides the PC's
// (host_sync.h, os.h) are. Each stand-in also logs what the call means, in words both share, to compare the two.
#include <csetjmp>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "external_libraries/demonware/platform_thread.h"
#include "host_sync.h"
#include "os.h"

using namespace d1;
using namespace d1::demonware;
#define ABI D1_GAME_ABI
using u64 = uint64_t;

namespace {
u64 g_seed;
u64 next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
u64 below(u64 n) { return next() % n; }
std::string g_log, g_means, g_kept[2];
void put(std::string& to, const char* f, va_list a) {
    char b[1024];
    std::vsnprintf(b, sizeof b, f, a);
    to += b, to += '\n';
}
void L(const char* f, ...) { va_list a; va_start(a, f), put(g_log, f, a), va_end(a); }
void M(const char* f, ...) { va_list a; va_start(a, f), put(g_means, f, a), va_end(a); }
const char* text(const char* t) { return t ? t : "(none)"; }

bool g_fail;              // whether calls may fail
int32_t g_error;          // (a made-up result, so that it is seen in the log)
u64 g_handle;
int32_t result() { return !g_fail || below(3) ? 0 : g_error = int32_t(0x80020000 | (1 + below(90))); }
u64 handle() { return 0x5000 + (g_handle += 0x10); }
int64_t g_seconds, g_us;
u64 g_ticks, g_frequency;
std::jmp_buf g_exit;

struct Objects {
    Thread thread;
    u64 slot;
    uint8_t args[16];
} g_o;
u64 at(const void* p) {  // an object's place, 0 for none, 1 for something else (the caller's own)
    const u64 d = u64(p) - u64(&g_o);
    return !p ? 0 : d < sizeof g_o ? 0x100 + d : 1;
}

ABI int32_t s_create(u64* to, void* attributes, u64 start, void* arg, const char* name) {
    L("create %llx %llx %llx %llx %s", at(to), at(attributes), start, at(arg), text(name));
    const int32_t r = result();
    if (!r) *to = handle();
    M("thread %llx %llx", start, at(arg));
    return r;
}
ABI int32_t s_join(u64 t, void** r) { return L("join %llx %llx", t, at(r)), M("join %llx", t), result(); }
ABI void s_exit(const int32_t* r) { L("exit %x running %d", *r, g_o.thread.running), M("ends, running %d", g_o.thread.running), std::longjmp(g_exit, 1); }
ABI int32_t s_attributes(u64* a) { return L("attributes %llx", at(a)), *a = 0xA77, result(); }
ABI int32_t s_kind(u64* a, int32_t k) { return L("kind %llx %d", *a, k), result(); }
ABI int32_t s_mutex(u64* m, u64* a, const char* name) {
    L("mutex %llx %llx %s", at(m), *a, text(name));
    const int32_t r = result();
    if (!r) *m = handle();
    M("mutex, recursive");
    return r;
}
ABI int32_t s_lock(u64* m) { return L("lock %llx", at(m)), M("lock %llx", *m), result(); }
ABI int32_t s_unlock(u64* m) { return L("unlock %llx", at(m)), M("unlock %llx", *m), result(); }
ABI int32_t s_mutex_end(u64* m) {
    L("mutex end %llx", at(m)), M("mutex end %llx", *m);
    const int32_t r = result();
    if (!r) *m = 0;
    return r;
}
ABI int32_t s_semaphore(u64* s, const char* name, uint32_t a, int32_t initial, int32_t most, void* o) {
    L("semaphore %llx '%s' %x %d %d %llx", at(s), name, a, initial, most, at(o)), M("semaphore %d %d", initial, most);
    const int32_t r = result();
    if (!r) *s = handle();
    return r;
}
ABI int32_t s_semaphore_end(u64 s) { return L("semaphore end %llx", s), M("semaphore end %llx", s), result(); }
ABI int32_t s_signal(u64 s, int32_t n) { return L("signal %llx %d", s, n), M("signal %llx %d", s, n), result(); }
ABI int32_t s_wait(u64 s, int32_t n, uint32_t* t) { return L("wait %llx %d %llx", s, n, at(t)), M("wait %llx %d", s, n), result(); }
ABI int32_t s_time(int64_t* t) { return L("time"), t[0] = g_seconds, t[1] = g_us, 0; }
ABI int32_t s_sleep(uint32_t us) { return L("sleep %u", us), M("sleep %llu", u64(us)), result(); }
ABI void s_log(int32_t kind, const char* a, const char* channel, const char* file, const char* function, uint32_t line, const char* t, uint32_t v) {
    L("log %d '%s' '%s' '%s' '%s' %u '%s' %x", kind, a, channel, file, function, line, t, v);
}
ABI void s_print(void* to, const char* t, int32_t v) { L("print %llx '%s' %x", u64(to), t, v); }

ABI int32_t run_stand_in(Runnable* r, void* args) {
    M("run %llx %llx, running %d", u64(r), at(args), g_o.thread.running);
    L("run %llx %llx, running %d", u64(r), at(args), g_o.thread.running);
    return int32_t(next());
}
const Runnable::Table g_table{{}, run_stand_in};
Runnable g_runnable{&g_table};
bool g_pc_fails;
int g_bad;  // what an override must give the PC and did not
}  // namespace

namespace d1 {
HostThread* host_thread_create(ThreadEntry start, void* arg, u64 stack, bool detached, int priority, u64 affinity, const char* name, HostThread** to, int* error) {
    M("thread %llx %llx", u64(start), at(arg));
    g_bad += !name || !*name || stack < 0x8000 || detached || priority != 700 || affinity != 0x7f || !error;
    return *to = g_pc_fails ? nullptr : reinterpret_cast<HostThread*>(handle());
}
int host_thread_join(HostThread* t, void** r) { return M("join %llx", u64(t)), g_bad += r != nullptr, 0; }
HostMutex* host_mutex_create(HostMutexKind kind, const char*) { return M(kind == kMutexRecursive ? "mutex, recursive" : "mutex"), reinterpret_cast<HostMutex*>(handle()); }
HostMutex* host_mutex_at(HostMutex** slot) { return *slot; }
void host_mutex_destroy(HostMutex** slot) { M("mutex end %llx", u64(*slot)), *slot = nullptr; }
int host_mutex_lock(HostMutex* m) { return M("lock %llx", u64(m)), g_pc_fails; }
int host_mutex_unlock(HostMutex* m) { return M("unlock %llx", u64(m)), g_pc_fails; }
HostSemaphore* host_semaphore_create(int initial, int most, const char*) { return M("semaphore %d %d", initial, most), reinterpret_cast<HostSemaphore*>(handle()); }
int host_semaphore_destroy(HostSemaphore* s) { return M("semaphore end %llx", u64(s)), 0; }
int host_semaphore_signal(HostSemaphore* s, int n) { return M("signal %llx %d", u64(s), n), 0; }
int host_semaphore_wait(HostSemaphore* s, int n, uint32_t* t) { return M("wait %llx %d", u64(s), n), g_bad += t != nullptr, g_pc_fails; }
namespace os {
u64 clock_ticks() { return g_ticks; }
u64 clock_frequency() { return g_frequency; }
int64_t realtime_us() { return g_seconds * 1000000 + g_us; }
void sleep_us(u64 us) { M("sleep %llu", us); }
}  // namespace os
}  // namespace d1

namespace {
template <class F>
F* as(const void* f) { return reinterpret_cast<F*>(u64(f)); }
struct Outcome {
    u64 value;
    Objects objects;
};
Outcome run(int which, u64 seed, const void* f, bool may_fail) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear(), g_means.clear();
    g_fail = may_fail, g_handle = 0, g_error = 0;
    for (size_t i = 0; i < sizeof g_o; ++i) reinterpret_cast<uint8_t*>(&g_o)[i] = uint8_t(next());
    g_o.thread.run = {below(3) ? g_o.args : nullptr, &g_runnable, &g_o.thread};
    g_o.thread.running = 1;
    g_o.slot = 0x9000 + (next() & 0xff0);
    g_seconds = below(4) ? int64_t(1700000000 + below(1u << 30)) : int64_t(below(5000));
    g_us = int64_t(below(1000000));
    const int32_t a = int32_t(below(1000)) - 10, b = int32_t(below(1000));
    const uint32_t ms = below(4) ? uint32_t(below(5000)) : uint32_t(next());
    Outcome o{};
    switch (which) {
    case 0: o.value = as<ABI bool(ThreadStart, void*, u64*, int32_t, uint32_t, uint32_t, uint32_t)>(f)(
        reinterpret_cast<ThreadStart>(kImageBase + 0x01228e30), &g_o.thread.run, &g_o.slot, a, uint32_t(b), 0, 0); break;
    case 1: as<ABI void(const u64*)>(f)(&g_o.slot); break;
    case 2:
        if (!setjmp(g_exit)) {
            as<ABI void*(ThreadRun*)>(f)(&g_o.thread.run);
            M("ends, running %d", g_o.thread.running);
        }
        break;
    case 3: o.value = as<ABI u64()>(f)(); break;
    case 4: case 5: case 6: o.value = as<ABI bool(u64*)>(f)(&g_o.slot); break;
    case 7: o.value = as<ABI u64(int32_t, int32_t)>(f)(a, b); break;
    case 8: case 9: as<ABI void(const u64*)>(f)(&g_o.slot); break;
    case 10: o.value = as<ABI bool(const u64*)>(f)(&g_o.slot); break;
    case 11: o.value = as<ABI u64()>(f)(); break;
    case 12: o.value = as<ABI uint32_t()>(f)(); break;
    case 13: as<ABI void(uint32_t)>(f)(ms & (may_fail ? ~0u : 0xfffffu)); break;
    }
    o.objects = g_o;
    return o;
}
const void* const kStandIns[] = {
    (void*)s_create, (void*)s_join, (void*)s_exit, (void*)s_attributes, (void*)s_kind, (void*)s_mutex, (void*)s_lock, (void*)s_unlock, (void*)s_mutex_end,
    (void*)s_semaphore, (void*)s_semaphore_end, (void*)s_signal, (void*)s_wait, (void*)s_time, (void*)s_sleep, (void*)s_log, (void*)s_print};
const u64 kFunctions[] = {0x0123f440, 0x0123f480, 0x01228e30, 0x0123ea60, 0x0123eb90, 0x0123ebf0, 0x0123ec50, 0x012aa440,
                          0x012aa4c0, 0x012aa4d0, 0x012aa4e0, 0x0123f750, 0x0123f7f0, 0x0123f7e0};
const void* find(int which, bool enhanced) {
    for (auto* f = reconstructed_functions(); f; f = f->next)
        if (f->va == kFunctions[which] && f->enhanced == enhanced) return f->fn;
    return nullptr;
}
bool same(const Outcome& a, const Outcome& b) { return a.value == b.value && !std::memcmp(&a.objects, &b.objects, sizeof a.objects); }
}  // namespace

extern "C" {
u64 probe_fn(int i) { return u64(kStandIns[i]); }
const char* probe_log(int i) { return g_kept[i].c_str(); }
// 0: the reconstruction does what the original does
int probe_faithful(int which, u64 seed, u64 original) {
    const Outcome theirs = run(which, seed, reinterpret_cast<void*>(original), true);
    g_kept[0] = g_log;
    const Outcome ours = run(which, seed, find(which, false), true);
    g_kept[1] = g_log;
    return !same(theirs, ours) || g_kept[0] != g_kept[1];
}
// 0: the override means what the original does where every call succeeds
int probe_enhanced(int which, u64 seed, u64 original) {
    const Outcome theirs = run(which, seed, reinterpret_cast<void*>(original), false);
    g_kept[0] = g_means, g_bad = 0, g_pc_fails = false;
    const Outcome ours = run(which, seed, find(which, true), false);
    g_kept[1] = g_means;
    if (!g_log.empty() && (g_log.rfind("run ", 0) || g_log.find('\n') != g_log.size() - 1)) return 3;  // (a console call)
    return !same(theirs, ours) || g_kept[0] != g_kept[1] ? 1 : g_bad ? 2 : 0;
}
// 0: the override does the right thing where the PC refuses
int probe_refused(int which, u64 seed) {
    g_pc_fails = true;
    const Outcome o = run(which, seed, find(which, true), false);
    g_pc_fails = false;
    if (which == 0) return o.value || o.objects.slot;
    return o.value != 0;
}
int probe_join_nothing() {
    g_o.slot = 0, g_means.clear();
    as<ABI void(const u64*)>(find(1, true))(&g_o.slot);
    return !g_means.empty();
}
// The override's time with the counter `ticks` further than when it was first asked and the clock on the wall set to
// `seconds`. The first call of all starts it.
u64 probe_time(int which, u64 ticks, u64 frequency, int64_t seconds, int64_t us) {
    g_ticks = ticks, g_frequency = frequency, g_seconds = seconds, g_us = us;
    return which == 11 ? as<ABI u64()>(find(which, true))() : as<ABI uint32_t()>(find(which, true))();
}
}
