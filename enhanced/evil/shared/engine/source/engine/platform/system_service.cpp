// P0095: what the engine asked the console's system software for, from the PC: the language is the PC's (or the
// setting's) when the game's files for it are installed, the name is the setting's. The game runs on when another
// window is in front, and Windows suspends a process without asking it, so neither of the console's states is ever
// entered. "Join" hands its session straight to the engine. No library is loaded for any of it.
#include "engine/platform/system_service.h"

#include "native_system.h"

namespace d1::engine::platform {

D1_GAME_ABI uint8_t system_services_init_enhanced() { return 1; }
D1_ENHANCED(00002280, system_services_init_enhanced);

D1_GAME_ABI void system_modules_unload_enhanced() {}
D1_ENHANCED(000022c0, system_modules_unload_enhanced);

D1_GAME_ABI void application_state_tick_enhanced() { native_app_tick(); }
D1_ENHANCED(00067490, application_state_tick_enhanced);

D1_GAME_ABI uint8_t user_name_enhanced(char* out, int32_t size) {
    if (!game_function<D1_GAME_ABI uint8_t()>(0x000014d0)())
        game_function<D1_GAME_ABI char*(char*, const char*, int64_t)>(0x00065030)(out, native_player_name(), size);
    return 1;
}
D1_ENHANCED(000687d0, user_name_enhanced);

D1_GAME_ABI void language_init_enhanced() { image_global<uint32_t>(kLanguage) = native_language(); }
D1_ENHANCED(00291870, language_init_enhanced);

D1_GAME_ABI void network_events_tick_enhanced() {
    game_function<D1_GAME_ABI int32_t()>(0x012ab6f0)();  // sceNpCheckCallback (the online services are still HLE)
    if (native_take_invitation(&image_global<Invitation>(kInvitationSession), sizeof(Invitation)))
        __atomic_store_n(&image_global<int32_t>(kPendingEvents + kInvitation * 4), 1, __ATOMIC_SEQ_CST);
    tell_network_events();
}
D1_ENHANCED(00295460, network_events_tick_enhanced);

}  // namespace d1::engine::platform
