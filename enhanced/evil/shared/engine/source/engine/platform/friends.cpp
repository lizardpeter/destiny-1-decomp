// P0106: the player's friends and presence are the port's backend's, asked directly (native_friends.h): no request to
// Sony's toolkit, no list of its records, no events to wait for. The engine's friends ask and look at the same places.
#include "engine/platform/friends.h"

#include <cstring>
#include <vector>

#include "native_friends.h"

namespace d1::engine::platform {

D1_GAME_ABI void friends_platform_init_enhanced(uint32_t presence_size) {
    FriendsPlatform* const g = friends_memory(presence_size);
    image_global<FriendsPlatform*>(kFriendsPlatform) = g;
    if (!g) return;
    std::memset(static_cast<void*>(g), 0, sizeof *g + presence_size);
    g->shown = reinterpret_cast<uint8_t*>(g + 1);
    g->shown_size = g->friend_presence = presence_size;
    uint8_t* presence = g->shown + presence_size;
    for (Friend& f : g->friends) f.presence = presence, presence += presence_size;
}
D1_ENHANCED(002b8960, friends_platform_init_enhanced);

D1_GAME_ABI void friends_platform_shutdown_enhanced() {
    image_global<FriendsPlatform*>(kFriendsPlatform) = nullptr;
    game_function<D1_GAME_ABI void(uint32_t)>(0x000af8f0)(image_global<uint16_t>(kFriendsArena));
}
D1_ENHANCED(002b8aa0, friends_platform_shutdown_enhanced);

static void copy_presence(uint8_t* to, uint32_t size, const std::vector<uint8_t>& from) {
    const size_t n = from.size() < size ? from.size() : size;
    if (n) std::memcpy(to, from.data(), n);
    if (n < size) std::memset(to + n, 0, size - n);
}

D1_GAME_ABI void friends_platform_tick_enhanced() {
    FriendsPlatform* const g = friends_platform();
    if (g->showing) {
        const NativeFriendsState shown = native_presence_poll();
        if (shown == NativeFriendsState::kDone) {
            g->is_shown = 1;
            g->showing = g->status_changed = 0;
        } else if (shown == NativeFriendsState::kFailed) {
            g->showing = 0;
            no_player(&g->shown_player);  // to be sent again
        }
    }
    if (g->query != kFriendsList) return;
    std::vector<NativeFriend> friends;
    const NativeFriendsState state = native_friends_poll(friends);
    if (state == NativeFriendsState::kWaiting) return;
    if (state != NativeFriendsState::kDone) {
        g->query = kFriendsFailed;
        return;
    }
    g->count = friends.size() < kMostFriends ? uint32_t(friends.size()) : kMostFriends;
    for (uint32_t i = 0; i < g->count; ++i) {
        const NativeFriend& from = friends[i];
        Friend& f = g->friends[i];
        char online_id[0x18] = {};
        std::memcpy(online_id, from.name.data(), from.name.size() < 0x10 ? from.name.size() : 0x10);
        player_named(&f.player, online_id);
        std::memcpy(f.name, online_id, sizeof f.name);
        // (the backend has only players of this game: one who is online is in it)
        f.state = from.online ? kFriendInGame : kFriendOffline;
        f.presence_size = from.online ? g->friend_presence : 0;
        if (from.online) copy_presence(f.presence, f.presence_size, from.presence);
    }
    g->query = kFriendsDone;
}
D1_ENHANCED(002b8b30, friends_platform_tick_enhanced);

// The line of text beside a player's name (status) was for the console's own screens: the backend shows it to nobody.
D1_GAME_ABI void presence_show_enhanced(const uint64_t* account, const uint8_t* data) {
    FriendsPlatform* const g = friends_platform();
    g->is_shown = 0, g->showing = 0;
    g->shown_account = *account;
    PlayerIdentity player;
    player_of(account, &player);
    if (!has_online_id(&player)) return;
    const bool same_player = game_function<D1_GAME_ABI uint8_t(const PlayerIdentity*, const PlayerIdentity*)>(0x002b82d0)(&g->shown_player, &player);
    if (data && (!same_player || std::memcmp(g->shown, data, g->shown_size) != 0)) {
        native_presence_show(data, g->shown_size);
        std::memcpy(g->shown, data, g->shown_size);
        g->showing = 1;
    } else {
        g->is_shown = 1, g->status_changed = 0;
    }
    g->shown_player = player;
}
D1_ENHANCED(002b8c40, presence_show_enhanced);

D1_GAME_ABI void friends_ask_enhanced(const uint64_t* account) {
    FriendsPlatform* const g = friends_platform();
    g->account = *account;
    g->count = 0;
    g->query = kFriendsList;
    native_friends_ask();
}
D1_ENHANCED(002b8f60, friends_ask_enhanced);

// A player's name is the one they are known by: there is no profile with a real name to read, so whoever asked is
// answered at the next tick.
D1_GAME_ABI void names_shutdown_enhanced() {
    NameQueries& q = name_queries();
    q.first = q.count = 0;
}
D1_ENHANCED(002bb8b0, names_shutdown_enhanced);

D1_GAME_ABI void names_tick_enhanced() {
    NameQueries& q = name_queries();
    for (int32_t left = q.count; left > 0; --left) {  // (an answer may ask for more: those are the next tick's)
        const NameQuery asked = q.waiting[q.first];
        q.first = (q.first + 1) % 0x6e;
        --q.count;
        PlayerName name{};
        std::memcpy(name.name, asked.player.bytes, sizeof name.name - 1);
        game_function<D1_GAME_ABI uint8_t(const uint64_t*, const PlayerIdentity*, const char*, const char*)>(0x002c63c0)(&asked.account, &asked.player,
                                                                                                                      name.name, name.real_name);
    }
}
D1_ENHANCED(002bb9b0, names_tick_enhanced);

D1_GAME_ABI void name_ask_enhanced(const uint64_t* account, const PlayerIdentity* player) {
    NameQueries& q = name_queries();
    if (!has_online_id(player) || q.count >= 0x6e) return;
    q.waiting[(q.first + q.count) % 0x6e] = {*account, *player};
    ++q.count;
}
D1_ENHANCED(002bc0f0, name_ask_enhanced);

}  // namespace d1::engine::platform
