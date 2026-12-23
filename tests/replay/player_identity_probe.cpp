// The probe for verify_player_identity.py: engine/platform/player_identity.cpp and the enhanced overrides (P0101). Every
// call out is answered by a stand-in that logs it; the users, the sign-on's client and the globals are compared after each
// run. The enhanced overrides' results are checked by meaning, against the state before.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/player_identity.h"
#include "native_system.h"
#define native_player_online native_player_online_real
#include "native_identity.cpp"
#undef native_player_online
#include "pc_network.cpp"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return next() % n; }
std::string g_log, g_first;
void put(const char* f, ...) {
    char b[1024];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    g_log += b, g_log += '\n';
}
uint64_t hash(const void* p, size_t n) {
    uint64_t h = 1;
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull;
    return h;
}
constexpr size_t kUsersSize = 0x698;
alignas(16) uint8_t g_users_bytes[kUsersSize], g_before[kUsersSize];
PlatformUsers& g_users = *reinterpret_cast<PlatformUsers*>(g_users_bytes);
alignas(16) uint8_t g_tuning[0x2800];
SecurityClient g_client;
char g_token[kTokenCapacity];
uint8_t g_auth;
uint32_t g_clock;
bool g_online;
constexpr uint64_t kGlobals = 0x02651a38, kGlobalsSize = 0x130;  // the availability check, log kinds, guards, times
constexpr uint64_t kLogs = 0x02655db8, kLogsSize = 0x20;
long at(const void* p) {
    const long o = long(static_cast<const uint8_t*>(p) - g_users_bytes);
    return o >= 0 && o < long(kUsersSize) ? o : p == &image_global<uint8_t>(kAvailability) ? 0xa000 : -1;
}
long va(const void* p) { return long(static_cast<const uint8_t*>(p) - &image_global<uint8_t>(0)); }
int32_t result() { return below(3) ? 0 : int32_t(next()) | 1; }
int32_t availability() {
    static const int32_t some[] = {0, 0, kNeedsUpdate, kNeedsSystemUpdate, int32_t(0x8055000b), int32_t(0x80550003), int32_t(0x8055000e), int32_t(0x80550011), 5};
    return some[below(9)];
}

ABI uint32_t s_clock() { return put("clock"), g_clock += uint32_t(below(3)); }
ABI int64_t s_frame_clock() { return put("frame clock"), int64_t(1000000 + below(50)); }
ABI int32_t s_guard(uint8_t* g) { return put("guard %lx", va(g)), int32_t(below(3)); }
ABI void s_guard_done(uint8_t* g) { put("guard done %lx", va(g)), *g = 1; }
ABI int32_t s_log_kind(const char* f) { return put("log kind %lx", va(f)), int32_t(next()); }
ABI void s_format(char* out, const char* f, uint64_t a, uint64_t b) {
    // (only as many arguments as the format takes: the registers hold anything after them)
    int n = 0;
    bool wide = false;
    for (const char* c = f; (c = std::strchr(c, '%')); ++c) ++n, wide |= n == 1 && c[1] == 'l';
    std::snprintf(out, 0x40, "line %lx %llx %x", va(f), n > 0 ? (unsigned long long)(wide ? a : uint32_t(a)) : 0, n > 1 ? uint32_t(b) : 0);
    put("format %s", out);
}
ABI void s_log(int32_t kind, const char* line) { put("log %x %s", kind, line); }
ABI uint8_t s_logged(int32_t area, int32_t level) { return put("logged? %x %x", area, level), below(2); }
ABI void s_random(int32_t n, void* p) {
    put("random %d %lx", n, at(p));
    const uint64_t v = below(3) ? next() | 1ull << 40 : 0;
    std::memcpy(p, &v, 8);
}
ABI int32_t s_user(int32_t* u) { return put("console: initial user"), below(5) ? (*u = 77, 0) : -1; }
ABI int32_t s_user_init(const int32_t* p) { return put("console: user init %d", *p), 0; }
ABI int32_t s_user_end() { return put("console: user end"), 0; }
ABI int32_t s_state(int32_t u, int32_t* s) { return put("console: state %d %d", u, *s), *s = below(4) ? 2 : int32_t(below(4)), 0; }
void write_name(char* p, size_t n) {
    for (size_t i = 0; i < n; ++i) p[i] = char('a' + below(26));
}
ABI int32_t s_np_id(int32_t u, char* p) {
    put("console: np id %d", u);
    const int32_t r = result();
    return write_name(p, 0x24), r;
}
ABI int32_t s_online_id(int32_t u, char* p) {
    put("console: online id %d %llx", u, (unsigned long long)hash(p, 0x14));
    const int32_t r = result();
    return write_name(p, 0x14), r;
}
ABI int32_t s_user_name(int32_t u, char* p, uint64_t n) { return put("console: user name %d %llx", u, (unsigned long long)n), write_name(p, 0x10), p[0x10] = 0; }
ABI int32_t s_presence(const char* p, int32_t* s) {
    return put("console: presence %.36s %d", p, *s), *s = below(3) ? 1 : int32_t(below(4)), 0;
}
ABI int32_t s_notice(const uint8_t* n) { return put("console: plus %llx", (unsigned long long)hash(n, 0x38)), result(); }
ABI int32_t s_country(const char* name, char* c) {
    put("console: country %.20s", name);
    return std::memcpy(c, below(2) ? "jp" : "us", 3), result();
}
ABI int32_t s_request() { return put("console: request"), below(4) ? 5 : -int32_t(below(2)); }
ABI int32_t s_request_end(int32_t r) { return put("console: request end %d", r), 0; }
ABI int32_t s_available(int32_t r, const char* name, void* o) { return put("console: available %d %.20s %d", r, name, o == nullptr), availability(); }
ABI void s_name_set(char* out, const char* in) { put("name set %s", in), std::memset(out, 0, 0x11), std::strncpy(out, in, 0x10); }
ABI void s_identity(PlayerIdentity* i, const char* p) {
    put("identity %.36s", std::string(p, strnlen(p, 0x14)).c_str());
    std::memset(i, 0, sizeof *i), std::memcpy(i, p, 0x14), i->hash = hash(p, 0x14);
}
bool g_same, g_player_known;
ABI uint8_t s_identity_equal(const PlayerIdentity* a, const PlayerIdentity* b) {
    return put("identity equal %lx %llx", at(a), (unsigned long long)hash(b, 0x30)), g_same = below(3), g_same;
}
ABI uint8_t s_name_equal(const char* a, const char* b) { return put("name equal %.17s %lx", a, at(b)), g_same = below(4), g_same; }
ABI void s_check_start(const void* c) { put("console: check %lx %llx", at(c), (unsigned long long)hash(c, 0x68)); }
ABI void s_check_make(void* c) { put("console: checks make %lx", at(c)); }
ABI void s_check_end(void* c) { put("console: checks end %lx", at(c)); }
ABI uint8_t s_checks_running(const void* c) { return put("checks running? %lx", at(c)), below(3) != 0; }
ABI void s_shop(void* c) { put("console: shop %lx", at(c)); }
ABI void s_checks_begin(void* c, void* u) { put("console: checks begin %lx %lx", at(c), at(u)); }
ABI uint8_t s_checks_end(void* c, void* u) { return put("console: checks taken %lx %lx", at(c), at(u)), below(2); }
ABI uint8_t s_multiplayer() { return put("console: plus used?"), below(2); }
ABI void s_availability_tick(void* c) { put("console: availability %lx", at(c)); }
ABI void s_machine_name() { put("machine name"); }
ABI void s_listen(const void* f, uint64_t events, void* p) { put("listen %lx %llx %lx", va(f), (unsigned long long)events, at(p)); }
ABI void s_listen_end(const void* f) { put("listen end %lx", va(f)); }
ABI int32_t s_length(const char* s) { return put("length %lx", va(s)), 2; }
ABI int32_t s_compare(const char* a, const char* b, int64_t n) { return put("compare %s %lx %lld", a, va(b), (long long)n), std::strncmp(a, b, size_t(n)); }
ABI int32_t s_module(uint32_t m) { return put("console: module %x", m), result(); }
ABI void s_auth(void* p, uint32_t a, const void* title, uint32_t size) { put("console: auth %d %x %lx %x", p == &g_auth, a, va(title), size); }
ABI void s_user_identity(const uint64_t* u, PlayerIdentity* i) {
    put("user identity %d", u == &g_client.user);
    std::memset(i, 0, sizeof *i);
    g_player_known = below(5);
    if (g_player_known) write_name(i->name, 3 + below(14));
}
ABI uint8_t s_auth_start(void* p, const char* n, const char* id, const char* secret, const char* scope) {
    return put("console: auth start %d %.20s %lx %lx %lx", p == &g_auth, n, va(id), va(secret), va(scope)), below(2);
}

enum { kInit, kEvent, kShutdown, kUpdate, kCheckPlus, kOfferPlus, kJapan, kNeedsUpdateFn, kKnown, kPlayerKnown, kRights, kSecurity, kFunctions };
uint32_t g_event;
uint8_t g_ask;
int g_user;
uint64_t run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + uint64_t(which) + 1;
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    g_clock = uint32_t(next());
    for (uint8_t& b : g_users_bytes) b = uint8_t(next());
    for (PlatformUser& u : g_users.users) {
        if (below(3) == 0) u.id = 0;
        if (below(2)) u.identity.name[0] = 0;
        if (below(2)) u.console_user = kNoConsoleUser;
        else if (below(2)) u.console_user = 0;
        u.check_again = uint8_t(below(2));
        u.parental.check.state = int32_t(below(5)), u.plus.check.state = int32_t(below(5)), u.purchased.check.state = int32_t(below(5));
        u.plus.taken = uint8_t(below(3)), u.parental.taken = uint8_t(below(3));
        u.purchase = int32_t(below(5));
    }
    g_users.request = int32_t(below(4)), g_users.request_controller = int32_t(below(4));
    g_users.look_again = uint8_t(below(2));
    if (below(2)) g_users.presence_changed = 0;
    else g_users.presence_changed = int64_t(1000000 - below(200));
    if (below(3) == 0) g_users.plus_told_at = 0;
    else g_users.plus_told_at = int32_t(g_clock - below(200));
    for (size_t i = 0; i < kGlobalsSize; ++i) image_global<uint8_t>(kGlobals + i) = uint8_t(next());
    for (uint64_t guard : {0x2651a98, 0x2651aa8, 0x2651ab8, 0x2651ac8, 0x2651ad8, 0x2651ae8, 0x2651b38, 0x2651b48, 0x2651b58})
        image_global<uint8_t>(guard) = uint8_t(below(2));
    auto& a = image_global<AvailabilityCheck>(kAvailability);
    a.check.state = int32_t(below(5)), a.requested = uint8_t(below(2)), a.answered = uint8_t(below(3)), a.player_known = uint8_t(below(3));
    image_global<int32_t>(kAvailabilityResult) = availability();
    image_global<uint32_t>(0x02651b30) = g_clock - uint32_t(29998 + below(6));
    image_global<uint32_t>(0x02651ad0) = g_clock - uint32_t(9998 + below(6));
    image_global<uint32_t>(0x02651b40) = g_clock - uint32_t(998 + below(6));
    for (size_t i = 0; i < kLogsSize; ++i) image_global<uint8_t>(kLogs + i) = 0;
    image_global<uint8_t>(0x02655dc0) = uint8_t(below(2)), image_global<uint8_t>(0x02655dd0) = uint8_t(below(2));
    image_global<uint8_t>(0x026553a8) = uint8_t(below(2)), image_global<int64_t>(0x026553b0) = int64_t(1000000 + below(50));
    image_global<uint8_t*>(0x02693df8) = g_tuning;
    std::memset(g_tuning, 0, sizeof g_tuning);
    g_tuning[0x26c8 + 0x60] = uint8_t(below(2));
    *reinterpret_cast<int32_t*>(g_tuning + 0x26c8 + 0x64) = int32_t(below(200));
    *reinterpret_cast<int32_t*>(g_tuning + 0x26c8 + 0x74) = int32_t(below(200));
    g_tuning[0x970 + 0x7d] = uint8_t(below(2));
    std::memset(&g_client, 0x5a, sizeof g_client), std::memset(g_token, 0x5a, sizeof g_token);
    g_client.auth_memory = &g_auth, g_client.auth = nullptr, g_client.token = g_token, g_client.next = 3;
    g_online = below(3) != 0;
    static const uint32_t events[] = {kSignInStateChanged, kPlusMayHaveChanged, kPresenceChanged, 0, 0x33};
    g_event = events[below(5)], g_ask = uint8_t(below(2)), g_user = int(below(4));
    std::memcpy(g_before, g_users_bytes, sizeof g_before);

    PlatformUser& user = g_users.users[g_user];
    uint64_t r = 0;
    switch (which) {
    case kInit: case kShutdown: reinterpret_cast<ABI void (*)(void*)>(f)(&g_users); break;
    case kEvent: reinterpret_cast<ABI void (*)(void*, uint32_t)>(f)(&g_users, g_event); break;
    case kUpdate: r = reinterpret_cast<ABI uint8_t (*)(void*)>(f)(&g_users); break;
    case kCheckPlus: case kOfferPlus: case kJapan: r = reinterpret_cast<ABI uint8_t (*)(void*)>(f)(&user); break;
    case kNeedsUpdateFn: r = reinterpret_cast<ABI uint8_t (*)(uint8_t)>(f)(g_ask); break;
    case kKnown: case kPlayerKnown: r = reinterpret_cast<ABI uint8_t (*)()>(f)(); break;
    case kRights: reinterpret_cast<ABI void (*)(void*, void*)>(f)(&user.parental, &user); break;
    case kSecurity: r = reinterpret_cast<ABI uint8_t (*)(void*, void*)>(f)(nullptr, &g_client); break;
    }
    put("= %llu", (unsigned long long)r);
    put("after %llx %llx %llx %llx", (unsigned long long)hash(g_users_bytes, sizeof g_users_bytes),
        (unsigned long long)hash(&image_global<uint8_t>(kGlobals), kGlobalsSize), (unsigned long long)hash(&image_global<uint8_t>(kLogs), kLogsSize),
        (unsigned long long)hash(&g_client, sizeof g_client));
    return r;
}

const char* const kPlayer = "Guardian_1234567";  // (as long as a name may be)
#define CHECK(x) do { if (!(x)) return "not: " #x; } while (0)
bool every_right(const PlatformUser& u) {
    return (u.rights & 0x100c070) == 0x100c070 && !(u.rights & 0xc0000) && u.age >= 13 && !u.restricted;
}
bool rest_unchanged(const PlatformUser& a, const PlatformUser& b) {  // everything the overrides never write
    return !std::memcmp(&a.parental, &b.parental, offsetof(PlatformUser, age) - offsetof(PlatformUser, parental)) && a.controller == b.controller &&
           a.guest == b.guest && !((a.rights ^ b.rights) & ~0x11cc071u);
}
// What an override should have done, by meaning. (The random answers to "the same player?" are the stand-ins'.)
const char* judge(int which, uint64_t r) {
    const PlatformUsers& was = *reinterpret_cast<PlatformUsers*>(g_before);
    const PlatformUsers& now = g_users;
    const PlatformUser &user = now.users[g_user], &user_was = was.users[g_user];
    const bool same = !std::memcmp(g_before, g_users_bytes, sizeof g_before);
    if (which == kInit) {
        CHECK(g_log.find("listen 246060 800000001000 0\n") == 0 && now.request == 0 && now.plus_told_at == 0 && now.presence_changed == 0);
        for (int i = 0; i < 4; ++i)
            CHECK(now.users[i].console_user == -1 && now.users[i].restricted == 1 && now.users[i].age == 0 && now.users[i].check_again == 0);
    } else if (which == kEvent) {
        CHECK(now.look_again == (g_event == kSignInStateChanged ? 1 : was.look_again));
        CHECK((g_log.find("machine name") != std::string::npos) == (g_event == kSignInStateChanged));
    } else if (which == kShutdown) CHECK(same && g_log.find("listen end 246060\n") == 0);
    else if (which == kUpdate) {
        const int c = was.request_controller;
        const bool there = was.users[c].id != 0;
        const bool in = was.request == 1 && !there, out = (was.request == 1 || was.request == 2) && there;
        CHECK(now.signed_in == was.signed_in + in - out);
        CHECK(now.request == (in || (was.request == 2 && there) ? 0 : was.request));
        CHECK(now.look_again == 0);
        const bool looked = was.look_again || in;
        bool changed = in || out;
        for (int i = 0; i < 4; ++i) {
            const PlatformUser &u = now.users[i], &w = was.users[i];
            const bool signs_out = out && i == c, signs_in = in && i == c;
            CHECK((u.id != 0) == (signs_in || (w.id != 0 && !signs_out)));
            CHECK(rest_unchanged(u, w));
            CHECK(u.check_again == (signs_in ? 0 : w.check_again));
            if (signs_out) { CHECK(u.identity.name[0] == 0 && u.identity.hash == 0 && !(u.rights & 1)); continue; }
            if (u.id == 0) { CHECK(!std::memcmp(&u, &w, sizeof u)); continue; }
            if (signs_in) CHECK(u.rights & 1);
            const bool came = !std::strcmp(u.identity.name, kPlayer);  // (nobody was called that)
            if (looked && g_online) {
                if (came) {
                    CHECK(every_right(u) && !std::strcmp(u.name, kPlayer) && u.console_user == 0 && (u.rights & 0x100000) &&
                          g_clock - u.online_since < 10);
                    char player[0x14] = {};
                    std::strcpy(player, kPlayer);
                    CHECK(u.identity.hash == hash(player, sizeof player) && !std::memcmp(u.identity.name, player, sizeof player));
                    changed = true;
                    continue;
                }
                CHECK(!std::memcmp(&u.identity, &w.identity, 0x30));
            } else if (looked) {
                CHECK(u.identity.name[0] == 0);
                CHECK(w.identity.name[0] == 0 || (u.console_user == -1 && u.name[0] == 0 && u.identity.hash == 0));
            } else CHECK(!std::memcmp(&u.identity, &w.identity, 0x30) && u.console_user == w.console_user);
            if (u.console_user == -1) {
                CHECK(u.age == 0x12 && u.restricted == 0 && (u.rights & 0x10cc070) == 0xc0000);
                changed = true;
            } else CHECK(u.age == w.age && u.restricted == w.restricted && ((signs_in ? u.rights | 0x1000001 : u.rights) == (signs_in ? w.rights | 0x1000001 : w.rights)));
        }
        CHECK(r == changed);
        CHECK(now.presence_changed == was.presence_changed && now.primary_controller == was.primary_controller);
    } else if (which == kRights) {
        CHECK(rest_unchanged(user, user_was) && !std::memcmp(&user, &user_was, offsetof(PlatformUser, rights)));
        if (user_was.console_user == -1) CHECK(same);
        else CHECK(every_right(user));
    } else if (which == kSecurity) {
        CHECK(same && r == 0 && g_client.auth == nullptr);
        CHECK((g_client.next == kSecurityFailed) == !g_player_known);  // no token without a name in it
        if (!g_player_known) CHECK(g_client.token_size == 0 && g_token[0] == 0x5a);
        else {
            CHECK(g_client.next == 4 && std::strlen(g_token) == g_client.token_size);
            // what the backend looks for (backend/src/signon.rs)
            const char* const p = std::strstr(g_token, "\"access_token\":\"d1b-D1NATIVE-");
            CHECK(p && std::strstr(g_log.c_str(), ("signs on as " + std::string(p + 29, std::strchr(p + 29, '"')) + "\n").c_str()));
        }
    } else {
        CHECK(same && g_log.find("= ") == 0);
        CHECK(r == (which == kCheckPlus || which == kKnown || which == kPlayerKnown));
    }
    return "";
}
}  // namespace

namespace d1 {
const char* native_player_name() { return kPlayer; }
bool native_player_online() { return put("PC online?"), g_online; }
void log(const char* f, ...) {
    char b[256];
    va_list a;
    va_start(a, f), std::vsnprintf(b, sizeof b, f, a), va_end(a);
    if (const char* n = std::strstr(b, " as ")) put("signs on%s", n);
}
namespace engine::platform {
ABI void platform_users_init_enhanced(PlatformUsers*);
ABI void platform_users_event_enhanced(PlatformUsers*, uint32_t);
ABI void platform_users_shutdown_enhanced(PlatformUsers*);
ABI uint8_t platform_users_update_enhanced(PlatformUsers*);
ABI uint8_t platform_user_check_plus_enhanced(PlatformUser*);
ABI uint8_t platform_user_offer_plus_enhanced(PlatformUser*);
ABI uint8_t platform_user_in_japan_enhanced(const PlatformUser*);
ABI uint8_t online_needs_update_enhanced(uint8_t);
ABI uint8_t online_availability_known_enhanced();
ABI uint8_t online_player_known_enhanced();
ABI void platform_user_check_rights_enhanced(ParentalCheck*, PlatformUser*);
ABI uint8_t security_request_enter_enhanced(void*, SecurityClient*);
}  // namespace engine::platform
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    static void* const f[] = {
        (void*)s_clock, (void*)s_frame_clock, (void*)s_guard, (void*)s_guard_done, (void*)s_log_kind, (void*)s_format, (void*)s_log, (void*)s_logged,
        (void*)s_random, (void*)s_user, (void*)s_user_init, (void*)s_user_end, (void*)s_state, (void*)s_np_id, (void*)s_online_id, (void*)s_user_name,
        (void*)s_presence, (void*)s_notice, (void*)s_country, (void*)s_request, (void*)s_request_end, (void*)s_available, (void*)s_name_set,
        (void*)s_identity, (void*)s_identity_equal, (void*)s_name_equal, (void*)s_check_start, (void*)s_check_make, (void*)s_check_end,
        (void*)s_checks_running, (void*)s_shop, (void*)s_checks_begin, (void*)s_checks_end, (void*)s_multiplayer, (void*)s_availability_tick,
        (void*)s_machine_name, (void*)s_listen, (void*)s_listen_end, (void*)s_length, (void*)s_compare, (void*)s_module, (void*)s_auth,
        (void*)s_user_identity, (void*)s_auth_start};
    return reinterpret_cast<uint64_t>(f[i]);
}
int probe_faithful(const uint64_t* original, int which, uint64_t seed) {
    static void* const ours[] = {(void*)platform_users_init, (void*)platform_users_event, (void*)platform_users_shutdown, (void*)platform_users_update,
                                 (void*)platform_user_check_plus, (void*)platform_user_offer_plus, (void*)platform_user_in_japan, (void*)online_needs_update,
                                 (void*)online_availability_known, (void*)online_player_known, (void*)platform_user_check_rights, (void*)security_request_enter};
    static_assert(sizeof ours / sizeof *ours == kFunctions);
    run(which, seed, reinterpret_cast<void*>(original[which])), g_first = g_log;
    run(which, seed, ours[which]);
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed) {
    static void* const ours[] = {(void*)platform_users_init_enhanced, (void*)platform_users_event_enhanced, (void*)platform_users_shutdown_enhanced,
                                 (void*)platform_users_update_enhanced, (void*)platform_user_check_plus_enhanced, (void*)platform_user_offer_plus_enhanced,
                                 (void*)platform_user_in_japan_enhanced, (void*)online_needs_update_enhanced, (void*)online_availability_known_enhanced,
                                 (void*)online_player_known_enhanced, (void*)platform_user_check_rights_enhanced, (void*)security_request_enter_enhanced};
    return judge(which, run(which, seed, ours[which]));
}
int probe_online() { return native_player_online_real(); }  // (decided once: one answer in a process)
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
}
