// SPDX-License-Identifier: GPL-2.0-or-later
// Sampler descriptors, the choice of dual source blending and the second colour's place in the shader. Invented words.
#ifdef NDEBUG
#error This test requires assertions
#endif
#include <assert.h>
#include <stdio.h>
#include "../src/gcn.c"
#include "../src/spirv.c"
#include "../src/gcn_translate.c"

static void samplers(void) {
    const uint32_t s[4] = {2 | 6 << 3 | 3u << 9, 0x100 | 0x800 << 12, (uint32_t)(-128 & 0x3fff) | 3 << 20 | 1 << 22 | 2u << 26,
                           2u << 30};
    GcnSampler g = gcn_sampler(s);
    assert(g.wrap[0] == 2 && g.wrap[1] == 6 && g.wrap[2] == 0 && g.border == 2);
    assert(g.mag_linear && g.min_linear && g.mip_linear && g.aniso == 8);
    assert(g.lod_bias == -0.5f && g.min_lod == 1 && g.max_lod == 8);
    // every field is part of the key; the compare function is not
    for (int w = 0; w < 4; w++) {
        uint32_t t[4] = {s[0], s[1], s[2], s[3]};
        t[w] ^= w == 3 ? 1u << 30 : 1;
        assert(gcn_sampler(t).key != g.key);
    }
    uint32_t t[4] = {s[0] | 3 << 12, s[1], s[2], s[3]};
    assert(gcn_sampler(t).key == g.key);
    t[1] = 0;
    assert(!((gcn_sampler(t).key ^ g.key) & GCN_SAMPLER_SHAPE));
    const uint32_t point[4] = {4u << 9, 0x800 << 12, 0, 0};  // no anisotropic filter, no mip filter
    g = gcn_sampler(point);
    assert(g.aniso == 1 && g.min_lod == 0 && g.max_lod == 0.25f);
    // what Vulkan ignores is not part of the key: the ratio without an anisotropic filter, the LOD range without a mip
    // filter, the border colour without a clamp to border
    const uint32_t same[4] = {0, 0x100 | 0x900 << 12, 0, 1u << 30};
    assert(gcn_sampler(same).key == g.key);
}

static void dual_choice(void) {
    static uint32_t ctx[0x400];
    ctx[0x08E] = 0xf;
    ctx[0x1E0] = 1u << 30 | 1 | 15 << 8;  // ONE, SRC1_COLOR
    assert(gcn_dual_src(ctx));
    ctx[0x1E0] &= ~(1u << 30);
    assert(!gcn_dual_src(ctx));
    ctx[0x1E0] = 1u << 30 | 4 | 5 << 8 | 17 << 16;  // a SRC1 factor for alpha counts only when alpha has its own
    assert(!gcn_dual_src(ctx));
    ctx[0x1E0] |= 1u << 29;
    assert(gcn_dual_src(ctx));
    ctx[0x08E] = 0xff;  // MRT1 written but not bound: still one target
    assert(gcn_dual_src(ctx));
    ctx[0x318 + 0xf] = 0x1000;
    ctx[0x318 + 0xf + 4] = 10 << 2;
    assert(!gcn_dual_src(ctx));
}

static int has_index_1(const GcnShaderOut* out) {
    for (size_t i = 5; i < out->spirv_words; i += out->spirv[i] >> 16)
        if ((out->spirv[i] & 0xffff) == SpvOpDecorate && out->spirv[i + 2] == SpvDecorationIndex && out->spirv[i + 3] == 1) return 1;
    return 0;
}

static void second_colour(void) {
    const uint32_t code[] = {0xf800000f, 0, 0xf800001f, 0, 0xf800182f, 0, 0xbf810000};  // exp mrt0, mrt1, mrt2 done
    for (int dual = 0; dual < 2; dual++) {
        GcnShaderIn in = {.stage = GCN_STAGE_PS, .code = code, .code_dwords = 7, .col_format = 0x444, .dual_src = dual};
        GcnShaderOut out;
        assert(!gcn_translate(&in, &out) && !out.unsupported && out.outputs == (dual ? 3u : 7u));
        assert(has_index_1(&out) == dual);
        gcn_translate_free(&out);
    }
    // a shader that exports MRT0 only has no second colour, whatever the factor asks for
    static uint32_t ctx[0x400];
    ctx[0x08E] = 0xf;
    ctx[0x1E0] = 1u << 30 | 1 | 18 << 8;  // ONE, ONE_MINUS_SRC1_ALPHA
    const uint32_t only0[] = {0xf800180f, 0, 0xbf810000};
    GcnShaderIn in = {.stage = GCN_STAGE_PS, .code = only0, .code_dwords = 3, .col_format = 4, .dual_src = 1};
    GcnShaderOut out;
    assert(!gcn_translate(&in, &out) && !out.unsupported);
    assert(gcn_dual_src(ctx) && !gcn_blend_second(ctx, out.outputs) && gcn_blend_second(ctx, 3));
    gcn_translate_free(&out);
}

int main(void) {
    samplers();
    dual_choice();
    second_colour();
    puts("blend_sampler_test: PASS");
}
