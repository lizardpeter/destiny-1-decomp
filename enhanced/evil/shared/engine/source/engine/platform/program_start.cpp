// P0108: the program starts without loading a system library, and its crashes are the port's own to report: its handler
// is in place from the start (install_crash_handler, native/src/runtime.cpp), and nothing of the game's replaces it.
#include "engine/platform/program_start.h"

namespace d1::engine::platform {

D1_GAME_ABI int32_t program_run_enhanced(int32_t count, const char* const* arguments) {
    return program_main(count, arguments, [] {});
}
D1_ENHANCED(00002120, program_run_enhanced);

// (nor is anything gathered for the console's core dump: 000c0a30)
D1_GAME_ABI void crash_handlers_install_enhanced() {}
D1_ENHANCED(000be7f0, crash_handlers_install_enhanced);

D1_GAME_ABI void crash_handlers_remove_enhanced() {}
D1_ENHANCED(000be970, crash_handlers_remove_enhanced);

D1_GAME_ABI void core_dump_configure_enhanced() {}
D1_ENHANCED(000c0cd0, core_dump_configure_enhanced);

}  // namespace d1::engine::platform
