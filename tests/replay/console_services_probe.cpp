// The probe for verify_console_services.py: engine/platform/console_services.cpp and the enhanced overrides (P0106). Every
// call out is answered by a stand-in that logs it with what its pointers hold; the globals are compared after each run.
#include <sys/mman.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/console_services.h"
#include "native_system.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return (next() >> 8) % n; }
void fill(void* p, size_t n) {
    for (size_t i = 0; i < n; ++i) static_cast<uint8_t*>(p)[i] = uint8_t(next() >> 9);
}
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[512];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
unsigned long long hash(const void* p, size_t n) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull;
    return h;
}
uint8_t* g_memory;  // the toolkit's 128 MB
const char* where(const void* p) {
    static char texts[8][40];
    static int n;
    char* const t = texts[n++ & 7];
    const uint64_t off = reinterpret_cast<uint64_t>(p) - kImageBase;
    if (!p) return "null";
    if (p == g_memory) return "memory";
    if (off < 0x2a00000) return std::snprintf(t, 40, "image+%llx", (unsigned long long)off), t;
    return "stack";
}
const char* text_of(const ToolkitString& s) { return s.room >= 0x10 ? s.text : s.inside; }

ABI void* s_arena(uint32_t a, uint32_t b, uint32_t size, uint32_t c, const char* name, void* arena) {
    put("arena %x %x %x %x '%s' %s", a, b, size, c, name, where(arena));
    return g_memory;
}
ABI void s_arena_end(uint32_t a) { put("arena end %x", a & 0xffff); }
uint8_t g_title[0x90];
char g_id[0x40], g_kinds[3][8];
ABI const void* s_title() { return put("title"), g_title; }
ABI const void* s_kind(uint32_t kind) { return put("kind %x", kind), g_kinds[kind % 3]; }
ABI void s_register(const void* p, uint32_t kind) { put("register %d %x", int((static_cast<const char*>(p) - g_kinds[0]) / 8), kind); }
ABI const char* s_id() { return put("id"), g_id; }
ABI int32_t s_start(ToolkitSettings* s, uint32_t flag) {
    const bool clear = g_memory[0] == 0 && g_memory[kToolkitMemory / 2] == 0 && g_memory[kToolkitMemory - 1] == 0;
    int pending = 0;
    for (uint32_t i = 0; i < kNetworkEvents; ++i) pending += (&image_global<int32_t>(kPendingEvents))[i] != 0;
    put("start %x %x %x %s %s title %d event %s %llx %llx text '%s' %llx %llx memory %s %llx", flag & 0xff, s->unknown_00, s->unknown_02, where(s->out), where(s->err),
        !std::memcmp(s->title, g_title, sizeof g_title), where(s->event), (unsigned long long)s->unknown_b0[0], (unsigned long long)s->unknown_b0[1], text_of(s->text),
        (unsigned long long)s->text.size, (unsigned long long)s->text.room, where(s->memory), (unsigned long long)s->memory_size);
    put(" %llx %d %x, clear %d pending %d", hash(s->unknown_f8, sizeof s->unknown_f8), s->unknown_120, s->unknown_124, clear, pending);
    if (below(2)) s->text.text = g_id, s->text.room = 0xf + below(3);
    return int32_t(next());
}
ABI void s_string(ToolkitString* s, const char* text, uint64_t size) {
    put("string '%s' %llx: %llx %llx %x", text, (unsigned long long)size, (unsigned long long)s->size, (unsigned long long)s->room, uint8_t(s->inside[0]));
    s->text = g_id, s->size = size, s->room = 0xf + below(3);
    if (s->room < 0x10) std::snprintf(s->inside, sizeof s->inside, "%s", text);
}
ABI void s_text(const ToolkitString* s) { put("text '%.15s'", text_of(*s)); }
ABI void s_delete(void* p) { put("delete %d", p == g_id); }
#define CALLED(name, text) \
    ABI int32_t name() { return put(text), int32_t(next()); }
CALLED(s_stop, "stop") CALLED(s_no_plus, "no plus") CALLED(s_store_end, "store end") CALLED(s_store_init, "store init") CALLED(s_profile_end, "profile end")
CALLED(s_profile_init, "profile init") CALLED(s_error_end, "error end")
ABI int32_t s_plus(void* f, void* context) { return put("plus %s %s", where(f), where(context)), 0; }
ABI int32_t s_presence(void* f, void* context) { return put("presence %s %s", where(f), where(context)), 0; }
int32_t status() { return below(3) ? 3 : int32_t(below(5)); }
ABI int32_t s_store_status() { return put("store status"), status(); }
ABI int32_t s_profile_status() { return put("profile status"), status(); }
ABI int32_t s_error_status() { return put("error status"), status(); }
ABI int32_t s_store_result(int32_t* r) { return put("store result"), *r = below(8) ? int32_t(below(5)) : int32_t(next()), 0; }
ABI uint8_t s_used() { return put("used"), below(3) == 0; }
ABI int32_t s_user(int32_t* u) {
    if (below(6) == 0) return put("no user %d", *u == -1), *u = 0, int32_t(next() | 1);
    return put("user"), *u = int32_t(next()), 0;
}
void parameter(const uint8_t* p, int size) {
    for (int i = 0; i < size; i += 4) {
        uint32_t v;
        std::memcpy(&v, p + i, 4);
        if (i == 0x2c) v -= uint32_t(reinterpret_cast<uint64_t>(p));
        if (v && !(size == 0x80 && (i == 0x40 || i == 0x44))) put(" +%x %x", i, v);
    }
}
ABI int32_t s_store_open(const uint8_t* p) {
    const char* const* targets;
    std::memcpy(&targets, p + 0x40, 8);
    put("store open %s '%.20s'", targets ? where(targets[0]) : "", targets ? targets[0] : ""), parameter(p, 0x80);
    return below(2) ? 0 : int32_t(next() | 1);
}
ABI int32_t s_profile_open(const uint8_t* p) {
    put("profile open"), parameter(p, 0x40), put(" of '%.20s' %llx", reinterpret_cast<const char*>(p + 0x40), hash(p + 0x54, 0x2c));
    return int32_t(next());
}
ABI void s_look(void* t, const void* request) { put("look %s %llx", where(t), hash(request, 0x42)); }
ABI void s_run(void* t) { put("run %s", where(t)); }
ABI uint8_t s_running(void* t) { return put("running %s", where(t)), below(3) == 0; }
ABI uint8_t s_succeeded(void* t) { return put("succeeded %s", where(t)), below(4) ? 1 : 0; }
ABI int32_t s_code(void* t) { return put("code of %s", where(t)), int32_t(next()); }
ABI void s_event(uint32_t kind) { put("event %x", kind); }
ABI void s_unlisten(void* f) { put("unlisten %s", where(f)); }
ABI void s_online_id(const PlayerIdentity* p, OnlineId* id) { put("online id %llx", hash(p, sizeof *p)), std::memcpy(id, p, 0x14); }
ABI void s_overrun() { put("stack overrun"); }

struct Patch {
    uint32_t va;
    void* fn;
};
const Patch kPatches[] = {
    {0xaf600, (void*)s_arena}, {0xaf8f0, (void*)s_arena_end}, {0x296240, (void*)s_title}, {0x296250, (void*)s_kind}, {0xf8fff0, (void*)s_register},
    {0x296270, (void*)s_id}, {0xf8fe10, (void*)s_start}, {0x100b3d0, (void*)s_string}, {0xf90000, (void*)s_text}, {0x12aaa40, (void*)s_delete},
    {0xf8ff50, (void*)s_stop}, {0x12ab6e0, (void*)s_no_plus}, {0x12ab6c0, (void*)s_plus}, {0x12ab6d0, (void*)s_presence}, {0x12ab630, (void*)s_store_status},
    {0x12ab640, (void*)s_store_result}, {0x12ab580, (void*)s_store_end}, {0x12ab650, (void*)s_store_init}, {0x12ab660, (void*)s_store_open},
    {0x12ab800, (void*)s_used}, {0x12aac40, (void*)s_user}, {0x2b5670, (void*)s_look}, {0x23afb0, (void*)s_run}, {0x23a180, (void*)s_running},
    {0x23a1a0, (void*)s_succeeded}, {0x71db0, (void*)s_code}, {0x2949c0, (void*)s_event}, {0x2946f0, (void*)s_unlisten}, {0x2b8460, (void*)s_online_id},
    {0x12abbb0, (void*)s_profile_end}, {0x12abbc0, (void*)s_profile_status}, {0x12abbd0, (void*)s_error_status}, {0x12abbe0, (void*)s_error_end},
    {0x12abc10, (void*)s_profile_init}, {0x12abc20, (void*)s_profile_open}, {0x12aa7f0, (void*)s_overrun}, {0x12aa7c0, (void*)std::memcpy},
    {0x12aa980, (void*)std::memset}, {0x12aa810, (void*)std::strlen},
};

void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + uint64_t(which);
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    if (!g_memory) g_memory = static_cast<uint8_t*>(mmap(nullptr, kToolkitMemory, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (which == 0) g_memory[0] = g_memory[kToolkitMemory / 2] = g_memory[kToolkitMemory - 1] = 1;
    fill(g_title, sizeof g_title);
    const uint64_t length = below(0x20);
    std::memset(g_id, 0, sizeof g_id);
    for (uint64_t i = 0; i < length; ++i) g_id[i] = char('a' + below(26));
    Store& s = store();
    fill(&s, sizeof s);
    s.step = uint32_t(below(7));
    for (char* t : {s.look.product, s.look.offer, s.request.product, s.request.category}) t[0x10] = 0;
    if (below(2)) s.request.category[0] = 0;
    if (below(2)) s.look.owned = 0;
    fill(&image_global<uint8_t>(kPendingEvents - 4), 4 * kNetworkEvents + 8);
    image_global<uint16_t>(kToolkitArena) = uint16_t(next());
    for (uint64_t va : {0x01a1f300, 0x01a1f308}) image_global<uint64_t>(va) = kImageBase + va * 2 - 0x2000000;
    StoreRequest request;
    fill(&request, sizeof request);
    PlayerIdentity player;
    fill(&player, sizeof player);
    if (which <= 2 || which == 5 || which == 6) reinterpret_cast<ABI void (*)()>(f)();
    else if (which == 7) put("= %x", reinterpret_cast<ABI int32_t (*)(uint64_t, PlayerIdentity)>(f)(next(), player));
    else reinterpret_cast<ABI void (*)(const StoreRequest*)>(f)(&request);
    int pending = 0;
    for (uint32_t i = 0; i < kNetworkEvents; ++i) pending += (&image_global<int32_t>(kPendingEvents))[i] != 0;
    put("pending %llx %d, %x", hash(&image_global<uint8_t>(kPendingEvents - 4), 4 * kNetworkEvents + 8), pending, (&image_global<int32_t>(kPendingEvents))[kSignInChanged]);
    put("arena %x, store %llx", image_global<uint16_t>(kToolkitArena), hash(&s, sizeof s));
    put("store step %x result %x code %x", s.step, s.result, s.code);
}
}  // namespace

namespace d1 {
void native_message_show(const std::string& text) { put("PC message '%s'", text.c_str()); }
namespace engine::platform {
ABI void toolkit_start_enhanced();
ABI void toolkit_stop_enhanced();
ABI void store_tick_enhanced();
ABI void store_open_enhanced(const StoreRequest*);
ABI void store_open_code_enhanced(const StoreRequest*);
ABI void profile_dialog_shutdown_enhanced();
ABI void console_dialogs_tick_enhanced();
ABI int32_t profile_dialog_open_enhanced(uint64_t, PlayerIdentity);
}  // namespace engine::platform
}  // namespace d1

extern "C" {
uint32_t probe_patch(int i, uint64_t* fn) {
    if (i >= int(sizeof kPatches / sizeof *kPatches)) return 0;
    return *fn = reinterpret_cast<uint64_t>(kPatches[i].fn), kPatches[i].va;
}
int probe_faithful(uint64_t original, int which, uint64_t seed) {
    static void* const ours[] = {(void*)toolkit_start, (void*)toolkit_stop, (void*)store_tick, (void*)store_open, (void*)store_open_code, (void*)profile_dialog_shutdown,
                                 (void*)console_dialogs_tick, (void*)profile_dialog_open};
    run(which, seed, reinterpret_cast<void*>(original)), g_first = g_log;
    run(which, seed, ours[which]);
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed) {
    static void* const ours[] = {(void*)toolkit_start_enhanced, (void*)toolkit_stop_enhanced, (void*)store_tick_enhanced, (void*)store_open_enhanced,
                                 (void*)store_open_code_enhanced, (void*)profile_dialog_shutdown_enhanced, (void*)console_dialogs_tick_enhanced,
                                 (void*)profile_dialog_open_enhanced};
    return run(which, seed, ours[which]), g_log.c_str();
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
