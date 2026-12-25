// A shader stage's constants. A technique has, for each stage, its constants as authored and a program for the expression
// machine (00829300) that works out the others from blocks the engine fills: the frame, the view, the model, a light...
// Names and layout are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/gfx/device_context.h"

namespace d1::engine::gfx {

// An array in a tag: how many, and where from the second field on (plus 0x10; none: no array).
struct TagArray {
    int64_t count, offset;
    const uint8_t* data() const { return offset ? reinterpret_cast<const uint8_t*>(&offset) + offset + 0x10 : nullptr; }
};
struct StageProgram {
    TagArray resources;    // +0x00
    uint8_t unknown_10[8];
    TagArray code;         // +0x18
    TagArray literals;     // +0x28
    int64_t samplers;      // +0x38
    int64_t samplers_at;   // +0x40
    TagArray constants;    // +0x48 vec4
    uint8_t unknown_58[0x18];
    uint32_t slot;         // +0x70 the constant buffer they are bound to
};
static_assert(offsetof(StageProgram, code) == 0x18);
static_assert(offsetof(StageProgram, samplers_at) == 0x40);
static_assert(offsetof(StageProgram, constants) == 0x48);
static_assert(offsetof(StageProgram, slot) == 0x70);

// The context programs run in, as far as it is needed here.
struct RenderContext {
    uint8_t arena[0x1000];
    int32_t arena_used;       // +0x1000
    uint8_t unknown_1004[4];
    const float* block[81];   // +0x1008 by its number
    uint8_t unknown_1290[0x15c0 - 0x1290];
    GfxDevice* device;        // +0x15c0
    const void* renderer;     // +0x15c8 its frame's
};
static_assert(offsetof(RenderContext, block) == 0x1008);
static_assert(offsetof(RenderContext, device) == 0x15c0);
static_assert(offsetof(RenderContext, renderer) == 0x15c8);

// 0082bd10: a stage's constants (allocated and bound, copied, worked out) and its resources. True.
D1_GAME_ABI bool stage_bind(RenderContext* context, uint32_t stage, const StageProgram* program);

// The same, with a look at the constants once they are worked out (the enhanced one's; null: none).
bool stage_bind_with(RenderContext* context, uint32_t stage, const StageProgram* program,
                         void (*worked_out)(RenderContext* context, const StageProgram* program, float* constants));

inline void run_program(RenderContext* context, const StageProgram* program, float* constants) {
    const uint8_t* samplers = program->samplers_at ? reinterpret_cast<const uint8_t*>(&program->samplers_at) + program->samplers_at + 0x10 : nullptr;
    game_function<D1_GAME_ABI void(RenderContext*, const TagArray*, float*, const uint8_t*)>(0x00829300)(context, &program->code, constants, samplers);
}

}  // namespace d1::engine::gfx
