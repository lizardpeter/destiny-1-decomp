// Enhanced shader constants. They are worked out in ordinary memory and copied once (P0225): the memory the GPU reads them
// from may be the graphics card's own, which the CPU writes fast, in order, but reads slowly. Those that depend on the
// scene's camera also go to the GPU's late latch (P0147).
#include "engine/gfx/shader_constants.h"

#include <cstring>
#include <vector>

#include "late_latch.h"

namespace d1::engine::gfx {

D1_GAME_ABI bool stage_bind_enhanced(RenderContext* context, uint32_t stage, const StageProgram* program) {
    const uint32_t hardware = game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x007e2c90)(stage);
    const int32_t count = int32_t(program->constants.count);
    const bool works = program->code.count > 0;
    if (count > 0) {
        const size_t bytes = size_t(count) * 16;
        float* const constants = static_cast<float*>(game_function<D1_GAME_ABI void*(GfxDevice*, uint32_t, uint32_t, uint32_t)>(0x007df630)(
            context->device, hardware, program->slot, uint32_t(bytes)));
        const void* values = program->constants.data();
        if (works) {
            struct alignas(32) Pair { float v[8]; };
            thread_local std::vector<Pair> room;
            if (room.size() * sizeof(Pair) < bytes) room.resize((bytes + sizeof(Pair) - 1) / sizeof(Pair));
            float* const at = room.data()->v;
            std::memcpy(at, values, bytes);
            run_program(context, program, at);
            late_latch::constants(context, program, at, constants);
            values = at;
        }
        std::memcpy(constants, values, bytes);
    } else if (works) {
        run_program(context, program, nullptr);
    }
    game_function<D1_GAME_ABI void(RenderContext*, uint32_t, const StageProgram*)>(0x0082be10)(context, stage, program);
    return true;
}
D1_ENHANCED(0082bd10, stage_bind_enhanced);

}  // namespace d1::engine::gfx
