// The sign-in screen's wait for the console's online service (include/engine/platform/sign_in_screen.h). Verified by
// tests/replay/verify_sign_in_screen.py. The names are made up (records/names.tsv).
#include "engine/platform/sign_in_screen.h"

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
bool signed_in() {
    int32_t user, state;
    return call<D1_GAME_ABI int32_t(int32_t*)>(0x012aac40)(&user) == 0 &&                  // sceUserServiceGetInitialUser
           call<D1_GAME_ABI int32_t(int32_t, int32_t*)>(0x012ab590)(user, &state) == 0 &&  // sceNpGetState
           state == 2;
}
struct SystemStatus {  // sceSystemServiceGetStatus's
    int32_t events;
    uint8_t system_ui, overlay, cpu_mode, background_media;
    uint8_t reserved[128];
};
}  // namespace

D1_GAME_ABI void sign_in_wait_tick(SignInScreen* screen) {
    switch (screen->step) {
    case SignInStep::kAsk:
        if (signed_in()) {
            sign_in_wait(*screen, sign_in_clock());
        } else {
            screen->step = SignInStep::kOffer;
            const uint32_t message = image_global<uint32_t>(0x026cffa8);
            call<D1_GAME_ABI void(const uint32_t*, uint32_t, uint32_t, int32_t*)>(0x0078eab0)(&message, 1, 1, screen->answer);
        }
        break;
    case SignInStep::kOpen:
        if (call<D1_GAME_ABI uint8_t(uint32_t, uint32_t)>(0x00b405f0)(1, 0)) screen->step = SignInStep::kOpened;
        break;
    case SignInStep::kClosed: {
        SystemStatus status;
        if (call<D1_GAME_ABI int32_t(SystemStatus*)>(0x012aabf0)(&status) != 0) {  // sceSystemServiceGetStatus
            screen->step = SignInStep::kFailed;
            break;
        }
        if (status.system_ui || status.overlay) break;
        const bool in = signed_in();
        const uint32_t now = sign_in_clock();
        if (in) {
            sign_in_wait(*screen, now);
        } else {
            screen->until = now + 3000;
            screen->step = SignInStep::kSettle;
        }
        break;
    }
    case SignInStep::kSettle: {
        const bool in = signed_in();
        const uint32_t now = sign_in_clock();
        if (in) sign_in_wait(*screen, now);
        else if (screen->until <= now) screen->step = SignInStep::kFailed;
        break;
    }
    case SignInStep::kWait: {
        const uint32_t now = sign_in_clock();
        if (!screen->asked_again) {
            screen->asked_again = 1;
            call<D1_GAME_ABI void()>(0x00245c30)();  // whether the service lets the player in is asked again
        }
        sign_in_look_again();
        if (screen->until <= now) screen->step = SignInStep::kFailed;
        break;
    }
    case SignInStep::kFailed:
        sign_in_failed(signed_in() ? kServiceUnreachable : kNotSignedIn);
        break;
    default: break;
    }
}
D1_FAITHFUL(0079f850, sign_in_wait_tick);

}  // namespace d1::engine::platform
