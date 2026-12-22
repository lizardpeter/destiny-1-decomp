// The probe for verify_system_dialog.py: engine/platform/system_dialog.cpp and the enhanced overrides (P0095). Every
// call out is answered by a stand-in that logs it, with the console's dialog parameters written out.
#include <csetjmp>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/system_dialog.h"
#include "native_system.h"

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
// 0: random, for the crash's progress; the stop's end
alignas(16) uint8_t g_progress[0x1900];
CrashProgress& progress() { return *reinterpret_cast<CrashProgress*>(g_progress); }
sigjmp_buf g_stop;
void trapped(int) { put("trap"), siglongjmp(g_stop, 1); }
constexpr char kText[] = "why it stopped";
const SystemMessage kMessages[2] = {{1, {}}, {2, {}}};
MessageScreen g_screen;
bool g_open;
uint32_t g_count;
void put_screen() { put("screen %d %u", g_screen.state, g_screen.count); }

ABI int32_t s_status() {
    static const int32_t is[] = {0, 1, 2, 3, 3};
    return put("dialog status"), is[below(5)];
}
ABI int32_t s_end() { return put("dialog end"), 0; }
ABI int32_t s_begin() { return put("dialog begin"), int32_t(next()); }
ABI int32_t s_open(const MessageDialog* d) {
    const auto* const bytes = reinterpret_cast<const uint8_t*>(d);
    uint32_t zeros = 0;  // (everything that isn't a field below)
    for (uint32_t i = 0; i < sizeof *d; ++i)
        if (!(i < 8 || (i >= 0x2c && i < 0x3c) || (i >= 0x40 && i < 0x48) || (i >= 0x50 && i < 0x5c))) zeros += bytes[i] != 0;
    put("dialog open %llx %d %llx mode %d user %x, %u set", (unsigned long long)d->base_size,
        d->base_check == uint32_t(reinterpret_cast<uintptr_t>(d)) + 0xc0d1a109u, (unsigned long long)d->size, d->mode, d->user, zeros);
    if (d->system) put("system %d", static_cast<const SystemMessage*>(d->system)->type);
    if (d->text) {
        const auto* t = static_cast<const MessageText*>(d->text);
        uint32_t rest = 0;
        for (uint8_t b : t->rest) rest += b != 0;
        put("text %d '%s' %u", t->buttons, t->text, rest);
    }
    return below(3) ? 0 : -9;
}
ABI uint8_t s_current() { return put("current?"), uint8_t(below(5) ? 1 + below(255) : 0); }
ABI int32_t s_step() { return put("step?"), below(2) ? 8 : int32_t(below(12)); }
ABI void s_go(int32_t to) { put("go %d", to); }
ABI void s_next(int32_t to) { put("next %d", to); }
ABI uint8_t s_player(uint64_t* p) { return *p = 0x77, put("player"), 1; }
ABI int32_t s_user(uint64_t* p) { return put("user of %llx", (unsigned long long)*p), 0x4321; }

ABI void s_no_handler() { put("no handler"); }
ABI void s_log(int32_t level, const char* f, const char* phase, int32_t percent, const char* what) { put("log %d", level), put(f, phase, percent, what); }
ABI uint8_t s_file_open(void* f) { return put("file? %d", f == progress().file), uint8_t(below(2) ? 1 + below(255) : 0); }
ABI void s_time(int32_t kind, char* out, int32_t n) { put("time %d %d", kind, n), std::snprintf(out, size_t(n), "12:34"); }
ABI void s_file_print(void* f, const char* format, const char* time, const char* phase, int32_t percent, const char* what) {
    put("file %d", f == progress().file), put(format, time, phase, percent, what);
}
ABI void s_file_flush(void* f) { put("file flush %d", f == progress().file); }
ABI void s_draw(CrashProgress* p, const char* f, const char* phase, int32_t percent, const char* what) {
    put("draw %d %d", p == &progress(), p->waiting);
    if (!p->for_players) put(f, phase, percent, what);
    else put("%s", f);
}
ABI void s_submit_done() { put("submit done"); }
using Progress = ABI void (*)(CrashProgress*, int32_t, const char*);
using End = ABI void (*)();
using Tick = ABI void (*)(MessageScreen*);
using Show = ABI void (*)(const char*, uint8_t);
using Closed = ABI uint8_t (*)();
void run(int which, uint64_t seed, void* const* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    g_open = below(2);
    for (uint8_t& b : g_screen.unknown_00) b = uint8_t(next());
    const bool swap = below(2);
    g_screen.messages[0] = &kMessages[swap], g_screen.messages[1] = &kMessages[!swap];
    g_screen.state = int32_t(below(9) ? below(3) : below(6));
    g_screen.count = uint32_t(below(3));
    if (which == 1) g_screen.count = 1 + uint32_t(below(2));
    g_count = g_screen.count;
    switch (which) {
    case 0: reinterpret_cast<Tick>(f[0])(&g_screen); break;
    case 1: reinterpret_cast<Tick>(f[1])(&g_screen); break;
    case 2: reinterpret_cast<Show>(f[2])(kText, uint8_t(below(2) ? next() : 0)); break;
    case 3: put("= %d", reinterpret_cast<Closed>(f[3])()); break;
    case 4:
        if (sigsetjmp(g_stop, 1) == 0) reinterpret_cast<End>(f[4])();
        break;
    default: {
        for (uint8_t& b : g_progress) b = uint8_t(next());
        CrashProgress& p = progress();
        p.phase = uint32_t(below(7)), p.failed = uint8_t(below(2) * 3);
        p.drawing = uint8_t(below(4) * 5), p.on_screen = uint8_t(below(4) * 7), p.for_players = uint8_t(below(2) * 9);
        if (below(4) == 0) p.background = 0;
        if (below(2)) p.waiting = -1;
        image_global<uint8_t>(kCrashScreen) = uint8_t(below(4) * 3);
        reinterpret_cast<Progress>(f[5])(&p, int32_t(below(101)), below(2) ? "writing" : nullptr);
        uint64_t h = 1;
        for (uint8_t b : g_progress) h = (h ^ b) * 0x100000001B3ull;
        put("progress %llx", (unsigned long long)h);
    }
    }
    put_screen();
}
ABI void s_show(MessageScreen* s) { put("show %d %u", s == &g_screen, s->count), s->state = int32_t(below(3)); }
}  // namespace

namespace d1 {
void native_message_show(const std::string& text) { put("window '%s'", text.c_str()); }
bool native_message_open() { return put("window open?"), g_open; }
void native_stop(const char* reason) { put("stop for %d", reason == &image_global<const char>(kStopReason)), siglongjmp(g_stop, 1); }
void native_stop_message_show(const char* text) { put("stop window '%s'", text); }
namespace engine::platform {
ABI void message_screen_tick_enhanced(MessageScreen*);
ABI void message_screen_show_enhanced(MessageScreen*);
ABI void stop_message_show_enhanced(const char*, uint8_t);
ABI uint8_t stop_message_closed_enhanced();
ABI void stop_end_enhanced();
ABI void crash_progress_enhanced(CrashProgress*, int32_t, const char*);
}  // namespace engine::platform
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {(void*)s_status, (void*)s_end, (void*)s_begin, (void*)s_open, (void*)s_current, (void*)s_step,
                              (void*)s_go, (void*)s_next, (void*)s_player, (void*)s_user, (void*)s_show, (void*)s_no_handler, (void*)s_log, (void*)s_file_open,
                              (void*)s_time, (void*)s_file_print, (void*)s_file_flush, (void*)s_draw, (void*)s_submit_done};
    return reinterpret_cast<uint64_t>(f[i]);
}
int probe_faithful(const uint64_t* original, int which, uint64_t seed) {
    static void* const ours[] = {(void*)message_screen_tick, (void*)message_screen_show, (void*)stop_message_show, (void*)stop_message_closed,
                                 (void*)stop_end, (void*)crash_progress};
    std::signal(SIGILL, trapped);
    void* theirs[6];
    for (int i = 0; i < 6; ++i) theirs[i] = reinterpret_cast<void*>(original[i]);
    run(which, seed, theirs), g_first = g_log;
    run(which, seed, ours);
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed) {
    static void* const ours[] = {(void*)message_screen_tick_enhanced, (void*)message_screen_show_enhanced, (void*)stop_message_show_enhanced,
                                 (void*)stop_message_closed_enhanced, (void*)stop_end_enhanced, (void*)crash_progress_enhanced};
    return run(which, seed, ours), g_log.c_str();
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
int probe_open() { return g_open; }
int probe_left() { return int(g_count - g_screen.count); }
}
