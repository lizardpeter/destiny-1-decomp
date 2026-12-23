// P0105: the sign-in screen on the PC. The port has no sign-in to open: with a server to play on the player is signed in,
// and the engine is asked to look again until it has seen it (platform_users_update); without one the screen says so at
// once, instead of offering a sign-in that can't come.
#include "engine/platform/sign_in_screen.h"

#include "native_identity.h"

namespace d1::engine::platform {

D1_GAME_ABI void sign_in_wait_tick_enhanced(SignInScreen* screen) {
    switch (screen->step) {
    case SignInStep::kAsk:
        if (native_player_online()) sign_in_wait(*screen, sign_in_clock());
        else screen->step = SignInStep::kFailed;
        break;
    case SignInStep::kWait: {
        const uint32_t now = sign_in_clock();
        sign_in_look_again();
        if (screen->until <= now) screen->step = SignInStep::kFailed;
        break;
    }
    case SignInStep::kFailed:
        sign_in_failed(native_player_online() ? kServiceUnreachable : kNotSignedIn);
        break;
    default: break;  // (the others belong to the console's sign-in, and are never entered)
    }
}
D1_ENHANCED(0079f850, sign_in_wait_tick_enhanced);

}  // namespace d1::engine::platform
