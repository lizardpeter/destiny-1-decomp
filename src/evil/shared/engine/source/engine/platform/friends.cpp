// The player's friends, presence and players' names through Sony's NP Toolkit (include/engine/platform/friends.h). Verified
// by tests/replay/verify_friends.py. The names are made up (records/names.tsv).
#include "engine/platform/friends.h"

#include <cstring>

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
bool running(void* task) { return call<D1_GAME_ABI uint8_t(void*)>(0x0023a180)(task); }
void wait(void* task) {
    if (running(task)) call<D1_GAME_ABI void(void*)>(0x0023aff0)(task);
}
void start(void* task) { call<D1_GAME_ABI void(void*)>(0x0023afb0)(task); }
bool task_succeeded(void* task) { return call<D1_GAME_ABI uint8_t(void*)>(0x0023a1a0)(task); }
bool answered(void* future) { return call<D1_GAME_ABI uint8_t(void*)>(0x00fd80f0)(future); }

struct FriendList {
    const uint8_t* first;
    uint32_t count;
    const ToolkitFriend* operator[](uint32_t i) const { return reinterpret_cast<const ToolkitFriend*>(first + size_t(i) * sizeof(ToolkitFriend)); }
};
FriendList friends_of(FriendsPlatform::Task& t) {
    const auto* const list = answered(t.answer) ? &t.friends : nullptr;  // (without an answer the original reads from nothing)
    return {list->first, uint32_t((list->last - list->first) / int64_t(sizeof(ToolkitFriend)))};
}
void* presence_listener() { return &image_global<uint8_t>(0x002b8a30); }
}  // namespace

D1_GAME_ABI void friends_platform_init(uint32_t presence_size) {
    FriendsPlatform* const g = friends_memory(presence_size);
    if (g) {
        uint8_t* const after = reinterpret_cast<uint8_t*>(g + 1);
        call<D1_GAME_ABI void(FriendsPlatform*, void*, uint32_t)>(0x002b9370)(g, after + presence_size, presence_size);
        g->shown = after;
        g->shown_size = presence_size;
        g->is_shown = 0, g->status_changed = 0;
        g->shown_account = 0;
        no_player(&g->shown_player);
        if (g->shown_size) std::memset(g->shown, 0, g->shown_size);
    }
    image_global<FriendsPlatform*>(kFriendsPlatform) = g;
    call<D1_GAME_ABI void(void*, uint64_t, uint64_t)>(0x002946c0)(presence_listener(), 1u << kPresenceSet | 1u << kPresenceFailed, 0);
}
D1_FAITHFUL(002b8960, friends_platform_init);

D1_GAME_ABI void friends_platform_shutdown() {
    FriendsPlatform* const g = friends_platform();
    wait(&g->list);
    wait(&g->in_game);
    g->query = kFriendsFailed;
    call<D1_GAME_ABI void(uint32_t)>(0x000af8f0)(image_global<uint16_t>(kFriendsArena));
    image_global<FriendsPlatform*>(kFriendsPlatform) = nullptr;
    call<D1_GAME_ABI void(void*)>(0x002946f0)(presence_listener());
}
D1_FAITHFUL(002b8aa0, friends_platform_shutdown);

D1_GAME_ABI void friends_platform_tick() {
    FriendsPlatform* const g = friends_platform();
    if (g->query == kFriendsPresence) {
        if (!running(&g->in_game)) call<D1_GAME_ABI void(FriendsPlatform*)>(0x002b97e0)(g);
    } else if (g->query == kFriendsList) {
        if (!running(&g->list)) call<D1_GAME_ABI void(FriendsPlatform*)>(0x002b96b0)(g);
    }
}
D1_FAITHFUL(002b8b30, friends_platform_tick);

D1_GAME_ABI void presence_show(const uint64_t* account, const uint8_t* data) {
    const auto global = [] { return friends_platform(); };
    global()->is_shown = 0;
    global()->showing = 1;
    global()->shown_account = *account;
    PlayerIdentity player;
    player_of(account, &player);
    if (!has_online_id(&player)) return;  // (showing stays set: records/bugs.tsv)
    const bool same_player = call<D1_GAME_ABI uint8_t(const PlayerIdentity*, const PlayerIdentity*)>(0x002b82d0)(&global()->shown_player, &player);
    FriendsPlatform* g = global();
    const bool changed = data && std::memcmp(g->shown, data, g->shown_size) != 0;
    if (g->status_changed && g->status_account != *account) g->status_changed = 0;
    if (!changed && same_player && !global()->status_changed) {
        global()->is_shown = 1;
        global()->showing = 0;
        return;
    }
    struct alignas(32) : ToolkitPresence {
    } show{};
    int32_t user, error = call<D1_GAME_ABI int32_t(int32_t*)>(0x012aac40)(&user);  // sceUserServiceGetInitialUser
    show.user = error == 0 ? user : -1;
    if (data) {
        g = global();
        std::memcpy(show.data, data, g->shown_size);
        show.data_size = g->shown_size;
        show.what = 1;
        error = call<D1_GAME_ABI int32_t(ToolkitPresence*, uint32_t)>(0x00f91870)(&show, 1);
    }
    g = global();
    if (g->status_changed && error == 0) {  // (without data, the user service's error)
        show.what = 2;
        call<D1_GAME_ABI void(void*, const char*, uint64_t)>(0x0100b3d0)(&show.status, g->status, std::strlen(g->status));
        error = call<D1_GAME_ABI int32_t(ToolkitPresence*, uint32_t)>(0x00f91870)(&show, 1);
        g = global();
    }
    if (error != 0) {
        g->showing = 0;
    } else {
        std::memcpy(&g->shown_player, &player, sizeof player);
        if (data) std::memcpy(g->shown, data, g->shown_size);
    }
    if (show.status.room >= 0x10) call<D1_GAME_ABI void(void*)>(0x012aaa40)(show.status.text);  // operator delete
}
D1_FAITHFUL(002b8c40, presence_show);

D1_GAME_ABI void friends_ask(const uint64_t* account) {
    FriendsPlatform* const g = friends_platform();
    g->account = *account;
    g->count = 0;
    g->list.account = *account;
    g->in_game.account = *account;
    g->query = kFriendsList;
    start(&g->list);
}
D1_FAITHFUL(002b8f60, friends_ask);

D1_GAME_ABI void friends_listed(FriendsPlatform* g) {
    if (!task_succeeded(&g->list)) {
        g->query = kFriendsFailed;
        return;
    }
    const FriendList list = friends_of(g->list);
    g->count = list.count > kMostFriends ? kMostFriends : list.count;
    for (uint32_t i = 0, n = g->count; i != n; ++i) {
        Friend& f = g->friends[i];
        player_named(&f.player, list[i]->online_id);
        call<D1_GAME_ABI void(char*, const char*)>(0x002483e0)(f.name, list[i]->online_id);
        f.state = list[i]->online == 1 ? kFriendOnline : kFriendOffline;
    }
    g->query = kFriendsPresence;
    start(&g->in_game);
}
D1_FAITHFUL(002b96b0, friends_listed);

D1_GAME_ABI void friends_in_game_listed(FriendsPlatform* g) {
    if (!task_succeeded(&g->in_game)) {
        g->query = kFriendsFailed;
        return;
    }
    const auto* const list = answered(g->in_game.answer) ? &g->in_game.friends : nullptr;
    if (g->count != 0) {
        const FriendList in_game{list->first, uint32_t((list->last - list->first) / int64_t(sizeof(ToolkitFriend)))};
        for (uint32_t i = 0; i < g->count; ++i) {
            Friend& f = g->friends[i];
            if (f.state != kFriendOnline) {
                f.presence_size = 0;
                continue;
            }
            uint32_t at = 0;
            for (; at < in_game.count; ++at) {
                OnlineId id;
                call<D1_GAME_ABI void(const PlayerIdentity*, OnlineId*)>(0x002b8460)(&f.player, &id);
                if (call<D1_GAME_ABI int32_t(const char*, const OnlineId*)>(0x012ab810)(in_game[at]->online_id, &id) == 0) break;  // sceNpCmpOnlineId
            }
            if (at < in_game.count) {
                std::memcpy(f.presence, in_game[at]->presence, friends_platform()->shown_size);
                f.presence_size = g->friend_presence;
                f.state = kFriendInGame;
            } else {
                char name[0x18];  // (for a log line that is gone)
                call<D1_GAME_ABI void(const char*, char*, int32_t)>(0x00248380)(f.name, name, 0x11);
                f.state = kFriendOnline;  // (its presence keeps the size it had; nobody reads it then)
            }
        }
    }
    g->query = kFriendsDone;
}
D1_FAITHFUL(002b97e0, friends_in_game_listed);

// ------------------------------------------------------------------ names
D1_GAME_ABI void names_shutdown() {
    NameQueries& q = name_queries();
    q.first = q.count = 0;
    for (NameTask& t : q.tasks)
        if (t.running && running(&t)) {
            call<D1_GAME_ABI void(void*)>(0x0023aff0)(&t);
            t.running = 0;
        }
}
D1_FAITHFUL(002bb8b0, names_shutdown);

D1_GAME_ABI void names_tick() {
    NameQueries& q = name_queries();
    for (NameTask& t : q.tasks)
        if (t.running && !running(&t)) {
            if (t.state == 2)
                call<D1_GAME_ABI uint8_t(const uint64_t*, const PlayerIdentity*, const char*, const char*)>(0x002c63c0)(&t.query.account, &t.player, t.name.name, t.name.real_name);
            else call<D1_GAME_ABI void(const uint64_t*, const PlayerIdentity*)>(0x002c61c0)(&t.query.account, &t.player);
            t.running = 0;
        }
    for (NameTask& t : q.tasks)
        if (!t.running && q.count != 0) {
            t.query = q.waiting[q.first];
            t.player = t.query.player;
            q.first = (q.first + 1) % 0x6e;
            --q.count;
            t.running = 1;
            start(&t);
        }
}
D1_FAITHFUL(002bb9b0, names_tick);

D1_GAME_ABI void name_ask(const uint64_t* account, const PlayerIdentity* player) {
    if (!has_online_id(player)) return;
    NameQueries& q = name_queries();
    for (NameTask& t : q.tasks)
        if (!t.running) {
            t.query.account = *account;
            t.query.player = t.player = *player;
            t.running = 1;
            return start(&t);
        }
    if (q.count >= 0x6e) return;
    q.waiting[(q.first + q.count) % 0x6e] = {*account, *player};
    ++q.count;
}
D1_FAITHFUL(002bc0f0, name_ask);

}  // namespace d1::engine::platform
