// P0101: who plays, from the PC: the name in the settings, and whether there is a server to play on. Both are known at
// once, so there is no library to ask, no question to wait for and no console user, handle or request number. The PC has no
// subscription and no parental controls of its own for the game: a player who is online has every right. The token the
// sign-on service knows the player by is written where the engine wants it, without the console's authorization code, the
// auth client and its two requests to the network's token server.
#include "engine/platform/player_identity.h"

#include "native_identity.h"
#include "native_system.h"

namespace d1::engine::platform {
namespace {
constexpr int32_t kLocalPlayer = 0;  // PlatformUser::console_user of who is online: the PC has one player
constexpr int32_t kAdult = 30;       // (the engine asks for 13 and more)
void every_right(PlatformUser& user) {
    user.age = kAdult;
    user.restricted = 0;
    user.rights = (user.rights & ~kRightsLimited) | kRightsUnrestricted | kRightsPlus | kRightsChecked;
}
}  // namespace

D1_GAME_ABI void platform_users_init_enhanced(PlatformUsers* users) {
    platform_users_reset(*users);
    platform_users_listen(users);
}
D1_ENHANCED(00245f30, platform_users_init_enhanced);

D1_GAME_ABI void platform_users_event_enhanced(PlatformUsers* users, uint32_t event) {
    if (event == kSignInStateChanged) platform_users_look_again(*users);
}
D1_ENHANCED(00246060, platform_users_event_enhanced);

D1_GAME_ABI void platform_users_shutdown_enhanced(PlatformUsers*) { platform_users_stop_listening(); }
D1_ENHANCED(00246560, platform_users_shutdown_enhanced);

D1_GAME_ABI uint8_t platform_users_update_enhanced(PlatformUsers* users) {
    bool changed = platform_users_take_request(*users);
    if (users->look_again) {
        users->look_again = 0;
        const bool online = native_player_online();
        PlayerIdentity identity;
        char name[0x11];
        if (online) {
            char player[0x14] = {};
            game_function<D1_GAME_ABI void(char*, const char*)>(0x002483e0)(name, native_player_name());
            for (int i = 0; i < 0x10 && name[i]; ++i) player[i] = name[i];
            game_function<D1_GAME_ABI void(PlayerIdentity*, const char*)>(0x002b8580)(&identity, player);
        }
        for (int32_t i = 0; i < 4; ++i) {
            PlatformUser& user = users->users[i];
            if (user.id == 0) continue;
            if (!online) {
                if (user.identity.name[0] == 0) continue;
                platform_user_goes_offline(user, i);
            } else {
                if (platform_user_is(user, identity, name)) continue;
                platform_user_goes_online(user, i, kLocalPlayer, identity, name);
                every_right(user);
            }
            changed = true;
        }
    }
    for (PlatformUser& user : users->users) {
        if (user.id == 0 || user.console_user != kNoConsoleUser) continue;
        platform_user_no_rights(user);
        changed = true;
    }
    return changed;
}
D1_ENHANCED(002467a0, platform_users_update_enhanced);

// Rights don't change while a player is online, and nothing is for sale.
D1_GAME_ABI uint8_t platform_user_check_plus_enhanced(PlatformUser*) { return 1; }
D1_ENHANCED(002472d0, platform_user_check_plus_enhanced);
D1_GAME_ABI uint8_t platform_user_offer_plus_enhanced(PlatformUser*) { return 0; }
D1_ENHANCED(00247340, platform_user_offer_plus_enhanced);
D1_GAME_ABI void platform_user_check_rights_enhanced(ParentalCheck*, PlatformUser* user) {
    if (user->console_user != kNoConsoleUser) every_right(*user);
}
D1_ENHANCED(00247f60, platform_user_check_rights_enhanced);

// The engine asks only whether the account is a Japanese one (00550880). The port's accounts have no country.
D1_GAME_ABI uint8_t platform_user_in_japan_enhanced(const PlatformUser*) { return 0; }
D1_ENHANCED(002473e0, platform_user_in_japan_enhanced);

// No service decides who may come in: the answer is always there, and it is never "update first".
D1_GAME_ABI uint8_t online_needs_update_enhanced(uint8_t) { return 0; }
D1_ENHANCED(00247470, online_needs_update_enhanced);
D1_GAME_ABI uint8_t online_availability_known_enhanced() { return 1; }
D1_ENHANCED(00247530, online_availability_known_enhanced);
D1_GAME_ABI uint8_t online_player_known_enhanced() { return 1; }
D1_ENHANCED(00247570, online_player_known_enhanced);

D1_GAME_ABI uint8_t security_request_enter_enhanced(void*, SecurityClient* client) {
    PlayerIdentity player;
    game_function<D1_GAME_ABI void(const uint64_t*, PlayerIdentity*)>(0x002447a0)(&client->user, &player);
    char name[0x15] = {};
    for (int i = 0; i < 0x14; ++i) name[i] = player.name[i];
    client->token_size = native_sign_on_token(name, client->token, kTokenCapacity);
    client->next = client->token_size != 0 ? kSecurityTokenHere : kSecurityFailed;
    return 0;  // the state is over: there is nothing to wait for (002a6bd0)
}
D1_ENHANCED(002a6a00, security_request_enter_enhanced);

}  // namespace d1::engine::platform
