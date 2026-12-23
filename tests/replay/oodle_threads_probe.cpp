// The probe for verify_oodle_threads.py: Oodle's threads, locks, events and clocks (01275730..012760b0)
// reconstructed and replaced, against the original.
// Stand-ins for the console's calls (the executable's import stubs are patched to them) and for the PC's calls the
// overrides make (host_sync.h, os.h). Each writes two logs: every argument (the reconstruction against the original, call
// for call) and what the call means (the override against the original). Which calls fail is the case's choice, the same on
// both sides. A new thread runs at once, inside the call that makes it. The library's stop (int 0x41) is logged and stepped
// over, so what follows it is compared too.
#include <signal.h>
#include <ucontext.h>

#include <cstdint>
#include <cstring>
#include <string>

#include "external_libraries/oodle/platform_threads.h"
#include "host_sync.h"

namespace o = d1::oodle;
using d1::image_global;

namespace d1::oodle {
D1_GAME_ABI uint32_t broadcast_lock_init_enhanced(BroadcastLock*);
D1_GAME_ABI int32_t broadcast_lock_take_enhanced(BroadcastLock*);
D1_GAME_ABI int32_t broadcast_lock_leave_enhanced(BroadcastLock*);
D1_GAME_ABI void ticks_init_enhanced();
D1_GAME_ABI uint64_t process_time_enhanced();
D1_GAME_ABI void thread_self_init_enhanced();
D1_GAME_ABI Thread* thread_self_enhanced();
D1_GAME_ABI uint32_t thread_create_enhanced(Thread*, ThreadMain, uint32_t, void*, uint32_t, const char*);
D1_GAME_ABI uint32_t thread_entry_enhanced(Thread*);
D1_GAME_ABI int32_t thread_start_enhanced(Thread*);
D1_GAME_ABI void thread_set_priority_enhanced(Thread*, uint32_t);
D1_GAME_ABI uint64_t thread_id_enhanced();
D1_GAME_ABI int32_t yield_enhanced();
D1_GAME_ABI uint32_t mutex_init_enhanced(Mutex*);
D1_GAME_ABI void mutex_lock_enhanced(Mutex*);
D1_GAME_ABI void mutex_unlock_enhanced(Mutex*);
D1_GAME_ABI uint32_t event_init_enhanced(Event*);
D1_GAME_ABI uint32_t event_wait_enhanced(Event*, int32_t);
D1_GAME_ABI int32_t event_clear_enhanced(Event*);
D1_GAME_ABI void event_set_enhanced(Event*);
}  // namespace d1::oodle

namespace {
uint64_t g_seed, g_log, g_sem, g_next_handle, g_ticks, g_frequency, g_process_time;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
void L(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
void S(uint64_t v) { g_sem = (g_sem ^ v) * 0x100000001B3ull; }
void B(uint64_t v) { L(v), S(v); }
enum Call : int {
    kOther, kMutexInit, kConditionInit, kLock, kUnlock, kKeyMake, kSemaphoreMake, kThreadMake, kGetSchedule,
    kSetSchedule, kFlagMake, kFlagWait, kFlagPoll, kFlagSet, kSemaphoreWait, kSemaphoreSignal, kSemaphoreDelete, kCalls
};
// what the PC's calls can fail at too; a poll there fails only for a flag that is not set
constexpr uint32_t kPcFails = 1u << kLock | 1u << kUnlock | 1u << kThreadMake | 1u << kFlagWait | 1u << kFlagPoll | 1u << kSemaphoreWait;
uint32_t g_fail;     // bit: that call fails in this case
int32_t g_error[2];  // the codes failing calls give: its first, and any later
int32_t result(Call c) { return g_fail >> c & 1 ? g_error[c == kGetSchedule] : 0; }
uint64_t new_handle() { return 0x5000 + (g_next_handle += 0x10); }
uint64_t text(const char* s, size_t most = ~size_t(0)) {
    uint64_t h = s ? 1469598103934665603ull : 1;
    for (; s && *s && most; ++s, --most) h = (h ^ uint8_t(*s)) * 1099511628211ull;
    return h;
}
constexpr uint64_t kSelf = 0x7777, kKey = 0x33;
int32_t g_self_priority, g_thread_priority;
void* g_specific;   // the console's thread-specific value
int g_side;         // 0: the original, 1: the reconstruction, 2: the override
bool g_handler_stops;
void* self_record() { return g_side == 2 ? o::thread_self_enhanced() : g_specific; }

void on_stop(int, siginfo_t*, void* c) {
    auto& rip = static_cast<ucontext_t*>(c)->uc_mcontext.gregs[REG_RIP];
    const auto* at = reinterpret_cast<const uint8_t*>(rip);
    if (at[0] != 0xcd || at[1] != 0x41) {
        signal(SIGSEGV, SIG_DFL);
        return;
    }
    rip += 2, B(0x41);
}
D1_GAME_ABI int32_t handler(int32_t* ignore, const char* file, int32_t line, const char* function, const char* message) {
    B(ignore != nullptr), B(text(file)), B(uint32_t(line)), B(text(function)), B(text(message));
    return g_handler_stops ? int32_t(0x100) : 0;
}

// what both sides' calls mean
void semaphore_made(int32_t initial, int32_t max, uint64_t h) { S(1), S(uint32_t(initial)), S(uint32_t(max)), S(h); }
void semaphore_called(int which, uint64_t h, int32_t n) { S(2), S(uint32_t(which)), S(h), S(uint32_t(n)); }
void mutex_made(int kind, const char* name, uint64_t h) { S(3), S(uint32_t(kind)), S(text(name)), S(h); }
void flag_called(int which, uint64_t h, uint64_t bits, uint32_t mode, const uint32_t* t) {
    S(4), S(uint32_t(which)), S(h), S(bits), S(mode), S(t ? *t : ~0ull);
}
}  // namespace

// ---- the console's
using Q = uint64_t;
D1_GAME_ABI int32_t k_sem_create(Q* out, const char* name, uint32_t attr, int32_t init, int32_t max, void* opt) {
    L(100), L(text(name)), L(attr), L(uint32_t(init)), L(uint32_t(max)), L(Q(opt));
    const int32_t r = result(kSemaphoreMake);
    if (!r) *out = new_handle(), semaphore_made(init, max, *out);
    return r;
}
D1_GAME_ABI int32_t k_sem_delete(Q s) { L(101), L(s), semaphore_called(0, s, 0); return result(kSemaphoreDelete); }
D1_GAME_ABI int32_t k_sem_signal(Q s, int32_t n) { L(102), L(s), L(uint32_t(n)), semaphore_called(1, s, n); return result(kSemaphoreSignal); }
D1_GAME_ABI int32_t k_sem_wait(Q s, int32_t n, uint32_t* t) {
    L(103), L(s), L(uint32_t(n)), L(Q(t)), semaphore_called(2, s, n);
    return result(kSemaphoreWait);
}
D1_GAME_ABI int32_t k_flag_create(Q* out, const char* name, uint32_t attr, Q init, void* opt) {
    L(104), L(Q(out)), L(text(name)), L(attr), L(init), L(Q(opt));
    const int32_t r = result(kFlagMake);
    if (!r) *out = new_handle(), S(5), S(init), S(text(name)), S(*out);
    return r;
}
D1_GAME_ABI int32_t k_flag_wait(Q e, Q pattern, uint32_t mode, Q* seen, uint32_t* t) {
    L(105), L(e), L(pattern), L(mode), L(Q(seen)), L(t ? *t : ~0ull), flag_called(0, e, pattern, mode, t);
    return result(kFlagWait);
}
D1_GAME_ABI int32_t k_flag_poll(Q e, Q pattern, uint32_t mode, Q* seen) {
    L(106), L(e), L(pattern), L(mode), L(Q(seen)), flag_called(1, e, pattern, mode, nullptr);
    return result(kFlagPoll);
}
D1_GAME_ABI int32_t k_flag_set(Q e, Q bits) { L(107), L(e), L(bits), flag_called(2, e, bits, 0, nullptr); return result(kFlagSet); }
D1_GAME_ABI int32_t k_flag_clear(Q e, Q bits) { L(108), L(e), L(bits), flag_called(3, e, bits, 0, nullptr); return 0; }
D1_GAME_ABI int32_t k_yield() { L(109), S(6); return 0; }
D1_GAME_ABI Q k_self() { L(110); return kSelf; }
D1_GAME_ABI int32_t k_attr_init(Q* a) { L(111), *a = 0xA77; return 0; }
Q g_stack;
D1_GAME_ABI int32_t k_attr_stack(Q* a, Q s) { L(112), L(*a), L(s), g_stack = s; return 0; }
D1_GAME_ABI int32_t k_attr_detach(Q* a, int32_t d) { L(113), L(*a), L(uint32_t(d)); return 0; }
D1_GAME_ABI int32_t k_attr_destroy(Q* a) { L(114), L(*a); return 0; }
D1_GAME_ABI int32_t k_create(Q* t, Q* a, Q entry, void* arg, const char* name) {
    L(115), L(Q(t)), L(*a), L(entry), L(Q(arg)), L(text(name)), S(7), S(g_stack), S(text(name, 31));
    if (const int32_t r = result(kThreadMake)) return r;
    *t = new_handle(), S(*t);
    B(uint32_t(Q(reinterpret_cast<D1_GAME_ABI void* (*)(void*)>(entry)(arg))));
    return 0;
}
D1_GAME_ABI int32_t k_get_schedule(Q t, int32_t* policy, int32_t* priority) {
    L(116), L(t), L(uint32_t(*policy)), L(uint32_t(*priority));
    if (const int32_t r = result(kGetSchedule)) return r;
    *policy = t == kSelf ? 3 : 1, *priority = t == kSelf ? g_self_priority : g_thread_priority;
    return 0;
}
D1_GAME_ABI int32_t k_set_schedule(Q t, int32_t policy, const int32_t* priority) {
    L(117), L(t), L(uint32_t(policy)), L(uint32_t(*priority)), S(8), S(t), S(uint32_t(*priority));
    return result(kSetSchedule);
}
D1_GAME_ABI int32_t k_set_schedule_posix(Q t, int32_t policy, const int32_t* priority) { L(118); return k_set_schedule(t, policy, priority); }
D1_GAME_ABI int32_t k_key_create(uint32_t* key, void* destroy) {
    L(119), L(Q(destroy));
    const int32_t r = result(kKeyMake);
    *key = kKey;  // (even when it fails: the library must not use it then)
    return r;
}
D1_GAME_ABI void* k_get_specific(uint32_t key) { L(120), L(key); return g_specific; }
D1_GAME_ABI int32_t k_set_specific(uint32_t key, void* v) { L(121), L(key), L(Q(v)), g_specific = v; return 0; }
D1_GAME_ABI Q k_process_time() { L(122); return g_process_time; }
D1_GAME_ABI Q k_frequency() { L(123); return g_frequency; }
D1_GAME_ABI int32_t k_posix_mutex_init(Q* m, void* attr) {
    L(124), L(Q(m)), L(Q(attr));
    const int32_t r = result(kMutexInit);
    if (!r) *m = new_handle(), mutex_made(d1::kMutexChecked, nullptr, *m);
    return r;
}
D1_GAME_ABI int32_t k_condition_init(Q* c, void* attr) { L(125), L(Q(c)), L(Q(attr)), *c = 0; return result(kConditionInit); }
D1_GAME_ABI int32_t k_posix_mutex_destroy(Q* m) { L(126), L(Q(m)); return 0; }
D1_GAME_ABI int32_t k_posix_lock(Q* m) { L(127), L(Q(m)), S(9), S(*m); return result(kLock); }
D1_GAME_ABI int32_t k_posix_unlock(Q* m) { L(128), L(Q(m)), S(10), S(*m); return result(kUnlock); }
D1_GAME_ABI int32_t k_broadcast(Q* c) { L(129), L(Q(c)); return 0; }
Q g_kind;
D1_GAME_ABI int32_t k_mutex_attr_init(Q* a) { L(130), *a = 0xB77, g_kind = 1; return 0; }
D1_GAME_ABI int32_t k_mutex_attr_type(Q* a, int32_t t) { L(131), L(*a), L(uint32_t(t)), g_kind = Q(t); return 0; }
D1_GAME_ABI int32_t k_mutex_init(Q* m, Q* a, const char* name) {
    L(132), L(Q(m)), L(*a), L(text(name));
    const int32_t r = result(kMutexInit);
    if (!r) *m = new_handle(), mutex_made(g_kind == 2 ? d1::kMutexRecursive : d1::kMutexChecked, name, *m);
    return r;
}
D1_GAME_ABI int32_t k_lock(Q* m) { L(133), L(Q(m)), S(9), S(*m); return result(kLock); }
D1_GAME_ABI int32_t k_unlock(Q* m) { L(134), L(Q(m)), S(10), S(*m); return result(kUnlock); }
D1_GAME_ABI Q k_strlen(const char* s) { L(135), L(Q(s)); return std::strlen(s); }
D1_GAME_ABI void* k_memcpy(void* d, const void* s, Q n) { L(136), L(Q(s)), L(n); return std::memcpy(d, s, n); }
D1_GAME_ABI int32_t k_fprintf(void* f, const char* format, int32_t code) { L(137), L(Q(f)), L(text(format)), L(uint32_t(code)); return 0; }

// ---- the PC's
namespace d1 {
HostSemaphore* host_semaphore_create(int initial, int max, const char*) {
    const Q h = new_handle();
    semaphore_made(initial, max, h);
    return reinterpret_cast<HostSemaphore*>(h);
}
int host_semaphore_destroy(HostSemaphore* s) { semaphore_called(0, Q(s), 0); return 0; }
int host_semaphore_signal(HostSemaphore* s, int n) { semaphore_called(1, Q(s), n); return 0; }
int host_semaphore_wait(HostSemaphore* s, int n, uint32_t* t) { semaphore_called(2, Q(s), n); if (t) S(*t); return result(kSemaphoreWait); }
HostEventFlag* host_event_create(uint64_t bits, const char* name) {
    const Q h = new_handle();
    S(5), S(bits), S(text(name)), S(h);
    return reinterpret_cast<HostEventFlag*>(h);
}
void host_event_set(HostEventFlag* e, uint64_t bits) { flag_called(2, Q(e), bits, 0, nullptr); }
void host_event_clear(HostEventFlag* e, uint64_t keep) { flag_called(3, Q(e), keep, 0, nullptr); }
int host_event_wait(HostEventFlag* e, uint64_t want, uint32_t mode, uint64_t*, uint32_t* t) { flag_called(0, Q(e), want, mode, t); return result(kFlagWait); }
int host_event_poll(HostEventFlag* e, uint64_t want, uint32_t mode, uint64_t*) { flag_called(1, Q(e), want, mode, nullptr); return result(kFlagPoll); }
HostMutex* host_mutex_create(HostMutexKind kind, const char* name) {
    const Q h = new_handle();
    mutex_made(kind, name, h);
    return reinterpret_cast<HostMutex*>(h);
}
int host_mutex_lock(HostMutex* m) { S(9), S(Q(m)); return result(kLock); }
int host_mutex_unlock(HostMutex* m) { S(10), S(Q(m)); return result(kUnlock); }
HostThread* host_thread_create(ThreadEntry entry, void* arg, uint64_t stack, bool detached, int priority, uint64_t affinity,
                               const char* name, HostThread** publish, int* error) {
    S(7), S(stack), S(text(name, 31));
    if ((*error = result(kThreadMake))) return nullptr;
    const Q h = new_handle();
    S(h);
    *publish = reinterpret_cast<HostThread*>(h);
    S(uint32_t(Q(entry(arg))));
    S(8), S(h), S(uint32_t(priority));
    if (detached || affinity != 0x7f) S(~0ull);
    return *publish;
}
HostThread* host_thread_self() { return reinterpret_cast<HostThread*>(kSelf); }
int host_thread_priority(HostThread* t) { return Q(t) == kSelf ? g_self_priority : g_thread_priority; }
void host_thread_set_priority(HostThread* t, int priority) { S(8), S(Q(t)), S(uint32_t(priority)); }
void host_thread_yield() { S(6); }
namespace os {
uint64_t clock_ticks() { return g_ticks; }
uint64_t clock_frequency() { return g_frequency; }
}  // namespace os
}  // namespace d1

namespace {
D1_GAME_ABI uint32_t entry_fn(void* arg) {
    B(200), B(Q(arg)), S(Q(self_record()));
    return uint32_t(Q(arg) * 77);
}
constexpr size_t kObject = 0x140;
alignas(16) uint8_t g_object[kObject];
struct Outcome {
    Q log, sem, ret, count;
    uint32_t key;
    double tick;
    void* specific;
    uint8_t object[kObject];
};
Q g_orig[32];
std::string g_report;
constexpr Q kTickStart = 1000;

Outcome run(int which, int side, Q seed, bool pc) {
    g_seed = seed, g_side = side, g_log = g_sem = 0, g_next_handle = 0, g_stack = 0, g_kind = 0;
    // the same words for every side, whatever it does with them
    for (auto& b : g_object) b = uint8_t(next());
    g_fail = below(3) ? uint32_t(next()) & uint32_t(next()) : 0;
    if (pc) g_fail &= kPcFails;
    for (auto& e : g_error) e = below(3) ? int32_t(0x80020000 | (1 + below(90))) : int32_t(1 + below(90));
    // (a poll of a flag that is not set)
    if (which == 18 && (pc || below(2))) g_error[0] = int32_t(0x80020010);
    g_self_priority = int32_t(below(768)), g_thread_priority = int32_t(below(768));
    g_frequency = below(2) ? 1000000000 + below(5000000000) : (next() << 11 ^ next()) | 1;
    if (which == 5) g_frequency = 1000000000 + below(5000000000);
    const Q ran = next() >> below(40);
    g_process_time = Q((unsigned __int128)ran * 1000000 / g_frequency);
    g_ticks = kTickStart + ran;
    g_handler_stops = below(2);
    image_global<void*>(o::kAssertHandler) = below(3) ? reinterpret_cast<void*>(&handler) : nullptr;
    image_global<int64_t>(o::kThreadCount) = int64_t(next());
    image_global<uint32_t>(o::kSelfKey) = uint32_t(below(100));
    image_global<double>(o::kSecondsPerTick) = -1;
    g_specific = reinterpret_cast<void*>(next());
    if (pc) g_specific = nullptr;  // (the calling thread is not the library's)
    uint8_t* object = g_object + 8 * below(2);
    auto* lock = reinterpret_cast<o::BroadcastLock*>(object);
    auto* mutex = reinterpret_cast<o::Mutex*>(object);
    auto* event = reinterpret_cast<o::Event*>(object);
    auto* thread = reinterpret_cast<o::Thread*>(object);
    const bool made = which == 0 || which == 8 || which == 14 || which == 17;
    if (!made) {
        if (which < 4) lock->handles = o::aligned<o::LockHandles>(object);
        if (which == 15 || which == 16) mutex->handle = o::aligned<Q>(object) + below(3);
        if (which >= 18) event->self = reinterpret_cast<o::Event*>(g_object + 0x80);
        if (which > 8 && which < 14) thread->record = o::aligned<o::ThreadRecord>(object), thread->record->entry = &entry_fn;
    }
    static const uint32_t kLevels[] = {0, 1, 2, 3, 15, 16, 17, 18, 19, 20, 21, 0xfffffffd, 0xfffffffe, 0xffffffff};
    const uint32_t level = below(8) ? kLevels[below(14)] : uint32_t(next());
    static const int32_t kWaits[] = {0, -1, 1, -2, 100, 5000000};
    const int32_t ms = below(4) ? kWaits[below(6)] : int32_t(next());
    char name_text[48];
    const Q length = below(2) ? below(47) : 28 + below(6);
    for (Q i = 0; i < length; ++i) name_text[i] = char('a' + below(26));
    name_text[length] = 0;
    const char* name = below(6) ? name_text : nullptr;
    const auto stack = uint32_t(next());
    const auto flags = uint32_t(next());
    void* argument = reinterpret_cast<void*>(next());


    Q r = 0;
    using Fn = D1_GAME_ABI Q (*)(Q, Q, Q, Q, Q, Q);
    auto orig = [&](Q x0 = 0, Q x1 = 0, Q x2 = 0, Q x3 = 0, Q x4 = 0, Q x5 = 0) { return reinterpret_cast<Fn>(g_orig[which])(x0, x1, x2, x3, x4, x5); };
    const Q junk = 0xdead00000000ull;  // (above a 32-bit argument)
#define CALL(cast, original, faithful, enhanced) r = side == 0 ? Q(cast(original)) : side == 1 ? Q(cast(faithful)) : Q(cast(enhanced))
#define RUN(original, faithful, enhanced) side == 0 ? void(original) : side == 1 ? void(faithful) : void(enhanced)
    switch (which) {
    case 0: CALL(uint32_t, orig(Q(object)), o::broadcast_lock_init(lock), o::broadcast_lock_init_enhanced(lock)); break;
    case 1: CALL(uint32_t, orig(Q(object)), o::broadcast_lock_take(lock), o::broadcast_lock_take_enhanced(lock)); break;
    case 2: CALL(uint32_t, orig(Q(object)), o::broadcast_lock_leave(lock), o::broadcast_lock_leave_enhanced(lock)); break;
    case 3: CALL(uint32_t, orig(Q(object)), o::broadcast_lock_wake(lock), o::broadcast_lock_leave_enhanced(lock)); break;
    case 4: RUN(orig(), o::ticks_init(), o::ticks_init_enhanced()); break;
    case 5: CALL(Q, orig(), o::process_time(), o::process_time_enhanced()); break;
    case 6: RUN(orig(), o::thread_self_init(), o::thread_self_init_enhanced()); break;
    case 7: CALL(Q, orig(), o::thread_self(), o::thread_self_enhanced()); break;
    case 8:
        CALL(uint32_t, orig(Q(thread), Q(&entry_fn), junk | stack, Q(argument), junk | flags, Q(name)),
             o::thread_create(thread, &entry_fn, stack, argument, flags, name), o::thread_create_enhanced(thread, &entry_fn, stack, argument, flags, name));
        S(Q(self_record()));
        break;
    case 9:
        CALL(uint32_t, orig(Q(thread)), o::thread_entry(thread), o::thread_entry_enhanced(thread));
        S(Q(self_record()));
        break;
    case 10: CALL(uint32_t, orig(Q(thread)), o::thread_start(thread), o::thread_start_enhanced(thread)); break;
    case 11: RUN(orig(Q(thread), junk | level), o::thread_set_priority(thread, level), o::thread_set_priority_enhanced(thread, level)); break;
    case 12: CALL(Q, orig(), o::thread_id(), o::thread_id_enhanced()); break;
    case 13: CALL(uint32_t, orig(), o::yield(), o::yield_enhanced()); break;
    case 14: CALL(uint32_t, orig(Q(object)), o::mutex_init(mutex), o::mutex_init_enhanced(mutex)); break;
    case 15: RUN(orig(Q(object)), o::mutex_lock(mutex), o::mutex_lock_enhanced(mutex)); break;
    case 16: RUN(orig(Q(object)), o::mutex_unlock(mutex), o::mutex_unlock_enhanced(mutex)); break;
    case 17: CALL(uint32_t, orig(Q(object)), o::event_init(event), o::event_init_enhanced(event)); break;
    case 18: CALL(uint32_t, orig(Q(object), junk | uint32_t(ms)), o::event_wait(event, ms), o::event_wait_enhanced(event, ms)); break;
    case 19: CALL(uint32_t, orig(Q(object)), o::event_clear(event), o::event_clear_enhanced(event)); break;
    case 20: RUN(orig(Q(object)), o::event_set(event), o::event_set_enhanced(event)); break;
    }
    Outcome out{g_log, g_sem, r, image_global<Q>(o::kThreadCount), image_global<uint32_t>(o::kSelfKey), image_global<double>(o::kSecondsPerTick), g_specific, {}};
    std::memcpy(out.object, g_object, kObject);
    return out;
}
std::string differences(const Outcome& a, const Outcome& b, bool pc) {
    std::string s;
    if (!pc && a.log != b.log) s += " calls";
    if (a.sem != b.sem) s += " meaning";
    if (a.ret != b.ret) s += " result";
    if (a.count != b.count) s += " count";
    if (!pc && a.key != b.key) s += " key";
    if (!pc && a.specific != b.specific) s += " specific";
    if (std::memcmp(&a.tick, &b.tick, 8)) s += " tick";
    if (std::memcmp(a.object, b.object, kObject)) s += " object";
    return s;
}
}  // namespace

extern "C" {
const char* probe_report() { return g_report.c_str(); }
Q probe_fn(int i) {
    const void* f[] = {(void*)&k_sem_create, (void*)&k_sem_delete, (void*)&k_sem_signal, (void*)&k_sem_wait, (void*)&k_flag_create,
                       (void*)&k_flag_wait, (void*)&k_flag_poll, (void*)&k_flag_set, (void*)&k_flag_clear, (void*)&k_yield, (void*)&k_self,
                       (void*)&k_attr_init, (void*)&k_attr_stack, (void*)&k_attr_detach, (void*)&k_attr_destroy, (void*)&k_create,
                       (void*)&k_get_schedule, (void*)&k_set_schedule, (void*)&k_set_schedule_posix, (void*)&k_key_create,
                       (void*)&k_get_specific, (void*)&k_set_specific, (void*)&k_process_time, (void*)&k_frequency,
                       (void*)&k_posix_mutex_init, (void*)&k_condition_init, (void*)&k_posix_mutex_destroy, (void*)&k_posix_lock,
                       (void*)&k_posix_unlock, (void*)&k_broadcast, (void*)&k_mutex_attr_init, (void*)&k_mutex_attr_type,
                       (void*)&k_mutex_init, (void*)&k_lock, (void*)&k_unlock, (void*)&k_strlen, (void*)&k_memcpy, (void*)&k_fprintf};
    return Q(f[i]);
}
void probe_start() {
    struct sigaction a{};
    a.sa_sigaction = &on_stop, a.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &a, nullptr);
    g_ticks = kTickStart, g_frequency = 1;
    o::process_time_enhanced();  // (the time it counts from)
}
void probe_set_original(int which, Q addr) { g_orig[which] = addr; }
// 0 when every case agrees, else the failing case + 1
Q probe_run(int which, Q seed, Q count, Q* checked) {
    for (Q c = 0; c < count; ++c) {
        const Q s = seed * 0x9E3779B97F4A7C15ull + c * 0x2545F4914F6CDD1Dull;
        for (int side = 1; side < 3; ++side) {
            const Outcome a = run(which, 0, s, side == 2), b = run(which, side, s, side == 2);
            const std::string d = differences(a, b, side == 2);
            if (!d.empty()) return g_report = (side == 1 ? "faithful:" : "enhanced:") + d, c + 1;
            ++checked[side - 1];
        }
    }
    return 0;
}
}
