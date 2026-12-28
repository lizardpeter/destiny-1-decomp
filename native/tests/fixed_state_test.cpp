// The engine's state setters keep the renderer's state (native_fixed_state.h) where the console build kept GPU
// register words. This checks, over random sequences of setter calls with random preset rows, that the
// draw state (native_fixed_render_state.h), as Vulkan is given it, is exactly what the register-word path gave: the console's
// packing (the Gnm helpers the faithful setters call, as in src/.../gfx/device_context.cpp) decoded by the
// renderer's former convert_state and stencil_dynamic, kept here as the reference.
#include <vulkan/vulkan_core.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

#include "native_fixed_render_state.h"
#include "vk/draw_state.h"

namespace {
int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { std::printf(__VA_ARGS__); std::printf("\n"); ++failures; } } while (0)

uint32_t u32(const uint8_t* row, int o) { uint32_t v; std::memcpy(&v, row + o, 4); return v; }
void put(uint8_t* row, int o, uint32_t v) { std::memcpy(row + o, &v, 4); }
void field(uint32_t& w, int lo, int bits, uint32_t v) { const uint32_t m = ((1u << bits) - 1) << lo; w = (w & ~m) | (v << lo & m); }

// ---- the register words, as the faithful setters write them
struct Words { uint32_t w[6] = {0, 0x240, 0, 0, 0, 0}; uint32_t target_mask = 0; };
void words_blend(Words& s, const uint8_t* row) {
    uint32_t& b = s.w[2];
    field(b, 30, 1, row[4]);
    field(b, 0, 5, u32(row, 8)), field(b, 5, 3, u32(row, 0x10)), field(b, 8, 5, u32(row, 0xC));
    field(b, 16, 5, u32(row, 0x14)), field(b, 21, 3, u32(row, 0x1C)), field(b, 24, 5, u32(row, 0x18));
    field(b, 29, 1, 1);
    s.target_mask = u32(row, 0x20);
}
void words_raster(Words& s, const uint8_t* row) { field(s.w[1], 0, 2, u32(row, 8)); }
void words_poly(Words& s, bool on) { field(s.w[1], 11, 1, on), field(s.w[1], 12, 1, on); }
void words_depth(Words& s, const uint8_t* row) { field(s.w[3], 1, 1, row[4]), field(s.w[3], 2, 1, row[5]), field(s.w[3], 4, 3, u32(row, 8)); }
void words_stencil(Words& s, const uint8_t* st, bool ref_from_state, uint8_t ref) {
    uint32_t& d = s.w[3];
    field(d, 0, 1, st[4]), field(d, 7, 1, st[4]), field(d, 8, 3, u32(st, 8)), field(d, 20, 3, u32(st, 0x18));
    uint32_t& o = s.w[4];
    field(o, 0, 4, u32(st, 0x10)), field(o, 4, 4, u32(st, 0xC)), field(o, 8, 4, u32(st, 0x14));
    field(o, 12, 4, u32(st, 0x20)), field(o, 16, 4, u32(st, 0x1C)), field(o, 20, 4, u32(st, 0x24));
    const uint8_t r = ref_from_state && st[4] == 0 ? 0 : ref;
    s.w[5] = r | uint32_t(st[5]) << 8 | uint32_t(st[6]) << 16 | uint32_t(r) << 24;
}
void words_reset(Words& s, const uint8_t* blend0) {
    s.w[0] = 0, s.w[1] = 0x240, s.w[2] = s.w[3] = s.w[4] = s.w[5] = 0;
    s.target_mask = u32(blend0, 0x20);
}

// ---- the renderer's former decode of those words (convert_state / stencil_dynamic)
VkBlendFactor blend_factor(uint32_t f) {
    switch (f) {
    case 0: return VK_BLEND_FACTOR_ZERO; case 1: return VK_BLEND_FACTOR_ONE;
    case 2: return VK_BLEND_FACTOR_SRC_COLOR; case 3: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 4: return VK_BLEND_FACTOR_SRC_ALPHA; case 5: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 6: return VK_BLEND_FACTOR_DST_ALPHA; case 7: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 8: return VK_BLEND_FACTOR_DST_COLOR; case 9: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 10: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case 13: return VK_BLEND_FACTOR_CONSTANT_COLOR; case 14: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case 15: return VK_BLEND_FACTOR_SRC_COLOR; case 16: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 17: return VK_BLEND_FACTOR_SRC_ALPHA; case 18: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 19: return VK_BLEND_FACTOR_CONSTANT_ALPHA; case 20: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    default: return VK_BLEND_FACTOR_ONE;
    }
}
VkBlendOp blend_op(uint32_t f) {
    switch (f) {
    case 1: return VK_BLEND_OP_SUBTRACT; case 2: return VK_BLEND_OP_MIN; case 3: return VK_BLEND_OP_MAX;
    case 4: return VK_BLEND_OP_REVERSE_SUBTRACT; default: return VK_BLEND_OP_ADD;
    }
}
VkStencilOp stencil_op(uint32_t o) {
    switch (o) {
    case 1: return VK_STENCIL_OP_ZERO;
    case 2: case 3: case 4: return VK_STENCIL_OP_REPLACE;
    case 5: return VK_STENCIL_OP_INCREMENT_AND_CLAMP; case 6: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
    case 7: return VK_STENCIL_OP_INVERT; case 8: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case 9: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
    case 10: case 11: return VK_STENCIL_OP_REPLACE; case 12: return VK_STENCIL_OP_INVERT;
    default: return VK_STENCIL_OP_KEEP;
    }
}
// (that decode's result: Vulkan's values)
struct VkState {
    uint8_t prim = 4, cull = 0, front_face = 0, depth_bias = 0, depth_test = 0, depth_write = 0, depth_compare = 0, stencil_test = 0;
    struct Face { uint8_t fail = 0, pass = 0, depth_fail = 0, compare = 0; } front, back;
    uint8_t stencil_writes = 0, blend = 0, color_src = 0, color_dst = 0, color_op = 0, alpha_src = 0, alpha_dst = 0, alpha_op = 0;
    uint32_t write_mask = 0;
};
struct Old { VkState r; uint8_t stencil_op = 0, ref_from_op = 0; };
Old convert_state(uint8_t prim, uint32_t su_sc_mode, uint32_t blend, uint32_t target_mask, uint32_t depth_ctl, uint32_t stencil_ctl) {
    Old o;
    VkState& r = o.r;
    r.prim = prim;
    r.cull = uint8_t((su_sc_mode & 1 ? VK_CULL_MODE_FRONT_BIT : 0) | (su_sc_mode & 2 ? VK_CULL_MODE_BACK_BIT : 0));
    r.front_face = uint8_t((su_sc_mode & 4) ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE);
    r.depth_bias = (su_sc_mode >> 11 & 3) != 0;
    r.depth_test = depth_ctl >> 1 & 1, r.depth_write = depth_ctl >> 2 & 1, r.depth_compare = uint8_t(depth_ctl >> 4 & 7);
    r.stencil_test = depth_ctl & 1;
    auto face = [](uint32_t func, uint32_t ops) {
        return VkState::Face{uint8_t(stencil_op(ops & 0xF)), uint8_t(stencil_op(ops >> 4 & 0xF)),
                                     uint8_t(stencil_op(ops >> 8 & 0xF)), uint8_t(func & 7)};
    };
    r.front = face(depth_ctl >> 8, stencil_ctl);
    r.back = (depth_ctl >> 7 & 1) ? face(depth_ctl >> 20, stencil_ctl >> 12) : r.front;
    uint32_t op = stencil_ctl >> 4 & 0xF;
    if (!op) op = stencil_ctl >> 8 & 0xF;
    if (!op) op = stencil_ctl & 0xF;
    o.stencil_op = uint8_t(op);
    const uint32_t func = depth_ctl >> 8 & 7;
    o.ref_from_op = func == 0 || func == 7 || !(depth_ctl & 1);
    r.stencil_writes = (stencil_ctl & 0xFFFFFF) != 0;
    if (blend >> 30 & 1) {
        r.blend = 1;
        r.color_src = uint8_t(blend_factor(blend & 0x1F)), r.color_op = uint8_t(blend_op(blend >> 5 & 7));
        r.color_dst = uint8_t(blend_factor(blend >> 8 & 0x1F));
        if (blend >> 29 & 1) {
            r.alpha_src = uint8_t(blend_factor(blend >> 16 & 0x1F)), r.alpha_op = uint8_t(blend_op(blend >> 21 & 7));
            r.alpha_dst = uint8_t(blend_factor(blend >> 24 & 0x1F));
        } else {
            r.alpha_src = r.color_src, r.alpha_op = r.color_op, r.alpha_dst = r.color_dst;
        }
    }
    r.write_mask = target_mask;
    return o;
}
void stencil_dynamic(const Old& o, uint32_t refmask, uint32_t& ref, uint32_t& write_mask) {
    ref = refmask & 0xFF, write_mask = refmask >> 16 & 0xFF;
    const uint32_t opval = refmask >> 24 & 0xFF;
    int value = -1;
    switch (o.stencil_op) {
    case 2: value = 0xFF; break;
    case 4: value = int(opval); break;
    case 10: value = 0, write_mask &= ~opval & 0xFF; break;
    case 11: value = 0xFF, write_mask &= opval; break;
    case 12: write_mask &= opval; break;
    default: break;
    }
    if (value >= 0 && o.ref_from_op) ref = uint32_t(value);
}

// The neutral state, as Vulkan is given it (vk/draw_state.h).
bool same(const VkState& a, const d1::ng::RenderState& b) {
    namespace to = d1::vk;
    auto face = [](const VkState::Face& x, const d1::StencilFace& y) {
        return x.fail == to::stencil_op(y.fail()) && x.pass == to::stencil_op(y.pass()) && x.depth_fail == to::stencil_op(y.depth_fail()) &&
               x.compare == to::compare_op(y.compare());
    };
    return a.prim == b.prim && a.cull == to::cull_mode(b.cull_front, b.cull_back) && a.front_face == to::kFrontFace && a.depth_bias == b.depth_bias &&
           a.depth_test == b.depth_test && a.depth_write == b.depth_write && a.depth_compare == to::compare_op(b.depth_compare) &&
           a.stencil_test == b.stencil_test && face(a.front, b.front) && face(a.back, b.back) && a.stencil_writes == b.stencil_writes &&
           a.blend == b.blend && a.color_src == to::blend_factor(b.color_src) && a.color_dst == to::blend_factor(b.color_dst) &&
           a.color_op == to::blend_op(b.color_op) && a.alpha_src == to::blend_factor(b.alpha_src) && a.alpha_dst == to::blend_factor(b.alpha_dst) &&
           a.alpha_op == to::blend_op(b.alpha_op) && a.write_mask == b.write_mask;
}
}  // namespace

int main() {
    std::mt19937 rng(1234);
    auto rnd = [&](uint32_t n) { return uint32_t(rng() % n); };
    uint8_t blend0[0x24] = {};
    put(blend0, 0x20, 0xF);
    uint64_t compared = 0, stencil_compared = 0, blends = 0, writes = 0;
    for (int seq = 0; seq < 2000; ++seq) {
        Words w;
        d1::NativeFixedState n{};
        words_reset(w, blend0), d1::fixed::reset(n), n.write_mask = u32(blend0, 0x20);
        uint8_t last_st[0x28] = {};
        for (int step = 0; step < 40; ++step) {
            switch (rnd(6)) {
            case 0: {  // set_blend_preset
                uint8_t row[0x24] = {};
                row[4] = uint8_t(rnd(2));
                put(row, 8, rnd(21)), put(row, 0xC, rnd(21)), put(row, 0x10, rnd(5));
                put(row, 0x14, rnd(21)), put(row, 0x18, rnd(21)), put(row, 0x1C, rnd(5));
                put(row, 0x20, rng());
                words_blend(w, row), d1::fixed::blend(n, row);
                break;
            }
            case 1: {  // set_depth_preset (raster row)
                uint8_t row[0x10] = {};
                put(row, 4, rnd(3)), put(row, 8, rnd(4)), row[0xC] = uint8_t(rnd(2));
                words_raster(w, row), d1::fixed::raster(n, row);
                break;
            }
            case 2: {  // set_poly_offset_preset
                const bool on = rnd(2);
                words_poly(w, on), d1::fixed::poly_offset(n, on);
                break;
            }
            case 3: case 4: {  // set_stencil_preset (depth row and stencil state) / set_stencil_ref
                uint8_t st[0x28] = {};
                st[4] = uint8_t(rnd(2)), st[5] = uint8_t(rng()), st[6] = uint8_t(rng());
                put(st, 8, rnd(8)), put(st, 0x18, rnd(8));
                for (int o : {0xC, 0x10, 0x14, 0x1C, 0x20, 0x24}) put(st, o, rnd(3) ? rnd(13) : 0);
                const uint8_t ref = uint8_t(rng());
                if (rnd(2) || step == 0) {
                    uint8_t row[0xC] = {};
                    row[4] = uint8_t(rnd(2)), row[5] = uint8_t(rnd(2)), put(row, 8, rnd(8));
                    words_depth(w, row), d1::fixed::depth(n, row);
                    words_stencil(w, st, true, ref), d1::fixed::stencil(n, st, true, ref);
                    std::memcpy(last_st, st, sizeof st);
                } else {  // the reference again, on the preset's state
                    words_stencil(w, last_st, false, ref), d1::fixed::stencil(n, last_st, false, ref);
                }
                break;
            }
            case 5:  // reset_device_state (full)
                words_reset(w, blend0), d1::fixed::reset(n), n.write_mask = u32(blend0, 0x20);
                break;
            }
            const uint8_t prim = uint8_t(rnd(20));
            const Old old = convert_state(prim, w.w[1], w.w[2], w.target_mask, w.w[3], w.w[4]);
            const d1::ng::RenderState now = d1::to_render_state(prim, n);
            CHECK(same(old.r, now), "seq %d step %d: draw state differs from the register-word path", seq, step);
            ++compared;
            blends += old.r.blend;
            {  // (also with the test off: the values are set on every draw)
                uint32_t ref, wm;
                stencil_dynamic(old, w.w[5], ref, wm);
                const uint32_t v = d1::to_stencil_values(n);
                CHECK((v & 0xFF) == ref && (v >> 16 & 0xFF) == wm && (v >> 8 & 0xFF) == (w.w[5] >> 8 & 0xFF),
                      "seq %d step %d: stencil values %06x, the register-word path ref %02x wmask %02x cmask %02x", seq, step,
                      v, ref, wm, w.w[5] >> 8 & 0xFF);
                ++stencil_compared;
                writes += old.r.stencil_test && old.r.stencil_writes;
            }
            if (failures > 10) return 1;
        }
    }
    std::printf("fixed state: %llu draw states (%llu blending), %llu stencil states (%llu writing) compared, %d failures\n",
                (unsigned long long)compared, (unsigned long long)blends, (unsigned long long)stencil_compared,
                (unsigned long long)writes, failures);
    return failures ? 1 : 0;
}
