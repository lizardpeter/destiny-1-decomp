// Enhanced shader constants (P0147): those that depend on the scene's camera also go to the GPU's late latch.
#include "engine/gfx/shader_constants.h"

#include "late_latch.h"

namespace d1::engine::gfx {

D1_GAME_ABI bool stage_bind_enhanced(RenderContext* context, uint32_t stage, const StageProgram* program) {
    return stage_bind_with(context, stage, program, late_latch::constants);
}
D1_ENHANCED(0082bd10, stage_bind_enhanced);

}  // namespace d1::engine::gfx
