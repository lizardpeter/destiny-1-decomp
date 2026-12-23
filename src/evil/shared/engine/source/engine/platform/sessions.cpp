// The fireteam's session with the console's network, and the invitations into one (include/engine/platform/sessions.h).
// Verified by tests/replay/verify_sessions.py. The names are made up (records/names.tsv).
#include "engine/platform/sessions.h"

#include <cstring>
#include <initializer_list>

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
template <class F>
F* function_of(const SessionRequest* r, int i) { return reinterpret_cast<F*>(const_cast<void*>(r->functions[i])); }
const void* const* functions_at(uint64_t va) { return &image_global<const void* const>(va); }

void player_identity(const uint64_t* account, PlayerIdentity* p) { call<D1_GAME_ABI void(const uint64_t*, PlayerIdentity*)>(0x002447a0)(account, p); }
void online_id_of(const PlayerIdentity* p, OnlineId* id) { call<D1_GAME_ABI void(const PlayerIdentity*, OnlineId*)>(0x002b8460)(p, id); }
void signed_in_online_id(OnlineId* id) {
    uint64_t account;
    PlayerIdentity player;
    signed_in_account(&account);
    player_identity(&account, &player);
    online_id_of(&player, id);
}
void request_user(SessionRequest* r, const OnlineId* user) { call<D1_GAME_ABI void(SessionRequest*, const OnlineId*)>(0x002bc910)(r, user); }

// (the requests' forwarders)
bool has_user(SessionRequest* r) { return call<D1_GAME_ABI uint8_t(SessionRequest*)>(0x002ba070)(r); }
bool pending(SessionRequest* r) { return call<D1_GAME_ABI uint8_t(SessionRequest*)>(0x002ba0a0)(r); }
bool succeeded(SessionRequest* r) { return call<D1_GAME_ABI uint8_t(SessionRequest*)>(0x002ba0b0)(r); }
void abort_request(SessionRequest* r) { call<D1_GAME_ABI void(SessionRequest*)>(0x002ba270)(r); }
void end_request(SessionRequest* r) { call<D1_GAME_ABI void(SessionRequest*)>(0x002ba080)(r); }
void* at(void* p, size_t offset) { return static_cast<uint8_t*>(p) + offset; }

void session_name(SessionInfo& info) {
    char name[0x100], status[0x100];
    name[0] = status[0] = 0;
    call<D1_GAME_ABI void(char*, char*)>(0x002f1e70)(name, status);
    copy_text(info.name, name, sizeof info.name);
    copy_text(info.status, status, sizeof info.status);
}

struct Lock {  // the web heap's
    int32_t& word = image_global<int32_t>(kWebHeapLock);
    Lock() {
        for (int32_t spins = 0x3e; !taken();) {
            if (spins == 0) call<D1_GAME_ABI void()>(0x000f7680)();
            else --spins;
        }
    }
    ~Lock() { __atomic_store_n(&word, 0, __ATOMIC_SEQ_CST); }
    bool taken() {
        int32_t free = 0;
        return __atomic_compare_exchange_n(&word, &free, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    }
};
int32_t console_result(int32_t result) {
    if (result < 0) call<D1_GAME_ABI void(int32_t)>(0x0008e8a0)(result);
    return result;
}
}  // namespace

// ------------------------------------------------------------------ the engine's managed sessions
D1_GAME_ABI void session_remove(int32_t session, uint8_t host, uint8_t online, SessionKeys* keys, SessionDone* done) {
    if (!session_forget(online, keys)) return session_answer(session, done, 0);
    OnlineId user;
    signed_in_online_id(&user);
    char id[kSessionIdText];
    session_id_write(&keys->id, id);
    SessionGlobals& g = session_globals();
    if (host) {
        request_user(&g.remove, &user);
        call<D1_GAME_ABI void(SessionRequest*, const char*)>(0x002bcb10)(&g.remove, id);
        session_begin(kDelete, &g.remove, session, done);
    } else {
        request_user(&g.leave, &user);
        call<D1_GAME_ABI void(SessionRequest*, const char*, const OnlineId*)>(0x002bca90)(&g.leave, id, &user);
        session_begin(kLeave, &g.leave, session, done);
    }
}
D1_FAITHFUL(002b5ee0, session_remove);

D1_GAME_ABI void session_tick() {
    SessionGlobals& g = session_globals();
    const auto work_name = [&] { return (&image_global<const char* const>(kSessionWorkNames))[g.work]; };
    if (g.work != kNoWork) {
        const bool ok = function_of<D1_GAME_ABI uint8_t(SessionRequest*)>(g.request, 4)(g.request);
        if (ok) {
            if (g.work == kCreate) {
                char id[kSessionIdText];
                id[0] = 0;
                call<D1_GAME_ABI uint8_t(SessionRequest*, char*)>(0x002bebc0)(&g.create, id);
                session_id_read(id, &g.keys->id);
                session_log(2, 0x01625250, 0x0266ef78, [&] { return g.session; }, [&] { return +id; });  // created
            }
            session_log(2, 0x0162528a, 0x0266ef88, [&] { return g.session; }, work_name);  // succeeded
        } else {
            if (function_of<D1_GAME_ABI uint8_t(SessionRequest*)>(g.request, 2)(g.request)) return session_tell();
            SessionError error;
            function_of<D1_GAME_ABI void(SessionRequest*, SessionError*)>(g.request, 5)(g.request, &error);
            session_log(4, 0x016252d0, 0x0266ef98, [&] { return g.session; }, work_name, [] { return &image_global<const char>(0x012ad038); },
                        [&] { return error.code; }, [&] { return error.console; });  // failed
        }
        g.done = g.callback, g.done_session = g.session, g.done_error = ok ? 0 : -1;
        if (g.work == kUpdate) {
            if (!ok) session_log(2, 0x01625337, 0x0266efa8, [&] { return g.done_session; });  // counted as done all the same
            g.done_error = 0;
        }
        function_of<D1_GAME_ABI void(SessionRequest*)>(g.request, 0)(g.request);
        session_begin(kNoWork, nullptr, -1, nullptr);
    }
    session_tell();
}
D1_FAITHFUL(002b60f0, session_tick);

D1_GAME_ABI void session_make(int32_t session, int32_t kind, uint8_t host, uint8_t online, SessionKeys* keys, SessionDone* done) {
    OnlineId user;
    signed_in_online_id(&user);
    SessionGlobals& g = session_globals();
    switch (session_plan(kind, host, online, keys)) {
    case SessionPlan::kNothing: return session_answer(session, done, 0);
    case SessionPlan::kFail:
        session_log(4, 0x016257e7, 0x0266f088, [&] { return session; }, [&] { return session_keys_text(keys); },
                    [&] { return session_id_text(&keys->id); });
        return session_answer(session, done, -1);
    case SessionPlan::kHost: {
        const void* picture;
        uint64_t picture_size;
        call<D1_GAME_ABI void(const void**, uint64_t*)>(0x002bc830)(&picture, &picture_size);
        SessionInfo info;
        std::memset(&info, 0, kSessionInfoSent);
        session_name(info);
        info.most_players = 1;
        info.privacy = info.type = info.platform = 1;
        request_user(&g.create, &user);
        call<D1_GAME_ABI void(SessionRequest*, const SessionInfo*, const void*, uint64_t, const SessionKeys*, int32_t)>(0x002bd350)(
            &g.create, &info, picture, picture_size, keys, sizeof *keys);
        session_begin(kCreate, &g.create, session, done);
        g.keys = keys;
        session_log(2, 0x01625757, 0x0266f068, [&] { return session; }, [&] { return session_keys_text(keys); });
        return;
    }
    case SessionPlan::kJoin: {
        char id[kSessionIdText];
        session_id_write(&keys->id, id);
        request_user(&g.join, &user);
        call<D1_GAME_ABI void(SessionRequest*, const char*)>(0x002bd2c0)(&g.join, id);
        session_begin(kJoin, &g.join, session, done);
        session_log(2, 0x0162579d, 0x0266f078, [&] { return session; }, [&] { return session_keys_text(keys); },
                    [&] { return session_id_text(&keys->id); });
        return;
    }
    }
}
D1_FAITHFUL(002b65a0, session_make);

D1_GAME_ABI void session_make_abort(int32_t session) {
    SessionGlobals& g = session_globals();
    const auto number = [&] { return session; };
    session_log(2, 0x016253e0, 0x0266efc8, number);
    if (g.work == kJoin) {
        if (!call<D1_GAME_ABI uint8_t(SessionRequest*)>(0x002bd340)(&g.join)) session_log(3, 0x0162546d, 0x0266efe8, number);
    } else if (g.work == kCreate) {
        if (!call<D1_GAME_ABI uint8_t(SessionRequest*)>(0x002beb90)(&g.create)) session_log(3, 0x01625423, 0x0266efd8, number);
    } else {
        session_log(3, 0x016254b3, 0x0266eff8, number);  // none is being made
    }
}
D1_FAITHFUL(002b6ac0, session_make_abort);

D1_GAME_ABI void session_update_abort(int32_t session) {
    SessionGlobals& g = session_globals();
    const auto number = [&] { return session; };
    session_log(2, 0x01625527, 0x0266f008, number);
    if (g.work != kUpdate) return session_log(2, 0x01625610, 0x0266f038, number);  // none is going on
    if (call<D1_GAME_ABI uint8_t(SessionRequest*)>(0x002beb90)(&g.update)) session_log(2, 0x0162557f, 0x0266f018, number);
    else session_log(2, 0x016255c8, 0x0266f028, number);
}
D1_FAITHFUL(002b6d10, session_update_abort);

D1_GAME_ABI void session_update(int32_t session, const ManagedSession* s, SessionDone* done, const SessionPlayers* players) {
    if ((s->flags & 3) != 3) return session_answer(session, done, 0);
    OnlineId user;
    signed_in_online_id(&user);
    char id[kSessionIdText];
    session_id_write(&s->keys.id, id);
    SessionInfo info;
    std::memset(&info, 0, kSessionInfoSent);
    session_name(info);
    int32_t here = 0;
    for (const auto& p : players->players) here += p.flags & 1;
    const int32_t slots = int32_t(uint32_t(players->private_slots) + uint32_t(players->public_slots));
    info.most_players = slots < here ? here : slots;
    SessionGlobals& g = session_globals();
    request_user(&g.update, &user);
    call<D1_GAME_ABI void(SessionRequest*, const char*, const SessionInfo*)>(0x002bec30)(&g.update, id, &info);
    session_begin(kUpdate, &g.update, session, done);
}
D1_FAITHFUL(002b7160, session_update);

// ------------------------------------------------------------------ invitations
D1_GAME_ABI void invitations_init() {
    auto* g = static_cast<InvitationGlobals*>(engine_global(kInvitationGlobals, 0x01625000, sizeof(InvitationGlobals), 0x01911630, 2));
    if (g) {
        std::memset(static_cast<void*>(g), 0, sizeof *g);
        const auto request = call<D1_GAME_ABI void(void*)>(0x002c15c0);
        const auto json = call<D1_GAME_ABI void(void*)>(0x00f92fc0);
        g->data()->functions = functions_at(0x01911e50);
        call<D1_GAME_ABI void(void*)>(0x002c1f80)(at(g, 8));
        g->data()->functions = functions_at(0x01911710);
        const auto make = [&](SessionRequest& r, uint64_t base, uint64_t functions) {
            r.functions = functions_at(base);
            request(at(&r, 8));
            *static_cast<const void* const**>(at(&r, 8)) = functions_at(0x019120b0);
            json(at(&r, 0x78));
            r.functions = functions_at(functions);
        };
        make(g->info_request, 0x01911df0, 0x019116b0);
        make(g->invite_request, 0x01911b90, 0x01911650);
        g->session[0] = 0;
        g->read = 1, g->usable = 0, g->reading = 0;
        g->dialog.open = g->dialog.sent = 0;
        g = invitation_globals();
    }
    std::memset(at(g, offsetof(InvitationGlobals, asked)), 0, sizeof *g - offsetof(InvitationGlobals, asked));
    call<D1_GAME_ABI void(void*, uint64_t, uint64_t)>(0x002946c0)(invitations_listener(), 1ull << kInvitation, 0);
}
D1_FAITHFUL(002b40d0, invitations_init);

D1_GAME_ABI void invitations_shutdown() {
    call<D1_GAME_ABI void(void*)>(0x002946f0)(invitations_listener());
    InvitationGlobals* const g = invitation_globals();
    const auto request_end = call<D1_GAME_ABI void(void*)>(0x002c1650);
    const auto json_end = call<D1_GAME_ABI void(void*)>(0x00f928c0);
    const auto end = [&](SessionRequest& r, uint64_t base) {
        r.functions = functions_at(base);
        *static_cast<const void* const**>(at(&r, 8)) = functions_at(0x019120b0);
        json_end(at(&r, 0x78));
        request_end(at(&r, 8));
    };
    end(g->invite_request, 0x01911b90);
    end(g->info_request, 0x01911df0);
    g->data()->functions = functions_at(0x01911e50);
    request_end(at(g, 8));
    engine_global_free(kInvitationGlobals);
}
D1_FAITHFUL(002b4360, invitations_shutdown);

D1_GAME_ABI void invitations_on_event(uint64_t, uint32_t kind) {
    if (kind != kInvitation) return;
    const void* const invitation = call<D1_GAME_ABI const void*()>(0x002956c0)();
    InvitationGlobals* const g = invitation_globals();
    uint64_t account;
    const bool signed_in = signed_in_account(&account);
    if (g->reading)
        for (SessionRequest* const r : {g->data(), &g->info_request, &g->invite_request})
            if (has_user(r)) abort_request(r);
    g->asked = 1;
    g->asked_signed_out = !signed_in;
    std::memcpy(&g->invitation, invitation, sizeof g->invitation);
}
D1_FAITHFUL(002b4270, invitations_on_event);

D1_GAME_ABI void invitation_read(InvitationGlobals* g, const uint64_t* account, const Invitation* invitation) {
    PlayerIdentity player;
    OnlineId user;
    player_identity(account, &player);
    online_id_of(&player, &user);
    g->found.account = *account;
    call<D1_GAME_ABI void(PlayerIdentity*)>(0x002b8260)(&g->found.player);
    call<D1_GAME_ABI void(SessionKeys*)>(0x002e93e0)(&g->found.keys);
    g->found.from_session = 1;
    const char* const asked = reinterpret_cast<const char*>(invitation->bytes);
    copy_text(g->session, asked, sizeof g->session);
    if (asked[0x70] & 1) {
        char id[0x40];
        id[0] = 0;
        copy_text(id, asked + 0x30, 0x3c);
        call<D1_GAME_ABI void(SessionRequest*, const OnlineId*)>(0x002ba060)(&g->invite_request, &user);
        call<D1_GAME_ABI void(SessionRequest*, const OnlineId*, const char*, uint32_t, int32_t)>(0x002ba1a0)(&g->invite_request, &user, id, 0, 0);
    } else {
        request_user(&g->info_request, &user);
        call<D1_GAME_ABI void(SessionRequest*, const char*, uint32_t, int32_t)>(0x002bcb90)(&g->info_request, g->session, 1, 0);
    }
    call<D1_GAME_ABI void(SessionRequest*, const OnlineId*, SessionKeys*, int64_t)>(0x002bca10)(g->data(), &user, &g->found.keys, sizeof g->found.keys);
    call<D1_GAME_ABI void(SessionRequest*, const char*)>(0x002bd1a0)(g->data(), g->session);
    g->read = g->usable = 0;
    g->reading = 1;
}
D1_FAITHFUL(002b4600, invitation_read);

D1_GAME_ABI void invitation_check(InvitationGlobals* g) {
    if (g->read) return;
    SessionRequest *const info = &g->info_request, *const invite = &g->invite_request;
    if (pending(g->data()) || pending(info) || pending(invite)) return;
    const auto identity = call<D1_GAME_ABI void(PlayerIdentity*, const void*)>(0x002b8580);
    const bool no_invite = call<D1_GAME_ABI uint8_t(SessionRequest*)>(0x002ba090)(invite) && !succeeded(invite);
    // (asked twice, so a session that could not be read never counts as failed: records/bugs.tsv)
    const bool no_info = succeeded(info) && !succeeded(info);
    if (succeeded(g->data()) && !no_invite && !no_info) {
        bool bad_invite = false, bad_info = false;
        if (succeeded(invite)) {
            struct {
                uint8_t unknown_000[0xa], a[0x200], online_id[0x16];
                int32_t b;
                uint8_t unknown_224[0x1500], c, unknown_1725[0x2c], d, unknown_1752[0x3f], e, unknown_1792[0x5e];
            } read;
            static_assert(offsetof(decltype(read), online_id) == 0x20a && offsetof(decltype(read), b) == 0x220 && offsetof(decltype(read), e) == 0x1791);
            read.a[0] = 0, read.b = 0, read.c = read.d = read.e = 0;
            bad_invite = !call<D1_GAME_ABI uint8_t(SessionRequest*, void*)>(0x002ba280)(invite, &read);
            if (!bad_invite) identity(&g->found.player, read.online_id), g->found.from_session = 0;
        }
        if (succeeded(info)) {
            SessionInfo read;
            read.name[0] = read.status[0] = 0;
            read.names.count = read.statuses.count = read.member_count = 0;
            for (LocalText& t : read.names.texts) t.text[0] = 0;
            for (LocalText& t : read.statuses.texts) t.text[0] = 0;
            bad_info = !call<D1_GAME_ABI uint8_t(SessionRequest*, SessionInfo*)>(0x002bcc70)(info, &read);
            if (!bad_info) {  // the last one in it; with nobody in it, what is before the list (records/bugs.tsv)
                const auto* const members = reinterpret_cast<const uint8_t*>(&read) + offsetof(SessionInfo, members);
                identity(&g->found.player, members + int64_t(int32_t(uint32_t(read.member_count) - 1)) * int64_t(sizeof(SessionMember)));
                g->found.from_session = 1;
            }
        }
        bool bad = call<D1_GAME_ABI uint64_t(void*)>(0x000b2020)(at(g, 8)) != sizeof(SessionKeys);
        if (!bad) bad = !session_id_read(g->session, &g->found.keys.id);
        g->usable = !bad_invite && !bad_info && !bad;
    }
    g->read = 1;
}
D1_FAITHFUL(002b4af0, invitation_check);

D1_GAME_ABI void invitations_tick() {
    InvitationGlobals* g = invitation_globals();
    if (g->asked && !g->reading) {
        uint64_t account;
        if (signed_in_account(&account)) {
            call<D1_GAME_ABI void(InvitationGlobals*, const uint64_t*, const Invitation*)>(0x002b4600)(g, &account, &g->invitation);
            g->asked = 0;
        }
    }
    g = invitation_globals();
    if (!g->read) {
        call<D1_GAME_ABI void(InvitationGlobals*)>(0x002b4af0)(g);
        if (g->read) {
            if (g->usable) {
                std::memcpy(g->last_found, &g->found, kFoundSession);
                call<D1_GAME_ABI void(uint32_t, const uint64_t*)>(0x00294a00)(kSessionFound, &g->found.account);
            }
            for (SessionRequest* const r : {&g->invite_request, &g->info_request})
                if (has_user(r)) end_request(r);
            call<D1_GAME_ABI void(SessionRequest*)>(0x002ba150)(g->data());
            g->read = 1, g->usable = 0;
            g->reading = 0;
        }
    }
    g = invitation_globals();
    if (g->dialog.open && call<D1_GAME_ABI int32_t()>(0x012ab7a0)() == 3) {  // sceInvitationDialogUpdateStatus
        struct alignas(32) {
            uint64_t unknown_00;
            int32_t error, button;
            uint64_t unknown_10[5];
        } result{};
        call<D1_GAME_ABI int32_t(void*)>(0x012ab7b0)(&result);  // sceInvitationDialogGetResult
        g->dialog.sent = result.error == 0 && result.button == 0;
    }
    if (call<D1_GAME_ABI int32_t()>(0x012ab7c0)() == 3) {  // sceInvitationDialogGetStatus
        if (g->dialog.sent) call<D1_GAME_ABI void(uint32_t)>(0x002949c0)(kInvitationSent);
        call<D1_GAME_ABI int32_t()>(0x012ab7d0)();  // sceInvitationDialogTerminate
        g->dialog.open = 0;
    }
}
D1_FAITHFUL(002b4420, invitations_tick);

D1_GAME_ABI void invitation_dialog_open(InvitationDialog* dialog, const uint64_t* account, const PlayerIdentity* player, const SessionKeys* keys,
                                        const char16_t* text) {
    if (dialog->open) {
        call<D1_GAME_ABI int32_t()>(0x012ab7d0)();  // sceInvitationDialogTerminate
        dialog->open = 0;
    }
    OnlineId to;
    online_id_of(player, &to);
    char message[0x200], id[kSessionIdText], session[0x2e];
    call<D1_GAME_ABI void(const char16_t*, char*, int32_t, int32_t*)>(0x00066250)(text, message, sizeof message, nullptr);
    session_id_write(&keys->id, id);
    copy_text(session, id, sizeof session);
    struct alignas(32) {  // (the console's SceInvitationDialogSendInvitationParam)
        const char *message, *session;
        uint32_t dialog, pad_14;
        const OnlineId* to;
        uint32_t players;
        uint8_t reserved[0x1c];
    } send{};
    send.message = message, send.session = session, send.dialog = 1, send.to = &to, send.players = 1;
    struct alignas(32) {  // (SceInvitationDialogParam)
        uint64_t size;
        uint8_t reserved[0x24];
        uint32_t magic;
        uint32_t whole_size, mode;
        int32_t user;
        uint32_t pad_3c;
        uint64_t unknown_40;
        const void* send;
        uint8_t unknown_50[0x40];
    } param{};
    static_assert(offsetof(decltype(param), user) == 0x38 && offsetof(decltype(param), send) == 0x48 && sizeof param == 0xa0);
    param.size = 0x30;
    param.magic = uint32_t(reinterpret_cast<uintptr_t>(&param)) + 0xc0d1a109u;
    param.whole_size = 0x90;
    param.user = call<D1_GAME_ABI int32_t(const uint64_t*)>(0x00245ef0)(account);
    param.mode = 1;
    param.send = &send;
    call<D1_GAME_ABI int32_t()>(0x012ab7e0)();             // sceInvitationDialogInitialize
    call<D1_GAME_ABI int32_t(const void*)>(0x012ab7f0)(&param);  // sceInvitationDialogOpen
    dialog->open = 1, dialog->sent = 0;
}
D1_FAITHFUL(002b47a0, invitation_dialog_open);

D1_GAME_ABI uint8_t invitation_dialog_busy() {
    return invitation_globals()->dialog.open && call<D1_GAME_ABI int32_t()>(0x012ab7c0)() != 3;
}
D1_FAITHFUL(002b49b0, invitation_dialog_busy);

// ------------------------------------------------------------------ the web request library
D1_GAME_ABI void web_library_init(void* const* functions) {
    auto* const users = static_cast<WebUsers*>(engine_global(kWebUsers, 0x01626254, sizeof(WebUsers), 0x01912130, 1));
    if (users) std::memset(users, 0, sizeof *users);
    for (WebUser& u : users->users) {
        std::memset(u.online_id, 0, sizeof u.online_id);
        u.context = u.uses = -1;
    }
    auto* const l = static_cast<WebLibrary*>(engine_global(kWebLibrary, 0x0162626a, sizeof(WebLibrary), 0x01912120, 9));
    if (l) *l = {};
    auto* const table = &image_global<void*>(kWebFunctions);
    static constexpr uint64_t kImports[10] = {  // context create, delete; request create, delete, status, read, send, abort; push register, unregister
        0x01a1f320, 0x01a1f328, 0x01a1f330, 0x01a1f338, 0x01a1f340, 0x01a1f348, 0x01a1f368, 0x01a1f360, 0x01a1f358, 0x01a1f350};
    for (int i = 0; i < 10; ++i) table[i] = image_global<void*>(kImports[i]);
    *l = {-1, -1, -1, -1, -1, -1};
    if (functions)
        for (int i = 0; i < 10; ++i) table[i] = functions[i];
    l->pool = console_result(call<D1_GAME_ABI int32_t(const char*, int32_t, int32_t)>(0x012ab820)(&image_global<const char>(0x015bb0e0), 0x80000, 0));  // sceNetPoolCreate
    l->ssl = call<D1_GAME_ABI int32_t(uint64_t)>(0x012ab830)(0x40000);                                    // sceSslInit
    l->http = call<D1_GAME_ABI int32_t(int32_t, int32_t, uint64_t)>(0x012ab840)(l->pool, l->ssl, 0x40000);  // sceHttpInit
    l->library = console_result(call<D1_GAME_ABI int32_t(int32_t, uint64_t)>(0x012ab850)(l->http, 0x200000));  // sceNpWebApiInitialize
    image_global<uint16_t>(kWebHeap) = call<D1_GAME_ABI uint16_t(uint32_t, uint64_t, uint32_t, const char*)>(0x000b0c70)(
        1, image_global<uint64_t>(kWebHeapSize), 0x19, &image_global<const char>(0x015bb100));
}
D1_FAITHFUL(002c0b80, web_library_init);

D1_GAME_ABI void web_library_shutdown() {
    const WebLibrary* const l = image_global<WebLibrary*>(kWebLibrary);
    if (l->filter >= 0) call<D1_GAME_ABI int32_t(int32_t, int32_t)>(0x012ab860)(l->library, l->filter);         // sceNpWebApiDeleteServicePushEventFilter
    if (l->handle >= 0) console_result(call<D1_GAME_ABI int32_t(int32_t, int32_t)>(0x012ab870)(l->library, l->handle));  // sceNpWebApiDeleteHandle
    {
        const Lock lock;
        auto& heap = image_global<uint16_t>(kWebHeap);
        call<D1_GAME_ABI void(uint32_t)>(0x000b0d70)(heap);
        heap = 0xffff;
    }
    const auto end = [](uint64_t import, int32_t id) { console_result(call<D1_GAME_ABI int32_t(int32_t)>(import)(id)); };
    end(0x012ab880, l->library);  // sceNpWebApiTerminate
    end(0x012ab890, l->http);     // sceHttpTerm
    end(0x012ab8a0, l->ssl);      // sceSslTerm
    end(0x012ab8b0, l->pool);     // sceNetPoolDestroy
    engine_global_free(kWebLibrary);
    engine_global_free(kWebUsers);
}
D1_FAITHFUL(002c0ec0, web_library_shutdown);

}  // namespace d1::engine::platform
