// P0102, P0121: the fireteam's session is kept by the port's backend, asked directly (native_sessions.h). The engine's managed
// sessions ask for the same work and are told of its end at the same place, once a frame; there is no console web request,
// request object, library or dialog behind it.
#include "engine/platform/sessions.h"

#include <cstring>

#include "native_invitations.h"
#include "native_sessions.h"

namespace d1::engine::platform {
static_assert(sizeof(SessionKeys) == kNativeSessionKeys);

// ------------------------------------------------------------------ the engine's managed sessions
D1_GAME_ABI void session_remove_enhanced(int32_t session, uint8_t host, uint8_t online, SessionKeys* keys, SessionDone* done) {
    if (!session_forget(online, keys)) return session_answer(session, done, 0);
    char id[kSessionIdText];
    session_id_write(&keys->id, id);
    native_session_leave(id);  // (the backend's session ends with the last player in it)
    session_begin(host ? kDelete : kLeave, nullptr, session, done);
}
D1_ENHANCED(002b5ee0, session_remove_enhanced);

D1_GAME_ABI void session_tick_enhanced() {
    SessionGlobals& g = session_globals();
    if (g.work != kNoWork) {
        std::string id;
        const NativeSessionState state = native_session_poll(id);
        if (state == NativeSessionState::kWaiting) return session_tell();
        bool ok = state == NativeSessionState::kDone;
        if (ok && g.work == kCreate) ok = session_id_read(id.c_str(), &g.keys->id);
        const auto number = [&] { return g.session; };
        const auto work_name = [&] { return (&image_global<const char* const>(kSessionWorkNames))[g.work]; };
        if (ok) session_log(2, 0x0162528a, 0x0266ef88, number, work_name);
        else session_log(4, 0x016252d0, 0x0266ef98, number, work_name, [] { return "the backend"; }, [] { return 0; }, [] { return 0; });
        g.done = g.callback, g.done_session = g.session, g.done_error = ok ? 0 : -1;
        session_begin(kNoWork, nullptr, -1, nullptr);
    }
    session_tell();
}
D1_ENHANCED(002b60f0, session_tick_enhanced);

D1_GAME_ABI void session_make_enhanced(int32_t session, int32_t kind, uint8_t host, uint8_t online, SessionKeys* keys, SessionDone* done) {
    SessionGlobals& g = session_globals();
    switch (session_plan(kind, host, online, keys)) {
    case SessionPlan::kNothing: return session_answer(session, done, 0);
    case SessionPlan::kFail: return session_answer(session, done, -1);
    case SessionPlan::kHost: {
        uint8_t bytes[kNativeSessionKeys];
        std::memcpy(bytes, keys, sizeof bytes);
        native_session_host(bytes);
        session_begin(kCreate, nullptr, session, done);
        g.keys = keys;
        return;
    }
    case SessionPlan::kJoin: {
        char id[kSessionIdText];
        session_id_write(&keys->id, id);
        native_session_join(id);
        return session_begin(kJoin, nullptr, session, done);
    }
    }
}
D1_ENHANCED(002b65a0, session_make_enhanced);

D1_GAME_ABI void session_make_abort_enhanced(int32_t) {
    const uint32_t work = session_globals().work;
    if (work == kCreate || work == kJoin) native_session_cancel();
}
D1_ENHANCED(002b6ac0, session_make_abort_enhanced);

// How many may join, the fireteam's name and its state are for the console's own screens: the backend needs none of them,
// so there is never an update to give up.
D1_GAME_ABI void session_update_abort_enhanced(int32_t) {}
D1_ENHANCED(002b6d10, session_update_abort_enhanced);
D1_GAME_ABI void session_update_enhanced(int32_t session, const ManagedSession*, SessionDone* done, const SessionPlayers*) {
    session_answer(session, done, 0);
}
D1_ENHANCED(002b7160, session_update_enhanced);

// ------------------------------------------------------------------ a session to join
D1_GAME_ABI void invitations_init_enhanced() {
    auto* const g = static_cast<InvitationGlobals*>(engine_global(kInvitationGlobals, 0x01625000, sizeof(InvitationGlobals), 0x01911630, 2));
    std::memset(static_cast<void*>(g), 0, sizeof *g);
    g->read = 1;
    game_function<D1_GAME_ABI void(void*, uint64_t, uint64_t)>(0x002946c0)(invitations_listener(), 1ull << kInvitation, 0);
}
D1_ENHANCED(002b40d0, invitations_init_enhanced);

D1_GAME_ABI void invitations_shutdown_enhanced() {
    game_function<D1_GAME_ABI void(void*)>(0x002946f0)(invitations_listener());
    native_session_find_cancel();
    engine_global_free(kInvitationGlobals);
}
D1_ENHANCED(002b4360, invitations_shutdown_enhanced);

D1_GAME_ABI void invitations_on_event_enhanced(uint64_t, uint32_t kind) {
    if (kind != kInvitation) return;
    InvitationGlobals* const g = invitation_globals();
    if (g->reading) {  // this one counts, not the one being looked at
        native_session_find_cancel();
        g->read = 1, g->reading = 0;
    }
    uint64_t account;
    g->asked_signed_out = !signed_in_account(&account);
    g->asked = 1;
    g->invitation = image_global<Invitation>(kInvitationSession);
}
D1_ENHANCED(002b4270, invitations_on_event_enhanced);

// "Join this session" says whether the player was invited, and by whom: that lets them into a fireteam that is by invitation
// only (00955ef0). The console's network was asked for the sender; the port's backend has already checked it (P0121).
constexpr size_t kInvitationFlags = 0x70, kInvitationFrom = 0x78;
static bool by_invitation(const Invitation& i) { return i.bytes[kInvitationFlags] & 1 && i.bytes[kInvitationFrom]; }

D1_GAME_ABI void invitation_read_enhanced(InvitationGlobals* g, const uint64_t* account, const Invitation* invitation) {
    std::memset(static_cast<void*>(&g->found), 0, sizeof g->found);
    g->found.account = *account;
    g->found.from_session = by_invitation(*invitation) ? 0 : 1;
    std::memcpy(g->session, invitation->bytes, sizeof g->session);
    g->session[sizeof g->session - 1] = 0;
    native_session_find(g->session);
    g->read = g->usable = 0;
    g->reading = 1;
}
D1_ENHANCED(002b4600, invitation_read_enhanced);

D1_GAME_ABI void invitation_check_enhanced(InvitationGlobals* g) {
    if (g->read) return;
    NativeFoundSession found;
    const NativeSessionState state = native_session_found(found);
    if (state == NativeSessionState::kWaiting) return;
    g->usable = 0;
    if (state == NativeSessionState::kDone) {
        char online_id[0x14] = {};
        if (g->found.from_session) std::memcpy(online_id, found.player.data(), found.player.size() < 0x10 ? found.player.size() : 0x10);
        else std::memcpy(online_id, g->invitation.bytes + kInvitationFrom, 0x10);
        game_function<D1_GAME_ABI void(PlayerIdentity*, const void*)>(0x002b8580)(&g->found.player, online_id);
        std::memcpy(&g->found.keys, found.keys, sizeof g->found.keys);
        g->usable = session_id_read(g->session, &g->found.keys.id);
    }
    g->read = 1;
}
D1_ENHANCED(002b4af0, invitation_check_enhanced);

D1_GAME_ABI void invitations_tick_enhanced() {
    InvitationGlobals* const g = invitation_globals();
    native_invitations_tick();
    if (g->dialog.open) {
        const NativeSessionState sent = native_invitation_sent();
        g->dialog.sent = sent == NativeSessionState::kDone;
        if (g->dialog.sent) game_function<D1_GAME_ABI void(uint32_t)>(0x002949c0)(kInvitationSent);
        if (sent != NativeSessionState::kWaiting) g->dialog.open = 0;
    }
    uint64_t account;
    if (g->asked && !g->reading && signed_in_account(&account)) {
        invitation_read_enhanced(g, &account, &g->invitation);
        g->asked = 0;
    }
    if (g->read) return;
    invitation_check_enhanced(g);
    if (!g->read) return;
    if (g->usable) {
        std::memcpy(g->last_found, &g->found, kFoundSession);
        game_function<D1_GAME_ABI void(uint32_t, const uint64_t*)>(0x00294a00)(kSessionFound, &g->found.account);
    }
    g->usable = g->reading = 0;
}
D1_ENHANCED(002b4420, invitations_tick_enhanced);

// Sending a player an invitation (P0121). The console opened a screen of its own for the player to send it from; here it
// goes to the backend at once, and a notice says how that went. The dialog's state is the engine's: open until then.
D1_GAME_ABI void invitation_dialog_open_enhanced(InvitationDialog* dialog, const uint64_t*, const PlayerIdentity* player, const SessionKeys* keys,
                                                 const char16_t*) {
    char id[kSessionIdText];
    session_id_write(&keys->id, id);
    // (a player from the roster has "@..." after the online id)
    const char* const name = reinterpret_cast<const char*>(player->bytes);
    size_t length = 0;
    while (length < sizeof player->bytes && name[length] && name[length] != '@') ++length;
    native_invitation_send(std::string(name, length), id);
    dialog->open = 1, dialog->sent = 0;
}
D1_ENHANCED(002b47a0, invitation_dialog_open_enhanced);
D1_GAME_ABI uint8_t invitation_dialog_busy_enhanced() { return invitation_globals()->dialog.open != 0; }
D1_ENHANCED(002b49b0, invitation_dialog_busy_enhanced);

// ------------------------------------------------------------------ the console's web request library: nothing asks it any more
D1_GAME_ABI void web_library_init_enhanced(void* const*) {}
D1_ENHANCED(002c0b80, web_library_init_enhanced);
D1_GAME_ABI void web_library_shutdown_enhanced() {}
D1_ENHANCED(002c0ec0, web_library_shutdown_enhanced);

}  // namespace d1::engine::platform
