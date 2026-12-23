// The probe for verify_wwise_threads.py: external_libraries/wwise/threads.cpp and the enhanced overrides (P0115)
// against the original.
//
// The console's thread library is replaced by stand-ins that log every call. Waiting is where other threads act: each
// wait changes the state it waits on at random. Faithful side: the same calls in the same order, the same memory.
// Enhanced side: the calls as what they mean (a lock, a wake-up, a thread with its stack and priority); the event
// nobody waits on, the attribute objects and the locks around the "queue is empty" flag have no meaning of their own.
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

#include "external_libraries/wwise/threads.h"
#include "host_condition.h"
#include "host_sync.h"
#include "pc_audio.h"

using namespace d1::wwise;
using d1::image_global;

namespace d1::wwise {
#define E(f) decltype(f) f##_enhanced;
E(thread_create) E(task_waits) E(io_thread_start) E(io_thread_main) E(io_thread_stop) E(io_manual_add)
E(io_manual_remove) E(io_automatic_add) E(io_automatic_remove) E(io_memory_freed) E(io_transfer_ended)
E(io_wait_for_task) E(io_task_done) E(audio_thread_main) E(audio_thread_start) E(audio_thread_stop)
E(command_queue_create) E(command_queue_destroy) E(command_queue_end_batch) E(command_queue_put)
#undef E
}  // namespace d1::wwise

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return n ? next() % n : 0; }
bool g_semantic;
std::string g_log, g_report;
template <class... A>
void put(const char* f, A... a) {
    char b[256];
    if constexpr (sizeof...(a) != 0) std::snprintf(b, sizeof b, f, a...);
    else std::snprintf(b, sizeof b, "%s", f);
    g_log += b, g_log += '\n';
}
#define C(...) (g_semantic ? void() : put(__VA_ARGS__))
#define S(...) (g_semantic ? put(__VA_ARGS__) : void())
using ull = unsigned long long;

// --- the state: one device, one task, one queue ---
struct Device {
    IoThread d;
    uint8_t after[0x40];
} g_device;
struct Task {
    StreamTask t;
    uint8_t after[0x40];
} g_task;
struct Queue {
    CommandQueue q;
    uint8_t after[0x40];
} g_queue;
void* g_vtable[8];
uint64_t g_handle[2];
ThreadSettings g_settings;
uint16_t g_command[0x40];
int g_which, g_side, g_steps;
uint64_t g_tokens;
uint64_t token() { return 0x700000 + 0x10 * ++g_tokens; }
bool queue_function() { return g_which >= 16; }

// Where a lock or condition variable is.
std::string place(const void* p) {
    char b[40];
    const auto a = reinterpret_cast<uint64_t>(p);
    const auto in = [&](const auto& o, const char* name) {
        const auto base = reinterpret_cast<uint64_t>(&o);
        if (a < base || a >= base + sizeof o) return false;
        std::snprintf(b, sizeof b, "%s+%llx", name, ull(a - base));
        return true;
    };
    if (in(g_device, "device") || in(g_queue, "queue") || in(g_task, "task") || in(g_handle, "handle")) return b;
    return "stack";
}
std::string text(const char* s) {
    if (!s) return "(none)";
    return s;
}

// --- mutexes. How often each is held, so a wait can be checked. ---
struct Held {
    const void* slot;
    int n;
} g_held[4];
int& held(const void* slot) {
    for (Held& h : g_held) {
        if (!h.slot) h.slot = slot;
        if (h.slot == slot) return h.n;
    }
    __builtin_trap();
}
bool meaningless(const void* slot) { return slot == &g_queue.q.drained_lock; }
int g_swallow;  // an unlock whose lock has been taken back (the end's pause)
void locks(const void* m) {
    ++held(m);
    if (!meaningless(m)) S("lock %s", place(m).c_str());
}
void unlocks(const void* m) {
    --held(m);
    if (g_swallow) { --g_swallow; return; }
    if (!meaningless(m)) S("unlock %s", place(m).c_str());
}
int32_t any() { return g_semantic ? 0 : int32_t(below(2)); }
struct Attr { int type; };
Attr g_attr[8];
int g_attrs;
D1_GAME_ABI int32_t mutexattr_init(Attr** a) { return g_attr[g_attrs].type = 1, *a = &g_attr[g_attrs++], C("mutexattr init"), 0; }
D1_GAME_ABI int32_t mutexattr_settype(Attr** a, int32_t t) { return (*a)->type = t, C("mutexattr %d type %d", int(*a - g_attr), t), 0; }
D1_GAME_ABI int32_t mutexattr_destroy(Attr** a) { return C("mutexattr %d destroy", int(*a - g_attr)), 0; }
int32_t failure() { return !g_semantic && below(12) == 0 ? int32_t(0x8002000c) : 0; }
D1_GAME_ABI int32_t mutex_init(uint64_t* m, Attr** a, const char* name) {
    const int type = a ? (*a)->type : 1;
    C("mutex %s attr %d name %s", place(m).c_str(), a ? int(*a - g_attr) : -1, text(name).c_str());
    S("mutex %s %d", place(m).c_str(), type);
    const int32_t r = failure();
    if (!r) *m = token();
    return r;
}
D1_GAME_ABI int32_t mutex_destroy(uint64_t* m) {
    if (*m) S("destroy mutex %s", place(m).c_str());
    C("destroy mutex %s", place(m).c_str());
    if (g_semantic) *m = 0;
    return 0;
}
D1_GAME_ABI int32_t mutex_lock(uint64_t* m) { return C("lock %s", place(m).c_str()), locks(m), any(); }
D1_GAME_ABI int32_t mutex_unlock(uint64_t* m) { return C("unlock %s", place(m).c_str()), unlocks(m), any(); }
D1_GAME_ABI int32_t posix_lock(uint64_t* m) { return C("posix lock %s", place(m).c_str()), locks(m), any(); }
D1_GAME_ABI int32_t posix_unlock(uint64_t* m) { return C("posix unlock %s", place(m).c_str()), unlocks(m), any(); }

// --- condition variables ---
D1_GAME_ABI int32_t condattr_init(int** a) { return *a = reinterpret_cast<int*>(0x40), C("condattr init"), 0; }
D1_GAME_ABI int32_t condattr_destroy(int**) { return C("condattr destroy"), 0; }
D1_GAME_ABI int32_t cond_init(uint64_t* c, int** a, const char* name) {
    C("cond %s attr %d name %s", place(c).c_str(), a != nullptr, text(name).c_str()), S("cond %s", place(c).c_str());
    const int32_t r = failure();
    if (!r) *c = token();
    return r;
}
D1_GAME_ABI int32_t cond_destroy(uint64_t* c) {
    if (*c) S("destroy cond %s", place(c).c_str());
    C("destroy cond %s", place(c).c_str());
    if (g_semantic) *c = 0;
    return 0;
}
// What other threads do while one waits.
void others(const void* c) {
    if (c == &g_queue.q.drained_wake) return;
    IoThread& d = g_device.d;
    if (c == &d.done) {
        if (below(3) == 0) g_task.t.waiting = 0;
        return;
    }
    d.transfers = uint32_t(below(4));
    d.manual_waiting = below(3) ? 0 : int32_t(below(3));
    d.automatic = below(2) ? 0 : int32_t(below(3));
    d.no_memory = uint8_t(below(2) ? 0 : below(256));
    if (++g_steps > 12 || below(8) == 0) d.run = 0;
}
D1_GAME_ABI int32_t cond_wait(uint64_t* c, uint64_t* m) {
    C("wait %s %s", place(c).c_str(), place(m).c_str());
    if (c != &g_queue.q.drained_wake) S("wait %s %s held %d", place(c).c_str(), place(m).c_str(), held(m));
    others(c);
    return 0;
}
D1_GAME_ABI int32_t cond_broadcast(uint64_t* c) { return C("broadcast %s", place(c).c_str()), S("broadcast %s", place(c).c_str()), 0; }
D1_GAME_ABI int32_t cond_signal(uint64_t* c) { return C("signal %s", place(c).c_str()), S("signal %s", place(c).c_str()), 0; }

// --- threads ---
constexpr uint64_t kSelf = 0x123450;
D1_GAME_ABI uint64_t posix_self() { return C("posix self"), kSelf; }
D1_GAME_ABI uint64_t thread_self() { return C("self"), kSelf; }
D1_GAME_ABI int32_t stub_usleep(uint32_t us) { return C("usleep %u", us), S("pause"), others(nullptr), 0; }
D1_GAME_ABI int32_t thread_join(uint64_t t, void** r) { return C("join %llx %d", ull(t), r != nullptr), S("join %llx", ull(t)), 0; }
D1_GAME_ABI int64_t stub_time(int64_t* p) { return C("time %d", p != nullptr), 0x1234567890ll; }
struct ThreadAttr {
    uint64_t stack, affinity;
    int32_t priority;
} g_thread_attr;
D1_GAME_ABI int32_t attr_init(ThreadAttr** a) { return g_thread_attr = {1, 1, 700}, *a = &g_thread_attr, C("attr init"), 0; }
D1_GAME_ABI int32_t attr_stack(ThreadAttr** a, uint64_t n) { return (*a)->stack = n, C("attr stack %llx", ull(n)), 0; }
D1_GAME_ABI int32_t attr_detach(ThreadAttr**, int32_t v) { return C("attr detach %d", v), 0; }
D1_GAME_ABI int32_t attr_inherit(ThreadAttr**, int32_t v) { return C("attr inherit %d", v), 0; }
D1_GAME_ABI int32_t attr_affinity(ThreadAttr** a, uint64_t v) { return (*a)->affinity = v, C("attr affinity %llx", ull(v)), 0; }
D1_GAME_ABI int32_t attr_policy(ThreadAttr**, int32_t v) { return C("attr policy %d", v), g_semantic ? 0 : int32_t(below(2)) * -7; }
D1_GAME_ABI int32_t attr_get_priority(ThreadAttr** a, int32_t* p) { return *p = (*a)->priority, C("attr get priority"), 0; }
D1_GAME_ABI int32_t attr_set_priority(ThreadAttr** a, const int32_t* p) { return (*a)->priority = *p, C("attr priority %d", *p), 0; }
D1_GAME_ABI int32_t attr_destroy(ThreadAttr**) { return C("attr destroy"), 0; }
std::string entry_name(const void* e) {
    if (e == &image_global<uint8_t>(0x00f27f10) || e == reinterpret_cast<const void*>(&io_thread_main_enhanced)) return "io_thread_main";
    if (e == &image_global<uint8_t>(0x00f03290) || e == reinterpret_cast<const void*>(&audio_thread_main_enhanced)) return "audio_thread_main";
    char b[32];
    return std::snprintf(b, sizeof b, "%p", e), b;
}
bool g_thread_fails;
void S_thread(const void* entry, const void* arg, uint64_t stack, int32_t priority, uint64_t affinity, const char* name) {
    S("thread %s(%s) stack %llx priority %d affinity %llx %s", entry_name(entry).c_str(), place(arg).c_str(), ull(stack), priority,
      ull(affinity), text(name).c_str());
}
D1_GAME_ABI int32_t thread_make(uint64_t* handle, ThreadAttr** a, void* entry, void* arg, const char* name) {
    C("create %s %s %s %s", place(handle).c_str(), entry_name(entry).c_str(), place(arg).c_str(), text(name).c_str());
    S_thread(entry, arg, (*a)->stack, (*a)->priority, (*a)->affinity, name);
    if (!g_thread_fails) return *handle = token(), 0;
    if (g_semantic) return 5;
    const uint64_t how = below(3);  // an error, no thread, both
    if (how) *handle = 0;
    return how == 1 ? 0 : 5;
}
// 0121db90 while its callers run
int32_t priority_of(const ThreadSettings* s) { return s->priority >= 0x100 && s->priority < 0x300 ? s->priority : 700; }
D1_GAME_ABI void make_thread(void* entry, void* arg, const ThreadSettings* s, uint64_t* handle, const char* name) {
    C("thread_create %s %s %p %p %s", entry_name(entry).c_str(), place(arg).c_str(), (const void*)s, (void*)handle, text(name).c_str());
    S_thread(entry, arg, s->stack, priority_of(s), s->affinity, name);
    *handle = g_thread_fails ? 0 : token();
}

// --- events: nobody waits on the audio thread's, so they have no meaning ---
D1_GAME_ABI int32_t event_create(uint64_t* e, const char* name, uint32_t attributes, uint64_t bits, void* o) {
    C("event %s (%llx) %s %x %llx %d", place(e).c_str(), ull(*e), name, attributes, ull(bits), o != nullptr);
    *e = g_semantic ? 0 : token();
    return 0;
}
D1_GAME_ABI int32_t event_delete(uint64_t e) { return C("event delete %llx", ull(e)), 0; }
D1_GAME_ABI int32_t event_set(uint64_t e, uint64_t bits) { return C("event set %llx %llx", ull(e), ull(bits)), 0; }
D1_GAME_ABI void set_thread_event(AudioThread* t) {
    C("audio event %s", place(t).c_str());
    if (!g_semantic && below(2)) g_queue.q.drained = uint8_t(below(256));  // the audio thread was quick
}

// --- the engine ---
D1_GAME_ABI void nothing() { C("nothing"); }
D1_GAME_ABI void audio_thread_clear(AudioThread* t) {
    C("audio thread clear %s", place(t).c_str());
    t->event = 0, t->stop = 0;
    image_global<uint64_t>(kAudioThreadHandle) = 0;
}
D1_GAME_ABI void audio_round(CommandQueue* q) {
    C("round %s", place(q).c_str()), S("round %s", place(q).c_str());
    if (++g_steps > 6 || below(4) == 0) g_queue.q.thread.stop = uint8_t(1 + below(255));
}
int g_full;  // so many puts find no room
bool g_again;
D1_GAME_ABI uint32_t ring_put(void* ring, const uint16_t* command, uint32_t size) {
    const uint32_t r = g_full > 0 ? 0x34 : 1;
    --g_full;
    if (g_side == 2 && g_again && g_queue.q.drained == 0) put("WRONG: tries again before the queue is empty");
    g_again = r != 1;
    C("put %s %u %u %u = %x", place(ring).c_str(), command[0], command[1], size, r);
    S("put %s %u %u %u drain %d held %d", place(ring).c_str(), command[0], command[1], size, g_queue.q.drain, held(&g_queue.q.lock));
    if (size >= 8 && command == g_command) C("  %x", command[3]);
    return r;
}
uint32_t g_largest;
D1_GAME_ABI uint32_t largest() { return C("largest"), g_largest; }
D1_GAME_ABI uint32_t queue_put(CommandQueue* q, uint16_t* command, uint32_t size) {
    if (g_semantic) return command_queue_put(q, command, size);  // (the reconstruction: identical by its own cases)
    C("queue_put %s %u %u %u", place(q).c_str(), command[0], command[1], size);
    return uint32_t(below(3));
}

// --- the device's virtuals ---
D1_GAME_ABI void v_transfer(IoThread* d) {
    C("transfer %s", place(d).c_str()), S("transfer %s held %d", place(d).c_str(), held(&d->lock));
    others(nullptr);
}
int g_endings;
D1_GAME_ABI uint32_t v_ended(IoThread* d) {
    C("ended? %s", place(d).c_str()), S("ended? %s held %d", place(d).c_str(), held(&d->lock));
    const bool yes = ++g_endings > 5 || below(3) == 0;
    return uint32_t(next()) << 8 | (yes ? uint32_t(1 + below(g_semantic ? 1 : 255)) : 0);
}
D1_GAME_ABI void v_starts(IoThread* d) { C("starts %s", place(d).c_str()), S("starts %s", place(d).c_str()); }

uint64_t g_original[32];
template <class F>
F* original(int which) { return reinterpret_cast<F*>(g_original[which]); }
void bytes(const char* name, const void* p, size_t n) {
    std::string s = name;
    char b[4];
    for (size_t i = 0; i < n; ++i) std::snprintf(b, sizeof b, "%02x", static_cast<const uint8_t*>(p)[i]), s += b;
    g_log += s + '\n';
}
template <class T>
void fill(T& o) {
    for (size_t i = 0; i < sizeof o; ++i) reinterpret_cast<uint8_t*>(&o)[i] = uint8_t(next());
}

void run() {
#define PICK(name) (g_side == 0 ? original<decltype(name)>(g_which) : g_side == 1 ? &name : &name##_enhanced)
#define RESULT(x) do { const auto r = x; put("= %llx", ull(r)); } while (0)
    IoThread& d = g_device.d;
    CommandQueue& q = g_queue.q;
    switch (g_which) {
    case 0: PICK(thread_create)(reinterpret_cast<ThreadMain*>(0x4440), &g_task, &g_settings, &g_handle[1], "a name"); break;
    case 1: PICK(task_waits)(&g_task.t); break;
    case 2: RESULT(PICK(io_thread_start)(&d, &g_settings)); break;
    case 3: RESULT(reinterpret_cast<uint64_t>(PICK(io_thread_main)(&d))); break;
    case 4: PICK(io_thread_stop)(&d); break;
    case 5: PICK(io_manual_add)(&d); break;
    case 6: PICK(io_manual_remove)(&d); break;
    case 7: PICK(io_automatic_add)(&d); break;
    case 8: PICK(io_automatic_remove)(&d); break;
    case 9: PICK(io_memory_freed)(&d); break;
    case 10: PICK(io_transfer_ended)(&d); break;
    case 11: PICK(io_wait_for_task)(&d, &g_task.t); break;
    case 12: PICK(io_task_done)(&d, &g_task.t); break;
    case 13: RESULT(reinterpret_cast<uint64_t>(PICK(audio_thread_main)(&q.thread))); break;
    case 14: RESULT(PICK(audio_thread_start)(&q.thread)); break;
    case 15: PICK(audio_thread_stop)(&q.thread); break;
    case 16: PICK(command_queue_create)(&q); break;
    case 17: PICK(command_queue_destroy)(&q); break;
    case 18: RESULT(PICK(command_queue_end_batch)(&q)); break;
    default:
        ++held(&q.lock);  // the caller's
        {
            const uint32_t size = uint32_t(below(0x820));
            if (below(8) == 0) g_largest = size;
            RESULT(PICK(command_queue_put)(&q, g_command, size));
        }
        --held(&q.lock);
        break;
    }
#undef PICK
    if (g_semantic) {
        if (g_which == 13) {  // the time it started: the PC's own clock
            int32_t& t = image_global<int32_t>(kAudioThreadStarted);
            if (g_side == 2 && std::abs(int64_t(std::time(nullptr)) - t) > 2) put("not the time");
            t = 0;
        }
        q.drained = 0;  // (whoever waited has read it)
    }
    for (const Held& h : g_held)
        if (h.n) put("still held: %s %d", place(h.slot).c_str(), h.n);
    bytes("device ", &g_device, sizeof g_device);
    bytes("task ", &g_task, sizeof g_task);
    bytes("queue ", &g_queue, sizeof g_queue);
    bytes("handle ", g_handle, sizeof g_handle);
    bytes("command ", g_command, sizeof g_command);
    bytes("globals ", &image_global<uint8_t>(kAudioThreadHandle), 0x10);
    bytes("started ", &image_global<uint8_t>(kAudioThreadStarted), 8);
}
}  // namespace

// --- the PC's side: a handle is its slot, so the logs name the same things ---
namespace d1 {
namespace {
void need(bool ok, const char* what) { if (!ok) put("WRONG: %s", what); }
uint64_t* slot(const void* p) { return static_cast<uint64_t*>(const_cast<void*>(p)); }
}  // namespace
HostMutex* host_mutex_create(HostMutexKind kind, const char*) {
    // (where it goes is known from the memory compared; the console's log is in the same order)
    static const char* const kIo[] = {"device+38", "device+18"};
    static const char* const kQueue[] = {"queue+0", "queue+b8"};
    const char* const* names = queue_function() ? kQueue : kIo;
    static int n;
    if (g_tokens == 0) n = 0;
    S("mutex %s %d", names[n++ % 2], kind == kMutexRecursive ? 2 : kind == kMutexChecked ? 1 : 3);
    return reinterpret_cast<HostMutex*>(token());
}
HostMutex* host_mutex_at(HostMutex** s) { return reinterpret_cast<HostMutex*>(s); }
void host_mutex_destroy(HostMutex** s) {
    if (*s) S("destroy mutex %s", place(s).c_str());
    *s = nullptr;
}
int host_mutex_lock(HostMutex* m) { return locks(m), 0; }
int host_mutex_unlock(HostMutex* m) { return unlocks(m), 0; }
HostCondition* host_condition_create() {
    static const char* const kIo[] = {"device+40", "device+20"};
    static int n;
    if (g_tokens <= 1) n = 0;
    S("cond %s", queue_function() ? "queue+c0" : kIo[n++ % 2]);
    return reinterpret_cast<HostCondition*>(token());
}
HostCondition* host_condition_at(HostCondition** s) { return reinterpret_cast<HostCondition*>(s); }
void host_condition_destroy(HostCondition** s) {
    if (*s) S("destroy cond %s", place(s).c_str());
    *s = nullptr;
}
int host_condition_wait(HostCondition* c, HostMutex* m) {
    if (slot(c) == &g_queue.q.drained_wake) {
        const CommandQueue& q = g_queue.q;
        need(slot(m) == &q.drained_lock && held(m) == 1, "waits for an empty queue without its lock");
        need(held(&q.lock) == 0, "waits for an empty queue with the queue locked");
        need(q.drain != 0 && q.drained == 0, "waits for an empty queue without asking for it");
        static int woken;
        if (++woken % 3) g_queue.q.drained = 1;  // (else: woken for nothing)
        return 0;
    }
    S("wait %s %s held %d", place(c).c_str(), place(m).c_str(), held(m));
    others(c);
    return 0;
}
int host_condition_wait_us(HostCondition* c, HostMutex* m, uint32_t us) {
    need(slot(c) == &g_device.d.wake && slot(m) == &g_device.d.lock && held(m) == 1 && us > 0 && us <= 100000, "the end's pause");
    const std::string lock = "lock " + place(m) + "\n";
    need(g_log.ends_with(lock), "the end's pause is locked");
    g_log.resize(g_log.size() - lock.size());
    ++g_swallow;
    S("pause");
    others(nullptr);
    return ETIMEDOUT;
}
int host_condition_signal(HostCondition* c) { return S("signal %s", place(c).c_str()), 0; }
int host_condition_broadcast(HostCondition* c) { return S("broadcast %s", place(c).c_str()), 0; }
HostThread* host_thread_create(ThreadEntry entry, void* arg, uint64_t stack, bool detached, int priority, uint64_t affinity,
                               const char* name, HostThread** publish, int* error) {
    need(!detached && publish && error, "a thread that is joined and knows its handle");
    S_thread(reinterpret_cast<const void*>(entry), arg, stack, priority, affinity, name);
    *publish = g_thread_fails ? nullptr : reinterpret_cast<HostThread*>(token());
    return *publish;
}
HostThread* host_thread_self() { return reinterpret_cast<HostThread*>(kSelf); }
int host_thread_join(HostThread* t, void** r) { return S("join %llx", ull(reinterpret_cast<uint64_t>(t))), need(!r, "join"), 0; }
}  // namespace d1
namespace d1::audio {
int g_stream_priority;
void stream_thread_priority() { ++g_stream_priority; }
}  // namespace d1::audio

extern "C" {
uint64_t probe_fn(int i) {
#define F(f) reinterpret_cast<const void*>(&f)
    static const void* const kFns[] = {
        F(mutexattr_init), F(mutexattr_settype), F(mutexattr_destroy), F(mutex_init), F(mutex_destroy), F(mutex_lock),
        F(mutex_unlock), F(posix_lock), F(posix_unlock), F(condattr_init), F(condattr_destroy), F(cond_init), F(cond_destroy),
        F(cond_wait), F(cond_broadcast), F(cond_signal), F(posix_self), F(stub_usleep), F(thread_join), F(thread_self),
        F(stub_time), F(attr_init), F(attr_stack), F(attr_detach), F(attr_inherit), F(attr_affinity), F(attr_policy),
        F(attr_get_priority), F(attr_set_priority), F(thread_make), F(attr_destroy), F(event_create), F(event_delete),
        F(event_set), F(set_thread_event), F(nothing), F(audio_thread_clear), F(audio_round), F(ring_put), F(largest),
        F(make_thread), F(queue_put)};
#undef F
    return reinterpret_cast<uint64_t>(kFns[i]);
}
void probe_set_original(int which, uint64_t addr) { g_original[which] = addr; }
const char* probe_report() { return g_report.c_str(); }

uint64_t probe_run(int which, uint64_t seed, uint64_t cases, uint64_t* checked) {
    g_which = which;
    for (uint64_t c = 0; c < cases; ++c) {
        for (int pass = 0; pass < 2; ++pass) {
            g_semantic = pass == 1;
            std::string logs[2];
            for (int s = 0; s < 2; ++s) {
                g_side = g_semantic ? (s ? 2 : 0) : s;
                g_seed = seed * 0x9E3779B97F4A7C15ull + c * 2 + uint64_t(pass) + 1;
                for (int i = 0; i < 8; ++i) next();
                fill(g_device), fill(g_task), fill(g_queue), fill(g_settings), fill(g_command);
                std::memset(g_held, 0, sizeof g_held);
                g_tokens = 0, g_attrs = 0, g_steps = 0, g_endings = 0, g_swallow = 0, g_again = false;
                g_handle[0] = 1, g_handle[1] = g_semantic ? 0 : next();
                IoThread& d = g_device.d;
                g_vtable[2] = reinterpret_cast<void*>(&v_transfer);
                g_vtable[3] = reinterpret_cast<void*>(&v_ended);
                g_vtable[4] = reinterpret_cast<void*>(&v_starts);
                d.vtable = g_vtable;
                // small numbers, and zeros often: they are what the conditions are about
                d.max_transfers = uint32_t(below(4) ? 1 + below(8) : next());
                d.transfers = uint32_t(below(4) ? below(4) : next());
                d.manual_waiting = int32_t(below(3)) - int32_t(below(2));
                d.automatic = int32_t(below(3)) - int32_t(below(2));
                d.no_memory = below(2) ? 0 : uint8_t(next());
                d.run = below(6) ? uint8_t(1 + below(255)) : 0;
                for (uint64_t* p : {&d.lock, &d.wake, &d.done_lock, &d.done, &d.thread})
                    if (below(4) == 0) *p = 0;
                if (below(3) == 0) g_task.t.waiting = 0;
                static const int32_t kPriorities[] = {0xff, 0x100, 0x101, 700, 0x2ff, 0x300, -1, 0};
                g_settings.priority = below(5) ? kPriorities[below(8)] : int32_t(next());
                CommandQueue& q = g_queue.q;
                q.read_block = uint32_t(below(2)), q.write_block = uint32_t(below(2));
                q.read_offset = uint32_t(below(2)), q.write_offset = uint32_t(below(2));
                if (below(2)) q.ring_full = 0;
                if (g_semantic && which != 16) q.thread.event = 0;
                if (which == 13 && below(4)) q.thread.stop = 0;
                g_full = below(2) ? 0 : int(below(4));
                g_largest = below(4) ? 0x800 : uint32_t(below(0x800));
                g_thread_fails = below(5) == 0;
                image_global<uint64_t>(kAudioThreadHandle) = below(4) ? next() : 0;
                image_global<uint64_t>(kAudioThreadSelf) = next();
                image_global<uint64_t>(kAudioThreadStarted) = next() & 0xffffffffull << 32;
                image_global<CommandQueue*>(kCommandQueue) = &q;
                image_global<ThreadSettings>(kAudioThreadSettings) = g_settings;
                d1::audio::g_stream_priority = 0;
                g_log.clear();
                run();
                if (g_side == 2 && d1::audio::g_stream_priority != (which == 3)) put("WRONG: the I/O thread's priority");
                logs[s] = g_log;
            }
            if (logs[0] != logs[1]) {
                g_report = std::string(g_semantic ? "enhanced" : "faithful") + "\n--- original\n" + logs[0] + "--- ours\n" + logs[1];
                return c + 1;
            }
            ++checked[pass];
        }
    }
    return 0;
}
}
