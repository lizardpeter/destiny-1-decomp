// The recompiler's proof that a pixel shader reads a texture at its own pixel (gcn::Result::own_pixel_mask,
// what lets the renderer read a colour attachment the draw also writes in place: docs/native-renderer-design.md,
// "Local reads"), on hand-encoded GCN programs: the position times two constants from a constant buffer,
// the position converted to integers, and the cases the proof must refuse (another input, an EXEC change
// or a branch target between the coordinate and the read, a modifier, a coordinate not of the position).
// Also: the variant that reads the attachment in place translates, and declares its input attachment.
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "gcn.h"
#include "recompile.h"

using namespace d1::gcn;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

namespace {
// encodings (gfx7)
uint32_t smrd_buffer_x4(uint32_t sdst, uint32_t sbase, uint32_t off) { return 0x18u << 27 | 10u << 22 | sdst << 15 | (sbase / 2) << 9 | 1u << 8 | off; }
uint32_t waitcnt0() { return 0x17Fu << 23 | 12u << 16 | 0x7F; }
uint32_t endpgm() { return 0x17Fu << 23 | 1u << 16; }
uint32_t cbranch_scc0(int16_t words) { return 0x17Fu << 23 | 4u << 16 | uint16_t(words); }
uint32_t vop2(uint32_t op, uint32_t vdst, uint32_t src0, uint32_t vsrc1) { return op << 25 | vdst << 17 | vsrc1 << 9 | src0; }
uint32_t vop1(uint32_t op, uint32_t vdst, uint32_t src0) { return 0x3Fu << 25 | vdst << 17 | op << 9 | src0; }
uint32_t s_mov_b64(uint32_t sdst, uint32_t src) { return 0x17Du << 23 | sdst << 16 | 4u << 8 | src; }
constexpr uint32_t V = 256;  // VGPR operand codes
constexpr uint32_t kMulF32 = 8, kCvtI32F32 = 8, kMovB32 = 1;
void mimg(std::vector<uint32_t>& c, uint32_t op, uint32_t vdata, uint32_t vaddr, uint32_t dmask, uint32_t tsharp = 8) {
    c.push_back(0x3Cu << 26 | op << 18 | dmask << 8);
    c.push_back(vaddr | vdata << 8 | (tsharp / 4) << 16 | (0u / 4) << 21);  // T# s[8:15] (slot 0) or s[20:27] (slot 1), S# s[0:3]
}
void exp_done(std::vector<uint32_t>& c, uint32_t v) {
    c.push_back(0x3Eu << 26 | 0xF | 1u << 11 | 1u << 12);
    c.push_back(v | (v + 1) << 8 | (v + 2) << 16 | (v + 3) << 24);
}

Result translate(const std::vector<uint32_t>& code, uint8_t kind0 = 0) {
    ShaderDesc d;
    d.stage = Stage::Pixel;
    d.code = reinterpret_cast<const uint8_t*>(code.data());
    d.code_size = uint32_t(code.size() * 4);
    d.slots = {{kUsageImmSampler, 0, 0, 0}, {kUsageImmConstBuffer, 0, 4, 0}, {kUsageImmResource, 0, 8, 0},
               {kUsageImmResource, 1, 20, 0}};
    d.user_sgprs = 28;
    d.ps_input_addr = 1u << 1 | 1u << 8 | 1u << 9;  // v0-1 perspective centre, v2 position x, v3 position y
    d.tex_kind[0] = kind0;
    return recompile(d);
}

// the decal pattern: the position scaled in place, uv = (v2, v3) = position * (cb0[14], cb0[15]), sampled. v2 is
// written right before v3 is read: a write of one VGPR is not a write of the next.
std::vector<uint32_t> sampled(bool exec_between, bool branch_between, uint32_t ysrc = V + 3, bool neg = false, bool vop3 = false) {
    std::vector<uint32_t> c{smrd_buffer_x4(16, 4, 12), waitcnt0()};
    if (branch_between) c.push_back(cbranch_scc0(1));  // (jumps over the next: a path where v2 is not the coordinate)
    c.push_back(vop2(kMulF32, 2, 18, 2));  // v2 = s18 * v2
    if (exec_between) c.push_back(s_mov_b64(126, 193));
    if (neg || vop3) {  // v_mul_f32 v3, (-)s19, y (VOP3: with a modifier on a source, or none)
        c.push_back(0x34u << 26 | (0x100u + kMulF32) << 17 | 3u);
        c.push_back(19u | (ysrc & 0x1FF) << 9 | (neg ? 1u << 29 : 0u));
    } else {
        c.push_back(vop2(kMulF32, 3, 19, ysrc - V));
    }
    mimg(c, 32, 6, 2, 0xF);  // image_sample v[6:9], v[2:3]
    exp_done(c, 6);
    c.push_back(endpgm());
    return c;
}
}  // namespace

// v2 = s18 * v2 inside a loop that also encloses the read (the loop's back edge comes after it)
std::vector<uint32_t> in_loop() {
    std::vector<uint32_t> c{smrd_buffer_x4(16, 4, 12), waitcnt0()};
    c.push_back(vop2(kMulF32, 2, 18, 2));
    c.push_back(vop2(kMulF32, 3, 19, 3));
    mimg(c, 32, 6, 2, 0xF);
    c.push_back(cbranch_scc0(int16_t(-6)));  // back to the first multiply
    exp_done(c, 6);
    c.push_back(endpgm());
    return c;
}
// ... and a loop entirely before the coordinate's computation, which does not matter
std::vector<uint32_t> loop_before() {
    std::vector<uint32_t> c{smrd_buffer_x4(16, 4, 12), waitcnt0()};
    c.push_back(vop2(kMulF32, 9, 18, 9));
    c.push_back(cbranch_scc0(int16_t(-2)));  // a loop of one instruction
    c.push_back(vop2(kMulF32, 2, 18, 2));
    c.push_back(vop2(kMulF32, 3, 19, 3));
    mimg(c, 32, 6, 2, 0xF);
    exp_done(c, 6);
    c.push_back(endpgm());
    return c;
}

// an image read into v1 (one component) before the coordinates are computed in v2, v3: it writes v1 only
std::vector<uint32_t> load_into_v1() {
    std::vector<uint32_t> c{smrd_buffer_x4(16, 4, 12), waitcnt0()};
    mimg(c, 32, 1, 0, 0x1, 20);  // image_sample v1, v[0:1] dmask x, from slot 1
    c.push_back(vop2(kMulF32, 2, 18, 2));
    c.push_back(vop2(kMulF32, 3, 19, 3));
    mimg(c, 32, 6, 2, 0xF);
    exp_done(c, 6);
    c.push_back(endpgm());
    return c;
}

// a ds_swizzle into v9 (one VGPR) before the coordinates: it writes v9 only
std::vector<uint32_t> swizzle_before() {
    std::vector<uint32_t> c{smrd_buffer_x4(16, 4, 12), waitcnt0()};
    c.push_back(0x36u << 26 | 0x35u << 18 | 0x1Fu);  // ds_swizzle_b32 v9, v8 offset 0x1f
    c.push_back(8u | 9u << 24);
    c.push_back(vop2(kMulF32, 2, 18, 2));
    c.push_back(vop2(kMulF32, 3, 19, 3));
    mimg(c, 32, 6, 2, 0xF);
    exp_done(c, 6);
    c.push_back(endpgm());
    return c;
}

int main() {
    CHECK(translate(swizzle_before()).own_pixel_mask == 1);
    CHECK(translate(load_into_v1()).own_pixel_mask == 1);  // (slot 0 at its own pixel; slot 1 is not)
    CHECK(translate(in_loop()).own_pixel_mask == 0);
    CHECK(translate(loop_before()).own_pixel_mask == 1);
    {
        const Result r = translate(sampled(false, false));
        CHECK(r.problems.empty());
        CHECK(r.own_pixel_mask == 1);
        CHECK(r.own_pixel[0].want == 1 && r.own_pixel[0].cb == 0 && r.own_pixel[0].dword[0] == 14 && r.own_pixel[0].dword[1] == 15);
        // the local-read variant: an input attachment, no sampled image
        const Result l = translate(sampled(false, false), 3 + 1);
        CHECK(l.problems.empty());
        CHECK(!l.spirv.empty());
        bool input_attachment = false;  // OpCapability InputAttachment
        for (size_t i = 5; i + 1 < l.spirv.size(); ++i)
            if (l.spirv[i] == (2u << 16 | 17u) && l.spirv[i + 1] == 40u) input_attachment = true;
        CHECK(input_attachment);
    }
    CHECK(translate(sampled(true, false)).own_pixel_mask == 0);          // EXEC changes between the coordinate and the read
    CHECK(translate(sampled(false, true)).own_pixel_mask == 0);          // a branch lands between them
    CHECK(translate(sampled(false, false, V + 1)).own_pixel_mask == 0);  // y from another input
    CHECK(translate(sampled(false, false, V + 3, false, true)).own_pixel_mask == 1);  // the product in VOP3 form
    CHECK(translate(sampled(false, false, V + 3, true)).own_pixel_mask == 0);  // a negated constant
    {   // integer coordinates: the position converted
        std::vector<uint32_t> c{vop1(kCvtI32F32, 4, V + 2), vop1(kCvtI32F32, 5, V + 3)};
        mimg(c, 0, 6, 4, 0xF);  // image_load v[6:9], v[4:5]
        exp_done(c, 6);
        c.push_back(endpgm());
        const Result r = translate(c);
        CHECK(r.own_pixel_mask == 1 && r.own_pixel[0].want == 0);
        // ... and the position moved first: v4 = v2, not provably the input
        std::vector<uint32_t> m{vop1(kMovB32, 7, V + 2), vop1(kCvtI32F32, 4, V + 7), vop1(kCvtI32F32, 5, V + 3)};
        mimg(m, 0, 8, 4, 0xF);
        exp_done(m, 8);
        m.push_back(endpgm());
        CHECK(translate(m).own_pixel_mask == 0);
    }
    if (failures) return 1;
    std::printf("own-pixel proof: 12 programs as expected\n");
    return 0;
}
