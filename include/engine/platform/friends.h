// The player's friends on the console's network, what each shows of their game (presence: the fireteam session's keys, by
// which a friend joins) and their real names. The engine's friends (002b2dc0, 002b3030) and names (002c6030) ask these. On
// the console the answers come through Sony's NP Toolkit; on the PC (P0106) from the port's backend
// (native/src/native_friends.h). Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/platform/sessions.h"

namespace d1::engine::platform {

struct alignas(8) PlatformTask {  // the engine's (0023a180 running, 0023a1a0 succeeded, 0023afb0 starts it, 0023aff0 waits)
    uint8_t bytes[0x28];
};

struct Friend {
    PlayerIdentity player;
    char name[0x11];  // +0x30
    uint8_t pad_41[3];
    uint32_t state;      // +0x44: kFriendOffline..
    uint8_t* presence;   // +0x48
    uint32_t presence_size;  // +0x50: 0 for none
    uint32_t pad_54;
};
static_assert(sizeof(Friend) == 0x58 && offsetof(Friend, presence) == 0x48);
enum : uint32_t { kFriendOffline, kFriendOnline, kFriendInGame };
constexpr uint32_t kMostFriends = 2000;

enum FriendsQuery : uint32_t { kFriendsNone, kFriendsList, kFriendsPresence, kFriendsDone, kFriendsFailed };
#pragma pack(push, 4)
struct FriendsPlatform {  // *0266f3d8
    const void* functions;
    struct Task {
        PlatformTask task;
        uint8_t answer[0x38];  // the toolkit's: a future, and from +0x60 a list of its friends
        struct {
            const void* unknown_00;
            const uint8_t *first, *last;
            const void *end, *unknown_20;
        } friends;
        uint64_t account;  // +0x88
        uint8_t presence;  // +0x90: what it asks for: all friends, or those in this game
        uint8_t pad_91[7];
    } list, in_game;
    Friend friends[kMostFriends];  // +0x138
    uint64_t account;              // +0x2b0b8: whose
    uint32_t count;
    uint32_t friend_presence;  // +0x2b0c4: bytes
    uint32_t query;            // +0x2b0c8: a FriendsQuery
    uint32_t pad_2b0cc;
    uint8_t* shown;        // +0x2b0d0: the player's own presence as last sent
    uint32_t shown_size;   // +0x2b0d8
    uint64_t status_account;  // +0x2b0dc
    char status[0x40];
    uint64_t shown_account;  // +0x2b124
    uint32_t pad_2b12c;
    PlayerIdentity shown_player;  // +0x2b130
    uint8_t is_shown, showing, status_changed;  // +0x2b160
    uint8_t pad_2b163[5];
};
#pragma pack(pop)
static_assert(sizeof(FriendsPlatform::Task) == 0x98 && offsetof(FriendsPlatform::Task, account) == 0x88);
static_assert(offsetof(FriendsPlatform, friends) == 0x138 && offsetof(FriendsPlatform, account) == 0x2b0b8);
static_assert(offsetof(FriendsPlatform, shown) == 0x2b0d0 && offsetof(FriendsPlatform, status_account) == 0x2b0dc);
static_assert(offsetof(FriendsPlatform, shown_account) == 0x2b124 && offsetof(FriendsPlatform, shown_player) == 0x2b130);
static_assert(offsetof(FriendsPlatform, is_shown) == 0x2b160 && sizeof(FriendsPlatform) == 0x2b168);
constexpr uint64_t kFriendsPlatform = 0x0266f3d8, kFriendsArena = 0x0266f3d2;
constexpr uint32_t kPresenceSet = 0x16, kPresenceFailed = 0x17;  // events

// The toolkit's friend, as far as it is read.
struct ToolkitFriend {
    char online_id[0x58];
    int32_t online;         // +0x58: 1
    uint8_t unknown_5c[0x7c];
    uint8_t presence[0x80];  // +0xd8
    uint8_t unknown_158[0x168];
};
static_assert(sizeof(ToolkitFriend) == 0x2c0 && offsetof(ToolkitFriend, presence) == 0xd8);
struct ToolkitPresence {  // what 00f91870 is asked to show
    int32_t user;
    uint8_t unknown_04[0x2c];
    struct {  // a string of the toolkit's (0100b3d0 makes one)
        uint64_t unknown_00;
        char* text;
        uint64_t unknown_10[2];
        uint64_t room;  // text is allocated from 0x10 on
    } status;            // +0x30
    uint8_t data[0x80];  // +0x58
    uint64_t data_size;  // +0xd8
    uint32_t what;       // +0xe0: 1 the data, 2 the status
    uint32_t pad_e4;
};
static_assert(offsetof(ToolkitPresence, data) == 0x58 && offsetof(ToolkitPresence, what) == 0xe0 && sizeof(ToolkitPresence) == 0xe8);

struct PlayerName {
    char name[0x11];
    char real_name[0x33];
};
struct NameQuery {
    uint64_t account;
    PlayerIdentity player;
};
static_assert(sizeof(NameQuery) == 0x38);
struct NameTask {
    PlatformTask task;
    uint8_t answer[0x300];
    NameQuery query;        // +0x328
    PlayerIdentity player;  // +0x360
    PlayerName name;        // +0x390
    uint32_t state;         // +0x3d4: 2 known
    uint8_t running;        // +0x3d8
    uint8_t pad_3d9[7];
};
static_assert(sizeof(NameTask) == 0x3e0 && offsetof(NameTask, query) == 0x328 && offsetof(NameTask, state) == 0x3d4);
struct NameQueries {  // 0266f410
    NameTask tasks[4];
    NameQuery waiting[0x6e];  // a ring
    int32_t first, count;
};
static_assert(offsetof(NameQueries, waiting) == 0xf80 && offsetof(NameQueries, first) == 0x2790);
constexpr uint64_t kNameQueries = 0x0266f410;

D1_GAME_ABI void friends_platform_init(uint32_t presence_size);                          // 002b8960
D1_GAME_ABI void friends_platform_shutdown();                                            // 002b8aa0
D1_GAME_ABI void friends_platform_tick();                                                // 002b8b30
D1_GAME_ABI void presence_show(const uint64_t* account, const uint8_t* data);            // 002b8c40
D1_GAME_ABI void friends_ask(const uint64_t* account);                                   // 002b8f60
D1_GAME_ABI void friends_listed(FriendsPlatform* g);                                     // 002b96b0
D1_GAME_ABI void friends_in_game_listed(FriendsPlatform* g);                             // 002b97e0
D1_GAME_ABI void names_shutdown();                                                       // 002bb8b0
D1_GAME_ABI void names_tick();                                                           // 002bb9b0
D1_GAME_ABI void name_ask(const uint64_t* account, const PlayerIdentity* player);        // 002bc0f0

inline FriendsPlatform* friends_platform() { return image_global<FriendsPlatform*>(kFriendsPlatform); }
inline NameQueries& name_queries() { return image_global<NameQueries>(kNameQueries); }
inline bool has_online_id(const PlayerIdentity* p) { return game_function<D1_GAME_ABI uint8_t(const PlayerIdentity*)>(0x002b8450)(p); }
inline void no_player(PlayerIdentity* p) { game_function<D1_GAME_ABI void(PlayerIdentity*)>(0x002b8260)(p); }
inline void player_of(const uint64_t* account, PlayerIdentity* p) {
    game_function<D1_GAME_ABI void(const uint64_t*, PlayerIdentity*)>(0x002447a0)(account, p);
}
inline void player_named(PlayerIdentity* p, const void* online_id) { game_function<D1_GAME_ABI void(PlayerIdentity*, const void*)>(0x002b8580)(p, online_id); }
inline FriendsPlatform* friends_memory(uint32_t presence_size) {
    return game_function<D1_GAME_ABI FriendsPlatform*(uint32_t, uint32_t, uint32_t, uint32_t, const char*, void*)>(0x000af600)(
        0xffff, 1, presence_size * (kMostFriends + 1) + uint32_t(sizeof(FriendsPlatform)), 0x19, &image_global<const char>(0x01625a23),
        &image_global<uint8_t>(kFriendsArena));
}

}  // namespace d1::engine::platform
