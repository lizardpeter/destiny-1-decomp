// The player's friends and presence on the port's backend (native_friends.h).
#include "native_friends.h"

#include <mutex>
#include <utility>

#include "backend_ask.h"
#include "friend_messages.h"
#include "port.h"
#include "settings.h"

namespace d1 {
namespace {
struct State {
    std::mutex lock;
    uint32_t list_number = 0, shown_number = 0;  // of the last asked for: an older one's end is nobody's
    NativeFriendsState list = NativeFriendsState::kNone, shown = NativeFriendsState::kNone;
    std::vector<NativeFriend> friends;
};
State& state() {  // (as long as the program: its requests' thread may still run at the end)
    static State& s = *new State;
    return s;
}
std::string mine(const char* path) { return "/v1/users/" + settings().name + path; }
NativeFriendsState told(NativeFriendsState& s) {
    return s == NativeFriendsState::kWaiting ? s : std::exchange(s, NativeFriendsState::kNone);
}
}  // namespace

void native_friends_ask() {
    State& s = state();
    std::lock_guard l(s.lock);
    s.list = NativeFriendsState::kWaiting;
    backend_run([&s, number = ++s.list_number] {
        BackendReply reply;
        const bool ok = backend_ask("userProfile", "GET", mine("/friendList"), nullptr, "", reply);
        std::vector<NativeFriend> friends;
        if (ok)
            for (auto& f : friend_messages::friends(reply.body, settings().name, 2000)) friends.push_back({std::move(f.name), f.online, std::move(f.presence)});
        std::lock_guard l(s.lock);
        if (s.list_number != number) return;
        if (ok && friends.size() != s.friends.size()) log("friends: %zu", friends.size());
        s.list = ok ? NativeFriendsState::kDone : NativeFriendsState::kFailed;
        if (ok) s.friends = std::move(friends);
    });
}
NativeFriendsState native_friends_poll(std::vector<NativeFriend>& friends) {
    State& s = state();
    std::lock_guard l(s.lock);
    if (s.list == NativeFriendsState::kDone) friends = s.friends;
    return told(s.list);
}

void native_presence_show(const uint8_t* data, size_t size) {
    State& s = state();
    std::lock_guard l(s.lock);
    s.shown = NativeFriendsState::kWaiting;
    backend_run([&s, number = ++s.shown_number, body = friend_messages::presence_body(data, size)] {
        BackendReply reply;
        const bool ok = backend_ask("userProfile", "PUT", mine("/presence/gameData"), "application/json", body, reply);
        std::lock_guard l(s.lock);
        if (s.shown_number == number) s.shown = ok ? NativeFriendsState::kDone : NativeFriendsState::kFailed;
    });
}
NativeFriendsState native_presence_poll() {
    State& s = state();
    std::lock_guard l(s.lock);
    return told(s.shown);
}

}  // namespace d1
