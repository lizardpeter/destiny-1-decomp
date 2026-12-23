// The sign-in screen's wait for the online service (the bootflow's platform sign-in, 0079f310, calls it each frame while
// the player isn't online). On the console it offers the system's own sign-in; on the PC (P0105) there is none to offer.
// Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::platform {

enum class SignInStep : int32_t {
    kAsk = 0,        // whether the player is signed in to the service
    kOffer = 1,      // the game's own message; its answer (0079fbc0) goes on
    kOpen = 2,       // the console's sign-in, in its error dialog
    kOpened = 3,     // until the console says it is closed (0079f2c0)
    kClosed = 4,     // until the game is in front again
    kSettle = 6,     // the service may take 3 s more
    kWait = 7,       // the engine learns of it (platform_users_update), 30 s at most
    kFailed = 8,
};
struct SignInScreen {
    uint8_t unknown_00[0x38];
    int32_t answer[2];      // +0x38: of the message (0079fba0 ..)
    int32_t unknown_40;
    SignInStep step;        // +0x44
    uint32_t until;         // +0x48, on the frame clock
    uint8_t unknown_4c[6];
    uint8_t asked_again;    // +0x52
};
static_assert(offsetof(SignInScreen, step) == 0x44 && offsetof(SignInScreen, asked_again) == 0x52);
constexpr uint32_t kSignInError = 0x19, kNotSignedIn = 0x86, kServiceUnreachable = 0x87;  // 00784e50's group and reasons

D1_GAME_ABI void sign_in_wait_tick(SignInScreen* screen);  // 0079f850

inline uint32_t sign_in_clock() {
    if (image_global<uint8_t>(0x026553a8)) return uint32_t(image_global<int64_t>(0x026553b0));
    return uint32_t(game_function<D1_GAME_ABI int64_t()>(0x000694d0)());
}
inline void sign_in_wait(SignInScreen& screen, uint32_t now) {
    screen.until = now + 30000;
    screen.step = SignInStep::kWait;
}
inline void sign_in_look_again() { game_function<D1_GAME_ABI void(uint32_t)>(0x002949c0)(0xc); }  // "the sign-in state changed"
inline void sign_in_failed(uint32_t reason) { game_function<D1_GAME_ABI void(uint32_t, uint32_t)>(0x00784e50)(kSignInError, reason); }

}  // namespace d1::engine::platform
