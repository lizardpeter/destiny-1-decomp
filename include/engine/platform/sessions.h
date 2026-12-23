// The fireteam's session with the console's network: what another player's game needs to join it. The engine's managed
// sessions (00b641d0) hand one piece of work at a time to these functions and hear of its end once a frame; the
// invitation manager reads the session a player was asked into. On the console both are web requests of PSN's; on the PC
// (P0102) they are the port's own (native/src/native_sessions.h). Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/platform/system_service.h"

namespace d1::engine::platform {

struct SessionId {  // the console's session id as numbers: 002e9b10 reads its text, 002e9a70 writes it
    uint8_t bytes[0x12];
};
struct SessionKeys {  // how a player's game reaches this one: address, id and key
    uint8_t address[0x3c];
    SessionId id;  // +0x3c
};
static_assert(sizeof(SessionKeys) == 0x4e);
constexpr int32_t kSessionIdText = 0x2d;

struct OnlineId {
    char text[0x18];
};
struct PlayerIdentity {
    uint8_t bytes[0x30];  // the online id first
};

// A web request of the engine's; its functions: 0 end, 2 pending, 4 succeeded, 5 error.
struct SessionRequest {
    const void* const* functions;
    uint8_t rest[0x90];
};
static_assert(sizeof(SessionRequest) == 0x98);
struct SessionError {
    int32_t code, console;
};

enum SessionWork : uint32_t { kNoWork, kCreate, kDelete, kUpdate, kJoin, kLeave };
using SessionDone = D1_GAME_ABI void(uint64_t session_and_error, uint32_t succeeded, uint32_t error);
struct SessionGlobals {  // 0266ec38
    SessionDone* done;       // to be told at the next tick
    int32_t done_session;    // +0x08
    int32_t done_error;      // +0x0c
    uint32_t work;           // +0x10: in progress
    SessionRequest* request;  // +0x18: its
    SessionDone* callback;   // +0x20
    int32_t session;         // +0x28
    SessionKeys* keys;       // +0x30: whose id a new session gets
    SessionRequest create, remove, join, leave, update;  // +0x38
};
static_assert(offsetof(SessionGlobals, session) == 0x28 && offsetof(SessionGlobals, create) == 0x38);
static_assert(offsetof(SessionGlobals, join) == 0x168 && offsetof(SessionGlobals, update) == 0x298);
constexpr uint64_t kSessionGlobals = 0x0266ec38;
constexpr uint64_t kSessionWorkNames = 0x01911850;  // const char* [work]

struct LocalText {
    int8_t language;
    char text[0x40];
};
struct LocalTexts {
    int32_t count;
    LocalText texts[10];
    uint8_t pad[2];
};
struct SessionMember {
    char online_id[0x14];
    uint8_t platform;
};
struct SessionInfo {
    char name[0x40];
    LocalTexts names;  // +0x40
    char status[0x40];  // +0x2d0
    LocalTexts statuses;  // +0x310
    int32_t most_players;  // +0x5a0
    char creator[0x14];
    uint64_t created;  // +0x5b8
    uint8_t privacy, type, platform, pad_5c3[5];  // +0x5c0
    int32_t member_count;  // +0x5c8: what a new session's or an update's ends before
    SessionMember members[0x100];
};
static_assert(offsetof(SessionInfo, status) == 0x2d0 && offsetof(SessionInfo, most_players) == 0x5a0);
static_assert(offsetof(SessionInfo, privacy) == 0x5c0 && offsetof(SessionInfo, member_count) == 0x5c8 && offsetof(SessionInfo, members) == 0x5cc);
constexpr size_t kSessionInfoSent = offsetof(SessionInfo, member_count);

struct ManagedSession {  // the part of 00b641d0's that an update looks at
    uint32_t unknown_00;
    uint16_t flags;  // +0x04: 1 this machine is the host, 2 the session is known to the console's network
    uint8_t unknown_06[0xe];
    SessionKeys keys;  // +0x14
};
static_assert(offsetof(ManagedSession, keys) + offsetof(SessionKeys, id) == 0x50);
struct SessionPlayers {
    uint8_t unknown_00[8];
    int32_t private_slots, public_slots;  // +0x08
    uint8_t unknown_10[0x60];
    struct {
        uint16_t flags;  // 1 taken
        uint8_t unknown_02[0xe];
    } players[0x20];  // +0x70
};
static_assert(offsetof(SessionPlayers, players) == 0x70);

struct FoundSession {  // what the join manager gets: 002b4a20
    uint64_t account;
    PlayerIdentity player;  // +0x08: in it
    SessionKeys keys;       // +0x38
    uint8_t pad_86[2];
    int32_t from_session;  // +0x88: 0 the player was named by an invitation, 1 by the session
};
static_assert(sizeof(FoundSession) == 0x90 && offsetof(FoundSession, from_session) == 0x88);
constexpr size_t kFoundSession = 0x8c;  // copied

struct InvitationDialog {
    uint8_t open, sent;
};
struct InvitationGlobals {  // *0266d6a0
    SessionRequest* data() { return reinterpret_cast<SessionRequest*>(this); }
    uint8_t data_request[0x90];     // the session's keys
    SessionRequest info_request;    // +0x90: the session and who is in it
    SessionRequest invite_request;  // +0x128: the invitation and who sent it
    FoundSession found;             // +0x1c0
    char session[kSessionIdText];   // +0x250
    uint8_t read, usable, reading;  // +0x27d
    uint8_t last_found[kFoundSession];  // +0x280: the last usable one
    uint8_t pad_30c[4];
    InvitationDialog dialog;  // +0x310
    uint8_t asked;            // +0x312: there is an invitation to look at
    uint8_t asked_signed_out;
    Invitation invitation;  // +0x314
};
static_assert(offsetof(InvitationGlobals, invite_request) == 0x128 && offsetof(InvitationGlobals, found) == 0x1c0);
static_assert(offsetof(InvitationGlobals, session) == 0x250 && offsetof(InvitationGlobals, read) == 0x27d);
static_assert(offsetof(InvitationGlobals, last_found) == 0x280 && offsetof(InvitationGlobals, dialog) == 0x310);
static_assert(offsetof(InvitationGlobals, invitation) == 0x314 && sizeof(InvitationGlobals) == 0x3a0);
constexpr uint64_t kInvitationGlobals = 0x0266d6a0;
constexpr uint32_t kSessionFound = 0x25, kInvitationSent = 0x29;  // events

// The console's web request library as the engine keeps it.
struct WebUser {
    char online_id[0x14];
    int32_t context, uses;
};
struct WebUsers {
    WebUser users[4];
};
static_assert(sizeof(WebUsers) == 0x70);
struct WebLibrary {
    int32_t pool, ssl, http, filter, library, handle;
};
constexpr uint64_t kWebUsers = 0x02671bc8, kWebLibrary = 0x02671bc0, kWebFunctions = 0x02671bd8, kWebHeap = 0x02671bb8;
constexpr uint64_t kWebHeapLock = 0x02671bbc, kWebHeapSize = 0x02671bd0;

D1_GAME_ABI void invitations_init();                                                       // 002b40d0
D1_GAME_ABI void invitations_on_event(uint64_t account, uint32_t kind);                    // 002b4270
D1_GAME_ABI void invitations_shutdown();                                                   // 002b4360
D1_GAME_ABI void invitations_tick();                                                       // 002b4420
D1_GAME_ABI void invitation_read(InvitationGlobals* g, const uint64_t* account, const Invitation* invitation);  // 002b4600
D1_GAME_ABI void invitation_dialog_open(InvitationDialog* dialog, const uint64_t* account, const PlayerIdentity* player,
                                        const SessionKeys* keys, const char16_t* text);    // 002b47a0
D1_GAME_ABI uint8_t invitation_dialog_busy();                                              // 002b49b0
D1_GAME_ABI void invitation_check(InvitationGlobals* g);                                   // 002b4af0
D1_GAME_ABI void session_remove(int32_t session, uint8_t host, uint8_t online, SessionKeys* keys, SessionDone* done);  // 002b5ee0
D1_GAME_ABI void session_tick();                                                           // 002b60f0
D1_GAME_ABI void session_make(int32_t session, int32_t kind, uint8_t host, uint8_t online, SessionKeys* keys, SessionDone* done);  // 002b65a0
D1_GAME_ABI void session_make_abort(int32_t session);                                      // 002b6ac0
D1_GAME_ABI void session_update_abort(int32_t session);                                    // 002b6d10
D1_GAME_ABI void session_update(int32_t session, const ManagedSession* s, SessionDone* done, const SessionPlayers* players);  // 002b7160
D1_GAME_ABI void web_library_init(void* const* functions);                                 // 002c0b80
D1_GAME_ABI void web_library_shutdown();                                                   // 002c0ec0

// ------------------------------------------------------------------ what both builds do
inline SessionGlobals& session_globals() { return image_global<SessionGlobals>(kSessionGlobals); }

// A line of the engine's log ("networking:managed_session"): site is its {i32 number, guard}, made at its first use.
template <class... A>
void session_log(uint32_t level, uint64_t format_at, uint64_t site, A... values) {
    if (!game_function<D1_GAME_ABI uint8_t(uint32_t, uint32_t)>(0x000e4d70)(0x13, level)) return;
    const char* const format = &image_global<const char>(format_at);
    auto* const guard = &image_global<uint64_t>(site + 8);
    auto& number = image_global<int32_t>(site);
    if (__atomic_load_n(reinterpret_cast<uint8_t*>(guard), __ATOMIC_ACQUIRE) == 0 &&
        game_function<D1_GAME_ABI int32_t(uint64_t*)>(0x012aa7d0)(guard)) {  // __cxa_guard_acquire
        number = game_function<D1_GAME_ABI int32_t(const char*)>(0x000e4a10)(format);
        game_function<D1_GAME_ABI void(uint64_t*)>(0x012aa7e0)(guard);  // __cxa_guard_release
    }
    char line[0x140];
    game_function<D1_GAME_ABI int32_t(char*, const char*, ...)>(0x01008290)(line, format, values()...);
    game_function<D1_GAME_ABI void(int32_t, const char*)>(0x000e4aa0)(number, line);
}
inline const char* session_keys_text(const SessionKeys* k) { return game_function<D1_GAME_ABI const char*(const SessionKeys*)>(0x002ea0f0)(k); }
inline const char* session_id_text(const SessionId* id) { return game_function<D1_GAME_ABI const char*(const SessionId*)>(0x002e9f90)(id); }

inline void session_id_write(const SessionId* id, char (&text)[kSessionIdText]) {
    text[0] = 0;
    game_function<D1_GAME_ABI int32_t(const SessionId*, char*, int32_t)>(0x002e9a70)(id, text, kSessionIdText);
}
inline bool session_id_read(const char* text, SessionId* id) {
    return game_function<D1_GAME_ABI uint8_t(const char*, SessionId*)>(0x002e9b10)(text, id);
}
inline bool all_zero(const void* p, uint64_t bytes) { return game_function<D1_GAME_ABI uint8_t(const void*, uint64_t)>(0x0005ce00)(p, bytes); }
inline void copy_text(char* to, const char* from, int64_t size) {
    game_function<D1_GAME_ABI char*(char*, const char*, int64_t)>(0x00065030)(to, from, size);
}
inline bool signed_in_account(uint64_t* account) { return game_function<D1_GAME_ABI uint8_t(uint64_t*)>(0x00244ee0)(account); }

// Nothing to do: whoever asked is told at the next tick.
inline void session_answer(int32_t session, SessionDone* done, int32_t error) {
    SessionGlobals& g = session_globals();
    g.done = done, g.done_session = session, g.done_error = error;
}
inline void session_begin(uint32_t work, SessionRequest* request, int32_t session, SessionDone* done) {
    SessionGlobals& g = session_globals();
    g.work = work, g.request = request, g.callback = done, g.session = session;
}
// Whoever asked is told once.
inline void session_tell() {
    SessionGlobals& g = session_globals();
    if (!g.done) return;
    const uint32_t error = uint32_t(g.done_error);
    g.done(uint32_t(g.done_session) | uint64_t(error) << 32, error == 0, error);
    g.done = nullptr, g.done_session = -1, g.done_error = 0;
}
// What to do for a session to be made: nothing, tell of a failure, host one or join one.
enum class SessionPlan { kNothing, kFail, kHost, kJoin };
inline SessionPlan session_plan(int32_t kind, uint8_t host, uint8_t online, SessionKeys* keys) {
    bool wanted, registered;
    if (kind == 2) {
        wanted = online, registered = true;
    } else {
        wanted = kind == 0 && online;
        registered = !host || game_function<D1_GAME_ABI uint8_t(SessionKeys*)>(0x002e8b90)(keys);  // the address and key, made here
        if (registered) registered = game_function<D1_GAME_ABI uint8_t(SessionKeys*)>(0x002e8c80)(keys);  // told to the secure sockets
    }
    if (!wanted) return SessionPlan::kNothing;
    if (!registered) return SessionPlan::kFail;
    return host ? SessionPlan::kHost : SessionPlan::kJoin;
}
// Drops the session's address and key, and tells whether the network has to hear of it.
inline bool session_forget(uint8_t online, SessionKeys* keys) {
    if (!all_zero(keys, sizeof *keys)) game_function<D1_GAME_ABI void(SessionKeys*)>(0x002e8c90)(keys);
    if (!online) return false;
    if (!all_zero(&keys->id, sizeof keys->id)) return true;
    session_log(3, 0x016251e7, 0x0266ef68, [] { return session_globals().session; });  // never created
    return false;
}
constexpr uint64_t kGlobalsEnd = 0x0100c8c0;
inline void* engine_global(uint64_t slot, uint64_t name, uint64_t size, uint64_t tag, uint32_t kind) {
    const int32_t* const t = image_global<const int32_t*>(tag);
    game_function<D1_GAME_ABI void(void*, const char*, uint64_t, uint32_t, int32_t, uint32_t, uint32_t, uint32_t, void*)>(0x0023e010)(
        &image_global<uint8_t>(slot), &image_global<const char>(name), size, 4, t ? *t : -1, kind, 3, 0x19, &image_global<uint8_t>(kGlobalsEnd));
    return image_global<void*>(slot);
}
inline void engine_global_free(uint64_t slot) { game_function<D1_GAME_ABI void(void*)>(0x0023e240)(&image_global<uint8_t>(slot)); }
inline InvitationGlobals* invitation_globals() { return image_global<InvitationGlobals*>(kInvitationGlobals); }
inline void* invitations_listener() { return &image_global<uint8_t>(0x002b4270); }

}  // namespace d1::engine::platform
