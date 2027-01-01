// The sun's shadow cascades (sun_cascades.h).
#include "engine/gfx/sun_cascades.h"

#include <cstring>

namespace d1::engine::gfx {
namespace {
struct Allocation {  // what 00076040 fills
    uint8_t* base;
    uint32_t size, used;
};
}  // namespace

D1_GAME_ABI void sun_cascades_to_frame(uint8_t* renderer, void* memory) {
    const int32_t count = image_global<int32_t>(0x0271d0f0);
    const uint64_t bytes = uint64_t(int64_t(count)) * sizeof(SunCascade);
    Allocation a;
    game_function<D1_GAME_ABI void(Allocation*, void*, uint64_t, uint32_t, uint32_t, uint32_t, uint64_t)>(0x00076040)(
        &a, memory, bytes + 0x10, 0xffff, 0, 0, 0);
    uint64_t to = 0;
    if (uint64_t(a.used) + 0x10 + bytes <= a.size) to = (uint64_t(a.base) + a.used + 0xf) & ~0xfull;
    *reinterpret_cast<uint64_t*>(renderer + 0x18930) = to;
    if (bytes) std::memcpy(reinterpret_cast<void*>(to), &image_global<uint8_t>(0x0271c2f0), bytes);
    *reinterpret_cast<int32_t*>(renderer + 0x18938) = image_global<int32_t>(0x0271d0f0);
}
D1_FAITHFUL(0088ca60, sun_cascades_to_frame);

}  // namespace d1::engine::gfx
