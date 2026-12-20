// resource_pool_destroy, enhanced (P0068): a package pool's native resources (its textures, buffers and
// shaders) end with it, after the original's teardown; the renderer's capture is held off the pool while
// the teardown starts (native_resource_pool_destroying). A pool not live is no lifetime event.
#include "engine/tag/resource_pool.h"

#include "device_lists.h"

namespace d1::engine {

D1_GAME_ABI void resource_pool_destroy_enhanced(uint32_t value) {
    const uint32_t pool = value & 0x3fff;
    if (!resource_pool_occupied(pool)) return;
    const bool retiring = native_resource_pool_destroying(pool);
    resource_pool_destroy(value);
    native_resource_pool_destroyed(pool, retiring);
}
D1_ENHANCED(0006fbc0, resource_pool_destroy_enhanced);

}  // namespace d1::engine
