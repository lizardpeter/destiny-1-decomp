// texture_build, enhanced (P0047): the faithful build, then the texture's native image is prepared again from
// what the build wrote (native_engine_texture_written), at the point the engine ends the build. Replaces the
// hook on the console library's tiler, which announced each tiled mip as an address range.
#include "engine/gfx/texture_builder.h"

#include "device_lists.h"

namespace d1::engine::gfx {

D1_GAME_ABI void texture_build_enhanced(int32_t owner, uint8_t* staging, uint32_t texture, const TextureBuildPart* parts,
                                        int32_t count, int32_t first_mip) {
    texture_build(owner, staging, texture, parts, count, first_mip);
    if (first_mip != 5) native_engine_texture_written(texture);  // (first mip 5: nothing tiled)
}
D1_ENHANCED(007d4e20, texture_build_enhanced);

}  // namespace d1::engine::gfx
