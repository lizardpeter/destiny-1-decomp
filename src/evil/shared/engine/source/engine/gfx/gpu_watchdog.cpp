// The GPU exception watchdog's start (include/engine/gfx/gpu_watchdog.h). The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/gpu_watchdog.h"

namespace d1::engine::gfx {

namespace {
struct ThreadParams {  // (what the thread start 000f8220 takes)
    uint64_t a;
    uint32_t b, c;
};
}  // namespace

D1_GAME_ABI bool gpu_watchdog_start() {
    ThreadParams params = {0x500020000ull, 5, 0};
    uint32_t affinity;
    game_function<D1_GAME_ABI void(uint32_t, uint32_t*)>(0x000f8530)(1, &affinity);
    void* thread = &image_global<uint8_t>(kGpuWatchdogThread);
    game_function<D1_GAME_ABI void(void*, const void*, uint64_t, uint32_t)>(0x000f86e0)(
        thread, &image_global<uint8_t>(kGpuWatchdogBody), 0, affinity);
    game_function<D1_GAME_ABI void(void*, const char*)>(0x000f84f0)(thread, &image_global<const char>(0x01661927));
    __atomic_exchange_n(&image_global<uint32_t>(kGpuWatchdogState), 1u, __ATOMIC_SEQ_CST);
    uint8_t& armed = image_global<uint8_t>(kGpuWatchdogArmed);
    void*& queue = image_global<void*>(kGpuWatchdogQueue);
    if (game_function<D1_GAME_ABI int32_t(void**, const char*)>(0x012abaa0)(&queue, &image_global<const char>(0x0166193e)) == 0 &&
        game_function<D1_GAME_ABI int32_t(void*, void*)>(0x012abb30)(queue, nullptr) == 0) {
        armed = 1;
    } else if (armed == 0) {
        return false;
    }
    game_function<D1_GAME_ABI void(void*, ThreadParams*)>(0x000f8220)(thread, &params);
    return true;
}
D1_FAITHFUL(008061a0, gpu_watchdog_start);

}  // namespace d1::engine::gfx
