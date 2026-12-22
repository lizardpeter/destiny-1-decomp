// The probe for verify_text_entry.py: engine/platform/text_entry.cpp and the enhanced overrides (P0096). Every call out
// is answered by a stand-in that logs it; the whole entry is compared after each run.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/system_service.h"
#include "engine/platform/text_entry.h"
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
alignas(16) TextEntry g_entry;
uint64_t g_now;
NativeTextEntry g_poll;
std::u16string g_typed;
void put_text(const char* what, const char16_t* s) {
    g_log += what;
    for (int i = 0; i < 0x100 && s[i]; ++i) g_log += " " + std::to_string(int(s[i]));
    g_log += '\n';
}

ABI int32_t s_status() {
    static const int32_t is[] = {0, 1, 1, 1, 2, 2, 3};
    return put("status"), is[below(7)];
}
ABI int32_t s_result(int32_t* r) {
    put("result %d %d %d %d", r[0], r[1], r[2], r[3]);
    r[0] = below(2) ? 0 : 1 + int32_t(below(2)), r[1] = int32_t(next());
    return below(4) ? 0 : -3;
}
ABI int32_t s_term() { return put("term"), int32_t(next()); }
ABI int32_t s_abort() { return put("abort"), below(2) ? 0 : -1; }
ABI int32_t s_init(const KeyboardDialog* d, const void* more) {
    put("init %d %d, text %d title %d hint %d", d == &g_entry.dialog, more == nullptr, d->text == g_entry.text, d->title == g_entry.request.title,
        d->hint == g_entry.request.hint);
    return below(3) ? 0 : -1;
}
ABI int32_t s_user(int32_t* u) { return put("user %d", *u), below(3) ? (*u = 0x55, 0) : -1; }
ABI int32_t s_system(SystemStatus* s) {
    uint32_t set = 0;
    for (size_t i = 0; i < sizeof *s; ++i) set += reinterpret_cast<uint8_t*>(s)[i] != 0;
    put("system status %u", set);
    s->background = uint8_t(below(2) * 3), s->system_ui = uint8_t(next());
    return 0;
}
ABI uint64_t s_ms() { return put("ms"), g_now += below(3); }
ABI void s_deliver(TextEntry* e, const char16_t* text, uint8_t* taken) {
    put("deliver %d %d", e == &g_entry, *taken);
    put_text("text", text);
    *taken = uint8_t(below(3) ? 1 + below(255) : 0);
}
ABI uint8_t s_show(TextEntry* e) { return put("show again %d", e == &g_entry), 1; }

using Tick = ABI void (*)(TextEntry*);
using Show = ABI uint8_t (*)(TextEntry*);
void fresh(uint64_t seed) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    for (size_t i = 0; i < sizeof g_entry; ++i) reinterpret_cast<uint8_t*>(&g_entry)[i] = uint8_t(next());
    g_entry.request.kind = uint32_t(below(4));
    g_entry.request.max = below(3) ? uint32_t(below(0x102)) : uint32_t(next());
    if (below(2)) g_entry.request.title[below(0x40)] = 0;  // (else it fills its field)
    if (below(2)) g_entry.request.hint[below(0x40)] = 0;
    g_entry.text[below(0x100)] = 0;
    g_entry.open = below(6) ? uint8_t(1 + below(255)) : 0;
    g_entry.closing = below(3) ? uint8_t(1 + below(255)) : 0;
    g_now = 1'000'000;
    g_entry.covered_at = g_now - 1998 - below(6);
    if (below(5) == 0) g_entry.covered_at = 0;
    image_global<uint8_t>(0x026553a8) = uint8_t(below(2) * 7);
    image_global<uint64_t>(0x026553b0) = g_now + below(4);
    g_poll = NativeTextEntry(below(3));
    g_typed.clear();
    for (uint64_t n = below(4) ? below(20) : 250 + below(20); n; --n) g_typed += char16_t(1 + below(0xffff));
}
void put_entry() {
    uint64_t h = 1;
    for (size_t i = 0; i < sizeof g_entry; ++i) h = (h ^ reinterpret_cast<uint8_t*>(&g_entry)[i]) * 0x100000001B3ull;
    put("entry %llx open %d closing %d", (unsigned long long)h, g_entry.open, g_entry.closing);
}
}  // namespace

namespace d1 {
void native_text_entry_open(const std::u16string& title, const std::u16string& hint, uint32_t max, bool password) {
    put("window %u %d", max, password);
    const auto same = [](const std::u16string& s, const char16_t* field) {
        size_t n = 0;
        while (n < 0x40 && field[n]) ++n;
        return s == std::u16string(field, n);
    };
    put("window text %d %d", same(title, g_entry.request.title), same(hint, g_entry.request.hint));
}
NativeTextEntry native_text_entry_poll(std::u16string& text) {
    put("poll %d", int(g_poll));
    if (g_poll == NativeTextEntry::kAccepted) text = g_typed;
    return g_poll;
}
void native_text_entry_close() { put("window close"); }
namespace engine::platform {
ABI void text_entry_tick_enhanced(TextEntry*);
ABI uint8_t text_entry_show_enhanced(TextEntry*);
ABI void text_entry_close_enhanced(TextEntry*);
}  // namespace engine::platform
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {(void*)s_status, (void*)s_result, (void*)s_term, (void*)s_abort, (void*)s_init, (void*)s_user, (void*)s_system,
                              (void*)s_ms, (void*)s_deliver, (void*)s_show};
    return reinterpret_cast<uint64_t>(f[i]);
}
int probe_faithful(const uint64_t* original, int which, uint64_t seed) {
    static void* const ours[] = {(void*)text_entry_tick, (void*)text_entry_show, (void*)text_entry_close};
    void* const both[] = {reinterpret_cast<void*>(original[which]), ours[which]};
    for (void* f : both) {
        g_first = g_log;
        fresh(seed);
        if (which == 1) put("= %d", reinterpret_cast<Show>(f)(&g_entry));
        else reinterpret_cast<Tick>(f)(&g_entry);
        put_entry();
    }
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed) {
    fresh(seed);
    const std::u16string typed = g_typed.substr(0, 0xff);
    if (which == 0) text_entry_tick_enhanced(&g_entry);
    if (which == 1) put("= %d", text_entry_show_enhanced(&g_entry));
    if (which == 2) text_entry_close_enhanced(&g_entry);
    put("max %u kind %u empty %d open %d", g_entry.request.max, g_entry.request.kind, g_entry.text[0] == 0, g_entry.open);
    put_text("typed", typed.c_str());
    return g_log.c_str();
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
