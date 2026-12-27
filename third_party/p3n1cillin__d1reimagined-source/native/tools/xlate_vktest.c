// SPDX-License-Identifier: GPL-2.0-or-later
// xlate_vktest: end-to-end check of the GCN -> SPIR-V translator on a real Vulkan device.
// Hand-assembled GCN vertex and pixel shaders (no game code) are translated, drawn into a 4x4
// float target, and the pixels compared with what the GCN programs compute. Exercises: VALU
// math, vertex index, s_load through a guest pointer, s_buffer_load through a V#, interpolation,
// lane masks with s_and_saveexec + s_cbranch_execz (ifs, or the block dispatcher with D1_SHADER_IFS=0), exports.
// Runs on any Vulkan 1.2 device; in a headless box use lavapipe (mesa-vulkan-drivers).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#include "../src/gcn_translate.h"

// ---- tiny GCN assembler
static uint32_t prog[2][128];
static int plen[2];
static int cur;
#define W(x) (prog[cur][plen[cur]++] = (uint32_t)(x))
static void SOP1(int op, int sd, int s0) { W(0xBE800000u | sd << 16 | op << 8 | s0); }
static void SOP2(int op, int sd, int s0, int s1) { W(0x80000000u | op << 23 | sd << 16 | s1 << 8 | s0); }
static void SOPP(int op, int simm) { W(0xBF800000u | op << 16 | (simm & 0xffff)); }
static void SMRD(int op, int sd, int sbase, int off) { W(0xC0000000u | op << 22 | sd << 15 | (sbase / 2) << 9 | 1 << 8 | off); }
static void VOP1(int op, int vd, int s0) { W(0x7E000000u | vd << 17 | op << 9 | s0); }
static void VOP2(int op, int vd, int s0, int v1) { W((uint32_t)op << 25 | vd << 17 | v1 << 9 | s0); }
static void VOPC(int op, int s0, int v1) { W(0x7C000000u | op << 17 | v1 << 9 | s0); }
static void VOP3(int op, int vd, int s0, int s1, int s2) { W(0xD0000000u | op << 17 | vd); W(s0 | s1 << 9 | s2 << 18); }
static void VINTRP(int op, int vd, int attr, int chan, int vs) { W(0xC8000000u | vd << 18 | op << 16 | attr << 10 | chan << 8 | vs); }
static void DS(int op, int vd, int addr, int off) { W(0xD8000000u | op << 18 | off); W(addr | vd << 24); }
static void MUBUF(int op, int vd, int vidx, int srsrc) { W(0xE0000000u | op << 18 | 1 << 13); W(vidx | vd << 8 | (srsrc / 4) << 16 | 128u << 24); }  // idxen
static void EXP(int en, int tgt, int done, int v0, int v1, int v2, int v3) {
    W(0xF8000000u | 1 << 12 | done << 11 | tgt << 4 | en);
    W(v0 | v1 << 8 | v2 << 16 | v3 << 24);
}
enum { V = 256, K0 = 128, K1 = 129, F05 = 240, F1 = 242, FM1 = 243, F2 = 244, F4 = 246, EXEC = 126, VCC = 106 };

static void build(void) {
    // vertex shader: full-screen triangle from the vertex index, param0 from guest memory
    cur = 0;
    VOP2(27, 1, K1, 0);          // v_and_b32 v1, 1, v0
    VOP2(26, 1, K1, 1);          // v_lshlrev_b32 v1, 1, v1   (a shift left and back: wrong shift
    VOP2(22, 1, K1, 1);          // v_lshrrev_b32 v1, 1, v1    directions collapse the triangle)
    VOP2(22, 2, K1, 0);          // v_lshrrev_b32 v2, 1, v0
    VOP1(6, 1, V + 1);           // v_cvt_f32_u32 v1, v1
    VOP1(6, 2, V + 2);           // v_cvt_f32_u32 v2, v2
    VOP3(321, 1, V + 1, F4, FM1);  // v_mad_f32 v1, v1, 4.0, -1.0
    VOP3(321, 2, V + 2, F4, FM1);  // v_mad_f32 v2, v2, 4.0, -1.0
    VOP1(1, 3, K0);              // v_mov_b32 v3, 0
    VOP1(1, 4, F1);              // v_mov_b32 v4, 1.0
    SMRD(2, 4, 0, 0);            // s_load_dwordx4 s[4:7], s[0:1], 0x0
    SOPP(12, 0x7f);              // s_waitcnt
    VOP1(1, 5, 4);               // v_mov_b32 v5..v8, s4..s7
    VOP1(1, 6, 5);
    VOP1(1, 7, 6);
    VOP1(1, 8, 7);
    EXP(15, 12, 1, 1, 2, 3, 4);  // exp pos0
    EXP(15, 32, 0, 5, 6, 7, 8);  // exp param0
    SOPP(1, 0);                  // s_endpgm
    // pixel shader: v0,v1 = ij; v2,v3 = position x,y
    cur = 1;
    if (getenv("PSTABLE")) { SMRD(2, 4, 0, 0); SOPP(12, 0x7f); }  // s_load_dwordx4 s[4:7], s[0:1] (V# from a table)
    VINTRP(0, 4, 0, 0, 0); VINTRP(1, 4, 0, 0, 1);  // attr0.x..w -> v4..v7
    VINTRP(0, 5, 0, 1, 0); VINTRP(1, 5, 0, 1, 1);
    VINTRP(0, 6, 0, 2, 0); VINTRP(1, 6, 0, 2, 1);
    VINTRP(0, 7, 0, 3, 0); VINTRP(1, 7, 0, 3, 1);
    // quad lane exchange (hand-made gradients): z = x(lane1) - x(lane0) = 1, w = y(3-lane) - y = +-1
    DS(53, 8, 2, 0x8055);        // ds_swizzle_b32 v8, v2 offset:quad(1,1,1,1)
    DS(53, 9, 2, 0x8000);        // ds_swizzle_b32 v9, v2 offset:quad(0,0,0,0)
    VOP2(4, 6, V + 8, 9);        // v_sub_f32 v6, v8, v9
    DS(53, 10, 3, 0x801b);       // ds_swizzle_b32 v10, v3 offset:quad(3,2,1,0)
    VOP2(4, 7, V + 10, 3);       // v_sub_f32 v7, v10, v3
    SMRD(10, 8, 4, 0);           // s_buffer_load_dwordx4 s[8:11], s[4:7], 0x0
    SOPP(12, 0x7f);
    VOP2(8, 4, 8, 4);            // v_mul_f32 v4, s8, v4
    // Bounds of direct loads (D1_DIRECT_VSHARP=1 only: the table path knows no size). Each leaves z (v6) at 1.
    if (getenv("X8")) {          // x8 on a 16 byte buffer: the first four dwords are read, the rest are zero
        SMRD(11, 8, 4, 0);       // s_buffer_load_dwordx8 s[8:15], s[4:7], 0x0
        VOP1(1, 6, 11);          // v_mov_b32 v6, s11   (1)
        VOP2(3, 6, 12, 6);       // v_add_f32 v6, s12, v6   (the dword past the end)
    }
    if (getenv("VERTEX")) {      // stride 12, two records, four dwords each
        VOP1(1, 30, K1);         // v_mov_b32 v30, 1
        MUBUF(3, 20, 30, 4);     // buffer_load_format_xyzw v[20:23], v30, s[4:7]: the last record, past its stride
        VOP1(1, 31, 130);        // v_mov_b32 v31, 2
        MUBUF(3, 24, 31, 4);     // v[24:27]: index == num_records, zeros
        VOP2(4, 6, V + 23, 22);  // v_sub_f32 v6, v23, v22   (9 - 8)
        VOP2(3, 6, V + 24, 6);   // v_add_f32 v6, v24, v6
    }
    VOPC(4, F1, 2);              // v_cmp_gt_f32 vcc, 1.0, v2   (pixel x < 1: splits every 2x2 quad)
    SOP1(36, 12, VCC);           // s_and_saveexec_b64 s[12:13], vcc
    SOPP(8, 6);                  // s_cbranch_execz +6
    VOP1(1, 5, F4);              // v_mov_b32 v5, 4.0
    VOPC(4, F1, 3);              // v_cmp_gt_f32 vcc, 1.0, v3   (pixel y < 1)
    SOP1(36, 16, VCC);           // s_and_saveexec_b64 s[16:17], vcc
    SOPP(8, 1);                  // s_cbranch_execz +1          (an if inside the if)
    VOP1(1, 5, F2);              // v_mov_b32 v5, 2.0
    SOP1(4, EXEC, 16);           // s_mov_b64 exec, s[16:17]
    SOP1(4, EXEC, 12);           // s_mov_b64 exec, s[12:13]
    SOPP(8, 1);                  // s_cbranch_execz +1          (and one after it, never taken)
    VOP1(1, 9, F4);              // v_mov_b32 v9, 4.0
    // alpha test as Destiny compiles it: rows 2 and 3 are killed, an export to mrt1 runs in whole
    // quad mode first, and only the final export's exec decides which pixels survive
    SOP1(4, 14, EXEC);           // s_mov_b64 s[14:15], exec
    VOPC(1, F2, 3);              // v_cmp_lt_f32 vcc, 2.0, v3
    SOP2(19, 14, 14, VCC);       // s_andn2_b64 s[14:15], s[14:15], vcc
    SOP2(15, EXEC, EXEC, 14);    // s_and_b64 exec, exec, s[14:15]
    SOP1(10, EXEC, EXEC);        // s_wqm_b64 exec, exec
    EXP(15, 1, 0, 4, 5, 6, 7);   // exp mrt1 (helper lanes on)
    SOP1(4, EXEC, 14);           // s_mov_b64 exec, s[14:15]
    VOPC(0x14, F2, 3);           // v_cmpx_gt_f32 vcc, 2.0, v3   (old-style kill on the same rows)
    EXP(15, 0, 1, 4, 5, 6, 7);   // exp mrt0
    SOPP(1, 0);
}

#define CK(x) do { VkResult r_ = (x); if (r_) { fprintf(stderr, "%s: %d\n", #x, r_); exit(1); } } while (0)

static uint32_t find_mem(VkPhysicalDevice pd, uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    fprintf(stderr, "no memory type\n");
    exit(1);
}

static GcnFlat g_flat[2][GCN_MAX_FLAT];
static int g_nflat[2];
static int opt_direct_vsharp(void) { const char* e = getenv("D1_DIRECT_VSHARP"); return e && !strcmp(e, "1"); }
static VkShaderModule module(VkDevice dev, int stage, const uint32_t* code, int n) {
    GcnShaderIn in = {.stage = stage, .code = code, .code_dwords = (size_t)n, .ps_input_ena = 0x302,
                      .flatten = getenv("FLAT") != NULL, .direct_vsharp = opt_direct_vsharp()};
    GcnShaderOut out;
    if (gcn_translate(&in, &out) || out.unsupported) {
        fprintf(stderr, "translate failed: %s %s\n", out.error, out.unsupported_list);
        exit(1);
    }
    if (getenv("DUMP")) {  // DUMP=folder
        char path[1024];
        snprintf(path, sizeof path, "%s/test_%s.spv", getenv("DUMP"), stage ? "ps" : "vs");
        FILE* f = fopen(path, "wb");
        fwrite(out.spirv, 4, out.spirv_words, f);
        fclose(f);
    }
    if (stage <= 1) { memcpy(g_flat[stage], out.flat, sizeof out.flat); g_nflat[stage] = out.nflat; }
    if (in.flatten) printf("stage %d: %d flattened loads, %d left in memory\n", stage, out.nflat, out.unflat_loads);
    VkShaderModuleCreateInfo ci = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, 0, 0, out.spirv_words * 4, out.spirv};
    VkShaderModule m;
    CK(vkCreateShaderModule(dev, &ci, 0, &m));
    if (out.kills != (stage == GCN_STAGE_PS)) {  // the test's pixel shader discards
        fprintf(stderr, "stage %d: kills = %d\n", stage, out.kills);
        exit(1);
    }
    gcn_translate_free(&out);
    return m;
}

static int compile_capture(VkDevice dev, const char* dir);

// A compute shader's buffer accesses, run: a formatted store converts, a store past the V#'s records or to memory
// that is not mapped is dropped, and a load past the records reads 0. Four threads, t = 0..3.
static int vbuf_desc(void* ctx, const GcnRef* r, int dwords, uint32_t out[8]) {
    memset(out, 0, 32);
    memcpy(out, (const uint32_t*)ctx + r->user, (size_t)dwords * 4);
    return 0;
}
static int compute_stores(VkPhysicalDevice pd, VkDevice dev, VkQueue q) {
    enum { PAGE = 0x4000 };
    const uint32_t xyzw = 4u | 5u << 3 | 6u << 6 | 7u << 9;
    // guest pages: 1 is mapped, 2 is not
    uint32_t user[16] = {
        0x4000, 4u << 16, 2, xyzw | 0u << 12 | 10u << 15,  // s[0:3]  two records of 8_8_8_8 unorm
        0x8000, 4u << 16, 4, xyzw | 4u << 12 | 4u << 15,   // s[4:7]  not mapped
        0x4100, 4u << 16, 1, xyzw | 4u << 12 | 4u << 15,   // s[8:11] one record to load from
        0x4200, 4u << 16, 4, xyzw | 4u << 12 | 4u << 15,   // s[12:15]
    };
    prog[0][0] = 0;
    cur = 0;
    plen[0] = 0;
    VOP1(1, 1, F1);    // v_mov_b32 v1, 1.0
    VOP1(1, 2, 240);   // v_mov_b32 v2, 0.5
    VOP1(1, 3, K0);    // v_mov_b32 v3, 0
    VOP1(1, 4, F1);    // v_mov_b32 v4, 1.0
#define MUBUF(op, vdata, srsrc) (W(0xE0000000u | (op) << 18 | 1u << 13), W(0x80u << 24 | (srsrc) / 4 << 16 | (vdata) << 8))
    MUBUF(7u, 1, 0);    // buffer_store_format_xyzw v1..v4, v0, s[0:3], idxen
    MUBUF(28u, 1, 4);   // buffer_store_dword v1, v0, s[4:7], idxen
    MUBUF(12u, 5, 8);   // buffer_load_dword v5, v0, s[8:11], idxen
    MUBUF(28u, 5, 12);  // buffer_store_dword v5, v0, s[12:15], idxen
    SOPP(1, 0);
    GcnShaderIn in = {.stage = GCN_STAGE_CS, .code = prog[0], .code_dwords = (size_t)plen[0], .cs_size = {4, 1, 1},
                      .cs_rsrc2 = 16 << 1, .desc = vbuf_desc, .desc_ctx = user};
    GcnShaderOut out;
    if (gcn_translate(&in, &out) || out.unsupported || out.nstores != 3) {
        printf("FAIL: compute translation: %s %s\n", out.error, out.unsupported_list);
        return 1;
    }
    VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, 0, 0, out.spirv_words * 4, out.spirv};
    VkShaderModule mod;
    CK(vkCreateShaderModule(dev, &mi, 0, &mod));
    VkPushConstantRange pcr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, GCN_PUSH_SIZE};
    VkPipelineLayoutCreateInfo li = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, 0, 0, 0, 0, 1, &pcr};
    VkPipelineLayout pl;
    CK(vkCreatePipelineLayout(dev, &li, 0, &pl));
    VkComputePipelineCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = pl,
        .stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_COMPUTE_BIT, mod, "main"}};
    VkPipeline pipe;
    CK(vkCreateComputePipelines(dev, 0, 1, &ci, 0, &pipe));

    // one buffer: the mapped guest page, the zero page, the page table
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, 0, 0, 3 * PAGE,
                             VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    VkBuffer buf;
    CK(vkCreateBuffer(dev, &bi, 0, &buf));
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(dev, buf, &mr);
    VkMemoryAllocateFlagsInfo af = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, 0, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &af, mr.size,
                               find_mem(pd, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    VkDeviceMemory mem;
    CK(vkAllocateMemory(dev, &ai, 0, &mem));
    CK(vkBindBufferMemory(dev, buf, mem, 0));
    uint32_t* m;
    CK(vkMapMemory(dev, mem, 0, 3 * PAGE, 0, (void**)&m));
    VkBufferDeviceAddressInfo da = {VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, 0, buf};
    uint64_t dva = vkGetBufferDeviceAddress(dev, &da), zero = dva + PAGE, table = dva + 2 * PAGE;
    memset(m, 0, 3 * PAGE);
    for (int i = 0; i < 0x300 / 4; i++) m[i] = 0xAAAAAAAAu;
    m[0x100 / 4] = 1234;
    uint64_t* tab = (uint64_t*)(m + 2 * PAGE / 4);
    for (uint64_t p = 0; p < 16; p++) tab[p] = zero - p * PAGE;
    tab[1] = dva - PAGE;

    uint8_t push[GCN_PUSH_SIZE] = {0};
    memcpy(push, &table, 8);
    memcpy(push + GCN_PUSH_VS_USER, user, sizeof user);
    memcpy(push + GCN_PUSH_PS_FLAT, &zero, 8);
    VkCommandPoolCreateInfo cpi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, 0, 0, 0};
    VkCommandPool pool;
    CK(vkCreateCommandPool(dev, &cpi, 0, &pool));
    VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, 0, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer cb;
    CK(vkAllocateCommandBuffers(dev, &cai, &cb));
    VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CK(vkBeginCommandBuffer(cb, &begin));
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, GCN_PUSH_SIZE, push);
    vkCmdDispatch(cb, 1, 1, 1);
    CK(vkEndCommandBuffer(cb));
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, 0, 0, 0, 0, 1, &cb};
    CK(vkQueueSubmit(q, 1, &si, 0));
    CK(vkQueueWaitIdle(q));
    gcn_translate_free(&out);

    int bad = m[0] != 0xFF0080FFu || m[1] != 0xFF0080FFu || m[2] != 0xAAAAAAAAu || m[3] != 0xAAAAAAAAu;
    bad |= m[0x200 / 4] != 1234 || m[0x204 / 4] || m[0x208 / 4] || m[0x20c / 4];
    for (int i = 0; i < PAGE / 4; i++) bad |= m[PAGE / 4 + i] != 0;
    printf(bad ? "FAIL: compute stores: %08x %08x %08x %08x, loaded %u %u, zero page %08x\n" : "PASS: compute stores are converted and kept inside their buffers\n",
           m[0], m[1], m[2], m[3], m[0x200 / 4], m[0x204 / 4], m[PAGE / 4]);
    return bad;
}

// image_store, run: into an image laid out as draw.c's cs_state() does it (storage image i at binding 16 + i).
static int image_desc(void* ctx, const GcnRef* r, int dwords, uint32_t out[8]) {
    (void)ctx; (void)r; (void)dwords;
    memset(out, 0, 32);
    out[1] = 10u << 20, out[3] = 9u << 28;  // a 2D 8_8_8_8 unorm image
    return 0;
}
static int compute_image_store(VkPhysicalDevice pd, VkDevice dev, VkQueue q) {
    prog[0][0] = 0;
    cur = 0;
    plen[0] = 0;
    VOP1(1, 1, K0);  // v_mov_b32 v1, 0       (v0 is the thread id: x)
    VOP1(1, 4, F1);  // v4..v7 = 1, 0, 1, 1
    VOP1(1, 5, K0);
    VOP1(1, 6, F1);
    VOP1(1, 7, F1);
    W(0xF0000000u | 8u << 18 | 15u << 8), W(4u << 8);  // image_store v[4:7], v[0:1], s[0:7]
    SOPP(1, 0);
    GcnShaderIn in = {.stage = GCN_STAGE_CS, .code = prog[0], .code_dwords = (size_t)plen[0], .cs_size = {4, 1, 1},
                      .cs_rsrc2 = 16 << 1, .desc = image_desc};
    GcnShaderOut out;
    if (gcn_translate(&in, &out) || out.unsupported || out.nimages != 1 || !out.images[0].is_storage) {
        printf("FAIL: image_store translation: %s %s\n", out.error, out.unsupported_list);
        return 1;
    }
    VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, 0, 0, out.spirv_words * 4, out.spirv};
    VkShaderModule mod;
    CK(vkCreateShaderModule(dev, &mi, 0, &mod));
    VkDescriptorSetLayoutBinding b = {(uint32_t)out.images[0].binding, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, 0};
    VkDescriptorSetLayoutCreateInfo dl = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, 0, 0, 1, &b};
    VkDescriptorSetLayout dsl;
    CK(vkCreateDescriptorSetLayout(dev, &dl, 0, &dsl));
    VkPushConstantRange pcr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, GCN_PUSH_SIZE};
    VkPipelineLayoutCreateInfo li = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, 0, 0, 1, &dsl, 1, &pcr};
    VkPipelineLayout pl;
    CK(vkCreatePipelineLayout(dev, &li, 0, &pl));
    VkComputePipelineCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = pl,
        .stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_COMPUTE_BIT, mod, "main"}};
    VkPipeline pipe;
    CK(vkCreateComputePipelines(dev, 0, 1, &ci, 0, &pipe));

    VkImageCreateInfo ii = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, 0, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, {4, 2, 1}, 1, 1,
                            VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                            VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    VkImage img;
    CK(vkCreateImage(dev, &ii, 0, &img));
    VkMemoryRequirements mr;
    vkGetImageMemoryRequirements(dev, img, &mr);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, 0, mr.size, find_mem(pd, mr.memoryTypeBits, 0)};
    VkDeviceMemory imem;
    CK(vkAllocateMemory(dev, &ai, 0, &imem));
    CK(vkBindImageMemory(dev, img, imem, 0));
    VkImageViewCreateInfo vci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, 0, 0, img, VK_IMAGE_VIEW_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM,
                                 {0}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView view;
    CK(vkCreateImageView(dev, &vci, 0, &view));
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, 0, 0, 32, VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer buf;
    CK(vkCreateBuffer(dev, &bi, 0, &buf));
    vkGetBufferMemoryRequirements(dev, buf, &mr);
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = find_mem(pd, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDeviceMemory mem;
    CK(vkAllocateMemory(dev, &ai, 0, &mem));
    CK(vkBindBufferMemory(dev, buf, mem, 0));
    VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1};
    VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, 0, 0, 1, 1, &ps};
    VkDescriptorPool dpool;
    CK(vkCreateDescriptorPool(dev, &dpi, 0, &dpool));
    VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, 0, dpool, 1, &dsl};
    VkDescriptorSet set;
    CK(vkAllocateDescriptorSets(dev, &dai, &set));
    VkDescriptorImageInfo di = {0, view, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet wr = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, 0, set, b.binding, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &di};
    vkUpdateDescriptorSets(dev, 1, &wr, 0, 0);

    VkCommandPoolCreateInfo cpi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, 0, 0, 0};
    VkCommandPool pool;
    CK(vkCreateCommandPool(dev, &cpi, 0, &pool));
    VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, 0, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer cb;
    CK(vkAllocateCommandBuffers(dev, &cai, &cb));
    VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CK(vkBeginCommandBuffer(cb, &begin));
    VkImageSubresourceRange all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageMemoryBarrier ib = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, 0, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                               VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img, all};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, 0, 0, 0, 1, &ib);
    VkClearColorValue zero = {{0}};
    vkCmdClearColorImage(cb, img, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &all);
    VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_WRITE_BIT};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, 0, 0, 0);
    uint8_t push[GCN_PUSH_SIZE] = {0};
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set, 0, 0);
    vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, GCN_PUSH_SIZE, push);
    vkCmdDispatch(cb, 1, 1, 1);
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, mb.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, 0, 0, 0);
    VkBufferImageCopy rg = {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {4, 2, 1}};
    vkCmdCopyImageToBuffer(cb, img, VK_IMAGE_LAYOUT_GENERAL, buf, 1, &rg);
    CK(vkEndCommandBuffer(cb));
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, 0, 0, 0, 0, 1, &cb};
    CK(vkQueueSubmit(q, 1, &si, 0));
    CK(vkQueueWaitIdle(q));
    gcn_translate_free(&out);
    uint32_t* px;
    CK(vkMapMemory(dev, mem, 0, 32, 0, (void**)&px));
    int bad = 0;
    for (int i = 0; i < 8; i++) bad |= px[i] != (i < 4 ? 0xFFFF00FFu : 0);
    printf(bad ? "FAIL: image_store: %08x %08x %08x %08x %08x\n" : "PASS: image_store writes the texels it names\n",
           px[0], px[1], px[2], px[3], px[4]);
    return bad;
}

int main(int argc, char** argv) {
    build();
    VkApplicationInfo ai = {VK_STRUCTURE_TYPE_APPLICATION_INFO, 0, "xlate_vktest", 1, "d1native", 1, VK_API_VERSION_1_2};
    VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, 0, 0, &ai};
    VkInstance inst;
    CK(vkCreateInstance(&ici, 0, &inst));
    uint32_t npd = 1;
    VkPhysicalDevice pd;
    vkEnumeratePhysicalDevices(inst, &npd, &pd);
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(pd, &props);
    printf("device: %s\n", props.deviceName);

    float prio = 1;
    VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, 0, 0, 0, 1, &prio};
    VkPhysicalDeviceVulkan12Features f12 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .bufferDeviceAddress = 1};
    VkPhysicalDeviceFeatures2 f2 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f12};
    f2.features.shaderInt64 = 1;
    f2.features.shaderImageGatherExtended = 1;
    f2.features.shaderStorageImageWriteWithoutFormat = 1;
    VkDeviceCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f2, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
    VkDevice dev;
    CK(vkCreateDevice(pd, &dci, 0, &dev));
    VkQueue q;
    vkGetDeviceQueue(dev, 0, 0, &q);
    if (argc > 1) return compile_capture(dev, argv[1]);
    if (compute_stores(pd, dev, q) || compute_image_store(pd, dev, q)) return 1;
    plen[0] = plen[1] = 0;
    build();

    // "guest memory": one 32 KiB buffer:
    //   [0x0000..0x3fff] = guest VA 0x1000 (page 0): vsdata, PSTABLE V#, flat blocks, STRADDLE page 0
    //   [0x4000..0x4fff] = guest VA 0x5000 (page 1): psdata (0x4000), STRADDLE/zero trap (0x4800)
    //   [0x6000..0x7fff] = GPU page table
    VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, 0, 0, 0x8000,
                              VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    VkBuffer gbuf;
    CK(vkCreateBuffer(dev, &bci, 0, &gbuf));
    VkMemoryRequirements mr;
    vkGetBufferMemoryRequirements(dev, gbuf, &mr);
    VkMemoryAllocateFlagsInfo afi = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, 0, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
    VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &afi, mr.size,
                                find_mem(pd, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    VkDeviceMemory gmem;
    CK(vkAllocateMemory(dev, &mai, 0, &gmem));
    CK(vkBindBufferMemory(dev, gbuf, gmem, 0));
    float* g;
    CK(vkMapMemory(dev, gmem, 0, 0x8000, 0, (void**)&g));
    memset(g, 0, 0x8000);
    float vsdata[4] = {0.25f, 0.5f, 0.75f, 1.0f}, psdata[4] = {2, 2, 2, 1};
    memcpy(g, vsdata, 16);
    memcpy((char*)g + 0x4000, psdata, 16);
    VkBufferDeviceAddressInfo bai = {VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, 0, gbuf};
    uint64_t gaddr = vkGetBufferDeviceAddress(dev, &bai);

    // render target 4x4 RGBA32F + readback buffer
    VkImageCreateInfo imci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, 0, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R32G32B32A32_SFLOAT,
                              {4, 4, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                              VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
    VkImage img;
    CK(vkCreateImage(dev, &imci, 0, &img));
    vkGetImageMemoryRequirements(dev, img, &mr);
    VkMemoryAllocateInfo imai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, 0, mr.size, find_mem(pd, mr.memoryTypeBits, 0)};
    VkDeviceMemory imem;
    CK(vkAllocateMemory(dev, &imai, 0, &imem));
    CK(vkBindImageMemory(dev, img, imem, 0));
    VkImageViewCreateInfo vci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, 0, 0, img, VK_IMAGE_VIEW_TYPE_2D,
                                 VK_FORMAT_R32G32B32A32_SFLOAT, {0}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView view;
    CK(vkCreateImageView(dev, &vci, 0, &view));
    VkBufferCreateInfo rbci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, 0, 0, 256, VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer rb;
    CK(vkCreateBuffer(dev, &rbci, 0, &rb));
    vkGetBufferMemoryRequirements(dev, rb, &mr);
    VkMemoryAllocateInfo rmai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, 0, mr.size,
                                 find_mem(pd, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    VkDeviceMemory rmem;
    CK(vkAllocateMemory(dev, &rmai, 0, &rmem));
    CK(vkBindBufferMemory(dev, rb, rmem, 0));

    VkAttachmentDescription att = {0, VK_FORMAT_R32G32B32A32_SFLOAT, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR,
                                   VK_ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                   VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL};
    VkAttachmentReference aref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp = {0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, 0, 1, &aref};
    VkRenderPassCreateInfo rpci = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, 0, 0, 1, &att, 1, &sp};
    VkRenderPass rp;
    CK(vkCreateRenderPass(dev, &rpci, 0, &rp));
    VkFramebufferCreateInfo fbci = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, 0, 0, rp, 1, &view, 4, 4, 1};
    VkFramebuffer fb;
    CK(vkCreateFramebuffer(dev, &fbci, 0, &fb));

    VkPushConstantRange pcr = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, GCN_PUSH_SIZE};
    VkPipelineLayoutCreateInfo plci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, 0, 0, 0, 0, 1, &pcr};
    VkPipelineLayout pl;
    CK(vkCreatePipelineLayout(dev, &plci, 0, &pl));
    VkPipelineShaderStageCreateInfo st[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_VERTEX_BIT, module(dev, GCN_STAGE_VS, prog[0], plen[0]), "main"},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_FRAGMENT_BIT, module(dev, GCN_STAGE_PS, prog[1], plen[1]), "main"},
    };
    VkPipelineVertexInputStateCreateInfo vis = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ias = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, 0, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkViewport vp = {0, 0, 4, 4, 0, 1};
    VkRect2D sc = {{0, 0}, {4, 4}};
    VkPipelineViewportStateCreateInfo vps = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, 0, 0, 1, &vp, 1, &sc};
    VkPipelineRasterizationStateCreateInfo rs = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1};
    VkPipelineMultisampleStateCreateInfo ms = {.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1};
    VkPipelineColorBlendAttachmentState cba = {.colorWriteMask = 15};
    VkPipelineColorBlendStateCreateInfo cbs = {.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &cba};
    VkGraphicsPipelineCreateInfo gpci = {.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = st,
                                         .pVertexInputState = &vis, .pInputAssemblyState = &ias, .pViewportState = &vps,
                                         .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cbs,
                                         .layout = pl, .renderPass = rp};
    VkPipeline pipe;
    CK(vkCreateGraphicsPipelines(dev, 0, 1, &gpci, 0, &pipe));

    VkCommandPoolCreateInfo cpci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, 0, 0, 0};
    VkCommandPool cp;
    CK(vkCreateCommandPool(dev, &cpci, 0, &cp));
    VkCommandBufferAllocateInfo cbai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, 0, cp, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer cb;
    CK(vkAllocateCommandBuffers(dev, &cbai, &cb));
    VkCommandBufferBeginInfo cbbi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CK(vkBeginCommandBuffer(cb, &cbbi));
    VkClearValue clear = {{{-1, -1, -1, -1}}};
    VkRenderPassBeginInfo rpbi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, 0, rp, fb, {{0, 0}, {4, 4}}, 1, &clear};
    vkCmdBeginRenderPass(cb, &rpbi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    uint8_t push[GCN_PUSH_SIZE] = {0};
    // page table at guest buffer offset 0x6000: device = guest + table[guest >> 14]
    uint64_t* table = (uint64_t*)((char*)g + 0x6000);
    memset(table, 0, 0x2000);
    table[0] = gaddr - 0x1000;  // page 0: guest 0x1000 = buffer start
    uint64_t ps_dev = gaddr + 0x4000;
    int direct_vsharp = opt_direct_vsharp() && ps_dev + 16 < (1ull << 47);
    uint32_t vsharp[4] = {0x5000, 0, 16, 0};
    float past[3] = {7, 8, 9};  // behind psdata: not to be seen by X8, seen by VERTEX's last record
    memcpy((char*)g + 0x4010, past, sizeof past);
    if (direct_vsharp) {
        // Point page 1 at zeros (0x4800) so only a genuine direct-BDA load reads psdata (2.0f).
        table[1] = (gaddr + 0x4800) - 0x5000;
        vsharp[0] = (uint32_t)ps_dev;
        vsharp[1] = (uint32_t)((ps_dev >> 32) & 0x7fffu) | 0x8000u;
        if (getenv("VERTEX")) { vsharp[1] |= 12u << 16; vsharp[2] = 2; }
    } else {
        table[1] = ps_dev - 0x5000;  // page 1: guest 0x5000 = buffer offset 0x4000
    }
    uint64_t table_addr = gaddr + 0x6000;
    memcpy(push, &table_addr, 8);
    uint32_t vs_user[2] = {0x1000, 0};
    uint32_t ps_user[8] = {0, 0, 0, 0, vsharp[0], vsharp[1], vsharp[2], vsharp[3]};  // s[4:7] = V# for psdata
    if (getenv("PSTABLE")) {  // the V# comes from a table at guest 0x1020 instead
        memcpy((char*)g + 0x20, vsharp, 16);
        memset(ps_user, 0, sizeof ps_user);
        ps_user[0] = 0x1020;
    }
    if (getenv("STRADDLE")) {  // the vertex shader's four dwords lie across two guest pages that are not next to each other
        for (int i = 0x2f00; i < 0x4000; i += 4) g[i / 4] = 9;
        for (int i = 0x4800; i < 0x5000; i += 4) g[i / 4] = 9;
        memcpy((char*)g + 0x2ffc, vsdata, 4);
        memcpy((char*)g + 0x4800, vsdata + 1, 12);
        table[1] = gaddr + 0x4800 - 0x4000;
        vs_user[0] = 0x3ffc;
    }
    memcpy(push + GCN_PUSH_VS_USER, vs_user, sizeof vs_user);
    memcpy(push + GCN_PUSH_PS_USER, ps_user, sizeof ps_user);
    // flattened loads: fill each stage's block as the renderer does (single-level refs here)
    for (int st_ = 0; st_ < 2; st_++) {
        const uint32_t* user = st_ ? ps_user : vs_user;
        uint64_t blk = 0x1000 + 1024 + st_ * 256;  // guest address of the block here; the shader gets its device address
        uint32_t* bp = (uint32_t*)((char*)g + (blk - 0x1000));
        for (int i = 0; i < g_nflat[st_]; i++) {
            const GcnFlat* f = &g_flat[st_][i];
            uint64_t p = user[f->ref.user] | (uint64_t)(user[f->ref.user + 1] & 0xff) << 32;
            uint64_t a = p + f->ref.offs[f->ref.nlevels - 1];
            for (int d = 0; d < f->dwords; d++) bp[f->at + d] = *(uint32_t*)((char*)g + (a + d * 4 >= 0x4000 ? a + d * 4 - 0x4000 + 0x4800 : a + d * 4 - 0x1000));
        }
        blk = gaddr + (blk - 0x1000);
        if (g_nflat[st_]) memcpy(push + (st_ ? GCN_PUSH_PS_FLAT : GCN_PUSH_VS_FLAT), &blk, 8);
    }
    vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, GCN_PUSH_SIZE, push);
    vkCmdDraw(cb, 3, 1, 0, 0);
    vkCmdEndRenderPass(cb);
    VkBufferImageCopy reg = {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {4, 4, 1}};
    vkCmdCopyImageToBuffer(cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb, 1, &reg);
    CK(vkEndCommandBuffer(cb));
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, 0, 0, 0, 0, 1, &cb};
    CK(vkQueueSubmit(q, 1, &si, 0));
    CK(vkQueueWaitIdle(q));

    float* px;
    CK(vkMapMemory(dev, rmem, 0, 256, 0, (void**)&px));
    int bad = 0;
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            float* p = px + (y * 4 + x) * 4;
            float want[4] = {0.5f, x >= 1 ? 0.5f : y < 1 ? 2.0f : 4.0f, 1.0f, y % 2 ? -1.0f : 1.0f};
            if (y >= 2) for (int c = 0; c < 4; c++) want[c] = -1;  // discarded: the clear colour stays
            int ok = 1;
            for (int c = 0; c < 4; c++) ok &= fabsf(p[c] - want[c]) < 1e-5f;
            bad += !ok;
            printf(" (%.2f %.2f %.2f %.2f)%s", p[0], p[1], p[2], p[3], ok ? "" : "!");
        }
        printf("\n");
    }
    printf(bad ? "FAIL: %d pixels wrong\n" : "PASS: all 16 pixels match the GCN programs\n", bad);
    return bad != 0;
}

// ---- compile every shader of a capture into a pipeline (driver-side check)
#include <dirent.h>

static uint32_t* loadf(const char* path, size_t* nd) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint32_t* b = calloc(1, (size_t)n + 8);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f);
    *nd = (size_t)n / 4;
    return b;
}

static int compile_capture(VkDevice dev, const char* dir) {
    char sdir[4096];
    snprintf(sdir, sizeof sdir, "%s/shaders", dir);
    DIR* d = opendir(sdir);
    if (!d) { perror(sdir); return 1; }
    // partners: the hand-assembled test shaders
    VkShaderModule vs_partner = module(dev, GCN_STAGE_VS, prog[0], plen[0]);
    VkShaderModule ps_partner = module(dev, GCN_STAGE_PS, prog[1], plen[1]);
    VkAttachmentDescription att[8];
    VkAttachmentReference aref[8];
    for (int i = 0; i < 8; i++) {
        att[i] = (VkAttachmentDescription){0, VK_FORMAT_R16G16B16A16_SFLOAT, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                           VK_ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                           VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL};
        aref[i] = (VkAttachmentReference){i, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    }
    VkSubpassDescription sp = {0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, 0, 8, aref};
    VkRenderPassCreateInfo rpci = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, 0, 0, 8, att, 1, &sp};
    VkRenderPass rp;
    CK(vkCreateRenderPass(dev, &rpci, 0, &rp));
    // one layout with every binding the translator can use
    VkDescriptorSetLayoutBinding b[2 * GCN_MAX_RES];
    for (int i = 0; i < GCN_MAX_RES; i++) {
        b[i] = (VkDescriptorSetLayoutBinding){i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_ALL_GRAPHICS};
        b[GCN_MAX_RES + i] = (VkDescriptorSetLayoutBinding){GCN_MAX_RES + i, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_ALL_GRAPHICS};
    }
    VkDescriptorSetLayoutCreateInfo dlci = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, 0, 0, 2 * GCN_MAX_RES, b};
    VkDescriptorSetLayout dsl;
    CK(vkCreateDescriptorSetLayout(dev, &dlci, 0, &dsl));
    VkPushConstantRange pcr = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, GCN_PUSH_SIZE};
    VkPipelineLayoutCreateInfo plci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, 0, 0, 1, &dsl, 1, &pcr};
    VkPipelineLayout pl;
    CK(vkCreatePipelineLayout(dev, &plci, 0, &pl));
    int n = 0, okc = 0;
    struct dirent* e;
    while ((e = readdir(d))) {
        int ps = !strncmp(e->d_name, "PS_", 3), vs = !strncmp(e->d_name, "VS_", 3);
        if (!ps && !vs) continue;
        char p[8192];
        snprintf(p, sizeof p, "%s/%s", sdir, e->d_name);
        size_t nd = 0;
        uint32_t* code = loadf(p, &nd);
        if (!code) continue;
        GcnShaderIn in = {.stage = ps ? GCN_STAGE_PS : GCN_STAGE_VS, .code = code, .code_dwords = nd, .ps_input_ena = 0x302,
                          .direct_vsharp = opt_direct_vsharp()};
        GcnShaderOut out;
        n++;
        if (gcn_translate(&in, &out)) { printf("%s: translate failed\n", e->d_name); free(code); continue; }
        VkShaderModuleCreateInfo ci = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, 0, 0, out.spirv_words * 4, out.spirv};
        VkShaderModule m;
        CK(vkCreateShaderModule(dev, &ci, 0, &m));
        VkPipelineShaderStageCreateInfo st[2] = {
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_VERTEX_BIT, vs ? m : vs_partner, "main"},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_FRAGMENT_BIT, ps ? m : ps_partner, "main"},
        };
        VkPipelineVertexInputStateCreateInfo vis = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ias = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, 0, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
        VkViewport vp = {0, 0, 4, 4, 0, 1};
        VkRect2D sc = {{0, 0}, {4, 4}};
        VkPipelineViewportStateCreateInfo vps = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, 0, 0, 1, &vp, 1, &sc};
        VkPipelineRasterizationStateCreateInfo rs = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1};
        VkPipelineMultisampleStateCreateInfo ms = {.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = 1};
        VkPipelineColorBlendAttachmentState cba[8] = {{.colorWriteMask = 15}, {.colorWriteMask = 15}, {.colorWriteMask = 15}, {.colorWriteMask = 15},
                                                      {.colorWriteMask = 15}, {.colorWriteMask = 15}, {.colorWriteMask = 15}, {.colorWriteMask = 15}};
        VkPipelineColorBlendStateCreateInfo cbs = {.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 8, .pAttachments = cba};
        VkPipelineDepthStencilStateCreateInfo dss = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        VkGraphicsPipelineCreateInfo gpci = {.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = st,
                                             .pVertexInputState = &vis, .pInputAssemblyState = &ias, .pViewportState = &vps,
                                             .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &dss,
                                             .pColorBlendState = &cbs, .layout = pl, .renderPass = rp};
        VkPipeline pipe;
        VkResult r = vkCreateGraphicsPipelines(dev, 0, 1, &gpci, 0, &pipe);
        if (r == VK_SUCCESS) { okc++; vkDestroyPipeline(dev, pipe, 0); }
        else printf("%s: pipeline creation failed (%d)\n", e->d_name, r);
        vkDestroyShaderModule(dev, m, 0);
        gcn_translate_free(&out);
        free(code);
    }
    closedir(d);
    printf("%d of %d shaders compiled into pipelines\n", okc, n);
    return okc != n;
}
