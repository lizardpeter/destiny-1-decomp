// The probe for verify_middleware_thread.py: the threading of CRIWARE and the lock of NP Toolkit's
// results, and their enhanced overrides (P0118). The console's calls and CRI's messages are stand-ins made from the table
// below, which log what they are given; for the overrides the PC's calls (host_sync.h, os.h) are.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

#include "external_libraries/cri/platform_thread.h"
#include "external_libraries/np_toolkit/future_lock.h"
#include "host_sync.h"
#include "os.h"

using namespace d1;
#define ABI D1_GAME_ABI
using u64 = uint64_t;
using ull = unsigned long long;

namespace {
u64 g_seed;
u64 next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
u64 below(u64 n) { return next() % n; }
std::string g_log, g_kept[2];
void L(const char* f, ...) {
    char b[1024];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b;
}
struct Objects {
    alignas(16) uint8_t room[0x80];
    cri::ThreadConfig config;
    np_toolkit::Future future;
    u64 slot;
} g_o;
ull at(const void* p) { return u64(p) - u64(&g_o) < sizeof g_o ? 0x100 + (u64(p) - u64(&g_o)) : p != nullptr; }
bool g_may_fail;
u64 g_handle;
uint32_t result() {
    static const uint32_t kErrors[] = {0x80020016, 0x80020010, 0x8002003c, 0x80020001, 5};
    return g_may_fail && !below(4) ? kErrors[below(5)] : 0;
}

// Arguments: o a place, a what a pointer to a 64-bit number points to, b both, i the same of 32 bits, x a number, d 32 bits of it,
// s a text. Does: n a new handle to the first argument (N: also
// when it fails), 0 nothing there any more, c the memory cleared, p a priority to
// the second, g a priority to the second that nobody should see, ! no result.
struct StandIn {
    const char *name, *arguments, *does;
};
constexpr StandIn kTable[] = {
    {"mutex kind", "o", "N"}, {"mutex protocol", "ad", ""}, {"mutex type", "ad", ""}, {"mutex", "oas", "n"}, {"mutex kind end", "o", ""},
    {"mutex end", "o", "0"}, {"lock", "o", ""}, {"unlock", "o", ""}, {"try", "o", ""},
    {"condition kind", "b", "N"}, {"condition", "oas", "n"}, {"condition kind end", "o", "0"}, {"condition end", "o", "0"},
    {"wait", "oo", ""}, {"wait for", "ood", ""}, {"wake one", "o", ""}, {"wake all", "o", ""},
    {"thread kind", "o", "N"}, {"detached", "ad", ""}, {"stack", "ax", ""}, {"inherits", "ad", ""}, {"thread priority", "ai", ""},
    {"thread cores", "ax", ""}, {"policy", "ad", ""}, {"read priority", "ao", "g"}, {"thread", "oaxos", "n"}, {"thread kind end", "o", ""},
    {"join", "xo", ""}, {"set priority", "xd", ""}, {"priority", "xo", "p"}, {"cores", "xx", ""}, {"sleep", "d", ""},
    {"says", "dsx", "!"}, {"says", "ds", "!"}, {"clear", "ox", "c"}};
template <size_t kI>
ABI u64 stand_in(u64 a, u64 b, u64 c, u64 d, u64 e) {
    const StandIn& t = kTable[kI];
    char does = t.does[0];
    const u64 v[] = {a, b, c, d, e};
    L("%s", t.name);
    for (int i = 0; t.arguments[i]; ++i) switch (const auto* p = reinterpret_cast<const void*>(v[i]); t.arguments[i]) {
        case 'o': L(" %llx", at(p)); break;
        case 'b': L(" %llx (%llx)", at(p), ull(*static_cast<const u64*>(p))); break;
        case 'a': L(" (%llx)", p ? ull(*static_cast<const u64*>(p)) : 0); break;
        case 'i': L(" (%x)", *static_cast<const uint32_t*>(p)); break;
        case 'x': L(" %llx", ull(v[i])); break;
        case 'd': L(" %x", uint32_t(v[i])); break;
        case 's': L(" '%s'", p ? static_cast<const char*>(p) : "(none)"); break;
        }
    L("\n");
    const uint32_t r = does == '!' || does == 'c' ? 0 : result();
    if (does == 'N') *reinterpret_cast<u64*>(a) = 0xA70 + kI;
    if (!r) switch (does) {
        case 'n': *reinterpret_cast<u64*>(a) = 0x5000 + (g_handle += 0x10); break;
        case '0': *reinterpret_cast<u64*>(a) = 0; break;
        case 'p': case 'g': *reinterpret_cast<uint32_t*>(b) = uint32_t(below(0x300)); break;
        case 'c': std::memset(reinterpret_cast<void*>(a), 0, b); break;
        }
    // (now and then a thread's creation succeeds without one)
    if (!r && std::strcmp(t.name, "thread") == 0 && g_may_fail && !below(8)) *reinterpret_cast<u64*>(a) = 0;
    return r;
}
template <size_t... I>
u64 stand_in_at(int i, std::index_sequence<I...>) {
    const u64 all[] = {u64(&stand_in<I>)...};
    return all[i];
}

bool g_pc_fails;
int g_self_priority;
template <class T>
T* pc_handle() { return reinterpret_cast<T*>(0x7000 + (g_handle += 0x10)); }
}  // namespace

namespace d1 {
HostMutex* host_mutex_create(HostMutexKind k, const char* name) { return L("PC mutex %d %d\n", k == kMutexRecursive, name && *name), pc_handle<HostMutex>(); }
HostMutex* host_mutex_at(HostMutex** slot) { return *slot; }
void host_mutex_destroy(HostMutex** slot) { L("PC mutex end %llx\n", ull(*slot)), *slot = nullptr; }
int host_mutex_lock(HostMutex* m) { return L("PC lock %llx\n", ull(m)), 0; }
int host_mutex_unlock(HostMutex* m) { return L("PC unlock %llx\n", ull(m)), 0; }
HostEventFlag* host_event_create(u64 bits, const char*) { return L("PC event %llx\n", ull(bits)), pc_handle<HostEventFlag>(); }
int host_event_destroy(HostEventFlag* e) { return L("PC event end %llx\n", ull(e)), 0; }
void host_event_set(HostEventFlag* e, u64 bits) { L("PC event set %llx %llx\n", ull(e), ull(bits)); }
int host_event_wait(HostEventFlag* e, u64 want, uint32_t mode, u64* got, uint32_t* t) {
    return L("PC event wait %llx %llx %x %d\n", ull(e), ull(want), mode, got || t), 0;
}
HostThread* host_thread_create(ThreadEntry f, void* arg, u64 stack, bool detached, int priority, u64 cores, const char* name, HostThread** to, int* error) {
    L("PC thread %llx %llx %llx %d %d %llx '%s' %llx %d\n", ull(f), at(arg), ull(stack), detached, priority, ull(cores), name ? name : "(none)", at(to), error != nullptr);
    return *to = g_pc_fails ? nullptr : pc_handle<HostThread>();
}
HostThread* host_thread_self() { return reinterpret_cast<HostThread*>(0x7777); }
int host_thread_join(HostThread* t, void** r) { return L("PC join %llx %d\n", ull(t), r != nullptr), 0; }
int host_thread_priority(HostThread* t) { return t == host_thread_self() ? g_self_priority : (L("PC priority %llx\n", ull(t)), 512); }
void host_thread_set_priority(HostThread* t, int p) { L("PC set priority %llx %d\n", ull(t), p); }
void os::sleep_us(u64 us) { L("PC sleep %llu\n", ull(us)); }
}  // namespace d1

namespace {
const u64 kFunctions[] = {0x00e59150, 0x00e59260, 0x00e592a0, 0x00e592d0, 0x00ffe380, 0x00ffe420, 0x00ffe480, 0x00ffe500, 0x00ffe590,
                          0x00ffe7b0, 0x00ffe820, 0x00ffe860, 0x00ffe8c0, 0x00fd7db0, 0x00fd7e70, 0x00fd7ec0, 0x00fd7ed0,
                          0x00fd7ee0, 0x00fd8140, 0x00fd82d0, 0x00fd8310, 0x00fd8350, 0x00fd8380, 0x00fd83b0};
template <class F>
F* as(u64 f) { return reinterpret_cast<F*>(f); }
struct Outcome {
    u64 value, versions[2];
    Objects objects;
};
Outcome run(int which, u64 seed, u64 f, bool may_fail) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear(), g_may_fail = may_fail, g_handle = 0;
    for (size_t i = 0; i < sizeof g_o; ++i) reinterpret_cast<uint8_t*>(&g_o)[i] = uint8_t(next());
    const auto priority = [] { return int32_t(below(4) ? 0x100 + below(0x200) : below(2) ? below(3) * 0x100 + 0xff : below(2) ? 0 : 0x300); };
    g_o.config = {below(2) ? next() : 0, priority(), 0};
    auto& s = g_o.future.signal;
    if (below(2)) s.attributes = 0;
    if (below(2)) s.condition = 0;
    if (below(2)) s.lock.mutex = 0;
    if (below(2)) reinterpret_cast<cri::Event*>(g_o.room + 8)->set = 0;
    // (where CRIWARE's modules keep their version strings)
    u64 &version = image_global<u64>(0x02936230), &thread_version = image_global<u64>(0x02959e98);
    version = thread_version = 0;
    g_self_priority = 700 + int(below(9));
    void* const room = g_o.room + below(8);
    auto* const object = reinterpret_cast<u64*>(g_o.room + 8);
    const int32_t bytes = int32_t(below(0x70)), stack = below(3) ? int32_t(below(1 << 20)) : 1 - int32_t(below(4)), number = priority();
    const char* const name = below(2) ? "a name" : nullptr;
    const uint32_t time = below(2) ? uint32_t(next()) : 0;
    const cri::ThreadConfig* const config = below(4) ? &g_o.config : nullptr;
    L("given %llx %d %d %d %s %d %d %llx %llx %d %llx\n", at(room), bytes, stack, number, name ? "named" : "nameless", g_self_priority, config ? config->priority : 0,
      ull(object[0]), 0ull, 0, ull(&g_o.slot));
    Outcome o{};
    using Main = cri::ThreadMain;
    switch (which) {
    case 0: case 4: o.value = at(as<ABI void*(void*, int32_t)>(f)(room, bytes)); break;
    case 1: case 2: case 3: case 5: case 6: case 7: case 9: as<ABI void(void*)>(f)(object); break;
    case 8:
        o.value = at(as<ABI void*(void*, int32_t, int32_t, Main, void*, const char*, const cri::ThreadConfig*)>(f)(
            room, bytes, stack, reinterpret_cast<Main>(0x1111), &g_o.slot, name, config));
        break;
    case 10: as<ABI void(void*, int32_t)>(f)(object, number); break;
    case 11: o.value = uint32_t(as<ABI int32_t(void*)>(f)(object)); break;
    case 12: o.value = as<ABI bool(void*, u64)>(f)(object, next()); break;
    case 13: case 14: case 15: case 16: o.value = as<ABI uint32_t(void*)>(f)(&s); break;
    case 17: o.value = as<ABI uint32_t(void*, uint32_t)>(f)(&s, time); break;
    case 18: as<ABI void(void*, uint32_t)>(f)(&g_o.future, time); break;
    case 19: o.value = as<ABI uint32_t(void*, const char*)>(f)(&s.lock, name); break;
    default: o.value = as<ABI uint32_t(void*)>(f)(&s.lock); break;
    }
    o.objects = g_o, o.versions[0] = version, o.versions[1] = thread_version;
    return o;
}
u64 find(int which, bool enhanced) {
    for (auto* f = reconstructed_functions(); f; f = f->next)
        if (f->va == kFunctions[which] && f->enhanced == enhanced) return u64(f->fn);
    return 0;
}
ABI u64 nothing() { return 0; }
}  // namespace

extern "C" {
u64 probe_fn(int i) { return stand_in_at(i, std::make_index_sequence<sizeof kTable / sizeof *kTable>()); }
const char* probe_log(int i) { return g_kept[i].c_str(); }
int probe_faithful(int which, u64 seed, u64 original) {
    const bool may_fail = seed % 3;
    const Outcome theirs = run(which, seed, original, may_fail);
    g_kept[0] = g_log;
    const Outcome ours = run(which, seed, find(which, false), may_fail);
    g_kept[1] = g_log;
    return theirs.value != ours.value || std::memcmp(theirs.versions, ours.versions, sizeof ours.versions) || std::memcmp(&theirs.objects, &ours.objects, sizeof ours.objects) || g_kept[0] != g_kept[1];
}
// what an override logs, its result, and the objects where it differs from the state it was given
const char* probe_enhanced(int which, u64 seed, int fails) {
    g_pc_fails = fails;
    const u64 f = find(which, true);
    const Outcome o = run(which, seed, f, false);
    L("= %llx\nroom", ull(o.value));
    for (size_t i = 0; i < sizeof g_o.room; i += 8) L(" %llx", ull(*reinterpret_cast<const u64*>(o.objects.room + i)));
    L("\nslot %llx signal %llx %llx %llx\n", ull(o.objects.slot), ull(o.objects.future.signal.attributes), ull(o.objects.future.signal.condition), ull(o.objects.future.signal.lock.mutex));
    return g_log.c_str();
}
// the same objects as probe_enhanced begins with
const char* probe_before(int which, u64 seed) {
    const Outcome o = run(which, seed, u64(&nothing), false);
    g_log.clear();
    for (size_t i = 0; i < sizeof g_o.room; i += 8) L("%s%llx", i ? " " : "", ull(*reinterpret_cast<const u64*>(o.objects.room + i)));
    L("|slot %llx signal %llx %llx %llx", ull(o.objects.slot), ull(o.objects.future.signal.attributes), ull(o.objects.future.signal.condition), ull(o.objects.future.signal.lock.mutex));
    return g_log.c_str();
}
}
