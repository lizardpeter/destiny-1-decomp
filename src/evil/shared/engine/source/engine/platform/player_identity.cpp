// Who plays, asked of the console's online library (include/engine/platform/player_identity.h). Verified by
// tests/replay/verify_player_identity.py. The names are made up (records/names.tsv).
#include "engine/platform/player_identity.h"

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
int32_t initial_user(int32_t* user) { return call<D1_GAME_ABI int32_t(int32_t*)>(0x012aac40)(user); }  // sceUserServiceGetInitialUser

struct ConsolePlayer {  // SceNpId
    char name[0x14];
    uint8_t unknown_14[0x10];
};
int32_t console_player(int32_t user, ConsolePlayer* player) {
    return call<D1_GAME_ABI int32_t(int32_t, ConsolePlayer*)>(0x012ab5a0)(user, player);  // sceNpGetNpId
}

bool check_running(const void* check) { return call<D1_GAME_ABI uint8_t(const void*)>(0x0023a180)(check) != 0; }
void check_start(void* check) { call<D1_GAME_ABI void(void*)>(0x0023afb0)(check); }
void plus_ask(PlusCheck& plus, int32_t console_user, bool again) {
    plus.console_user = console_user;
    plus.asked_at = clock_ms();
    plus.taken = 0;
    plus.again = again;
    check_start(&plus);
}

// sceNpNotifyPlusFeature's: the console is told that a paid feature is in use.
struct PlusNotice {
    uint64_t size;
    int32_t user;
    uint32_t pad_0c;
    uint64_t features;
    uint64_t reserved[4];
};
static_assert(sizeof(PlusNotice) == 0x38);

const uint8_t* settings_a() { return call<D1_GAME_ABI const uint8_t*()>(0x0034e550)(); }  // tuning
const uint8_t* settings_b() { return call<D1_GAME_ABI const uint8_t*()>(0x0034e3c0)(); }
int32_t setting(const uint8_t* settings, uint32_t at) { return *reinterpret_cast<const int32_t*>(settings + at); }
}  // namespace

D1_GAME_ABI void platform_users_init(PlatformUsers* users) {
    users->plus_told_at = 0;
    users->request = 0;
    users->presence_changed = 0;
    int32_t priority = 700;
    call<D1_GAME_ABI int32_t(const int32_t*)>(0x012aac50)(&priority);  // sceUserServiceInitialize
    platform_users_listen(users);
    for (PlatformUser& user : users->users) {
        user.console_user = kNoConsoleUser;
        user.check_again = 0;
        call<D1_GAME_ABI void(ParentalCheck*)>(0x00246340)(&user.parental);
        user.age = 0;
        user.restricted = 1;
    }
}
D1_FAITHFUL(00245f30, platform_users_init);

D1_GAME_ABI void platform_users_event(PlatformUsers* users, uint32_t event) {
    if (event == kPresenceChanged) {
        platform_log(0x02651b50, 0x02651b58, 0x01620903, users->primary_controller);
        users->presence_changed = frame_clock_ms();
    } else if (event == kPlusMayHaveChanged) {
        if (settings_a()[0x60] == 0) return;
        for (PlatformUser& user : users->users)
            if (user.id != 0 && !check_running(&user.plus)) plus_ask(user.plus, user.console_user, true);
    } else if (event == kSignInStateChanged) {
        platform_users_look_again(*users);
    }
}
D1_FAITHFUL(00246060, platform_users_event);

D1_GAME_ABI void platform_users_shutdown(PlatformUsers* users) {
    for (PlatformUser& user : users->users) call<D1_GAME_ABI void(ParentalCheck*)>(0x002465b0)(&user.parental);
    platform_users_stop_listening();
    call<D1_GAME_ABI int32_t()>(0x012ab560)();  // sceUserServiceTerminate
}
D1_FAITHFUL(00246560, platform_users_shutdown);

D1_GAME_ABI uint8_t platform_users_update(PlatformUsers* users) {
    bool changed = platform_users_take_request(*users);
    const int64_t presence_changed = users->presence_changed;
    if (users->look_again || presence_changed != 0) {
        const int64_t waited = frame_clock_ms() - presence_changed;
        const bool may_leave = users->look_again || waited > setting(settings_a(), 0x64);
        users->look_again = 0;
        int32_t console_user = -1, state = 0;
        initial_user(&console_user);
        call<D1_GAME_ABI int32_t(int32_t, int32_t*)>(0x012ab590)(console_user, &state);  // sceNpGetState
        bool offline = true;
        PlayerIdentity identity;
        char name[0x11];
        if (state == 2) {  // signed in to the service
            ConsolePlayer player;
            console_player(console_user, &player);
            char console_name[0x11];
            call<D1_GAME_ABI int32_t(int32_t, char*, uint64_t)>(0x012aac60)(console_user, console_name, sizeof console_name);  // sceUserServiceGetUserName
            call<D1_GAME_ABI void(char*, const char*)>(0x002483e0)(name, console_name);
            const int32_t available = image_global<int32_t>(kAvailabilityResult);
            if (settings_b()[0x7d]) {
                int32_t presence = 0;
                call<D1_GAME_ABI int32_t(const ConsolePlayer*, int32_t*)>(0x012ab5b0)(&player, &presence);  // sceNpGetGamePresenceStatus
                offline = presence != 1;
            } else if (available == 0 || available == kNeedsUpdate || available == kNeedsSystemUpdate || available == int32_t(0x8055000b)) {
                offline = false;
            } else if (clock_ms() - image_global<uint32_t>(0x02651b30) > 30000) {
                platform_log(0x02651b34, 0x02651b38, 0x01620855, image_global<int32_t>(kAvailabilityResult));
                image_global<uint32_t>(0x02651b30) = clock_ms();
            }
            if (!offline) call<D1_GAME_ABI void(PlayerIdentity*, const ConsolePlayer*)>(0x002b8580)(&identity, &player);
        }
        for (int32_t i = 0; i < 4; ++i) {
            PlatformUser& user = users->users[i];
            if (user.id == 0) continue;
            if (offline) {
                if (!call<D1_GAME_ABI uint8_t(const PlayerIdentity*)>(0x002b8450)(&user.identity)) continue;
                if (!may_leave) {
                    if (clock_ms() - image_global<uint32_t>(0x02651ad0) > 10000) {
                        platform_log(0x02651ad4, 0x02651ad8, 0x0162059e, waited, i);
                        image_global<uint32_t>(0x02651ad0) = clock_ms();
                    }
                    continue;
                }
                platform_user_goes_offline(user, i);
                changed = true;
            } else if (!platform_user_is(user, identity, name)) {
                platform_user_goes_online(user, i, console_user, identity, name);
                changed = true;
            }
            users->presence_changed = 0;
        }
    }
    for (PlatformUser& user : users->users) {
        if (user.id == 0) continue;
        const int32_t console_user = user.console_user;
        if (call<D1_GAME_ABI uint8_t(const ParentalCheck*)>(0x002466a0)(&user.parental)) {
            call<D1_GAME_ABI void(PlusCheck*)>(0x002479e0)(&user.purchased);
            if (user.check_again) call<D1_GAME_ABI void(ParentalCheck*, PlatformUser*)>(0x00247d80)(&user.parental, &user);
            if (call<D1_GAME_ABI uint8_t(ParentalCheck*, PlatformUser*)>(0x00247e50)(&user.parental, &user)) changed = true;
            if (user.plus.taken && user.parental.taken) user.rights |= kRightsChecked;
        } else if (console_user == kNoConsoleUser) {
            platform_user_no_rights(user);
            changed = true;
        }
    }
    if (call<D1_GAME_ABI uint8_t()>(0x002459d0)()) {  // in an activity with other players
        const int32_t now = int32_t(clock_ms());
        PlusNotice notice{};
        if ((users->plus_told_at == 0 || int32_t(uint32_t(now) - uint32_t(users->plus_told_at)) > setting(settings_a(), 0x74)) &&
            initial_user(&notice.user) == 0) {
            notice.size = sizeof notice;
            notice.features = 1;
            call<D1_GAME_ABI int32_t(const PlusNotice*)>(0x012ab5c0)(&notice);  // sceNpNotifyPlusFeature
            users->plus_told_at = now;
        }
    }
    call<D1_GAME_ABI void(AvailabilityCheck*)>(0x002470a0)(&image_global<AvailabilityCheck>(kAvailability));
    return changed;
}
D1_FAITHFUL(002467a0, platform_users_update);

D1_GAME_ABI uint8_t platform_user_check_plus(PlatformUser* user) {
    if (check_running(&user->plus)) return 0;
    plus_ask(user->plus, user->console_user, true);
    return 1;
}
D1_FAITHFUL(002472d0, platform_user_check_plus);

D1_GAME_ABI uint8_t platform_user_offer_plus(PlatformUser* user) {
    if (user->purchase == 1 || user->purchase == 2) return 0;
    user->purchase = 1;
    plus_ask(user->purchased, user->console_user, true);
    return 1;
}
D1_FAITHFUL(00247340, platform_user_offer_plus);

D1_GAME_ABI uint8_t platform_user_in_japan(const PlatformUser* user) {
    char name[0x18], country[8];
    call<D1_GAME_ABI void(const PlayerIdentity*, char*)>(0x002b8460)(&user->identity, name);
    if (call<D1_GAME_ABI int32_t(const char*, char*)>(0x012ab5e0)(name, country) != 0) return 0;  // sceNpGetAccountCountry
    const char* const japan = &image_global<const char>(0x016206ac);  // "jp"
    const int64_t length = call<D1_GAME_ABI int64_t(const char*)>(0x000652b0)(japan);
    return call<D1_GAME_ABI int32_t(const char*, const char*, int64_t)>(0x00064f00)(country, japan, length) == 0;
}
D1_FAITHFUL(002473e0, platform_user_in_japan);

D1_GAME_ABI uint8_t online_needs_update(uint8_t ask) {
    int32_t result = image_global<int32_t>(kAvailabilityResult);
    if (ask) {
        const int32_t request = call<D1_GAME_ABI int32_t()>(0x012ab5f0)();  // sceNpCreateRequest
        result = 0;
        if (request > 0) {
            int32_t user;
            char name[0x14] = {};
            if (initial_user(&user) == 0 && call<D1_GAME_ABI int32_t(int32_t, char*)>(0x012ab5d0)(user, name) == 0)  // sceNpGetOnlineId
                result = call<D1_GAME_ABI int32_t(int32_t, const char*, void*)>(0x012ab600)(request, name, nullptr);  // sceNpCheckNpAvailability
            call<D1_GAME_ABI int32_t(int32_t)>(0x012ab610)(request);  // sceNpDeleteRequest
        }
    }
    return result == kNeedsUpdate || image_global<int32_t>(kAvailabilityResult) == kNeedsSystemUpdate;
}
D1_FAITHFUL(00247470, online_needs_update);

D1_GAME_ABI uint8_t online_availability_known() {
    const auto& check = image_global<AvailabilityCheck>(kAvailability);
    return check.answered && !check_running(&check) && !check.requested;
}
D1_FAITHFUL(00247530, online_availability_known);

D1_GAME_ABI uint8_t online_player_known() { return image_global<AvailabilityCheck>(kAvailability).player_known; }
D1_FAITHFUL(00247570, online_player_known);

D1_GAME_ABI void platform_user_check_rights(ParentalCheck* checks, PlatformUser* user) {
    const int32_t console_user = user->console_user;
    ConsolePlayer player;
    if (!check_running(checks) && console_player(console_user, &player) == 0) {
        for (int i = 0; i < 0x14; ++i) checks->player[i] = player.name[i];
        checks->asked_at = clock_ms();
        checks->taken = 0;
        check_start(checks);
    }
    auto& plus = *reinterpret_cast<PlusCheck*>(checks + 1);
    if (!check_running(&plus)) plus_ask(plus, console_user, false);
}
D1_FAITHFUL(00247f60, platform_user_check_rights);

// ------------------------------------------------------------------ the sign-on's token
D1_GAME_ABI uint8_t security_request_enter(void*, SecurityClient* client) {
    call<D1_GAME_ABI int32_t(uint32_t)>(0x012aa830)(0x9d);  // sceSysmoduleLoadModule
    // the service's client id, secret and scope (002962a0 keeps the first two)
    const char* const id = call<D1_GAME_ABI const char*()>(0x00296270)();
    const char* const secret = call<D1_GAME_ABI const char*()>(0x00296280)();
    void* const auth = client->auth_memory;
    call<D1_GAME_ABI void(void*, uint32_t, const void*, uint32_t)>(0x0122a7d0)(auth, 0, &image_global<const uint8_t>(0x012ad038), 0x1bb);  // bdAuthPS4
    client->auth = auth;
    PlayerIdentity player;
    call<D1_GAME_ABI void(const uint64_t*, PlayerIdentity*)>(0x002447a0)(&client->user, &player);
    char name[0x14];
    call<D1_GAME_ABI void(const PlayerIdentity*, char*)>(0x002b8460)(&player, name);
    if (platform_logged(0xd, 0)) platform_log(0x02655db8, 0x02655dc0, 0x01623be2);
    const char* const scope = call<D1_GAME_ABI const char*()>(0x00296290)();
    if (call<D1_GAME_ABI uint8_t(void*, const char*, const char*, const char*, const char*)>(0x0122b720)(client->auth, name, id, secret, scope)) return 1;
    if (platform_logged(0xd, 4)) platform_log(0x02655dc8, 0x02655dd0, 0x01623c1a);
    client->next = kSecurityFailed;
    return 0;
}
D1_FAITHFUL(002a6a00, security_request_enter);

}  // namespace d1::engine::platform
