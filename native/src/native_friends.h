// The player's friends on the port's backend, and what each shows of their game (P0106): the fireteam session's keys, by
// which a friend can join. The engine asks here and looks once a frame.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace d1 {
enum class NativeFriendsState { kNone, kWaiting, kDone, kFailed };

struct NativeFriend {
    std::string name;
    bool online = false;
    std::vector<uint8_t> presence;  // at most 128 bytes; empty for none
};
void native_friends_ask();
NativeFriendsState native_friends_poll(std::vector<NativeFriend>& friends);  // tells the end once

// Shows data to the player's friends in place of what they saw before.
void native_presence_show(const uint8_t* data, size_t size);
NativeFriendsState native_presence_poll();
}  // namespace d1
