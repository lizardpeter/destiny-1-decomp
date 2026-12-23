// Who plays: the signed-in users ("Platform User", 026519d0), and the token the sign-on service knows the player by (the
// "platform security client", 02655ce8). On the console both come from its online library (libSceNpManager, libSceNpAuth);
// on the PC (P0101) from the player's name in the settings. Names and layouts are made up (records/names.tsv), the states'
// from the executable's own type names.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::platform {

// ------------------------------------------------------------------ the signed-in users
struct PlayerIdentity {  // how the engine names a player everywhere (002b8260 empties it, 002b82d0 compares two)
    char name[0x14];     // up to 16 characters
    uint8_t unknown_14[0x14];
    uint64_t hash;       // +0x28: of the name (012330e0)
};
static_assert(sizeof(PlayerIdentity) == 0x30);

#pragma pack(push, 1)
struct OnlineCheck {  // a question to the online library, asked and waited for by a job
    const void* functions;
    const char* name;
    int32_t result;  // +0x10
    int32_t state;   // +0x14: 1 queued, 2 waiting, 3 done
    int64_t timeout, began;
    int32_t request;  // +0x28
};
struct ParentalCheck {  // +0x64 of a user: age and restrictions
    OnlineCheck check;
    int8_t age;         // +0x2c
    uint8_t restrictions[3];
    uint8_t done, pad_31[3];
    uint32_t asked_at;  // +0x34
    uint8_t taken, pad_39[3];
    char player[0x14];  // +0x3c
};
struct PlusCheck {      // +0xb4: whether the console's subscription, which online play needs, is there
    OnlineCheck check;
    uint8_t authorized, reserved[0x20], done, pad_4e[2];
    uint32_t asked_at;  // +0x50
    uint8_t taken, pad_55[3];
    int32_t console_user;  // +0x58
    uint8_t again, pad_5d[3];  // +0x5c: asked again when it fails
    int32_t failures;
    uint32_t unknown_64;
};
struct PlatformUser {
    uint64_t id;       // random; 0: nobody
    PlayerIdentity identity;  // empty while offline
    int32_t controller;       // +0x38
    char name[0x11];          // +0x3c
    uint8_t pad_4d[3];
    uint32_t rights;          // +0x50
    uint32_t unknown_54;
    uint32_t online_since;    // +0x58
    uint8_t guest;            // +0x5c
    uint8_t check_again;      // +0x5d
    uint8_t pad_5e[2];
    int32_t console_user;     // +0x60; kNoConsoleUser while offline
    ParentalCheck parental;   // +0x64
    PlusCheck plus, purchased;  // +0xb4, +0x11c
    int32_t purchase;         // +0x184: 0 none, 1 asked whether it is there, 2 the shop is open, 3 asked again
    uint32_t unknown_188;
    int32_t age;              // +0x18c
    uint8_t restricted;       // +0x190: may not play online
    uint8_t pad_191[7];
};
struct PlatformUsers {  // +0x108 of the globals (026519d8)
    PlatformUser users[4];
    int32_t signed_in;        // +0x660
    int32_t request;          // +0x664: 1 sign in, 2 sign out
    int32_t request_controller;
    uint8_t look_again, pad_66d[3];  // +0x66c: ask who is online
    int32_t plus_told_at;     // +0x670
    uint32_t pad_674;
    int64_t presence_changed;  // +0x678
    uint8_t unknown_680[8];
    int32_t primary_controller;  // +0x688
};
struct AvailabilityCheck {  // 02651a38: whether the online service lets this player in
    OnlineCheck check;
    int32_t answer;
    uint8_t done;
    char player[0x14];  // +0x31
    uint8_t player_known, pad_46[2];
    int64_t asked_at;   // +0x48
    uint8_t requested, answered;  // +0x50
};
#pragma pack(pop)
static_assert(sizeof(ParentalCheck) == 0x50 && offsetof(ParentalCheck, player) == 0x3c && sizeof(PlusCheck) == 0x68);
static_assert(offsetof(PlatformUser, rights) == 0x50 && offsetof(PlatformUser, console_user) == 0x60 && offsetof(PlatformUser, plus) == 0xb4);
static_assert(offsetof(PlatformUser, purchase) == 0x184 && offsetof(PlatformUser, age) == 0x18c && sizeof(PlatformUser) == 0x198);
static_assert(offsetof(PlatformUsers, look_again) == 0x66c && offsetof(PlatformUsers, primary_controller) == 0x688);
static_assert(offsetof(AvailabilityCheck, player_known) == 0x45 && offsetof(AvailabilityCheck, answered) == 0x51);

constexpr uint64_t kAvailability = 0x02651a38, kAvailabilityResult = 0x02651af0;
constexpr int32_t kNoConsoleUser = -1;
constexpr int32_t kNeedsUpdate = int32_t(0x8055000f), kNeedsSystemUpdate = int32_t(0x80550010);  // libSceNpManager's
constexpr uint32_t kSignInStateChanged = 0xc, kPlusMayHaveChanged = 0x2f, kPresenceChanged = 0x32;  // network events
enum Rights : uint32_t {
    kRightSignedIn = 1,
    kRightsUnrestricted = 0x70,  // three bits, all from one of the parental restrictions
    kRightsPlus = 0xc000,        // online play is paid for
    kRightCameOnline = 0x100000,
    kRightsLimited = 0xc0000,    // two bits, from another of them
    kRightsChecked = 0x1000000,  // both checks have answered
    kRightsCheckFailed = 0x2000000,
};

D1_GAME_ABI void platform_users_init(PlatformUsers* users);                     // 00245f30
D1_GAME_ABI void platform_users_event(PlatformUsers* users, uint32_t event);    // 00246060
D1_GAME_ABI void platform_users_shutdown(PlatformUsers* users);                 // 00246560
D1_GAME_ABI uint8_t platform_users_update(PlatformUsers* users);                // 002467a0
D1_GAME_ABI uint8_t platform_user_check_plus(PlatformUser* user);               // 002472d0
D1_GAME_ABI uint8_t platform_user_offer_plus(PlatformUser* user);               // 00247340
D1_GAME_ABI uint8_t platform_user_in_japan(const PlatformUser* user);           // 002473e0
D1_GAME_ABI uint8_t online_needs_update(uint8_t ask);                           // 00247470
D1_GAME_ABI uint8_t online_availability_known();                                // 00247530
D1_GAME_ABI uint8_t online_player_known();                                      // 00247570
D1_GAME_ABI void platform_user_check_rights(ParentalCheck* checks, PlatformUser* user);  // 00247f60

// The engine's own clocks and log, as these functions use them.
inline uint32_t clock_ms() { return game_function<D1_GAME_ABI uint32_t()>(0x000697a0)(); }
inline int64_t frame_clock_ms() {
    if (image_global<uint8_t>(0x026553a8)) return image_global<int64_t>(0x026553b0);
    return game_function<D1_GAME_ABI int64_t()>(0x000694d0)();
}
// A line of the log: its format is registered once (the number at `kind`, the guard at `kind` + 8 or, for some, + 4).
template <class... Args>
inline void platform_log(uint64_t kind, uint64_t guard, uint64_t format, Args... args) {
    if (!__atomic_load_n(&image_global<uint8_t>(guard), __ATOMIC_ACQUIRE) &&
        game_function<D1_GAME_ABI int32_t(void*)>(0x012aa7d0)(&image_global<uint8_t>(guard)) != 0) {
        image_global<int32_t>(kind) = game_function<D1_GAME_ABI int32_t(const char*)>(0x000e4a10)(&image_global<const char>(format));
        game_function<D1_GAME_ABI void(void*)>(0x012aa7e0)(&image_global<uint8_t>(guard));
    }
    char line[0x140];
    game_function<D1_GAME_ABI void(char*, const char*, ...)>(0x01008290)(line, &image_global<const char>(format), args...);
    game_function<D1_GAME_ABI void(int32_t, const char*)>(0x000e4aa0)(image_global<int32_t>(kind), line);
}
inline bool platform_logged(int32_t area, int32_t level) {
    return game_function<D1_GAME_ABI uint8_t(int32_t, int32_t)>(0x000e4d70)(area, level) != 0;
}

inline void identity_clear(PlayerIdentity& identity) { game_function<D1_GAME_ABI void(PlayerIdentity*)>(0x002b8260)(&identity); }

// The parts of the users' functions that are the engine's own.
inline void platform_user_leave(PlatformUsers& users, PlatformUser& user) {
    user.id = 0;
    identity_clear(user.identity);
    user.rights &= ~kRightSignedIn;
    --users.signed_in;
}
// A controller's request to sign in or out (00246630, 00246660). True: something changed.
inline bool platform_users_take_request(PlatformUsers& users) {
    PlatformUser& user = users.users[users.request_controller];
    if (users.request == 2) {
        if (user.id == 0) return false;
        platform_log(0x02651ab0, 0x02651ab8, 0x0162051d, users.request_controller);
        platform_user_leave(users, user);
        users.request = 0;
        return true;
    }
    if (users.request != 1) return false;
    if (user.id != 0) {  // signed out now, and in at the next update
        platform_log(0x02651aa0, 0x02651aa8, 0x0162049e, users.request_controller);
        platform_user_leave(users, user);
        return true;
    }
    do game_function<D1_GAME_ABI void(int32_t, void*)>(0x002e9160)(8, &user.id);
    while (user.id == 0);
    user.rights = (user.rights & ~(kRightsChecked | kRightSignedIn)) | kRightSignedIn;
    user.check_again = 0;
    ++users.signed_in;
    users.request = 0;
    users.look_again = 1;
    platform_log(0x02651a90, 0x02651a98, 0x01620463, users.request_controller);
    return true;
}
inline void platform_user_goes_offline(PlatformUser& user, int32_t index) {
    platform_log(0x02651ae0, 0x02651ae8, 0x01620610, index);
    user.console_user = kNoConsoleUser;
    identity_clear(user.identity);
    game_function<D1_GAME_ABI void(char*)>(0x0006c520)(user.name);
}
inline bool platform_user_is(const PlatformUser& user, const PlayerIdentity& identity, const char* name) {
    return game_function<D1_GAME_ABI uint8_t(const PlayerIdentity*, const PlayerIdentity*)>(0x002b82d0)(&user.identity, &identity) &&
           game_function<D1_GAME_ABI uint8_t(const char*, const char*)>(0x00248350)(name, user.name);
}
inline void platform_user_goes_online(PlatformUser& user, int32_t index, int32_t console_user, const PlayerIdentity& identity,
                                      const char (&name)[0x11]) {
    platform_log(0x02651ac0, 0x02651ac8, 0x01620559, index);
    user.console_user = console_user;
    for (int i = 0; i < 0x11; ++i) user.name[i] = name[i];
    user.identity = identity;
    user.online_since = clock_ms();
    user.rights |= kRightCameOnline;
}
// Offline, a user has a child's rights until they are known.
inline void platform_user_no_rights(PlatformUser& user) {
    user.age = 0x12;
    user.restricted = 0;
    user.rights = (user.rights & ~(kRightsUnrestricted | kRightsPlus | kRightsLimited | kRightsChecked)) | kRightsLimited;
}
inline void platform_users_reset(PlatformUsers& users) {
    users.plus_told_at = 0;
    users.request = 0;
    users.presence_changed = 0;
    for (PlatformUser& user : users.users) {
        user.console_user = kNoConsoleUser;
        user.check_again = 0;
        user.age = 0;
        user.restricted = 1;
    }
}
constexpr uint64_t kPlatformUsersEvents = 1ull << kSignInStateChanged | 1ull << kPlusMayHaveChanged;
inline void platform_users_listen(PlatformUsers* users) {
    game_function<D1_GAME_ABI void(const void*, uint64_t, void*)>(0x002946c0)(&image_global<const uint8_t>(0x00246060), kPlatformUsersEvents, users);
}
inline void platform_users_stop_listening() {
    game_function<D1_GAME_ABI void(const void*)>(0x002946f0)(&image_global<const uint8_t>(0x00246060));
}
inline void platform_users_look_again(PlatformUsers& users) {
    if (clock_ms() - image_global<uint32_t>(0x02651b40) > 1000) {
        platform_log(0x02651b44, 0x02651b48, 0x0162088b, users.primary_controller);
        image_global<uint32_t>(0x02651b40) = clock_ms();
    }
    users.look_again = 1;
    game_function<D1_GAME_ABI void()>(0x00059550)();  // the machine's name, as the engine writes it
}

// ------------------------------------------------------------------ the sign-on's token
// The states of 02655ce8 (002a6820 runs them): initializing, checking cache, sending request, updating cache, complete.
struct SecurityClient {
    uint8_t finished;
    uint8_t pad_01[3];
    uint32_t before, state, next;  // +0x04; a state's function writes `next` to leave it
    void* auth_memory;             // +0x10: where the console's auth client is made
    void* auth;                    // +0x18
    PlayerIdentity cached_for;     // +0x20
    int64_t cached_at;             // +0x50
    char* token;                   // +0x58: 0x1000 bytes
    uint64_t token_size;           // +0x60
    uint64_t user;                 // +0x68: a PlatformUser's id
};
static_assert(offsetof(SecurityClient, cached_for) == 0x20 && offsetof(SecurityClient, token) == 0x58 && offsetof(SecurityClient, user) == 0x68);
constexpr uint32_t kSecurityTokenHere = 4, kSecurityFailed = 6;
constexpr uint32_t kTokenCapacity = 0x1000;

D1_GAME_ABI uint8_t security_request_enter(void* state, SecurityClient* client);  // 002a6a00

}  // namespace d1::engine::platform
