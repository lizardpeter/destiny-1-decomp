// P0095: the engine's messages in windows of the PC's. The console's build answered them unseen here: the player never
// learned why the game had stopped. A window is open beside the game, which goes on and asks whether it is closed, as
// it asked the console.
#include "engine/platform/system_dialog.h"

#include "native_system.h"

namespace d1::engine::platform {

D1_GAME_ABI void message_screen_tick_enhanced(MessageScreen* screen) {
    message_screen_step(screen, [] { return !native_message_open(); });
}
D1_ENHANCED(0079eec0, message_screen_tick_enhanced);

D1_GAME_ABI void message_screen_show_enhanced(MessageScreen* screen) {
    const SystemMessage* const m = screen->messages[--screen->count];
    // (the console words these itself; the game has no text for them)
    native_message_show(m->type == 1 ? "This account's settings don't allow chat with other players."
                                     : "This account's settings don't allow content made by other players.");
    screen->state = 2;
}
D1_ENHANCED(0079ef50, message_screen_show_enhanced);

// The window always has its button: a PC game that has stopped is closed by the player.
D1_GAME_ABI void stop_message_show_enhanced(const char* text, uint8_t) { native_stop_message_show(text); }
D1_ENHANCED(00b40660, stop_message_show_enhanced);

D1_GAME_ABI uint8_t stop_message_closed_enhanced() { return !native_message_open(); }
D1_ENHANCED(00b40770, stop_message_closed_enhanced);

// The stop ends with its reason in the log, and in a window if the player wasn't told anything yet (a stop of kind 4,
// or one before the game could draw).
D1_GAME_ABI void stop_end_enhanced() { native_stop(&image_global<const char>(kStopReason)); }
D1_ENHANCED(00b40790, stop_end_enhanced);

// No crash screen: it is drawn into the console's display memory. The phases go to the log.
D1_GAME_ABI void crash_progress_enhanced(CrashProgress* p, int32_t percent, const char* what) {
    crash_progress_note(p, crash_phase(p), percent, what ? what : "");
}
D1_ENHANCED(0005b0e0, crash_progress_enhanced);

}  // namespace d1::engine::platform
