// A shader stage's constants (include/engine/gfx/shader_constants.h). Verified by
// tests/replay/verify_shader_constants.py. The names and the file's place are made up (records/names.tsv).
#include "engine/gfx/shader_constants.h"

#include <cstring>

namespace d1::engine::gfx {

bool stage_bind_with(RenderContext* context, uint32_t stage, const StageProgram* program,
                         void (*worked_out)(RenderContext* context, const StageProgram* program, float* constants)) {
    const uint32_t hardware = game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x007e2c90)(stage);
    float* constants = nullptr;
    const int32_t count = int32_t(program->constants.count);
    if (count > 0) {
        const uint64_t bytes = uint64_t(count) * 16;
        constants = static_cast<float*>(game_function<D1_GAME_ABI void*(GfxDevice*, uint32_t, uint32_t, uint32_t)>(0x007df630)(
            context->device, hardware, program->slot, uint32_t(bytes)));
        std::memcpy(constants, program->constants.data(), bytes);
    }
    if (program->code.count > 0) {
        run_program(context, program, constants);
        if (worked_out) worked_out(context, program, constants);
    }
    game_function<D1_GAME_ABI void(RenderContext*, uint32_t, const StageProgram*)>(0x0082be10)(context, stage, program);
    return true;
}
D1_GAME_ABI bool stage_bind(RenderContext* context, uint32_t stage, const StageProgram* program) {
    return stage_bind_with(context, stage, program, nullptr);
}
D1_FAITHFUL(0082bd10, stage_bind);

}  // namespace d1::engine::gfx
