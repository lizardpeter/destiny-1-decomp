// Invitations into a fireteam over the port's backend (native_invitations.h).
#include "native_invitations.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "backend_ask.h"
#include "frontend.h"
#include "port.h"
#include "invitation_messages.h"
#include "native_system.h"
#include "notice_card.h"
#include "pc_controller.h"
#include "pc_frontend.h"
#include "settings.h"

namespace d1 {
namespace {
using namespace invitation_messages;

constexpr seconds kPoll{5}, kPollLater{30};  // (later: the backend didn't answer)
constexpr seconds kJoinWithin{60};           // an accepted one that the game can't take by then is dropped
constexpr const char* kMine = "/v1/users/me/invitations";

struct State {
    std::mutex lock;
    NativeSessionState sent = NativeSessionState::kNone;
    uint32_t sent_number = 0;  // of the last one: an older one's end is nobody's
    bool polling = false;
    Time poll_at{};
    Desk desk;
    HeldAnswer held;
    bool taking = false;            // the backend is asked for an accepted one
    std::optional<Invitation> join;  // taken: for the engine, when it can join
    Time join_until{};
    int cards_being_made = 0;
    std::vector<std::weak_ptr<const ng::Notice>> cards;  // (gone when the presenter has let go of them)
};
State& state() {  // (as long as the program: its threads may still run at the end)
    static State& s = *new State;
    return s;
}
std::atomic<bool> g_asking{false};  // for the controller's reads, most of which have nothing to answer

bool ask(const char* method, const std::string& path, const std::string& body, BackendReply& reply) {
    return backend_ask("sessionInvitation", method, path, body.empty() ? nullptr : "application/json", body, reply);
}

// A card over the frame, made off the caller's thread. (With s.lock held.)
void show_card(State& s, std::string small, std::string large) {
    ++s.cards_being_made;
    std::thread([&s, small = std::move(small), large = std::move(large)] {
        uint32_t w = 0, h = 0;
        frontend::drawable_size(w, h);
        const std::shared_ptr<const ng::Notice> card = notice_card({}, small, large, 0x4fb286, std::clamp(ng::notice_scale(w, h), 0.5, 4.0));
        {
            std::lock_guard l(s.lock);
            --s.cards_being_made;
            s.cards.push_back(card);
        }
        ng::notices().post(card);
    }).detach();
}
bool card_up(State& s) {
    std::erase_if(s.cards, [](const auto& c) { return c.expired(); });
    return s.cards_being_made || !s.cards.empty();
}

void poll(State& s) {
    s.polling = true;
    backend_run([&s] {
        BackendReply reply;
        const bool ok = ask("GET", kMine, "", reply);
        const auto list = ok ? invitations(reply.body, settings().name) : std::vector<Invitation>();
        std::lock_guard l(s.lock);
        const Time now = Clock::now();
        s.polling = false;
        s.poll_at = now + (ok ? kPoll : kPollLater);
        if (ok) s.desk.heard(list, now);
    });
}

// The player's answer to the one on the screen. (With s.lock held.)
void answer(State& s, bool accept, Time now) {
    auto given = s.desk.answer(accept, now);
    if (!given) return;
    g_asking = false;
    log("invitation: %s's is %s", given->from.c_str(), accept ? "accepted" : "refused");
    if (accept) s.taking = true;
    else show_card(s, "Invitation refused", given->from);
    backend_run([&s, accept, i = std::move(*given)] {
        BackendReply reply;
        const bool ok = ask(accept ? "PUT" : "DELETE", std::string(kMine) + "/" + i.number, "", reply);
        if (!accept) return;
        // (used up by this: the backend says whether its sender is still there)
        const auto taken = ok ? invitation(reply.body, settings().name) : std::nullopt;
        std::lock_guard l(s.lock);
        s.taking = false;
        if (!taken || taken->number != i.number || taken->session != i.session || taken->from != i.from)
            return show_card(s, "The invitation has ended", i.from);
        s.join = *taken, s.join_until = Clock::now() + kJoinWithin;
        show_card(s, "Joining the fireteam of", i.from);
    });
}

// D1_INVITE_ANSWER=accept|refuse[@<seconds>] (testing): answers each invitation that long (2 s) after it is shown.
void scripted_answer(State& s, Time now) {
    static const char* const test = getenv("D1_INVITE_ANSWER");
    if (!test || !s.desk.asking(now)) return;
    static const char* const at = std::strchr(test, '@');
    static const double after = at ? std::atof(at + 1) : 2.0;
    if (std::chrono::duration<double>(now - s.desk.since()).count() >= after) answer(s, std::strncmp(test, "accept", 6) == 0, now);
}
}  // namespace

void native_invitation_send(const std::string& to, const std::string& session) {
    State& s = state();
    std::lock_guard l(s.lock);
    s.sent = NativeSessionState::kWaiting;
    backend_run([&s, number = ++s.sent_number, to, id = session_messages::backend_id(session)] {
        BackendReply reply;
        const bool good = session_messages::is_player_name(to) && session_messages::is_session_id(id);
        const bool ok = good && ask("POST", "/v1/sessions/" + id + "/invitations", invite_body(to), reply);
        log("invitation: to %s %s", good ? to.c_str() : "nobody", ok ? "sent" : "not sent");
        std::lock_guard l(s.lock);
        show_card(s,
                  ok                     ? "Invitation sent to"
                  : reply.status == 409  ? "Already in your fireteam"
                  : reply.status == 429  ? "Wait a moment before inviting again"
                                         : "The invitation could not be sent to",
                  good ? to : "this player");
        if (s.sent_number == number) s.sent = ok ? NativeSessionState::kDone : NativeSessionState::kFailed;
    });
}
NativeSessionState native_invitation_sent() {
    State& s = state();
    std::lock_guard l(s.lock);
    return s.sent == NativeSessionState::kWaiting ? s.sent : std::exchange(s.sent, NativeSessionState::kNone);
}

void native_invitations_tick() {
    State& s = state();
    const bool can_join = hooks_can_join();
    std::lock_guard l(s.lock);
    const Time now = Clock::now();
    if (can_join && !s.polling && now >= s.poll_at) poll(s);
    if (s.join) {
        if (can_join) {
            const auto event = event_of(*s.join);
            log("invitation: joining %s's session %s", s.join->from.c_str(), s.join->session.c_str());
            native_post_invitation(event.data(), event.size());
            s.join.reset();
        } else if (now >= s.join_until) {
            show_card(s, "The invitation has ended", s.join->from);
            s.join.reset();
        }
    }
    if (const Invitation* const i = s.desk.show(now, can_join && !s.taking && !s.join && !card_up(s))) {
        if (s.desk.since() == now) log("invitation: %s asks this player into session %s", i->from.c_str(), i->session.c_str());
        show_card(s, i->from + " invites you to their fireteam",
                  render::keyboard_prompts() ? "Join: F6    Refuse: F7" : "Join: hold D-pad up    Refuse: hold D-pad down");
    }
    scripted_answer(s, now);
    g_asking = s.desk.asking(now);
}

void native_invitation_answer(bool accept) {
    State& s = state();
    std::lock_guard l(s.lock);
    answer(s, accept, Clock::now());
}

void native_invitation_buttons(uint32_t held) {
    static std::atomic<bool> was{false};  // (once more after the question has gone: a hold ends with it)
    const bool asking = g_asking;
    if (!was.exchange(asking) && !asking) return;
    State& s = state();
    std::lock_guard l(s.lock);
    const Time now = Clock::now();
    if (const auto yes = s.held.read(held & controller::kDpadUp, held & controller::kDpadDown, asking, now)) answer(s, *yes, now);
}

}  // namespace d1
