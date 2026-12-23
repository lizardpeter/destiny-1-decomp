// P0106: no NP Toolkit (its 128 MB, its thread and its jobs), no store and no profile screen. The engine's own friends,
// presence and names are friends.cpp's.
#include "engine/platform/console_services.h"

#include "native_system.h"

namespace d1::engine::platform {

// The toolkit's thread told the engine that the player had signed in: whoever listens looks once more.
D1_GAME_ABI void toolkit_start_enhanced() {
    no_network_events();
    __atomic_store_n(&(&image_global<int32_t>(kPendingEvents))[kSignInChanged], 1, __ATOMIC_SEQ_CST);
}
D1_ENHANCED(00294bb0, toolkit_start_enhanced);
D1_GAME_ABI void toolkit_stop_enhanced() {}
D1_ENHANCED(00295430, toolkit_stop_enhanced);

// Nothing can be bought: the player is told, and for the game the store was closed again.
static void store_closed() {
    Store& s = store();
    s.step = kStoreIdle, s.result = kStoreClosed, s.code = 1;
    native_message_show("The console's store isn't on the PC: nothing can be bought here.");
}
D1_GAME_ABI void store_open_enhanced(const StoreRequest*) { store_closed(); }
D1_ENHANCED(002b5620, store_open_enhanced);
D1_GAME_ABI void store_open_code_enhanced(const StoreRequest*) { store_closed(); }
D1_ENHANCED(002b5740, store_open_code_enhanced);
D1_GAME_ABI void store_tick_enhanced() {}
D1_ENHANCED(002b53d0, store_tick_enhanced);

D1_GAME_ABI void profile_dialog_shutdown_enhanced() { game_function<D1_GAME_ABI void(void*)>(0x002946f0)(profile_listener()); }
D1_ENHANCED(00b405a0, profile_dialog_shutdown_enhanced);
D1_GAME_ABI void console_dialogs_tick_enhanced() {}
D1_ENHANCED(00b405c0, console_dialogs_tick_enhanced);
D1_GAME_ABI int32_t profile_dialog_open_enhanced(uint64_t, PlayerIdentity) { return -1; }  // not opened: nobody has a profile
D1_ENHANCED(00b407f0, profile_dialog_open_enhanced);

}  // namespace d1::engine::platform
