// The GPU exception watchdog, enhanced (P0041): not started. On the console it is a thread that polls a
// kernel event queue for the driver's GPU exception events every 500 ms. Natively nothing raises those
// events; the native renderer reports a lost or failed GPU itself, where its Vulkan calls fail
// (native/gfx/nrender.cpp). The watchdog's state stays as constructed (not running, not armed), so its stop
// (008064f0) has nothing to stop.
#include "engine/gfx/gpu_watchdog.h"

namespace d1::engine::gfx {

D1_GAME_ABI bool gpu_watchdog_start_enhanced() { return true; }
D1_ENHANCED(008061a0, gpu_watchdog_start_enhanced);

}  // namespace d1::engine::gfx
