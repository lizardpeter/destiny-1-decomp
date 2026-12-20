// The probe for verify_platform_thread.py: engine/platform/thread.cpp's reconstructions of the engine's
// semaphores, events and threads (000f51c0..000f7e70) and their enhanced overrides, against the original.
// Stand-ins for the console kernel's calls (the executable's import stubs are patched to them), for the
// engine's operator new / delete stubs and for the PC's (host_sync.h, host_heap.h, os.h) calls the overrides
// make. Each stand-in writes two logs: every argument (the faithful side against the original, call for
// call) and what the call means (counts, timeouts, wait modes, stack, priority, name and the objects
// touched): the enhanced side against the original, its PC calls in place of the console's.
#include <csetjmp>
#include <cstdint>
#include <cstring>
#include <string>

#include "engine/platform/thread.h"
#include "host_heap.h"
#include "host_sync.h"

using namespace d1::engine;

namespace d1::engine {
D1_GAME_ABI uint64_t semaphore_create_enhanced(int32_t, int32_t);
D1_GAME_ABI bool semaphore_destroy_enhanced(uint64_t);
D1_GAME_ABI bool semaphore_signal_enhanced(uint64_t);
D1_GAME_ABI bool semaphore_wait_enhanced(uint64_t);
D1_GAME_ABI bool semaphore_wait_ms_enhanced(uint64_t, int32_t);
D1_GAME_ABI PlatformEvent* event_create_enhanced(bool, bool);
D1_GAME_ABI void event_destroy_enhanced(PlatformEvent*);
D1_GAME_ABI void event_wait_enhanced(PlatformEvent*);
D1_GAME_ABI bool event_wait_ms_enhanced(PlatformEvent*, int32_t);
D1_GAME_ABI void event_set_enhanced(PlatformEvent*);
D1_GAME_ABI void event_reset_enhanced(PlatformEvent*);
D1_GAME_ABI bool thread_yield_enhanced();
D1_GAME_ABI void thread_sleep_ms_enhanced(int32_t);
D1_GAME_ABI void thread_set_priority_enhanced(const uint64_t*, uint32_t);
D1_GAME_ABI PlatformThread* thread_current_enhanced();
D1_GAME_ABI int64_t thread_current_id_enhanced();
D1_GAME_ABI void thread_entry_enhanced(PlatformThread*);
D1_GAME_ABI PlatformThread* thread_create_enhanced(ThreadMain, void*, int32_t, uint64_t, const char*, int32_t, uint64_t*);
D1_GAME_ABI int32_t thread_resume_enhanced(PlatformThread*);
D1_GAME_ABI void thread_destroy_enhanced(PlatformThread*);
D1_GAME_ABI void thread_join_enhanced(PlatformThread*);
D1_GAME_ABI bool thread_join_checked_enhanced(PlatformThread*);
D1_GAME_ABI void thread_set_name_enhanced(const char*);
D1_GAME_ABI void thread_set_core_enhanced(const uint64_t*, int32_t);
}  // namespace d1::engine

namespace {
uint64_t g_seed, g_log, g_sem;
bool g_succeed, g_refused;
uint64_t g_next_handle;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
void L(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
void S(uint64_t v) { g_sem = (g_sem ^ v) * 0x100000001B3ull; }
int32_t result() { return g_succeed || next() % 4 ? 0 : int32_t(0x80020000 | (next() % 90)); }
uint64_t new_handle() { return 0x5000 + (g_next_handle += 0x10); }
const uint64_t kSelf = 0x7777;
int32_t g_self_record[4] = {0x1234567, 0, 0, 0};
alignas(16) uint8_t g_tls[256];
alignas(16) uint8_t g_heap[0x1000];
size_t g_heap_used;
std::jmp_buf g_exit;
uint64_t name_id(const char* n) {
    uint64_t h = 1469598103934665603ull;
    for (; n && *n; ++n) h = (h ^ uint8_t(*n)) * 1099511628211ull;
    return h;
}
// the thread's attributes as the console calls set them, for what thread creation means
uint64_t g_attr_stack;
int32_t g_attr_prio;
void* alloc(size_t n) {
    void* p = g_heap + g_heap_used;
    g_heap_used += (n + 15) & ~size_t(15);
    std::memset(p, 0xA5, n);
    return p;
}
}  // namespace

// The original reads its thread pointer at fs:[0]: here the probe thread's own. The slot's offset is chosen so
// that thread pointer plus offset is in g_tls, for the original and the reconstruction alike.
static uint8_t* fs0() {
    uint8_t* p;
    asm("mov %%fs:0, %0" : "=r"(p));
    return p;
}
void* d1::guest_thread_pointer() { return fs0(); }

// the console kernel and the engine's operator new / delete (the executable's stubs are patched to these)
D1_GAME_ABI int32_t k_sem_create(uint64_t* out, const char* name, uint32_t attr, int32_t init, int32_t max, void* opt) {
    L(1), L(name_id(name)), L(attr), L(uint64_t(init)), L(uint64_t(max)), L(uint64_t(opt));
    const int32_t r = result();
    if (!r) *out = new_handle(), S(1), S(uint64_t(init)), S(uint64_t(max)), S(name_id(name)), S(*out);
    else g_refused = true;
    return r;
}
D1_GAME_ABI int32_t k_sem_delete(uint64_t s) { L(2), L(s), S(2), S(s); return result(); }
D1_GAME_ABI int32_t k_sem_signal(uint64_t s, int32_t n) { L(3), L(s), L(uint64_t(n)), S(3), S(s), S(uint64_t(n)); return result(); }
D1_GAME_ABI int32_t k_sem_wait(uint64_t s, int32_t n, uint32_t* t) {
    L(4), L(s), L(uint64_t(n)), L(t ? *t : ~0ull), S(4), S(s), S(uint64_t(n)), S(t ? *t : ~0ull);
    return result();
}
D1_GAME_ABI int32_t k_flag_create(uint64_t* out, const char* name, uint32_t attr, uint64_t init, void* opt) {
    L(5), L(name_id(name)), L(attr), L(init), L(uint64_t(opt));
    const int32_t r = result();
    if (!r) *out = new_handle(), S(5), S(init), S(name_id(name)), S(*out);
    return r;
}
D1_GAME_ABI int32_t k_flag_delete(uint64_t e) { L(6), L(e), S(6), S(e); return result(); }
D1_GAME_ABI int32_t k_flag_wait(uint64_t e, uint64_t pattern, uint32_t mode, uint64_t* res, uint32_t* t) {
    L(7), L(e), L(pattern), L(mode), L(res != nullptr), L(t ? *t : ~0ull);
    S(7), S(e), S(pattern), S(mode), S(res != nullptr), S(t ? *t : ~0ull);
    if (res) *res = next();
    return result();
}
D1_GAME_ABI int32_t k_flag_set(uint64_t e, uint64_t bits) { L(8), L(e), L(bits), S(8), S(e), S(bits); return result(); }
D1_GAME_ABI int32_t k_flag_clear(uint64_t e, uint64_t bits) { L(9), L(e), L(bits), S(9), S(e), S(bits); return result(); }
D1_GAME_ABI int32_t k_yield() { L(10), S(10); return 0; }
D1_GAME_ABI int32_t k_usleep(uint32_t us) { L(11), L(us), S(11), S(us); return 0; }
D1_GAME_ABI int32_t k_setprio(uint64_t t, int32_t p) { L(12), L(t), L(uint64_t(p)), S(12), S(t), S(uint64_t(p)); return result(); }
D1_GAME_ABI uint64_t k_self() { L(13); return uint64_t(g_self_record); }
D1_GAME_ABI void k_exit(void* v) { L(14), L(v != nullptr), S(14); std::longjmp(g_exit, 1); }
D1_GAME_ABI int32_t k_attr_init(uint64_t* a) { L(15); *a = 0xA77; g_attr_stack = 0, g_attr_prio = 0; return 0; }
D1_GAME_ABI int32_t k_attr_stack(uint64_t* a, uint64_t s) { L(16), L(*a), L(s); g_attr_stack = s; return 0; }
D1_GAME_ABI int32_t k_attr_inherit(uint64_t* a, int32_t i) { L(17), L(*a), L(uint64_t(i)); return 0; }
D1_GAME_ABI int32_t k_attr_sched(uint64_t* a, const int32_t* p) { L(18), L(*a), L(uint64_t(*p)); g_attr_prio = *p; return 0; }
D1_GAME_ABI int32_t k_create(uint64_t* t, uint64_t* a, uint64_t entry, void* arg, const char* name) {
    L(19), L(*a), L(entry), L(uint64_t(arg)), L(name_id(name));
    const int32_t r = result();
    if (!r) *t = new_handle(), S(19), S(g_attr_stack), S(uint64_t(g_attr_prio)), S(uint64_t(arg)), S(name_id(name)), S(*t);
    return r;
}
D1_GAME_ABI int32_t k_attr_destroy(uint64_t* a) { L(20), L(*a); return 0; }
D1_GAME_ABI int32_t k_join(uint64_t t, void** r) { L(21), L(t), L(r != nullptr), S(21), S(t); return result(); }
D1_GAME_ABI int32_t k_rename(uint64_t t, const char* n) {
    L(22), L(t), L(name_id(n)), S(22), S(t == uint64_t(g_self_record) ? kSelf : t), S(name_id(n));
    return 0;
}
D1_GAME_ABI int32_t k_affinity(uint64_t t, uint64_t m) { L(23), L(t), L(m), S(23), S(t), S(m); return 0; }
D1_GAME_ABI void* k_new(size_t n) { L(24), L(n), S(24), S(n); return alloc(n); }
D1_GAME_ABI void k_delete(void* p) { L(25), L(uint64_t(p)), S(25), S(uint64_t(p)); }

// the PC's calls the enhanced overrides make
namespace d1 {
void* native_heap_alloc(size_t n) { S(24), S(n); return alloc(n); }
void native_heap_free(void* p) { S(25), S(uint64_t(p)); }
HostSemaphore* host_semaphore_create(int initial, int max, const char* name) {
    const uint64_t h = new_handle();
    S(1), S(uint64_t(initial)), S(uint64_t(max)), S(name_id(name)), S(h);
    return reinterpret_cast<HostSemaphore*>(h);
}
int host_semaphore_destroy(HostSemaphore* s) { S(2), S(uint64_t(s)); return 0; }
int host_semaphore_signal(HostSemaphore* s, int n) { S(3), S(uint64_t(s)), S(uint64_t(n)); return 0; }
int host_semaphore_wait(HostSemaphore* s, int n, uint32_t* t) { S(4), S(uint64_t(s)), S(uint64_t(n)), S(t ? *t : ~0ull); return 0; }
HostEventFlag* host_event_create(uint64_t bits, const char* name) {
    const uint64_t h = new_handle();
    S(5), S(bits), S(name_id(name)), S(h);
    return reinterpret_cast<HostEventFlag*>(h);
}
int host_event_destroy(HostEventFlag* e) { S(6), S(uint64_t(e)); return 0; }
void host_event_set(HostEventFlag* e, uint64_t bits) { S(8), S(uint64_t(e)), S(bits); }
void host_event_clear(HostEventFlag* e, uint64_t keep) { S(9), S(uint64_t(e)), S(keep); }
int host_event_wait(HostEventFlag* e, uint64_t want, uint32_t mode, uint64_t* res, uint32_t* t) {
    S(7), S(uint64_t(e)), S(want), S(mode), S(res != nullptr), S(t ? *t : ~0ull);
    if (res) *res = next();
    return 0;
}
HostThread* host_thread_create(ThreadEntry, void* arg, uint64_t stack, bool, int priority, uint64_t, const char* name,
                               HostThread** publish, int*) {
    const uint64_t h = new_handle();
    S(19), S(stack), S(uint64_t(priority)), S(uint64_t(arg)), S(name_id(name)), S(h);
    if (publish) *publish = reinterpret_cast<HostThread*>(h);
    return reinterpret_cast<HostThread*>(h);
}
HostThread* host_thread_self() { return reinterpret_cast<HostThread*>(kSelf); }
int host_thread_join(HostThread* t, void**) { S(21), S(uint64_t(t)); return 0; }
void host_thread_exit(void*) { S(14); std::longjmp(g_exit, 1); }
void host_thread_rename(HostThread* t, const char* n) { S(22), S(uint64_t(t)), S(name_id(n)); }
void host_thread_set_priority(HostThread* t, int p) { S(12), S(uint64_t(t)), S(uint64_t(p)); }
void host_thread_set_affinity(HostThread* t, uint64_t m) { S(23), S(uint64_t(t)), S(m); }
uint32_t host_thread_id() { return uint32_t(g_self_record[0]); }
void host_thread_yield() { S(10); }
namespace os {
void sleep_us(uint64_t us) { S(11), S(us); }
}  // namespace os
}  // namespace d1

namespace {
D1_GAME_ABI int32_t entry_fn(void* arg) { L(26), L(uint64_t(arg)), S(26), S(uint64_t(arg)); return int32_t(next()); }

// What a case leaves: the logs, the result, the bytes of the objects it touched and of the thread-local slot
// and the outside record.
struct Outcome {
    uint64_t log, sem, ret;
    uint8_t obj[0x28];
    uint8_t tls[16];
    uint8_t outside[0x28];
    bool operator==(const Outcome& o) const {
        return log == o.log && sem == o.sem && ret == o.ret && !std::memcmp(obj, o.obj, sizeof obj) &&
               !std::memcmp(tls, o.tls, sizeof tls) && !std::memcmp(outside, o.outside, sizeof outside);
    }
};
uint64_t g_orig[25];
std::string g_report;

// side 0: the original, 1: the faithful reconstruction, 2: the enhanced override
Outcome run(int which, int side, uint64_t seed, bool succeed) {
    g_seed = seed, g_log = 0, g_sem = 0, g_succeed = succeed, g_refused = false, g_next_handle = 0, g_heap_used = 0;
    std::memset(g_heap, 0, sizeof g_heap);
    d1::image_global<int64_t>(kCurrentThreadTls) = int64_t(uint64_t(g_tls + 64) - uint64_t(fs0()));
    auto& slot = *reinterpret_cast<uint64_t*>(g_tls + 64);
    auto& outside = d1::image_global<PlatformThread>(kOutsideThread);
    std::memset(&outside, 0x3C, sizeof outside);
    slot = next() % 3 ? 0 : uint64_t(g_heap + 0x800);
    // the objects the case works on
    alignas(16) uint8_t objbuf[0x28];
    for (auto& b : objbuf) b = uint8_t(next());
    auto* e = reinterpret_cast<PlatformEvent*>(objbuf);
    auto* t = reinterpret_cast<PlatformThread*>(objbuf);
    e->handle = 0x9000 + (next() & 0xFF0);
    e->manual = next() % 2;
    t->start = 0xA000 + (next() & 0xFF0);
    t->joined = next() % 2;
    t->entry = &entry_fn;
    static const int32_t kEdges[] = {-1, 0, 1, -2, 7, 8};
    const int32_t a = next() % 3 == 0 ? kEdges[next() % 6] : int32_t(int64_t(next() % 4000) - 500);
    const int32_t b = int32_t(next() % 6);
    const uint64_t h = 0x9000 + (next() & 0xFF0);
    const char* names[] = {nullptr, "worker", "audio"};
    const char* name = names[next() % 3];
    uint64_t handle_out = 0x1111;
    Outcome o{};
    uint64_t r = 0;
    using FnQ = D1_GAME_ABI uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    auto orig = [&](uint64_t x0 = 0, uint64_t x1 = 0, uint64_t x2 = 0, uint64_t x3 = 0, uint64_t x4 = 0, uint64_t x5 = 0, uint64_t x6 = 0) {
        return reinterpret_cast<FnQ>(g_orig[which])(x0, x1, x2, x3, x4, x5, x6);
    };
    // (the original's bool returns are in AL: compared through the low byte)
    switch (which) {
    case 0: r = side == 0 ? orig(uint64_t(a), uint64_t(b)) : side == 1 ? semaphore_create(a, b) : semaphore_create_enhanced(a, b); break;
    case 1: r = uint8_t(side == 0 ? orig(h) : side == 1 ? semaphore_destroy(h) : semaphore_destroy_enhanced(h)); break;
    case 2: r = uint8_t(side == 0 ? orig(h) : side == 1 ? semaphore_signal(h) : semaphore_signal_enhanced(h)); break;
    case 3: r = uint8_t(side == 0 ? orig(h) : side == 1 ? semaphore_wait(h) : semaphore_wait_enhanced(h)); break;
    case 4: r = uint8_t(side == 0 ? orig(h, uint64_t(a)) : side == 1 ? semaphore_wait_ms(h, a) : semaphore_wait_ms_enhanced(h, a)); break;
    case 5: {
        auto* ne = reinterpret_cast<PlatformEvent*>(side == 0 ? orig(b & 1, (b >> 1) & 1) : side == 1 ? uint64_t(event_create(b & 1, (b >> 1) & 1)) : uint64_t(event_create_enhanced(b & 1, (b >> 1) & 1)));
        std::memcpy(o.obj, ne, sizeof *ne);
        r = uint64_t(ne) - uint64_t(g_heap);
        break;
    }
    case 6: side == 0 ? orig(uint64_t(e)) : side == 1 ? (event_destroy(e), 0) : (event_destroy_enhanced(e), 0); break;
    case 7: side == 0 ? orig(uint64_t(e)) : side == 1 ? (event_wait(e), 0) : (event_wait_enhanced(e), 0); break;
    case 8: r = uint8_t(side == 0 ? orig(uint64_t(e), uint64_t(a)) : side == 1 ? event_wait_ms(e, a) : event_wait_ms_enhanced(e, a)); break;
    case 9: side == 0 ? orig(uint64_t(e)) : side == 1 ? (event_set(e), 0) : (event_set_enhanced(e), 0); break;
    case 10: side == 0 ? orig(uint64_t(e)) : side == 1 ? (event_reset(e), 0) : (event_reset_enhanced(e), 0); break;
    case 11: r = uint8_t(side == 0 ? orig() : side == 1 ? thread_yield() : thread_yield_enhanced()); break;
    case 12: side == 0 ? orig(uint64_t(a)) : side == 1 ? (thread_sleep_ms(a), 0) : (thread_sleep_ms_enhanced(a), 0); break;
    case 13: side == 0 ? orig(uint64_t(&h), uint64_t(b)) : side == 1 ? (thread_set_priority(&h, b), 0) : (thread_set_priority_enhanced(&h, b), 0); break;
    case 14: r = side == 0 ? orig() : uint64_t(side == 1 ? thread_current() : thread_current_enhanced()); break;
    case 15: r = side == 0 ? orig() : uint64_t(side == 1 ? thread_current_id() : thread_current_id_enhanced()); break;
    case 16:
        if (!setjmp(g_exit)) side == 0 ? orig(uint64_t(t)) : side == 1 ? (thread_entry(t), 0) : (thread_entry_enhanced(t), 0);
        break;
    case 17: {
        uint64_t* out = b % 2 ? &handle_out : nullptr;
        auto* nt = reinterpret_cast<PlatformThread*>(side == 0 ? orig(uint64_t(&entry_fn), 0x4242, uint64_t(b % 3 == 0), 0, uint64_t(name), uint64_t(int64_t(a)), uint64_t(out))
                                                   : side == 1 ? uint64_t(thread_create(&entry_fn, (void*)0x4242, b % 3 == 0, 0, name, a, out))
                                                               : uint64_t(thread_create_enhanced(&entry_fn, (void*)0x4242, b % 3 == 0, 0, name, a, out)));
        std::memcpy(o.obj, nt, 0x28);
        std::memset(o.obj + 0x10, 0, 8);  // (the entry is the probe's either way)
        r = (uint64_t(nt) - uint64_t(g_heap)) ^ (handle_out << 20);
        break;
    }
    case 18: r = side == 0 ? uint32_t(orig(uint64_t(t))) : uint32_t(side == 1 ? thread_resume(t) : thread_resume_enhanced(t)); break;
    case 19: side == 0 ? orig(uint64_t(t)) : side == 1 ? (thread_destroy(t), 0) : (thread_destroy_enhanced(t), 0); break;
    case 20: side == 0 ? orig(uint64_t(t)) : side == 1 ? (thread_join(t), 0) : (thread_join_enhanced(t), 0); break;
    case 21: r = uint8_t(side == 0 ? orig(uint64_t(t)) : side == 1 ? thread_join_checked(t) : thread_join_checked_enhanced(t)); break;
    case 22: side == 0 ? orig(uint64_t(name)) : side == 1 ? (thread_set_name(name), 0) : (thread_set_name_enhanced(name), 0); break;
    case 23: side == 0 ? orig(uint64_t(&h), uint64_t(int64_t(a % 12))) : side == 1 ? (thread_set_core(&h, a % 12), 0) : (thread_set_core_enhanced(&h, a % 12), 0); break;
    }
    // (a semaphore the kernel refused: semaphore_create returns its uninitialised local, B0223)
    if (which == 0 && g_refused) r = 0;
    o.log = g_log, o.sem = g_sem, o.ret = r;
    if (which != 5 && which != 17) std::memcpy(o.obj, objbuf, sizeof objbuf);
    std::memcpy(o.tls, &slot, 8);
    std::memcpy(o.outside, &outside, sizeof outside);
    // (the outside record and the slot hold the PC's own handle for "this thread" on the enhanced side)
    if (which == 14) {
        auto canon = [](uint8_t* p) {
            uint64_t v;
            std::memcpy(&v, p, 8);
            if (v == uint64_t(g_self_record) || v == kSelf) v = 1;
            std::memcpy(p, &v, 8);
        };
        canon(o.outside);
    }
    return o;
}
}  // namespace

extern "C" {
const char* probe_report() { return g_report.c_str(); }
uint64_t probe_fn(int i) {
    const void* f[] = {(void*)&k_sem_create, (void*)&k_sem_delete, (void*)&k_sem_signal, (void*)&k_sem_wait,
                       (void*)&k_flag_create, (void*)&k_flag_delete, (void*)&k_flag_wait, (void*)&k_flag_set,
                       (void*)&k_flag_clear, (void*)&k_yield, (void*)&k_usleep, (void*)&k_setprio, (void*)&k_self,
                       (void*)&k_exit, (void*)&k_attr_init, (void*)&k_attr_stack, (void*)&k_attr_inherit,
                       (void*)&k_attr_sched, (void*)&k_create, (void*)&k_attr_destroy, (void*)&k_join,
                       (void*)&k_rename, (void*)&k_affinity, (void*)&k_new, (void*)&k_delete};
    return uint64_t(f[i]);
}
void probe_set_original(int which, uint64_t addr) { g_orig[which] = addr; }
// 0 when every case agrees, else the failing case + 1 (report set). Faithful against the original call for
// call with the kernel answering at random; enhanced against the original in what the calls mean, with
// every kernel call succeeding.
uint64_t probe_run(int which, uint64_t seed, uint64_t count, uint64_t* checked) {
    for (uint64_t c = 0; c < count; ++c) {
        const uint64_t s = seed * 0x9E3779B97F4A7C15ull + c;
        for (int succeed = 0; succeed < 2; ++succeed) {
            const Outcome o = run(which, 0, s, succeed), f = run(which, 1, s, succeed);
            if (!(o == f)) {
                g_report = "faithful, function " + std::to_string(which) + " succeed " + std::to_string(succeed) +
                           (o.log != f.log ? " (calls)" : "") + (o.ret != f.ret ? " (result)" : "") +
                           (std::memcmp(o.obj, f.obj, sizeof o.obj) ? " (object)" : "") +
                           (std::memcmp(o.tls, f.tls, sizeof o.tls) ? " (slot)" : "") +
                           (std::memcmp(o.outside, f.outside, sizeof o.outside) ? " (outside record)" : "");
                return c + 1;
            }
            ++checked[0];
            if (!succeed) continue;
            Outcome e = run(which, 2, s, true);
            e.log = o.log;  // (the console's calls are not made)
            Outcome oo = o;
            if (which == 18) oo.ret = oo.ret != 0, e.ret = e.ret != 0;  // (0 for a start; not the kernel's code otherwise)
            if (!(oo == e)) {
                g_report = "enhanced, function " + std::to_string(which) + (oo.sem != e.sem ? " (what the calls mean)" : "") +
                           (oo.ret != e.ret ? " (result)" : "") + (std::memcmp(oo.obj, e.obj, sizeof oo.obj) ? " (object)" : "") +
                           (std::memcmp(oo.tls, e.tls, sizeof oo.tls) ? " (slot)" : "") +
                           (std::memcmp(oo.outside, e.outside, sizeof oo.outside) ? " (outside record)" : "");
                return c + 1;
            }
            ++checked[1];
        }
    }
    return 0;
}
}
