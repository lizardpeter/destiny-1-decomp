// The probe for verify_friends.py: engine/platform/friends.cpp and the enhanced overrides (P0106). Every call out is
// answered by a stand-in that logs it with what its pointers hold; the globals are compared after each run.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "engine/platform/friends.h"
#include "native_friends.h"

using namespace d1;
using namespace d1::engine::platform;
#define ABI D1_GAME_ABI

namespace {
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
uint64_t below(uint64_t n) { return (next() >> 8) % n; }
void fill(void* p, size_t n) {
    uint64_t x = next() | 1;
    for (size_t i = 0; i < n; ++i) static_cast<uint8_t*>(p)[i] = uint8_t(x >> 40), x = x * 6364136223846793005ull + 1;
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
    for (; n >= 8; n -= 8, p = static_cast<const uint8_t*>(p) + 8) {
        uint64_t v;
        std::memcpy(&v, p, 8), h = (h ^ v) * 0x9E3779B97F4A7C15ull, h ^= h >> 29;
    }
    for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001B3ull;
    return h;
}

constexpr uint32_t kMostPresence = 0x80;
struct Memory {
    alignas(16) FriendsPlatform g;
    uint8_t presence[(kMostFriends + 2) * kMostPresence];
} g_memory;
FriendsPlatform& g_friends = g_memory.g;
constexpr uint32_t kListed = 2010;
ToolkitFriend g_listed[kListed];
uint32_t g_presence_size;
const char* where(const void* p) {
    static char texts[8][40];
    static int n;
    char* const t = texts[n++ & 7];
    const auto in = [&](const void* o, size_t size, const char* name) {
        const uint64_t off = reinterpret_cast<uint64_t>(p) - reinterpret_cast<uint64_t>(o);
        return off < size ? (std::snprintf(t, 40, "%s+%llx", name, (unsigned long long)off), true) : false;
    };
    if (!p) return "null";
    if (in(&g_memory, sizeof g_memory, "friends") || in(g_listed, sizeof g_listed, "listed") || in(&image_global<uint8_t>(0), 0x2a00000, "image")) return t;
    return "stack";
}

ABI void* s_arena(uint32_t a, uint32_t b, uint32_t size, uint32_t c, const char* name, void* arena) {
    put("arena %x %x %x %x '%s' %s", a, b, size, c, name, where(arena));
    return below(20) ? &g_memory : nullptr;
}
ABI void s_construct(FriendsPlatform* g, void* data, uint32_t size) { put("construct %s %s %x", where(g), where(data), size), g->query = 0; }
ABI void s_arena_end(uint32_t a) { put("arena end %x, global %s", a & 0xffff, where(friends_platform())); }
ABI void s_listen(void* f, uint64_t mask, uint64_t context) { put("listen %s %llx %llx", where(f), (unsigned long long)mask, (unsigned long long)context); }
ABI void s_unlisten(void* f) { put("unlisten %s", where(f)); }
ABI uint8_t s_running(void* t) { return put("running %s", where(t)), below(2); }
ABI void s_wait(void* t) { put("wait %s", where(t)); }
ABI void s_start(void* t) { put("start %s", where(t)); }
ABI uint8_t s_succeeded(void* t) { return put("succeeded %s", where(t)), below(5) ? 1 : 0; }
ABI uint8_t s_answered(void* t) { return put("answered %s", where(t)), 1; }
ABI void s_no_player(PlayerIdentity* p) { put("no player %s", where(p)), std::memset(p, 0, sizeof *p); }
PlayerIdentity g_player;
ABI void s_player_of(const uint64_t* a, PlayerIdentity* p) { put("player of %llx", (unsigned long long)*a), *p = g_player; }
ABI uint8_t s_has_id(const PlayerIdentity* p) { return put("has id %llx = %d", hash(p, sizeof *p), p->bytes[0] != 0), p->bytes[0] != 0; }
ABI uint8_t s_same(const PlayerIdentity* a, const PlayerIdentity* b) { return put("same %s %llx", where(a), hash(b, sizeof *b)), std::memcmp(a, b, 0x10) == 0; }
ABI int32_t s_user(int32_t* u) { return put("user"), *u = int32_t(next()), below(4) ? 0 : int32_t(next() | 1); }
ABI int32_t s_show(ToolkitPresence* p, uint32_t later) {
    put("show %x %x %llx '%s' later %x", p->user, p->what, hash(p, p->what == 2 ? 0x30 : 0x58), p->what == 2 && p->status.text ? p->status.text : "", later);
    put(" data %llx", hash(p->data, 0x80 + 8));
    return below(4) ? 0 : int32_t(next() | 1);
}
char g_text[0x60];
ABI void s_string(void* s, const char* text, uint64_t size) {
    put("string '%s' %llx", text, (unsigned long long)size);
    auto* const out = static_cast<decltype(ToolkitPresence::status)*>(s);
    std::snprintf(g_text, sizeof g_text, "%s", text);
    out->text = g_text, out->room = size < 0x10 ? 0xf : 0x10 + below(2);
}
ABI void s_delete(void* p) { put("delete %d", p == g_text); }
ABI void s_named(PlayerIdentity* p, const char* id) { put("named %s '%.20s'", where(p), id), std::memset(p, 0x44, sizeof *p), std::memcpy(p, id, 0x14); }
ABI void s_name(char* to, const char* from) { put("name %s '%.17s'", where(to), from), std::strncpy(to, from, 0x11); }
ABI void s_online_id(const PlayerIdentity* p, OnlineId* id) { put("online id %s", where(p)), std::memcpy(id, p, 0x14); }
ABI int32_t s_compare(const char* a, const OnlineId* b) { return put("compare %s '%.16s'", where(a), b->text), std::strncmp(a, b->text, 0x10) ? int32_t(next() | 1) : 0; }
ABI void s_short_name(const char* from, char*, int32_t size) { put("short name %s %x", where(from), size); }
ABI void s_LISTED(FriendsPlatform* g) { put("LISTED %s", where(g)); }
ABI void s_IN_GAME(FriendsPlatform* g) { put("IN GAME %s", where(g)); }
ABI uint8_t s_known(const uint64_t* account, const PlayerIdentity* p, const char* name, const char* real) {
    put("known %llx %llx '%.17s' '%.51s'", (unsigned long long)*account, hash(p, sizeof *p), name, real);
    if (below(40) == 0) {  // whoever is told may ask for another
        NameQueries& q = name_queries();
        if (q.count < 0x6e) ++q.count, put("again");
    }
    return 1;
}
ABI void s_unknown(const uint64_t* account, const PlayerIdentity* p) { put("unknown %llx %llx", (unsigned long long)*account, hash(p, sizeof *p)); }
ABI void s_overrun() { put("stack overrun"); }

struct Patch {
    uint32_t va;
    void* fn;
};
const Patch kPatches[] = {
    {0xaf600, (void*)s_arena}, {0x2b9370, (void*)s_construct}, {0xaf8f0, (void*)s_arena_end}, {0x2946c0, (void*)s_listen}, {0x2946f0, (void*)s_unlisten},
    {0x23a180, (void*)s_running}, {0x23aff0, (void*)s_wait}, {0x23afb0, (void*)s_start}, {0x23a1a0, (void*)s_succeeded}, {0xfd80f0, (void*)s_answered},
    {0x2b8260, (void*)s_no_player}, {0x2447a0, (void*)s_player_of}, {0x2b8450, (void*)s_has_id}, {0x2b82d0, (void*)s_same}, {0x12aac40, (void*)s_user},
    {0xf91870, (void*)s_show}, {0x100b3d0, (void*)s_string}, {0x12aaa40, (void*)s_delete}, {0x2b8580, (void*)s_named}, {0x2483e0, (void*)s_name},
    {0x2b8460, (void*)s_online_id}, {0x12ab810, (void*)s_compare}, {0x248380, (void*)s_short_name}, {0x2c63c0, (void*)s_known}, {0x2c61c0, (void*)s_unknown},
    {0x12aa7f0, (void*)s_overrun}, {0x12aa7c0, (void*)std::memcpy}, {0x12aa980, (void*)std::memset}, {0x12aa820, (void*)std::memcmp}, {0x12aa810, (void*)std::strlen},
};
const Patch kTickPatches[] = {{0x2b96b0, (void*)s_LISTED}, {0x2b97e0, (void*)s_IN_GAME}};  // the two the tick calls, for its cases

void run(int which, uint64_t seed, void* f) {
    g_seed = seed * 0x9E3779B97F4A7C15ull + uint64_t(which);
    for (int i = 0; i < 8; ++i) next();
    g_log.clear();
    if (!g_listed[1].online)
        for (uint32_t i = 0; i < kListed; ++i) {
            std::memset(&g_listed[i], int(i), sizeof g_listed[i]);
            std::snprintf(g_listed[i].online_id, 0x14, "player%u", i);
            g_listed[i].online = int32_t(i * 5 % 3);
        }
    FriendsPlatform& g = g_friends;
    g_presence_size = below(4) ? 0x4e : uint32_t(below(kMostPresence + 1));
    fill(&g, offsetof(FriendsPlatform, friends) + 8 * sizeof(Friend)), fill(&g.account, sizeof g - offsetof(FriendsPlatform, account)), fill(g_memory.presence, 0x100);
    std::memset(g_memory.presence + 0x100, 0xcc, 8 * kMostPresence);  // (else what the original copied there would pass for a copy)
    g.shown = g_memory.presence, g.shown_size = g.friend_presence = g_presence_size;
    if (which == 0) g.shown = nullptr, g.shown_size = 0x5555;
    if (which == 6) g.friend_presence ^= 0x100;  // (told apart)
    g.query = uint32_t(below(6));
    g.count = uint32_t(below(6));
    for (uint32_t i = 0; i < 8; ++i) {
        std::snprintf(reinterpret_cast<char*>(g.friends[i].player.bytes), 0x14, "player%u", uint32_t(below(8)));
        g.friends[i].state = uint32_t(below(3));
    }
    for (uint32_t i = 0; i < kMostFriends; ++i) g.friends[i].presence = g_memory.presence + 0x100 + i * kMostPresence;
    const uint32_t listed = below(100) ? uint32_t(below(8)) : kListed - uint32_t(below(20)), from = listed < 100 ? uint32_t(below(6)) : 0;
    for (auto* t : {&g.list, &g.in_game})
        t->friends.first = reinterpret_cast<uint8_t*>(g_listed + from), t->friends.last = t->friends.first + listed * sizeof(ToolkitFriend);
    for (uint8_t* b : {&g.is_shown, &g.showing, &g.status_changed}) *b = uint8_t(below(2) * (1 + below(255)));
    for (char& c : g.status) c = char('a' + below(26));
    g.status[below(0x40)] = 0;
    if (!below(4)) g.status[0] = 0;
    fill(&g_player, sizeof g_player);
    if (g_player.bytes[0] == 0 || !below(8)) g_player.bytes[0] = uint8_t(below(2));
    if (below(2)) g.shown_player = g_player;
    const uint64_t account = next();
    if (below(2)) g.status_account = account;
    uint8_t data[kMostPresence];
    const bool given = below(4) != 0;
    std::memcpy(data, g_memory.presence, sizeof data);
    if (g_presence_size && below(2)) data[below(2) ? g_presence_size - 1 : below(g_presence_size)] ^= 0x10;
    image_global<void*>(kFriendsPlatform) = which == 0 ? nullptr : &g;
    image_global<uint16_t>(kFriendsArena) = uint16_t(next());

    NameQueries& q = name_queries();
    fill(&q, sizeof q);
    q.first = int32_t(below(0x6e)), q.count = below(3) ? int32_t(below(7)) : 0x6e - int32_t(below(3));
    for (NameTask& t : q.tasks) {
        t.running = uint8_t(below(which == 9 ? 8 : 2)), t.state = uint32_t(1 + below(3));
        t.name.name[0x10] = t.name.real_name[0x32] = 0;
        for (char* c : {t.name.name, t.name.real_name})
            for (int i = 0; i < 0x10; ++i) c[i] = char('a' + below(26));
    }
    for (NameQuery& w : q.waiting) std::snprintf(reinterpret_cast<char*>(w.player.bytes), 0x14, below(3) ? "player%u" : "player%010u", uint32_t(below(100000)));

    using U = uint32_t;
    const auto as = [&]<class F>(F*) { return reinterpret_cast<F*>(f); };
    if (which == 0) as((ABI void (*)(U)) nullptr)(g_presence_size);
    if (which == 1 || which == 2 || which == 7 || which == 8) as((ABI void (*)()) nullptr)();
    if (which == 3) as((ABI void (*)(const uint64_t*, const uint8_t*)) nullptr)(&account, given ? data : nullptr);
    if (which == 4) as((ABI void (*)(const uint64_t*)) nullptr)(&account);
    if (which == 5 || which == 6) as((ABI void (*)(FriendsPlatform*)) nullptr)(&g);
    if (which == 9) as((ABI void (*)(const uint64_t*, const PlayerIdentity*)) nullptr)(&account, &g_player);

    for (uint32_t i = 0; i < g.count && i < 8; ++i)
        put("friend %u '%.17s' '%.17s' state %x presence %s %x %llx", i, reinterpret_cast<const char*>(g.friends[i].player.bytes), g.friends[i].name, g.friends[i].state,
            where(g.friends[i].presence), g.friends[i].presence_size, hash(g.friends[i].presence, g_presence_size));
    const bool whole = which == 0 || g.count > 8;
    put("platform %llx, %llx", hash(&g, whole ? sizeof g : offsetof(FriendsPlatform, friends) + 8 * sizeof(Friend)),
        hash(&g.account, sizeof g - offsetof(FriendsPlatform, account)));
    put("presence %llx", hash(g_memory.presence, 0x800));
    put("query %x count %u for %d, shown %x %x %x for %d player %d data %d, global %s", g.query, g.count, g.account == account, g.is_shown, g.showing, g.status_changed,
        g.shown_account == account, !std::memcmp(&g.shown_player, &g_player, sizeof g_player), g.shown && !std::memcmp(g.shown, data, g_presence_size), where(friends_platform()));
    const NameQuery& last = q.waiting[(q.first + q.count + 0x6d) % 0x6e];
    put("given %d", given);
    put("names %llx, first %d count %d, last %d %d", hash(&q, sizeof q), q.first, q.count, last.account == account, !std::memcmp(&last.player, &g_player, sizeof g_player));
}
void remember(int which, uint64_t seed) {  // what the case starts from, for the checks of the PC's
    static const auto nothing = [](void*) ABI {};
    run(which, seed, reinterpret_cast<void*>(+nothing));
}
}  // namespace

namespace d1 {
namespace {
NativeFriendsState state() {
    static constexpr NativeFriendsState kStates[] = {NativeFriendsState::kNone, NativeFriendsState::kWaiting, NativeFriendsState::kDone, NativeFriendsState::kDone, NativeFriendsState::kFailed};
    return kStates[below(5)];
}
}  // namespace
void native_friends_ask() { put("PC ask"); }
NativeFriendsState native_friends_poll(std::vector<NativeFriend>& friends) {
    const auto s = state();
    put("PC friends %d", int(s));
    if (s != NativeFriendsState::kDone) return s;
    const uint64_t n = below(200) ? below(7) : 2003;
    for (uint64_t i = 0; i < n; ++i) {
        NativeFriend f;
        f.name = i % 7 == 3 ? "sixteen_letters_" : "friend" + std::to_string(i);
        f.online = below(3) != 0;
        f.presence.resize(below(3) ? below(2) ? 0x4e : below(0x81) : 0);
        for (uint8_t& b : f.presence) b = uint8_t(i + 1);
        if (i < 8) {
            uint8_t seen[kMostPresence] = {};
            for (size_t k = 0; k < f.presence.size() && k < g_presence_size; ++k) seen[k] = f.presence[k];
            put("PC friend %d '%s' online %d %llx", int(i), f.name.c_str(), f.online, hash(seen, g_presence_size));
        }
        friends.push_back(std::move(f));
    }
    return s;
}
void native_presence_show(const uint8_t* data, size_t size) { put("PC show %zx %llx", size, hash(data, size)); }
NativeFriendsState native_presence_poll() {
    const auto s = state();
    return put("PC shown %d", int(s)), s;
}
namespace engine::platform {
ABI void friends_platform_init_enhanced(uint32_t);
ABI void friends_platform_shutdown_enhanced();
ABI void friends_platform_tick_enhanced();
ABI void presence_show_enhanced(const uint64_t*, const uint8_t*);
ABI void friends_ask_enhanced(const uint64_t*);
ABI void names_shutdown_enhanced();
ABI void names_tick_enhanced();
ABI void name_ask_enhanced(const uint64_t*, const PlayerIdentity*);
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
    static void* const ours[] = {(void*)friends_platform_init, (void*)friends_platform_shutdown, (void*)friends_platform_tick, (void*)presence_show, (void*)friends_ask,
                                 (void*)friends_listed, (void*)friends_in_game_listed, (void*)names_shutdown, (void*)names_tick, (void*)name_ask};
    run(which, seed, reinterpret_cast<void*>(original)), g_first = g_log;
    run(which, seed, ours[which]);
    return g_first != g_log;
}
const char* probe_enhanced(int which, uint64_t seed) {
    static void* const ours[] = {(void*)friends_platform_init_enhanced, (void*)friends_platform_shutdown_enhanced, (void*)friends_platform_tick_enhanced,
                                 (void*)presence_show_enhanced, (void*)friends_ask_enhanced, nullptr, nullptr, (void*)names_shutdown_enhanced,
                                 (void*)names_tick_enhanced, (void*)name_ask_enhanced};
    if (!ours[which]) return nullptr;
    remember(which, seed), g_first = g_log;
    return run(which, seed, ours[which]), g_log.c_str();
}
const char* probe_log(int first) { return (first ? g_first : g_log).c_str(); }
uint64_t probe_rows() {  // the rows friends_platform_init made: each its own bytes, one after another
    const FriendsPlatform& g = g_friends;
    for (uint32_t i = 0; i < kMostFriends; ++i)
        if (g.friends[i].presence != g_memory.presence + (i + 1) * size_t(g_presence_size) || g.friends[i].state || g.friends[i].presence_size) return i;
    return kMostFriends + (g.shown == g_memory.presence && g.shown_size == g_presence_size && g.friend_presence == g_presence_size && !g.query && !g.is_shown &&
                           !g.showing && !g.status_changed && !g.account && !g.shown_account && !g.shown_player.bytes[0]);
}
}
