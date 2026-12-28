#pragma once
// The fixed-function state of a device, as the PC renderer uses it (docs/native-port-plan.md, "Native
// device state"). The engine's state setters (enhanced/.../device_context.cpp: set_blend_preset,
// set_depth_preset, set_poly_offset_preset, set_depth_bounds, set_stencil_preset, set_stencil,
// set_stencil_ref, reset_device_state, draw_fullscreen) keep it in the 24 bytes where the console build
// kept six GPU register words (GfxDevice::state_25d0). The engine itself only copies those bytes as a
// block (a list inheriting a view's state), so they carry this instead, and a draw reads it as it is:
// Vulkan values, no register words to decode.
//
// The setters fill it from the engine's own preset tables (static engine data, whose enums are the
// console's): each value is converted here, once, when the preset is set.
#include <cstdint>
#include <cstring>

namespace d1 {

// What the state is made of, in no graphics API's numbers: gfx/vk/draw_state.h and gfx/dx12/draw_state.h have each API's.
enum class Compare : uint8_t { Never, Less, Equal, LessEqual, Greater, NotEqual, GreaterEqual, AlwaysPass };
enum class StencilOp : uint8_t { Keep, Zero, Replace, IncrementClamp, DecrementClamp, Invert, IncrementWrap, DecrementWrap };
enum class BlendFactor : uint8_t { Zero, One, SrcColor, InvSrcColor, SrcAlpha, InvSrcAlpha, DstAlpha, InvDstAlpha, DstColor, InvDstColor,
                                   SrcAlphaSaturate, ConstantColor, InvConstantColor, ConstantAlpha, InvConstantAlpha };
enum class BlendOp : uint8_t { Add, Subtract, ReverseSubtract, Min, Max };
// One side's stencil test, in two bytes: what it compares by, and what it does to the stencil.
struct StencilFace {
    uint8_t fail_pass = 0, depth_fail_compare = 0;
    StencilFace() = default;
    constexpr StencilFace(StencilOp fail, StencilOp pass, StencilOp depth_fail, Compare c)
        : fail_pass(uint8_t(uint8_t(fail) | uint8_t(pass) << 4)), depth_fail_compare(uint8_t(uint8_t(depth_fail) | uint8_t(c) << 4)) {}
    constexpr StencilOp fail() const { return StencilOp(fail_pass & 0xF); }
    constexpr StencilOp pass() const { return StencilOp(fail_pass >> 4); }
    constexpr StencilOp depth_fail() const { return StencilOp(depth_fail_compare & 0xF); }
    constexpr Compare compare() const { return Compare(depth_fail_compare >> 4); }
};

struct NativeFixedState {
    enum : uint8_t { CullFront = 1, CullBack = 2, DepthBias = 4, DepthBounds = 8, Blend = 16, DepthTest = 32, DepthWrite = 64,
                     StencilTest = 128 };
    uint8_t flags = 0;
    Compare depth_compare = Compare::Never;
    uint8_t stencil_writes = 0;  // some stencil op changes the stencil
    BlendFactor color_src{}, color_dst{}, alpha_src{}, alpha_dst{};
    BlendOp color_op{}, alpha_op{};
    StencilFace front, back;
    uint8_t stencil_ref = 0, stencil_compare_mask = 0, stencil_write_mask = 0;  // the dynamic stencil values
    uint32_t write_mask = 0;     // the colour write mask, 4 bits per target (the blend preset's)
    uint8_t pad[4] = {};
    void set(uint8_t bit, bool on) { flags = uint8_t(on ? flags | bit : flags & ~bit); }
};
static_assert(sizeof(NativeFixedState) == 24, "the 24 bytes of GfxDevice::state_25d0");

// The device's state, in place of its register words.
inline NativeFixedState& fixed_state(void* state_words) { return *static_cast<NativeFixedState*>(state_words); }

namespace fixed {
// the console's numbers (the engine's preset tables)
inline BlendFactor blend_factor(uint32_t f) {
    switch (f) {
    case 0: return BlendFactor::Zero;
    case 1: return BlendFactor::One;
    case 2: return BlendFactor::SrcColor;
    case 3: return BlendFactor::InvSrcColor;
    case 4: return BlendFactor::SrcAlpha;
    case 5: return BlendFactor::InvSrcAlpha;
    case 6: return BlendFactor::DstAlpha;
    case 7: return BlendFactor::InvDstAlpha;
    case 8: return BlendFactor::DstColor;
    case 9: return BlendFactor::InvDstColor;
    case 10: return BlendFactor::SrcAlphaSaturate;
    case 13: return BlendFactor::ConstantColor;
    case 14: return BlendFactor::InvConstantColor;
    // dual-source factors: the translated shaders have no second output, so the first stands in
    case 15: return BlendFactor::SrcColor;
    case 16: return BlendFactor::InvSrcColor;
    case 17: return BlendFactor::SrcAlpha;
    case 18: return BlendFactor::InvSrcAlpha;
    case 19: return BlendFactor::ConstantAlpha;
    case 20: return BlendFactor::InvConstantAlpha;
    default: return BlendFactor::One;
    }
}
inline BlendOp blend_op(uint32_t f) {
    switch (f) {
    case 1: return BlendOp::Subtract;
    case 2: return BlendOp::Min;
    case 3: return BlendOp::Max;
    case 4: return BlendOp::ReverseSubtract;
    default: return BlendOp::Add;
    }
}
// 2 ONES, 3 REPLACE_TEST, 4 REPLACE_OP, 10 AND, 11 OR become a replace and 12 XOR an invert, whose value and
// write mask the setter works out (stencil_values).
inline StencilOp stencil_op(uint32_t o) {
    switch (o) {
    case 1: return StencilOp::Zero;
    case 2: case 3: case 4: return StencilOp::Replace;
    case 5: return StencilOp::IncrementClamp;
    case 6: return StencilOp::DecrementClamp;
    case 7: return StencilOp::Invert;
    case 8: return StencilOp::IncrementWrap;
    case 9: return StencilOp::DecrementWrap;
    case 10: case 11: return StencilOp::Replace;  // (with 0 / 0xFF through a write mask of the bits)
    case 12: return StencilOp::Invert;            // (those bits)
    default: return StencilOp::Keep;
    }
}
inline Compare compare(uint32_t f) {
    constexpr Compare by_number[8] = {Compare::Never, Compare::Less, Compare::Equal, Compare::LessEqual,
                                      Compare::Greater, Compare::NotEqual, Compare::GreaterEqual, Compare::AlwaysPass};
    return by_number[f & 7];
}
inline uint32_t u32(const uint8_t* row, int o) {
    uint32_t v;
    std::memcpy(&v, row + o, 4);
    return v;
}

// set_blend_preset's row (0x015d16c0, 0x24 bytes): enable at +4, colour src/op/dst at +8/+0x10/+0xC,
// alpha src/op/dst at +0x14/+0x1C/+0x18 (always separate), the colour write mask at +0x20.
inline void blend(NativeFixedState& s, const uint8_t* row) {
    s.set(NativeFixedState::Blend, row[4] != 0);
    s.write_mask = u32(row, 0x20);
    if (row[4]) {
        s.color_src = blend_factor(u32(row, 8) & 0x1F), s.color_op = blend_op(u32(row, 0x10) & 7), s.color_dst = blend_factor(u32(row, 0xC) & 0x1F);
        s.alpha_src = blend_factor(u32(row, 0x14) & 0x1F), s.alpha_op = blend_op(u32(row, 0x1C) & 7), s.alpha_dst = blend_factor(u32(row, 0x18) & 0x1F);
    } else {
        s.color_src = s.color_dst = s.alpha_src = s.alpha_dst = BlendFactor::Zero, s.color_op = s.alpha_op = BlendOp::Add;
    }
}

// set_depth_preset's row (0x015d2390, 0x10 bytes): the cull mode at +8 (bit 0 front, bit 1 back)
inline void raster(NativeFixedState& s, const uint8_t* row) {
    const uint32_t c = u32(row, 8) & 3;
    s.set(NativeFixedState::CullFront, c & 1), s.set(NativeFixedState::CullBack, c & 2);
}

// the stencil test's values: reference, compare mask and write mask, from the stencil state row and the
// reference (apply_stencil's register word: reference, row +5, row +6, op value = reference)
inline void stencil_values(NativeFixedState& s, const uint8_t* st, uint8_t ref) {
    const uint32_t front_func = u32(st, 8) & 7;
    // the op that writes (z-pass, else z-fail, else fail) decides the value a replace writes
    uint32_t op = u32(st, 0xC) & 0xF;
    if (!op) op = u32(st, 0x14) & 0xF;
    if (!op) op = u32(st, 0x10) & 0xF;
    const bool ref_from_op = front_func == 0 || front_func == 7 || st[4] == 0;
    uint32_t r = ref, wmask = st[6];
    const uint32_t opval = ref;
    int value = -1;
    switch (op) {
    case 2: value = 0xFF; break;
    case 4: value = int(opval); break;
    case 10: value = 0, wmask &= ~opval & 0xFF; break;
    case 11: value = 0xFF, wmask &= opval; break;
    case 12: wmask &= opval; break;
    default: break;
    }
    if (value >= 0 && ref_from_op) r = uint32_t(value);
    s.stencil_ref = uint8_t(r), s.stencil_compare_mask = st[5], s.stencil_write_mask = uint8_t(wmask);
}

// apply_stencil's state row (0x28 bytes: enable +4, test mask +5, write mask +6, front func +8, front
// z-pass/fail/z-fail +0xC/+0x10/+0x14, back func +0x18, back +0x1C/+0x20/+0x24); ref as the faithful
// function writes it (0 when ref_from_state and the test is off)
inline void stencil(NativeFixedState& s, const uint8_t* st, bool ref_from_state, uint8_t ref) {
    s.set(NativeFixedState::StencilTest, st[4] != 0);
    const bool two_sided = st[4] != 0;
    auto face = [&](int fail, int pass, int zfail, int func) {
        return StencilFace(stencil_op(u32(st, fail) & 0xF), stencil_op(u32(st, pass) & 0xF), stencil_op(u32(st, zfail) & 0xF), compare(u32(st, func)));
    };
    s.front = face(0x10, 0xC, 0x14, 8);
    s.back = two_sided ? face(0x20, 0x1C, 0x24, 0x18) : s.front;
    s.stencil_writes = ((u32(st, 0x10) & 0xF) | (u32(st, 0xC) & 0xF) << 4 | (u32(st, 0x14) & 0xF) << 8 |
                        (u32(st, 0x20) & 0xF) << 12 | (u32(st, 0x1C) & 0xF) << 16 | (u32(st, 0x24) & 0xF) << 20) != 0;  // (the back ops count even when one-sided, as the console's word held them)
    stencil_values(s, st, ref_from_state && st[4] == 0 ? 0 : ref);
}

// set_stencil_preset's depth row (0x015d1cd0 / 0x015d1d70, 0xC bytes): depth test +4, depth write +5,
// compare +8
inline void depth(NativeFixedState& s, const uint8_t* row) {
    s.set(NativeFixedState::DepthTest, row[4] != 0), s.set(NativeFixedState::DepthWrite, row[5] != 0);
    s.depth_compare = compare(u32(row, 8));
}

inline void poly_offset(NativeFixedState& s, bool on) { s.set(NativeFixedState::DepthBias, on); }
inline void depth_bounds(NativeFixedState& s, bool on) { s.set(NativeFixedState::DepthBounds, on); }

// reset_device_state (full): blending off, no culling, no depth or stencil test, no polygon offset
inline void reset(NativeFixedState& s) { s = NativeFixedState{}; }
}  // namespace fixed
}  // namespace d1
