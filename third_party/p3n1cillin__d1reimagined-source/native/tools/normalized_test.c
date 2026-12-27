// SPDX-License-Identifier: GPL-2.0-or-later
// Synthetic VOP2 and compressed MRT1 export. No device, window or game data.
#include <assert.h>
#include "../src/gcn_translate.h"
#include "../src/spirv.h"

static void check(unsigned opcode, unsigned format, unsigned pack, unsigned unpack) {
    const uint32_t code[] = {(opcode << 25) | 256, 0xf8000c1f, 0, 0xbf810000};
    GcnShaderIn in = {.stage = GCN_STAGE_PS, .code = code, .code_dwords = 4, .col_format = 4 | (format << 4)};
    GcnShaderOut out = {0};
    assert(gcn_translate(&in, &out) == 0 && !out.unsupported);
    unsigned packs = 0, unpacks = 0;
    for (size_t i = 5; i < out.spirv_words; i += out.spirv[i] >> 16) {
        assert(out.spirv[i] >> 16);
        if ((out.spirv[i] & 65535) != SpvOpExtInst) continue;
        packs += out.spirv[i + 4] == pack;
        unpacks += out.spirv[i + 4] == unpack;
    }
    assert(packs == 1 && unpacks == 2);
    gcn_translate_free(&out);
}

static int cube(void* ctx, const GcnRef* r, int dwords, uint32_t* out) {
    (void)ctx; (void)r;
    for (int i = 0; i < dwords; i++) out[i] = i == 3 ? 11u << 28 : 0;
    return 0;
}
// image_sample_d on a cube map: the gradients must be as wide as the direction (three).
static void check_cube_gradients(void) {
    const uint32_t code[] = {0xf0000000u | 0x22 << 18 | 15 << 8, 7 << 8 | 2 << 21, 0xf800180f, 0x0a090807, 0xbf810000};
    GcnShaderIn in = {.stage = GCN_STAGE_PS, .code = code, .code_dwords = 5, .col_format = 4, .desc = cube};
    GcnShaderOut out = {0};
    assert(gcn_translate(&in, &out) == 0 && !out.unsupported && out.nimages == 1);
    unsigned width[4096] = {0}, type[4096] = {0}, samples = 0;
    for (size_t i = 5; i < out.spirv_words; i += out.spirv[i] >> 16) {
        const uint32_t* w = &out.spirv[i];
        unsigned op = w[0] & 65535;
        if (op == SpvOpTypeVector && w[1] < 4096) width[w[1]] = w[3];
        if (op == SpvOpCompositeConstruct && w[2] < 4096) type[w[2]] = w[1];
        if (op != SpvOpImageSampleExplicitLod) continue;
        samples++;
        assert(w[5] == 4 /*Grad*/ && width[type[w[4]]] == 3 && type[w[6]] == type[w[4]] && type[w[7]] == type[w[4]]);
    }
    assert(samples == 1);
    gcn_translate_free(&out);
}

int main(int argc, char** argv) {
    (void)argv;
    check_cube_gradients();
    check(45, 6, GLSLPackSnorm2x16, GLSLUnpackSnorm2x16);
    check(46, 5, argc > 1 ? GLSLPackUnorm2x16 : GLSLPackSnorm2x16, GLSLUnpackUnorm2x16);
    check(47, 4, GLSLPackHalf2x16, GLSLUnpackHalf2x16);
    return 0;
}
