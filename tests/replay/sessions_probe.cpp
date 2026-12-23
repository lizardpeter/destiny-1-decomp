// The probe for verify_sessions.py: engine/platform/sessions.cpp and the enhanced overrides (P0102, P0121). Every call out is
// answered by a stand-in that logs it with what its pointers hold; the globals are compared after each run.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/sessions.h"
#include "native_invitations.h"
#include "native_sessions.h"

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
std::string g_log, g_first, g_before;  // g_before: what a session function was given, for the checks of the PC's
void put(const char* f, ...) {
    char b[1024];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
unsigned long long hash(const void* p, size_t n) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull;
    return h;
}

alignas(16) InvitationGlobals g_invitations;
alignas(16) WebUsers g_users;
alignas(16) WebLibrary g_library;
alignas(16) uint8_t g_params[0x400];  // what the caller owns
const char* where(const void* p) {
    static char texts[8][40];
    static int n;
    char* const t = texts[n++ & 7];
    const auto a = reinterpret_cast<uint64_t>(p);
    const auto in = [&](const void* o, size_t size, const char* name) {
        const uint64_t off = a - reinterpret_cast<uint64_t>(o);
        return off < size ? (std::snprintf(t, 40, "%s+%llx", name, (unsigned long long)off), true) : false;
    };
    if (!p) return "null";
    if (in(&g_invitations, sizeof g_invitations, "invitations") || in(&g_users, sizeof g_users, "users") || in(&g_library, sizeof g_library, "library") ||
        in(g_params, sizeof g_params, "params") || in(&image_global<uint8_t>(0), 0x2a00000, "image"))
        return t;
    return "stack";
}

// ---- the log
ABI uint8_t s_level(uint32_t channel, uint32_t level) { return put("level %x %x", channel, level), below(3) ? 0x80 : 0; }
ABI int32_t s_acquire(uint64_t* g) { return put("acquire %s", where(g)), below(4) != 0; }
ABI void s_release(uint64_t* g) { put("release %s", where(g)), *reinterpret_cast<uint8_t*>(g) = 1; }
ABI int32_t s_site(const char* format) { return put("site '%s'", format), int32_t(next()); }
ABI int32_t s_format(char* line, const char* format, ...) {
    va_list a;
    va_start(a, format);
    const int n = std::vsnprintf(line, 0x140, format, a);
    va_end(a);
    return n;
}
ABI void s_line(int32_t site, const char* line) { put("line %x '%s'", site, line); }
ABI const char* s_keys_text(const SessionKeys* k) { return put("keys text %s", where(k)), "KEYS"; }
ABI const char* s_id_text(const SessionId* k) { return put("id text %s", where(k)), "ID"; }

// ---- who plays
ABI uint8_t s_account(uint64_t* a) { const uint8_t in = below(4) ? 1 : 0; return *a = next(), put("account = %d", in), in; }
ABI void s_identity(const uint64_t* a, PlayerIdentity* p) { put("identity %llx", (unsigned long long)*a), fill(p, sizeof *p); }
ABI void s_online_id(const PlayerIdentity* p, OnlineId* id) { put("online id %llx", hash(p, sizeof *p)), std::memcpy(id, p, 0x14); }
ABI void s_make_identity(PlayerIdentity* p, const void* online_id) { put("make identity %s %llx", where(p), hash(online_id, 0x14)), std::memset(p, 0x33, sizeof *p), std::memcpy(p, online_id, 0x14); }
ABI void s_no_identity(PlayerIdentity* p) { put("no identity %s", where(p)), std::memset(p, 0, sizeof *p); }
ABI void s_no_keys(SessionKeys* p) { put("no keys %s", where(p)), std::memset(p, 0, sizeof *p); }
ABI int32_t s_user(const uint64_t* a) { return put("user of %llx", (unsigned long long)*a), int32_t(next()); }

// ---- texts, ids and keys
ABI char* s_copy(char* to, const char* from, int64_t size) {
    put("copy %s '%.90s' %llx", where(to), from, (unsigned long long)size);
    int64_t i = 0;
    for (; i + 1 < size && from[i]; ++i) to[i] = from[i];
    return to[i] = 0, to;
}
ABI void s_utf8(const char16_t* text, char* out, int32_t size, int32_t* count) { put("utf8 %s %x %s", where(text), size, where(count)), std::strcpy(out, "a message"); }
ABI int32_t s_write_id(const SessionId* id, char* out, int32_t size) {
    put("write id %s %llx %x", where(id), hash(id, sizeof *id), size);
    return std::snprintf(out, 0x2d, "D1B-%08x-0000-0000-0000-000000000001", uint32_t(hash(id, sizeof *id))), 0x2a;
}
ABI uint8_t s_read_id(const char* text, SessionId* id) {
    put("read id '%s' %s", text, where(id));
    if (!below(5)) return 0;
    return std::memset(id, 0x77, sizeof *id), g_before.back() = '1', 1;
}
ABI uint8_t s_zero(const void* p, uint64_t n) { const uint8_t zero = uint8_t(below(2)); return put("zero %s %llx = %d", where(p), (unsigned long long)n, zero), zero; }
ABI void s_unregister(SessionKeys* k) { put("unregister %s", where(k)); }
ABI uint8_t s_make_keys(SessionKeys* k) { return put("make keys %s", where(k)), below(4) ? 4 : 0; }
ABI uint8_t s_register(SessionKeys* k) { return put("register %s", where(k)), below(4) ? 8 : 0; }
ABI void s_name(char* name, char* status) {
    put("name %x %x", name[0], status[0]);
    for (char* t : {name, status}) {
        const uint64_t n = below(0x60);
        for (uint64_t i = 0; i < n; ++i) t[i] = char('a' + below(26));
        t[n] = 0;
    }
}
ABI void s_picture(const void** p, uint64_t* size) { put("picture"), *p = g_params + below(64), *size = next(); }

// ---- requests
#define REQUEST(name, text) \
    ABI void name(void* r) { put(text " %s", where(r)); }
#define ASKED(name, text, odds) \
    ABI uint8_t name(void* r) { return put(text " %s", where(r)), below(odds) ? 1 : 0; }  // (a true bool: the original flips its lowest bit)
REQUEST(s_end, "end") REQUEST(s_abort, "abort") REQUEST(s_end_data, "end data")
REQUEST(s_request, "request") REQUEST(s_request_data, "data request") REQUEST(s_json, "json") REQUEST(s_json_end, "json end") REQUEST(s_request_end, "request end")
ASKED(s_has_user, "has user", 3) ASKED(s_started, "started", 2) ASKED(s_succeeded, "succeeded", 4) ASKED(s_abort_join, "abort join", 2) ASKED(s_abort_make, "abort make", 2)
ABI uint8_t s_pending(void* r) { return put("pending %s", where(r)), below(8) == 0; }
ABI void v_end(SessionRequest* r) { put("function 0 %s", where(r)); }
ABI uint8_t v_pending(SessionRequest* r) { return put("function 2 %s", where(r)), below(3) == 0; }
ABI uint8_t v_succeeded(SessionRequest* r) { return put("function 4 %s", where(r)), below(2) ? 0x40 : 0; }
ABI void v_error(SessionRequest* r, SessionError* e) { put("function 5 %s", where(r)), e->code = int32_t(next()), e->console = int32_t(next()); }
ABI void v_other(SessionRequest*) { put("function other"); }
const void* const g_functions[6] = {(void*)v_end, (void*)v_other, (void*)v_pending, (void*)v_other, (void*)v_succeeded, (void*)v_error};

unsigned long long user(const OnlineId* u) { return hash(u, 0x14); }
ABI void s_for(void* r, const OnlineId* u) { put("for %s %llx", where(r), user(u)); }
ABI void s_for_invite(void* r, const OnlineId* u) { put("invite for %s %llx", where(r), user(u)); }
ABI void s_delete(void* r, const char* id) { put("delete %s '%s'", where(r), id); }
ABI void s_leave(void* r, const char* id, const OnlineId* u) { put("leave %s '%s' %llx", where(r), id, user(u)); }
ABI void s_join(void* r, const char* id) { put("join %s '%s'", where(r), id); }
ABI void s_create(void* r, const SessionInfo* i, const void* picture, uint64_t size, const SessionKeys* k, int32_t n) {
    put("create %s %llx %s %llx %s %x", where(r), hash(i, kSessionInfoSent), where(picture), (unsigned long long)size, where(k), n);
}
ABI void s_update(void* r, const char* id, const SessionInfo* i) { put("update %s '%s' %llx (%d)", where(r), id, hash(i, kSessionInfoSent), i->most_players); }
ABI uint8_t s_new_id(void* r, char* out) { return put("new id %s '%s'", where(r), out), std::snprintf(out, 0x2d, "NEW-%llx", (unsigned long long)below(1 << 20)), 1; }
ABI void s_get_invite(void* r, const OnlineId* u, const char* id, uint32_t members, int32_t language) { put("get invitation %s %llx '%s' %x %x", where(r), user(u), id, members & 0xff, language); }
ABI void s_get_info(void* r, const char* id, uint32_t members, int32_t language) { put("get session %s '%s' %x %x", where(r), id, members & 0xff, language); }
ABI void s_into(void* r, const OnlineId* u, void* to, int64_t size) { put("into %s %llx %s %llx", where(r), user(u), where(to), (unsigned long long)size); }
ABI void s_get_data(void* r, const char* id) { put("get data %s '%s'", where(r), id); }
ABI uint64_t s_size(void* r) { return put("size %s", where(r)), below(6) ? 0x4e : next(); }
ABI uint8_t s_read_invite(void* r, uint8_t* out) {
    put("read invitation %s %x %x %x %x %x", where(r), out[0xa], *reinterpret_cast<int32_t*>(out + 0x220), out[0x1724], out[0x1751], out[0x1791]);
    fill(out, 0x17e0);
    return below(4) ? 1 : 0;
}
ABI uint8_t s_read_info(void* r, SessionInfo* i) {
    int set = (i->name[0] != 0) + (i->status[0] != 0) + (i->names.count != 0) + (i->statuses.count != 0) + (i->member_count != 0);
    for (auto* t : {&i->names, &i->statuses})
        for (const LocalText& x : t->texts) set += x.text[0] != 0;
    put("read session %s %x", where(r), set);
    fill(i, sizeof *i);
    i->member_count = below(8) ? int32_t(1 + below(0x100)) : 0;
    return below(4) ? 1 : 0;
}

// ---- the engine's globals and events
ABI void s_global(void** slot, const char* name, uint64_t size, uint32_t align, int32_t tag, uint32_t kind, uint32_t a, uint32_t b, void* end) {
    put("global %s '%s' %llx %x %x %x %x %x %s", where(slot), name, (unsigned long long)size, align, tag, kind, a, b, where(end));
    *slot = size == sizeof g_invitations ? (void*)&g_invitations : size == sizeof g_users ? (void*)&g_users : (void*)&g_library;
}
ABI void s_global_end(void** slot) { put("global end %s", where(slot)); }
ABI void s_listen(void* f, uint64_t mask, uint64_t context) { put("listen %s %llx %llx", where(f), (unsigned long long)mask, (unsigned long long)context); }
ABI void s_unlisten(void* f) { put("unlisten %s", where(f)); }
ABI const void* s_invitation() { return put("invitation"), &image_global<uint8_t>(kInvitationSession); }
ABI void s_event_for(uint32_t kind, const uint64_t* account) { put("event %x for %llx", kind, (unsigned long long)*account); }
ABI void s_event(uint32_t kind) { put("event %x", kind); }
ABI void s_done(uint64_t session, uint32_t ok, uint32_t error) { put("done %llx %x %x", (unsigned long long)session, ok, error); }
ABI void s_invitation_read(InvitationGlobals* g, const uint64_t* account, const Invitation* i) {
    put("READ %s %llx %s", where(g), (unsigned long long)*account, where(i)), g->read = uint8_t(below(2)), g->usable = uint8_t(below(2));
}
ABI void s_invitation_check(InvitationGlobals* g) { put("CHECK %s", where(g)), g->read = uint8_t(below(3)), g->usable = uint8_t(below(3)); }

// ---- the invitation screen
int32_t dialog_status() { return below(2) ? 3 : int32_t(below(4)); }
ABI int32_t s_dialog_update() { return put("dialog update"), dialog_status(); }
ABI int32_t s_dialog_status() { return put("dialog status"), dialog_status(); }
ABI int32_t s_dialog_result(int32_t* r) {
    int set = 0;
    for (int i = 0; i < 14; ++i) set += r[i] != 0;
    put("dialog result %x", set);
    return r[2] = below(3) ? 0 : int32_t(next()) | 1, r[3] = int32_t(below(2)), 0;
}
ABI int32_t s_dialog_end() { return put("dialog end"), 0; }
ABI int32_t s_dialog_init() { return put("dialog init"), 0; }
ABI int32_t s_dialog_open(const uint8_t* p) {
    const auto word = [](const uint8_t* q, int at) { uint32_t v; return std::memcpy(&v, q + at, 4), v; };
    const uint8_t* s;
    std::memcpy(&s, p + 0x48, 8);
    put("dialog open magic %x", word(p, 0x2c) - uint32_t(reinterpret_cast<uint64_t>(p)));
    for (int i = 0; i < 0x90; i += 4)
        if (i != 0x2c && i != 0x48 && i != 0x4c && word(p, i)) put(" +%x %x", i, word(p, i));
    const char* t[2];
    const OnlineId* to;
    std::memcpy(t, s, 16), std::memcpy(&to, s + 0x18, 8);
    put(" '%s' '%s' %llx", t[0], t[1], user(to));
    for (int i = 0x10; i < 0x40; i += 4)
        if (i != 0x18 && i != 0x1c && word(s, i)) put(" send +%x %x", i, word(s, i));
    return 0;
}

// ---- the web request library
int32_t result() { return below(3) ? int32_t(below(1000)) : int32_t(next() | 0x80000000u); }
ABI int32_t s_pool(const char* name, int32_t size, int32_t flags) { return put("pool '%s' %x %x", name, size, flags), result(); }
ABI int32_t s_ssl(uint64_t size) { return put("ssl %llx", (unsigned long long)size), result(); }
ABI int32_t s_http(int32_t pool, int32_t ssl, uint64_t size) { return put("http %x %x %llx", pool, ssl, (unsigned long long)size), result(); }
ABI int32_t s_web(int32_t http, uint64_t size) { return put("web %x %llx", http, (unsigned long long)size), result(); }
ABI int32_t s_filter_end(int32_t l, int32_t f) { return put("filter end %x %x", l, f), result(); }
ABI int32_t s_handle_end(int32_t l, int32_t f) { return put("handle end %x %x", l, f), result(); }
#define END(name, text) \
    ABI int32_t name(int32_t id) { return put(text " %x", id), result(); }
END(s_web_end, "web end") END(s_http_end, "http end") END(s_ssl_end, "ssl end") END(s_pool_end, "pool end")
ABI void s_error(int32_t e) { put("error %x", e); }
ABI uint32_t s_heap(uint32_t a, uint64_t size, uint32_t b, const char* name) { return put("heap %x %llx %x '%s'", a, (unsigned long long)size, b, name), uint32_t(next()); }
ABI void s_heap_end(uint32_t h) { put("heap end %x, lock %x", h & 0xffff, image_global<int32_t>(kWebHeapLock)); }
int g_yields;
ABI void s_yield() {
    put("yield");
    if (++g_yields == 3) image_global<int32_t>(kWebHeapLock) = 0;
}
ABI void s_overrun() { put("stack overrun"); }

struct Patch {
    uint32_t va;
    void* fn;
};
const Patch kPatches[] = {
    {0xe4d70, (void*)s_level}, {0x12aa7d0, (void*)s_acquire}, {0x12aa7e0, (void*)s_release}, {0xe4a10, (void*)s_site}, {0x1008290, (void*)s_format},
    {0xe4aa0, (void*)s_line}, {0x2ea0f0, (void*)s_keys_text}, {0x2e9f90, (void*)s_id_text}, {0x244ee0, (void*)s_account}, {0x2447a0, (void*)s_identity},
    {0x2b8460, (void*)s_online_id}, {0x2b8580, (void*)s_make_identity}, {0x2b8260, (void*)s_no_identity}, {0x2e93e0, (void*)s_no_keys},
    {0x245ef0, (void*)s_user}, {0x65030, (void*)s_copy}, {0x66250, (void*)s_utf8}, {0x2e9a70, (void*)s_write_id}, {0x2e9b10, (void*)s_read_id},
    {0x5ce00, (void*)s_zero}, {0x2e8c90, (void*)s_unregister}, {0x2e8b90, (void*)s_make_keys}, {0x2e8c80, (void*)s_register}, {0x2f1e70, (void*)s_name},
    {0x2bc830, (void*)s_picture}, {0x2ba080, (void*)s_end}, {0x2ba270, (void*)s_abort}, {0x2ba150, (void*)s_end_data}, {0x2c15c0, (void*)s_request},
    {0x2c1f80, (void*)s_request_data}, {0xf92fc0, (void*)s_json}, {0xf928c0, (void*)s_json_end}, {0x2c1650, (void*)s_request_end}, {0x2ba070, (void*)s_has_user},
    {0x2ba090, (void*)s_started}, {0x2ba0b0, (void*)s_succeeded}, {0x2ba0a0, (void*)s_pending}, {0x2bd340, (void*)s_abort_join}, {0x2beb90, (void*)s_abort_make},
    {0x2bc910, (void*)s_for}, {0x2ba060, (void*)s_for_invite}, {0x2bcb10, (void*)s_delete}, {0x2bca90, (void*)s_leave}, {0x2bd2c0, (void*)s_join},
    {0x2bd350, (void*)s_create}, {0x2bec30, (void*)s_update}, {0x2bebc0, (void*)s_new_id}, {0x2ba1a0, (void*)s_get_invite}, {0x2bcb90, (void*)s_get_info},
    {0x2bca10, (void*)s_into}, {0x2bd1a0, (void*)s_get_data}, {0xb2020, (void*)s_size}, {0x2ba280, (void*)s_read_invite}, {0x2bcc70, (void*)s_read_info},
    {0x23e010, (void*)s_global}, {0x23e240, (void*)s_global_end}, {0x2946c0, (void*)s_listen}, {0x2946f0, (void*)s_unlisten}, {0x2956c0, (void*)s_invitation},
    {0x294a00, (void*)s_event_for}, {0x2949c0, (void*)s_event}, {0x12ab7a0, (void*)s_dialog_update}, {0x12ab7b0, (void*)s_dialog_result},
    {0x12ab7c0, (void*)s_dialog_status}, {0x12ab7d0, (void*)s_dialog_end}, {0x12ab7e0, (void*)s_dialog_init}, {0x12ab7f0, (void*)s_dialog_open},
    {0x12ab820, (void*)s_pool}, {0x12ab830, (void*)s_ssl}, {0x12ab840, (void*)s_http}, {0x12ab850, (void*)s_web}, {0x12ab860, (void*)s_filter_end},
    {0x12ab870, (void*)s_handle_end}, {0x12ab880, (void*)s_web_end}, {0x12ab890, (void*)s_http_end}, {0x12ab8a0, (void*)s_ssl_end}, {0x12ab8b0, (void*)s_pool_end},
    {0x8e8a0, (void*)s_error}, {0xb0c70, (void*)s_heap}, {0xb0d70, (void*)s_heap_end}, {0xf7680, (void*)s_yield}, {0x12aa7f0, (void*)s_overrun},
    {0x12aa7c0, (void*)std::memcpy}, {0x12aa980, (void*)std::memset},
};
const Patch kTickPatches[] = {{0x2b4600, (void*)s_invitation_read}, {0x2b4af0, (void*)s_invitation_check}};  // the two the tick calls, for its cases

void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + uint64_t(which);
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    const bool made = which == 6 || which == 14;  // by the function itself
    fill(&g_invitations, sizeof g_invitations), fill(&g_users, sizeof g_users), fill(&g_library, sizeof g_library), fill(g_params, sizeof g_params);
    for (uint8_t* const flag : {&g_invitations.read, &g_invitations.usable, &g_invitations.reading, &g_invitations.dialog.open, &g_invitations.dialog.sent,
                                &g_invitations.asked})
        *flag = below(2) ? uint8_t(1 + below(3)) : 0;
    g_invitations.session[kSessionIdText - 1] = 0;
    if (below(2)) g_invitations.invitation.bytes[0x70] &= 0xfe;
    if (below(4) == 0) g_invitations.invitation.bytes[0x78] = 0;
    g_invitations.found.from_session = int32_t(below(2));
    for (int at : {0, 0x30}) {
        const uint64_t n = below(0x2f);
        for (uint64_t i = 0; i < n; ++i) g_invitations.invitation.bytes[at + i] = uint8_t('A' + below(26));
        g_invitations.invitation.bytes[at + n] = 0;
    }
    for (int32_t* const id : {&g_library.filter, &g_library.handle}) *id = below(2) ? int32_t(below(100)) : -1 - int32_t(below(5));
    image_global<void*>(kInvitationGlobals) = made ? nullptr : &g_invitations;
    image_global<void*>(kWebUsers) = made ? nullptr : &g_users;
    image_global<void*>(kWebLibrary) = made ? nullptr : &g_library;
    fill(&image_global<uint8_t>(kInvitationSession), sizeof(Invitation));
    fill(&image_global<uint8_t>(kWebFunctions), 96);
    for (uint64_t va = 0x01a1f320; va <= 0x01a1f368; va += 8) image_global<uint64_t>(va) = va * 3;
    image_global<uint32_t>(kWebHeap) = uint32_t(next());
    image_global<int32_t>(kWebHeapLock) = below(3) == 0 ? int32_t(1 + below(5)) : 0;
    g_yields = 0;
    static const int32_t kTag = 0x1234;
    for (uint64_t tag : {0x01911630, 0x01912130, 0x01912120}) image_global<const int32_t*>(tag) = below(2) ? &kTag : nullptr;

    auto* const names = &image_global<const char*>(kSessionWorkNames);
    static const char* const kNames[6] = {"none", "create", "delete", "update", "join", "leave"};
    for (int i = 0; i < 6; ++i) names[i] = kNames[i];
    SessionGlobals& s = session_globals();
    fill(&s, 0x0266f098 - kSessionGlobals);
    for (uint64_t site = 0x0266ef68; site < 0x0266f098; site += 0x10) image_global<uint8_t>(site + 8) = below(2) ? 0 : 1;
    for (auto* r : {&s.create, &s.remove, &s.join, &s.leave, &s.update}) r->functions = g_functions;
    s.work = uint32_t(below(6));
    SessionRequest* const requests[] = {nullptr, &s.create, &s.remove, &s.update, &s.join, &s.leave};
    s.request = requests[s.work];
    s.done = below(3) ? nullptr : s_done;
    if (below(3)) s.done_error = 0;
    s.callback = below(5) ? s_done : nullptr;
    auto* const keys = reinterpret_cast<SessionKeys*>(g_params + 0x14);
    s.keys = keys;

    uint64_t account = next();
    const auto n = int32_t(below(10));
    const auto flag = [&] { return uint32_t(below(2) ? below(256) | 0xabcd00 : 0xabcd00); };  // (only its byte counts)
    const uint32_t host = flag(), online = flag();
    const auto kind = int32_t(below(4));
    char given[128];
    const auto invited_by = [] {  // (as an online id)
        char id[0x14] = {};
        std::memcpy(id, g_invitations.invitation.bytes + 0x78, 0x10);
        return (unsigned long long)hash(id, sizeof id);
    };
    const uint32_t event = below(4) ? uint32_t(kInvitation) : uint32_t(below(0x40));
    std::snprintf(given, sizeof given, "%x %d %x %x %x %x %x %x %x %d %d %llx 0", uint32_t(n), kind, host & 0xff, online & 0xff, s.work, uint32_t(s.session), event, g_invitations.asked, g_invitations.reading,
                  g_invitations.dialog.open, (g_invitations.invitation.bytes[0x70] & 1) && g_invitations.invitation.bytes[0x78], invited_by()), g_before = given;
    SessionDone* const done = below(8) ? s_done : nullptr;
    const auto as = [&]<class F>(F*) { return reinterpret_cast<F*>(f); };
    using U = uint32_t;
    if (which == 0) as((ABI void (*)(int32_t, U, U, SessionKeys*, SessionDone*)) nullptr)(n, host, online, keys, done);
    if (which == 1 || which == 6 || which == 7 || which == 10 || which == 15) as((ABI void (*)()) nullptr)();
    if (which == 2) as((ABI void (*)(int32_t, int32_t, U, U, SessionKeys*, SessionDone*)) nullptr)(n, kind, host, online, keys, done);
    if (which == 3 || which == 4) as((ABI void (*)(int32_t)) nullptr)(n);
    if (which == 5) {
        auto* const m = reinterpret_cast<ManagedSession*>(g_params);
        if (below(4)) m->flags |= 3;
        auto* const p = reinterpret_cast<SessionPlayers*>(g_params + 0x100);
        p->private_slots = int32_t(below(20)) - 4, p->public_slots = int32_t(below(20));
        if (below(2))
            for (auto& x : p->players) x.flags &= 0xfffe;
        as((ABI void (*)(int32_t, const ManagedSession*, SessionDone*, const SessionPlayers*)) nullptr)(n, m, done, p);
    }
    if (which == 8) as((ABI void (*)(uint64_t, U)) nullptr)(next(), event);
    if (which == 9) as((ABI void (*)(InvitationGlobals*, const uint64_t*, const Invitation*)) nullptr)(&g_invitations, &account, &g_invitations.invitation);
    if (which == 11) as((ABI void (*)(InvitationGlobals*)) nullptr)(&g_invitations);
    if (which == 12) {
        auto* const player = reinterpret_cast<char*>(g_params + 0x200);
        for (int i = 0; i < 0x14; ++i) player[i] = char('a' + below(26));
        player[3 + below(14)] = 0;
        if (below(2)) player[1 + below(17)] = '@';
        as((ABI void (*)(InvitationDialog*, const uint64_t*, const void*, const SessionKeys*, const void*)) nullptr)(&g_invitations.dialog, &account, player, keys,
                                                                                                                  g_params + 0x300);
    }
    if (which == 13) put("= %x", as((ABI uint8_t (*)()) nullptr)());
    if (which == 14) as((ABI void (*)(void* const*)) nullptr)(below(2) ? reinterpret_cast<void* const*>(g_params) : nullptr);

    put("invitations %llx, dialog %x %x, read %x %x %x, asked %x %x, taken %d", hash(&g_invitations, sizeof g_invitations), g_invitations.dialog.open, g_invitations.dialog.sent,
        g_invitations.read, g_invitations.usable, g_invitations.reading, g_invitations.asked, g_invitations.asked_signed_out,
        !std::memcmp(&g_invitations.invitation, &image_global<uint8_t>(kInvitationSession), sizeof(Invitation)));
    const uint8_t none[0x7e] = {};
    put("found for them %d from %x, player %d keys %d", g_invitations.found.account == account, g_invitations.found.from_session,
        std::memcmp(&g_invitations.found.player, none, 0x30) != 0, std::memcmp(&g_invitations.found.keys, none, 0x4e) != 0);
    put("web %llx %llx %llx, heap %x lock %x, params %llx", hash(&g_users, sizeof g_users), hash(&g_library, sizeof g_library),
        hash(&image_global<uint8_t>(kWebFunctions), 96), image_global<uint32_t>(kWebHeap), image_global<int32_t>(kWebHeapLock), hash(g_params, sizeof g_params));
    put("sessions %llx", hash(&s, 0x0266f098 - kSessionGlobals));
    put("work %x request %s session %x callback %d, done %d %x %x", s.work, where(s.request), s.session, s.callback == s_done, s.done == s_done, s.done_session, s.done_error);
}
}  // namespace

// ------------------------------------------------------------------ the PC's side
namespace d1 {
namespace {
NativeSessionState state() {
    static constexpr NativeSessionState kStates[] = {NativeSessionState::kNone, NativeSessionState::kWaiting, NativeSessionState::kDone, NativeSessionState::kDone, NativeSessionState::kFailed};
    const auto s = kStates[below(5)];
    return put("PC state %d", int(s)), s;
}
}  // namespace
void native_session_host(const uint8_t (&keys)[kNativeSessionKeys]) { put("PC host %d", !std::memcmp(keys, g_params + 0x14, sizeof keys)); }
void native_session_join(const char* id) { put("PC join '%s'", id); }
void native_session_leave(const char* id) { put("PC leave '%s'", id); }
NativeSessionState native_session_poll(std::string& id) { return id = "PC-ID", state(); }
void native_session_cancel() { put("PC cancel"); }
void native_session_find(const char* id) { put("PC find '%s'", id); }
NativeSessionState native_session_found(NativeFoundSession& found) {
    static const char* const kPlayers[] = {"Guardian", "a", "sixteen_letters_"};
    const char* const player = kPlayers[below(3)];
    found.player = player;
    for (size_t i = 0; i < sizeof found.keys; ++i) found.keys[i] = uint8_t(i + 1);
    char padded[0x14] = {};
    std::memcpy(padded, player, std::strlen(player));
    put("PC found %llx", hash(padded, sizeof padded));
    return state();
}
void native_session_find_cancel() { put("PC find cancel"); }
void native_invitation_send(const std::string& to, const std::string& session) {
    put("PC invite '%s'%s into '%s'", to.c_str(), to.size() == std::strlen(to.c_str()) ? "" : " and more", session.c_str());
}
NativeSessionState native_invitation_sent() { return put("PC invited"), state(); }
void native_invitations_tick() { put("PC invitations"); }
namespace engine::platform {
ABI void session_remove_enhanced(int32_t, uint8_t, uint8_t, SessionKeys*, SessionDone*);
ABI void session_tick_enhanced();
ABI void session_make_enhanced(int32_t, int32_t, uint8_t, uint8_t, SessionKeys*, SessionDone*);
ABI void session_make_abort_enhanced(int32_t);
ABI void session_update_abort_enhanced(int32_t);
ABI void session_update_enhanced(int32_t, const ManagedSession*, SessionDone*, const SessionPlayers*);
ABI void invitations_init_enhanced();
ABI void invitations_shutdown_enhanced();
ABI void invitations_on_event_enhanced(uint64_t, uint32_t);
ABI void invitation_read_enhanced(InvitationGlobals*, const uint64_t*, const Invitation*);
ABI void invitations_tick_enhanced();
ABI void invitation_check_enhanced(InvitationGlobals*);
ABI void invitation_dialog_open_enhanced(InvitationDialog*, const uint64_t*, const PlayerIdentity*, const SessionKeys*, const char16_t*);
ABI uint8_t invitation_dialog_busy_enhanced();
ABI void web_library_init_enhanced(void* const*);
ABI void web_library_shutdown_enhanced();
}  // namespace engine::platform
}  // namespace d1

extern "C" {
uint32_t probe_patch(int tick, int i, uint64_t* fn) {
    const int n = tick ? int(sizeof kTickPatches / sizeof *kTickPatches) : int(sizeof kPatches / sizeof *kPatches);
    if (i >= n) return 0;
    const Patch& p = (tick ? kTickPatches : kPatches)[i];
    return *fn = reinterpret_cast<uint64_t>(p.fn), p.va;
}
int probe_faithful(uint64_t original, int which, uint64_t seed) {
    static void* const ours[] = {(void*)session_remove, (void*)session_tick, (void*)session_make, (void*)session_make_abort, (void*)session_update_abort,
                                 (void*)session_update, (void*)invitations_init, (void*)invitations_shutdown, (void*)invitations_on_event, (void*)invitation_read,
                                 (void*)invitations_tick, (void*)invitation_check, (void*)invitation_dialog_open, (void*)invitation_dialog_busy,
                                 (void*)web_library_init, (void*)web_library_shutdown};
    run(which, seed, reinterpret_cast<void*>(original)), g_first = g_log;
    run(which, seed, ours[which]);
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed) {
    static void* const ours[] = {(void*)session_remove_enhanced, (void*)session_tick_enhanced, (void*)session_make_enhanced, (void*)session_make_abort_enhanced,
                                 (void*)session_update_abort_enhanced, (void*)session_update_enhanced, (void*)invitations_init_enhanced,
                                 (void*)invitations_shutdown_enhanced, (void*)invitations_on_event_enhanced, (void*)invitation_read_enhanced,
                                 (void*)invitations_tick_enhanced, (void*)invitation_check_enhanced, (void*)invitation_dialog_open_enhanced,
                                 (void*)invitation_dialog_busy_enhanced, (void*)web_library_init_enhanced, (void*)web_library_shutdown_enhanced};
    return run(which, seed, ours[which]), g_log.c_str();
}
const char* probe_before() { return g_before.c_str(); }
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
