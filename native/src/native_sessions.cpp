// The fireteam's session on the port's backend (native_sessions.h).
#include "native_sessions.h"

#include <cstring>
#include <functional>
#include <mutex>
#include <utility>

#include "backend_ask.h"
#include "port.h"
#include "session_messages.h"
#include "settings.h"

namespace d1 {
namespace {
using namespace session_messages;

struct State {
    std::mutex lock;
    struct Own {
        uint32_t number = 0;  // of the last work asked for: an older one's end is nobody's
        NativeSessionState state = NativeSessionState::kNone;
        std::string id;
    } own;
    struct Other {
        uint32_t number = 0;
        NativeSessionState state = NativeSessionState::kNone;
        NativeFoundSession found{};
    } other;
};
State& state() {  // (as long as the program: its requests' thread may still run at the end)
    static State& s = *new State;
    return s;
}

bool ask(const char* method, const std::string& path, const char* type, const std::string& body, BackendReply& reply) {
    return backend_ask("sessionInvitation", method, "/v1/sessions" + path, type, body, reply);
}
void leave(const std::string& id) {
    BackendReply reply;
    if (ask("DELETE", "/" + id + "/members", nullptr, "", reply)) log("session: left %s", id.c_str());
}

// work: does it, and tells the session the player is in then (none: "") or that it failed.
void own_work(std::function<bool(std::string&)> work) {
    State& n = state();
    std::lock_guard l(n.lock);
    const uint32_t number = ++n.own.number;
    n.own.state = NativeSessionState::kWaiting;
    backend_run([&n, number, work = std::move(work)] {
        std::string id;
        const bool ok = work(id);
        {
            std::lock_guard l(n.lock);
            if (n.own.number == number) {
                n.own.state = ok ? NativeSessionState::kDone : NativeSessionState::kFailed;
                n.own.id = std::move(id);
                return;
            }
        }
        if (ok && !id.empty()) leave(id);  // given up meanwhile
    });
}
}  // namespace

void native_session_host(const uint8_t (&keys)[kNativeSessionKeys]) {
    own_work([body = new_session_body(keys)](std::string& id) {
        BackendReply reply;
        if (!ask("POST", "", (std::string("multipart/mixed; boundary=") + kBoundary).c_str(), body, reply)) return false;
        id = new_session(reply.body);
        if (id.empty()) return log("session: the backend's answer has no session id"), false;
        log("session: made %s", id.c_str());
        return true;
    });
}
void native_session_join(const char* id) {
    own_work([to = backend_id(id)](std::string& in) {
        BackendReply reply;
        if (!is_session_id(to) || !ask("POST", "/" + to + "/members", nullptr, "", reply)) return false;
        log("session: joined %s", to.c_str());
        in = to;
        return true;
    });
}
void native_session_leave(const char* id) {
    own_work([from = backend_id(id)](std::string&) {
        if (!is_session_id(from)) return false;
        BackendReply reply;
        if (!ask("DELETE", "/" + from + "/members", nullptr, "", reply)) return false;
        log("session: left %s", from.c_str());
        return true;
    });
}
NativeSessionState native_session_poll(std::string& id) {
    State& n = state();
    std::lock_guard l(n.lock);
    if (n.own.state == NativeSessionState::kNone || n.own.state == NativeSessionState::kWaiting) return n.own.state;
    id = std::move(n.own.id);
    n.own.id.clear();
    return std::exchange(n.own.state, NativeSessionState::kNone);
}
void native_session_cancel() {
    State& n = state();
    std::lock_guard l(n.lock);
    if (n.own.state != NativeSessionState::kWaiting) return;
    ++n.own.number;
    n.own.state = NativeSessionState::kFailed;
}

void native_session_find(const char* id) {
    State& n = state();
    std::lock_guard l(n.lock);
    const uint32_t number = ++n.other.number;
    n.other.state = NativeSessionState::kWaiting;
    backend_run([&n, number, id = backend_id(id)] {
        NativeFoundSession found;
        BackendReply session, keys;
        bool ok = is_session_id(id) && ask("GET", "/" + id, nullptr, "", session) && ask("GET", "/" + id + "/sessionData", nullptr, "", keys);
        if (ok) {
            found.player = last_member(session.body, settings().name);
            ok = !found.player.empty() && keys.body.size() == sizeof found.keys;
            if (ok) std::memcpy(found.keys, keys.body.data(), sizeof found.keys);
            log("session: %s has %s and %zu bytes of keys", id.c_str(), found.player.empty() ? "nobody in it" : found.player.c_str(), keys.body.size());
        }
        std::lock_guard l(n.lock);
        if (n.other.number != number) return;
        n.other.state = ok ? NativeSessionState::kDone : NativeSessionState::kFailed;
        n.other.found = std::move(found);
    });
}
NativeSessionState native_session_found(NativeFoundSession& found) {
    State& n = state();
    std::lock_guard l(n.lock);
    if (n.other.state == NativeSessionState::kNone || n.other.state == NativeSessionState::kWaiting) return n.other.state;
    if (n.other.state == NativeSessionState::kDone) found = std::move(n.other.found);
    return std::exchange(n.other.state, NativeSessionState::kNone);
}
void native_session_find_cancel() {
    State& n = state();
    std::lock_guard l(n.lock);
    ++n.other.number;
    n.other.state = NativeSessionState::kNone;
}

}  // namespace d1
