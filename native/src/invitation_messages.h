// The invitations into a fireteam (native_invitations.h), without the network, the window or the clock: what is said to
// the backend and read back, which invitation the player is asked about and for how long, and the controller's answer.
// Everything read here comes from other players: every name, id and count is checked.
#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "session_messages.h"

namespace d1::invitation_messages {
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using std::chrono::milliseconds;
using std::chrono::seconds;

constexpr size_t kMost = 16;  // (as many as the backend keeps for a player)

struct Invitation {
    std::string number;   // the backend's; digits only (it goes into a request's path)
    std::string from;     // the player who sent it
    std::string session;  // theirs
};

inline bool is_number(std::string_view n) {
    return !n.empty() && n.size() <= 20 && std::all_of(n.begin(), n.end(), [](char c) { return c >= '0' && c <= '9'; });
}
// One invitation as the backend writes it; none when anything in it can't be used.
inline std::optional<Invitation> invitation(std::string_view one, std::string_view me) {
    using namespace session_messages;
    const std::string_view number = text_after(one, "invitationId"), from = text_after(one, "onlineId"), session = text_after(one, "sessionId");
    if (!is_number(number) || !is_player_name(from) || from == me || !is_session_id(session)) return {};
    return Invitation{std::string(number), std::string(from), std::string(session)};
}
inline std::vector<Invitation> invitations(std::string_view answer, std::string_view me) {
    std::vector<Invitation> all;
    for (const std::string_view one : json_look::objects_in(answer, "invitations")) {
        if (all.size() == kMost) break;
        if (auto i = invitation(one, me)) all.push_back(std::move(*i));
    }
    return all;
}
inline std::string invite_body(std::string_view to) { return "{\"to\":\"" + std::string(to) + "\"}"; }

// The engine's parameter of the console's "join this session" event (engine/platform/system_service.h Invitation), for
// an invitation: the session's id at 0, the invitation's at 0x30, flags at 0x70 (1: by invitation), the sender at 0x78.
constexpr size_t kEventSize = 0x8c;
inline std::array<uint8_t, kEventSize> event_of(const Invitation& i) {
    std::array<uint8_t, kEventSize> e{};
    const auto put = [&](size_t at, size_t most, const std::string& text) { std::copy_n(text.begin(), std::min(text.size(), most), e.begin() + at); };
    put(0, 0x2c, i.session), put(0x30, 0x3b, i.number), put(0x78, 0x10, i.from);
    e[0x70] = 1;
    return e;
}

// Which invitation the player is asked about: one at a time, for kAsk, its card again whenever it has gone. An
// unanswered one isn't shown again, and nobody the player refused is shown for kRefused.
class Desk {
public:
    static constexpr seconds kAsk{30}, kRefused{60};
    static constexpr milliseconds kCard{5500};  // a card's time on the screen (gfx/display_notice.h)
    static constexpr milliseconds kSeen{500};   // before that a key wasn't an answer to this one

    // What waits for the player now, as the backend says.
    void heard(const std::vector<Invitation>& list, Time now) {
        const auto has = [&](const std::string& number) { return std::any_of(list.begin(), list.end(), [&](const Invitation& i) { return i.number == number; }); };
        std::erase_if(known_, [&](const std::string& n) { return !has(n); });
        std::erase_if(refused_, [&](const auto& r) { return r.second <= now; });
        if (asked_ && !has(asked_->number)) asked_.reset();  // withdrawn
        waiting_.clear();
        for (const Invitation& i : list)
            if (std::find(known_.begin(), known_.end(), i.number) == known_.end() &&
                std::none_of(refused_.begin(), refused_.end(), [&](const auto& r) { return r.first == i.from; }))
                waiting_.push_back(i);
    }
    // The invitation whose card is to be shown now, or null. free: no card is up and the player could join.
    const Invitation* show(Time now, bool free) {
        if (asked_ && free && now + kCard > until_) asked_.reset();  // (no time for another card)
        if (!free) return nullptr;
        if (!asked_) {
            if (waiting_.empty()) return nullptr;
            asked_ = std::move(waiting_.front());
            waiting_.erase(waiting_.begin());
            known_.push_back(asked_->number);
            since_ = now, until_ = now + kAsk;
        }
        return &*asked_;
    }
    bool asking(Time now) const { return asked_ && now >= since_ + kSeen && now < until_; }
    Time since() const { return since_; }
    // The player's answer to the one shown; none when there is nothing to answer.
    std::optional<Invitation> answer(bool accept, Time now) {
        if (!asking(now)) return {};
        if (!accept) refused_.emplace_back(asked_->from, now + kRefused);
        return std::exchange(asked_, std::nullopt);
    }

private:
    std::vector<Invitation> waiting_;
    std::vector<std::string> known_;  // shown before, of those the backend still has
    std::vector<std::pair<std::string, Time>> refused_;
    std::optional<Invitation> asked_;
    Time since_{}, until_{};
};

// The controller's answer: the D-pad held up (yes) or down (no) for kHold. A hold from before the question doesn't count,
// and the game sees the buttons as ever.
class HeldAnswer {
public:
    static constexpr milliseconds kHold{1000};
    std::optional<bool> read(bool up, bool down, bool asking, Time now) {
        const int held = up == down ? 0 : up ? 1 : -1;
        if (!asking) return ready_ = false, was_ = 0, std::nullopt;
        if (!held) return ready_ = true, was_ = 0, std::nullopt;
        if (!ready_) return {};
        if (held != was_) return was_ = held, since_ = now, std::nullopt;
        if (now - since_ < kHold) return {};
        ready_ = false;
        return held > 0;
    }

private:
    bool ready_ = false;  // let go since the question came
    int was_ = 0;
    Time since_{};
};

}  // namespace d1::invitation_messages
