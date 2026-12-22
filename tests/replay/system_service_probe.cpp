// The probe for verify_system_service.py: engine/platform/system_service.cpp and the enhanced overrides (P0095). Every
// call out is answered by a stand-in that logs it; the answers and the globals come from the case's seed.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/system_service.h"
#include "native_system.h"

using namespace d1;
using namespace d1::engine::platform;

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
uint64_t hash(const void* p, size_t n) {
    uint64_t h = 1;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull;
    return h;
}
void fill(void* p, size_t n) { for (size_t i = 0; i < n; ++i) static_cast<uint8_t*>(p)[i] = uint8_t(next()); }
// What the console's events and answers were (for the enhanced side's expectations).
int32_t g_error_initial, g_error_init, g_error_name;
bool g_status_fails;
int32_t g_console_language;
char g_name[0x11];

#define ABI D1_GAME_ABI
ABI int32_t s_common_init() { return put("common init"), int32_t(next()); }
ABI int32_t s_suspend_notification() { return put("suspend notification"), int32_t(next()); }
ABI int32_t s_is_loaded(uint32_t id) { return put("loaded? %x", id), below(2) ? 0 : int32_t(next()); }
ABI int32_t s_unload(uint32_t id) { return put("unload %x", id), int32_t(next()); }
ABI int32_t s_status(SystemStatus* s) {
    put("status");
    fill(s, sizeof *s);
    s->events = below(6) ? int32_t(below(4)) : -int32_t(below(9));
    if (below(2)) s->background = image_global<SystemStatus>(kSystemStatus).background;
    if (below(3) == 0) s->background = 0;
    return g_status_fails ? int32_t(next() | 1) : 0;
}
ABI int32_t s_declare() { return put("ready for suspend"), 0; }
ABI void s_state(int32_t e) { put("state %x", e); }
ABI void s_suspend_later() { put("suspend later"); }
ABI uint64_t s_now() { return put("now"), 1000; }
ABI uint8_t s_quitting() {
    const auto yes = uint8_t(below(4) == 0 ? 1 + below(255) : 0);
    return put(yes ? "quitting" : "not quitting"), yes;
}
ABI int32_t s_initial_user(int32_t* u) {
    put("initial user");
    *u = 0x1234;
    const int32_t e = g_error_initial;
    if (e == int32_t(0x80960002) && below(3)) g_error_initial = 0;
    return e;
}
ABI int32_t s_user_init(const void* p) { return put("user init %d", p != nullptr), g_error_init; }
ABI int32_t s_user_name(int32_t u, char* out, uint64_t n) {
    put("user name %x %d", u, int(n));
    std::memcpy(out, g_name, sizeof g_name);
    return g_error_name;
}
ABI char* s_copy(char* out, const char* from, int64_t n) { return put("copy '%s' %lld", from, (long long)n), out; }
ABI int32_t s_param(int32_t id, int32_t* v) {
    put("param %d (%d)", id, *v);
    if (below(4)) *v = g_console_language;
    return 0;
}
ABI int32_t s_np() { return put("np"), 0; }
ABI int32_t s_receive(SystemEvent* e) {
    static const int32_t types[] = {kEventResume, kEventSuspend, kEventInvitation, kEventInvitation, 0x10000001, 0x20001001, 0};
    fill(e, sizeof *e);
    e->type = types[below(7)];
    return put("receive"), 0;
}
ABI void s_online(uint8_t* a, uint8_t* b) { put("online?"), *a = uint8_t(below(2) ? next() | 1 : 0), *b = uint8_t(next()); }
ABI void s_tell(uint32_t kind) {
    put("tell %x", kind);
    if (below(3) == 0) (&image_global<int32_t>(kPendingEvents))[below(kNetworkEvents)] = 1;  // (another thread's, or a listener's)
}
ABI uint32_t s_users() { return put("users"), uint32_t(below(4)); }
ABI void s_user(uint32_t i, uint64_t* u) { put("user %u", i), *u = 0x100 + i; }
ABI void s_tell_user(uint32_t kind, uint64_t* u) { put("tell %x to %llx", kind, (unsigned long long)*u); }

void fresh(uint64_t seed) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    fill(&image_global<SystemStatus>(kSystemStatus), sizeof(SystemStatus));
    if (below(2)) image_global<SystemStatus>(kSystemStatus).background = 0;
    image_global<uint64_t>(kSuspendAt) = below(3) ? ~0ull : 998 + below(5);
    image_global<uint32_t>(kLanguage) = uint32_t(next());
    fill(&image_global<Invitation>(kInvitationSession), sizeof(Invitation));
    auto* pending = &image_global<int32_t>(kPendingEvents);
    const uint64_t some = 1 + below(5);
    for (uint32_t i = 0; i < kNetworkEvents; ++i) pending[i] = below(some) ? 0 : int32_t(next());
    if (below(3) == 0) pending[kOnline] = pending[kOffline] = 1;
    g_status_fails = below(5) == 0;
    g_error_initial = below(3) == 0 ? int32_t(0x80960002) : below(4) == 0 ? -5 : 0;
    g_error_init = below(3) == 0 ? -1 : 0;
    g_error_name = below(4) == 0 ? -7 : 0;
    std::snprintf(g_name, sizeof g_name, "name%llu", (unsigned long long)below(1000));
    g_console_language = int32_t(below(0x18)) - 2;
}
void put_state() {
    put("status %llx suspend %llx language %d session %llx pending %llx", (unsigned long long)hash(&image_global<SystemStatus>(kSystemStatus), 0x88),
        (unsigned long long)image_global<uint64_t>(kSuspendAt), image_global<int32_t>(kLanguage),
        (unsigned long long)hash(&image_global<Invitation>(kInvitationSession), 0x8c), (unsigned long long)hash(&image_global<int32_t>(kPendingEvents), kNetworkEvents * 4));
}
using Yes = ABI uint8_t (*)();
using Name = ABI uint8_t (*)(char*, int32_t);
using Tick = ABI void (*)();
void run(int which, void* const* f) {
    char out[8];
    switch (which) {
    case 0: put("= %d", reinterpret_cast<Yes>(f[0])()); break;
    case 1: reinterpret_cast<Tick>(f[1])(); break;
    case 2: reinterpret_cast<Tick>(f[2])(); break;
    case 3: put("= %d", reinterpret_cast<Name>(f[3])(out, int32_t(below(3) ? 0x104 : -4))); break;
    case 4: reinterpret_cast<Tick>(f[4])(); break;
    default: reinterpret_cast<Tick>(f[5])(); break;
    }
    put_state();
}
bool g_has_invitation;
Invitation g_posted;
}  // namespace

namespace d1 {
uint32_t native_language() { return put("PC language"), 6; }
const char* native_player_name() { return g_name; }
void native_app_tick() { put("app tick"); }
bool native_take_invitation(void* out, size_t size) {
    put("take %d", int(size));
    if (g_has_invitation) std::memcpy(out, &g_posted, sizeof g_posted);
    return g_has_invitation;
}
namespace engine::platform {
ABI uint8_t system_services_init_enhanced();
ABI void system_modules_unload_enhanced();
ABI void application_state_tick_enhanced();
ABI uint8_t user_name_enhanced(char*, int32_t);
ABI void language_init_enhanced();
ABI void network_events_tick_enhanced();
}  // namespace engine::platform
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {(void*)s_common_init, (void*)s_suspend_notification, (void*)s_is_loaded, (void*)s_unload, (void*)s_status,
                              (void*)s_declare, (void*)s_state, (void*)s_suspend_later, (void*)s_now, (void*)s_quitting, (void*)s_initial_user,
                              (void*)s_user_init, (void*)s_user_name, (void*)s_copy, (void*)s_param, (void*)s_np, (void*)s_receive,
                              (void*)s_online, (void*)s_tell, (void*)s_users, (void*)s_user, (void*)s_tell_user};
    return reinterpret_cast<uint64_t>(f[i]);
}
// 0: the same
int probe_faithful(const uint64_t* original, int which, uint64_t seed) {
    static void* const ours[] = {(void*)system_services_init, (void*)system_modules_unload, (void*)application_state_tick,
                                       (void*)user_name, (void*)language_init, (void*)network_events_tick};
    void* theirs[6];
    for (int i = 0; i < 6; ++i) theirs[i] = reinterpret_cast<void*>(original[i]);
    fresh(seed), run(which, theirs), g_first = g_log;
    fresh(seed), run(which, ours);
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed, int invited) {
    static void* const ours[] = {(void*)system_services_init_enhanced, (void*)system_modules_unload_enhanced, (void*)application_state_tick_enhanced,
                                       (void*)user_name_enhanced, (void*)language_init_enhanced, (void*)network_events_tick_enhanced};
    fresh(seed);
    g_has_invitation = invited;
    std::memset(&g_posted, 0x5a, sizeof g_posted);
    run(which, ours);
    if (invited && std::memcmp(&image_global<Invitation>(kInvitationSession), &g_posted, sizeof g_posted) != 0) put("WRONG SESSION");
    return g_log.c_str();
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
