// d1-shadertool check: every recompiled shader against its original GCN program
// (docs/native-shaders.md, "Checked against the original").
//
// Vertex programs: 64 vertices (one GCN wave) with random attributes go to the interpreter, whose fetch
// shader call yields them, and to the recompiled shader as Vulkan vertex inputs; a geometry shader writes
// each vertex's position and parameters to a buffer. Every vertex's outputs must agree.
//
// For each pixel program and several random inputs, the same constants, textures and interpolants go to
//  - the GCN interpreter (gcn_interp.h), through the descriptors the engine's shader object says it
//    reads (usage slots: T#, S#, V#, tables, extended user data), built in simulated memory;
//  - the recompiled shader on the Vulkan device, bound as the renderer binds it (constant buffers as
//    pushed uniform buffers, textures and samplers through the bindless arrays and the push constants),
//    drawing a 16 x 16 target (four 8 x 8 waves).
// Every pixel's outputs, and whether it was discarded, must agree.
//
// Interpolants are dyadic linear functions of the pixel (exact in float on both sides); textures are
// RGBA32F with one level, sampled nearest with wrapping; textures are bound as 2D (the stored programs do
// not say what the engine binds: the same assumption on both sides).
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "../gcn.h"
#include "../recompile.h"
#include "../spirv.h"
#define D1_VK_SPACE vk_check  // (its device runs beside the game's)
#include "../vk/vk.h"
#include "gcn_interp.h"
#include "shader_check.h"

using namespace d1::gcn;
using namespace d1::vk_check;

namespace {

constexpr uint32_t kW = 16, kH = 16;
constexpr float kSentinel = -777.0f;  // the clear value: a discarded pixel keeps it
constexpr uint32_t kCbDwords = 16384;  // each constant buffer: 64 KiB, the most a binding covers

std::vector<uint8_t> slurp(const std::string& path) {
    std::vector<uint8_t> d;
    if (FILE* f = std::fopen(path.c_str(), "rb")) {
        uint8_t b[65536];
        size_t n;
        while ((n = std::fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n);
        std::fclose(f);
    }
    return d;
}

// the engine's shader object (as d1_shadertool.cpp's desc_from_object reads it)
bool desc_of(const std::vector<uint8_t>& obj, bool vs, ShaderDesc& d) {
    const size_t g = vs ? 0x14 : 0;
    const size_t regs = vs ? 0x1C : 0x30;
    if (obj.size() < g + 8 + regs + 4) return false;
    auto u32 = [&](size_t off) { uint32_t v; std::memcpy(&v, obj.data() + off, 4); return v; };
    d.stage = vs ? Stage::Vertex : Stage::Pixel;
    const uint32_t nslots = u32(g) >> 24;
    if (obj.size() < g + 8 + regs + 4 + 4 * nslots) return false;
    d.user_sgprs = (u32(g + 8 + 12) >> 1) & 0x1F;
    if (!vs) d.ps_input_addr = u32(g + 8 + 0x1C);
    for (uint32_t k = 0; k < nslots; ++k) {
        const uint8_t* b = obj.data() + g + 8 + regs + 4 + 4 * k;
        d.slots.push_back({b[0], b[1], b[2], b[3]});
    }
    return true;
}

// lane l of wave (wx, wy): the quad order of a GCN pixel wave
void lane_pixel(uint32_t wave, uint32_t l, uint32_t& x, uint32_t& y) {
    const uint32_t q = l >> 2;
    x = (wave % 2) * 8 + (q & 3) * 2 + (l & 1);
    y = (wave / 2) * 8 + (q >> 2) * 2 + ((l >> 1) & 1);
}

struct Linear { float a[4], bx[4], by[4]; };  // an attribute: a + bx * x + by * y at the pixel centre

struct Inputs {
    std::vector<uint32_t> cb[16];        // per constant-buffer API slot
    interp::Texture tex[16];             // per texture API slot
    Linear attr[32];
};

// ------------------------------------------------------------------------------------------- GPU side
struct Gpu {
    Context ctx;
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE, cbl = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkCommandPool cpool = VK_NULL_HANDLE;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    struct Buf { VkBuffer b = VK_NULL_HANDLE; VkDeviceMemory m = VK_NULL_HANDLE; void* map = nullptr; };
    Buf ring, staging, verts, capture;
    // vertex programs: the capture buffer (set 2), written by the geometry shader
    VkDescriptorSetLayout capl = VK_NULL_HANDLE;
    VkPipelineLayout vlayout = VK_NULL_HANDLE;
    VkDescriptorPool cpool2 = VK_NULL_HANDLE;
    VkDescriptorSet capset = VK_NULL_HANDLE;
    bool vertex_capture = false;
    static constexpr uint32_t kVerts = 64, kVec4PerVert = 33, kMaxAttribs = 16;
    VkImage tex[16] = {}, att[8] = {};
    VkImageView tex_view[16] = {}, att_view[8] = {};
    VkDeviceMemory tex_mem[16] = {}, att_mem[8] = {};
    static constexpr uint32_t kTex = 8;  // texture size

    Buf buffer(VkDeviceSize size, VkBufferUsageFlags usage) {
        Buf r;
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = size, bi.usage = usage;
        vkCreateBuffer(ctx.device, &bi, nullptr, &r.b);
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(ctx.device, r.b, &mr);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size;
        ai.memoryTypeIndex = find_memory_type(ctx, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        vkAllocateMemory(ctx.device, &ai, nullptr, &r.m);
        vkBindBufferMemory(ctx.device, r.b, r.m, 0);
        vkMapMemory(ctx.device, r.m, 0, VK_WHOLE_SIZE, 0, &r.map);
        return r;
    }
    void image(uint32_t w, uint32_t h, VkImageUsageFlags usage, VkImage& img, VkImageView& view, VkDeviceMemory& mem) {
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ii.imageType = VK_IMAGE_TYPE_2D, ii.format = VK_FORMAT_R32G32B32A32_SFLOAT, ii.extent = {w, h, 1};
        ii.mipLevels = 1, ii.arrayLayers = 1, ii.samples = VK_SAMPLE_COUNT_1_BIT, ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = usage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        vkCreateImage(ctx.device, &ii, nullptr, &img);
        VkMemoryRequirements mr;
        vkGetImageMemoryRequirements(ctx.device, img, &mr);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size, ai.memoryTypeIndex = find_memory_type(ctx, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        vkAllocateMemory(ctx.device, &ai, nullptr, &mem);
        vkBindImageMemory(ctx.device, img, mem, 0);
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = img, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = ii.format;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCreateImageView(ctx.device, &vi, nullptr, &view);
    }
    bool init(char* err, size_t n) {
        if (!create_context(ctx, -1, nullptr, 0, err, n)) return false;
        // set 0 as the renderer declares it (renderer/device.cpp): image arrays, sampler array; set 1: the constant
        // buffers, pushed
        VkDescriptorSetLayoutBinding b[13]{};
        VkDescriptorBindingFlags bf[13]{};
        const VkShaderStageFlags st = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        for (uint32_t i = 0; i < kBindlessImageBindings; ++i)
            b[i] = {i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kMaxBindlessViews, st, nullptr}, bf[i] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
        b[kBindlessSamplerBinding] = {kBindlessSamplerBinding, VK_DESCRIPTOR_TYPE_SAMPLER, kMaxBindlessSamplers, st, nullptr};
        bf[kBindlessSamplerBinding] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
        VkDescriptorSetLayoutBindingFlagsCreateInfo bfi{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
        bfi.bindingCount = 13, bfi.pBindingFlags = bf;
        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &bfi};
        li.bindingCount = 13, li.pBindings = b;
        if (vkCreateDescriptorSetLayout(ctx.device, &li, nullptr, &dsl) != VK_SUCCESS) return false;
        VkDescriptorSetLayoutBinding cbb[32]{};
        for (uint32_t i = 0; i < 32; ++i) cbb[i] = {i, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, st, nullptr};
        VkDescriptorSetLayoutCreateInfo cli{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        cli.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT, cli.bindingCount = 32, cli.pBindings = cbb;
        if (vkCreateDescriptorSetLayout(ctx.device, &cli, nullptr, &cbl) != VK_SUCCESS) return false;
        const VkDescriptorSetLayout sets[2] = {dsl, cbl};
        VkPushConstantRange pcr{st, 0, kSlotWordsBytes};
        VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pli.setLayoutCount = 2, pli.pSetLayouts = sets, pli.pushConstantRangeCount = 1, pli.pPushConstantRanges = &pcr;
        vkCreatePipelineLayout(ctx.device, &pli, nullptr, &layout);
        const VkDescriptorPoolSize ps[] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kBindlessImageBindings * kMaxBindlessViews},
                                           {VK_DESCRIPTOR_TYPE_SAMPLER, kMaxBindlessSamplers}};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.maxSets = 1, pi.poolSizeCount = 2, pi.pPoolSizes = ps;
        vkCreateDescriptorPool(ctx.device, &pi, nullptr, &pool);
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = pool, ai.descriptorSetCount = 1, ai.pSetLayouts = &dsl;
        vkAllocateDescriptorSets(ctx.device, &ai, &set);
        VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, ci.queueFamilyIndex = ctx.queue_family;
        vkCreateCommandPool(ctx.device, &ci, nullptr, &cpool);
        VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cai.commandPool = cpool, cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, cai.commandBufferCount = 1;
        vkAllocateCommandBuffers(ctx.device, &cai, &cb);
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        vkCreateFence(ctx.device, &fi, nullptr, &fence);
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter = si.minFilter = VK_FILTER_NEAREST, si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        si.maxLod = 0.0f;
        vkCreateSampler(ctx.device, &si, nullptr, &sampler);
        ring = buffer(16 * kCbDwords * 4, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);  // the constant buffers
        staging = buffer(1 << 20, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        for (uint32_t t = 0; t < 16; ++t) image(kTex, kTex, VK_IMAGE_USAGE_SAMPLED_BIT, tex[t], tex_view[t], tex_mem[t]);
        for (uint32_t a = 0; a < 8; ++a) image(kW, kH, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, att[a], att_view[a], att_mem[a]);
        // descriptors: texture API slot t is view t of the 2D float array, sampler slot s is sampler s
        std::vector<VkDescriptorImageInfo> ii(16), si2(16);
        for (uint32_t t = 0; t < 16; ++t) ii[t] = {VK_NULL_HANDLE, tex_view[t], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}, si2[t] = {sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkWriteDescriptorSet wr[2]{{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
        wr[0].dstSet = set, wr[0].dstBinding = 0, wr[0].descriptorCount = 16, wr[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, wr[0].pImageInfo = ii.data();
        wr[1].dstSet = set, wr[1].dstBinding = kBindlessSamplerBinding, wr[1].descriptorCount = 16, wr[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER, wr[1].pImageInfo = si2.data();
        vkUpdateDescriptorSets(ctx.device, 2, wr, 0, nullptr);
        // vertex programs: needs geometry shaders that store
        VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        vkGetPhysicalDeviceFeatures2(ctx.gpu, &f2);
        vertex_capture = f2.features.geometryShader && f2.features.vertexPipelineStoresAndAtomics;
        if (vertex_capture) {
            verts = buffer(kMaxAttribs * kVerts * 16, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
            capture = buffer(kVerts * kVec4PerVert * 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
            VkDescriptorSetLayoutBinding cb1{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_GEOMETRY_BIT, nullptr};
            VkDescriptorSetLayoutCreateInfo cl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
            cl.bindingCount = 1, cl.pBindings = &cb1;
            vkCreateDescriptorSetLayout(ctx.device, &cl, nullptr, &capl);
            const VkDescriptorSetLayout vsets[3] = {dsl, cbl, capl};
            VkPipelineLayoutCreateInfo vli = pli;
            vli.setLayoutCount = 3, vli.pSetLayouts = vsets;
            vkCreatePipelineLayout(ctx.device, &vli, nullptr, &vlayout);
            const VkDescriptorPoolSize cps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
            VkDescriptorPoolCreateInfo cpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            cpi.maxSets = 1, cpi.poolSizeCount = 1, cpi.pPoolSizes = &cps;
            vkCreateDescriptorPool(ctx.device, &cpi, nullptr, &cpool2);
            VkDescriptorSetAllocateInfo cai2{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            cai2.descriptorPool = cpool2, cai2.descriptorSetCount = 1, cai2.pSetLayouts = &capl;
            vkAllocateDescriptorSets(ctx.device, &cai2, &capset);
            VkDescriptorBufferInfo cbi{capture.b, 0, VK_WHOLE_SIZE};
            VkWriteDescriptorSet cw{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            cw.dstSet = capset, cw.dstBinding = 0, cw.descriptorCount = 1, cw.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, cw.pBufferInfo = &cbi;
            vkUpdateDescriptorSets(ctx.device, 1, &cw, 0, nullptr);
        }
        return true;
    }
    void barrier(VkImage img, VkImageLayout from, VkImageLayout to) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        b.srcAccessMask = b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        b.oldLayout = from, b.newLayout = to, b.image = img, b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        d.imageMemoryBarrierCount = 1, d.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cb, &d);
    }
};

// A vertex shader drawing one triangle over the target, each location carrying its linear attribute.
std::vector<uint32_t> harness_vs(uint32_t locations, const Linear* attr) {
    using namespace d1::spv;
    Module m;
    m.capability(CapShader);
    const Id tvoid = m.t_void(), tf = m.t_f32(), ti = m.t_i32(), tb = m.t_bool(), tv4 = m.t_vec(tf, 4), tb4 = m.t_vec(tb, 4);
    std::vector<Id> iface;
    const Id vi = m.variable(m.t_ptr(SCInput, ti), SCInput);
    m.decorate(vi, DecBuiltIn, {BuiltInVertexIndex});
    iface.push_back(vi);
    const Id pos = m.variable(m.t_ptr(SCOutput, tv4), SCOutput);
    m.decorate(pos, DecBuiltIn, {BuiltInPosition});
    iface.push_back(pos);
    const Id fn = m.begin_function(tvoid, m.t_func(tvoid));
    const Id v = m.op_r(OpLoad, ti, {vi});
    const Id is1 = m.op_r(OpIEqual, tb, {v, m.c_i32(1)}), is2 = m.op_r(OpIEqual, tb, {v, m.c_i32(2)});
    const Id is1v = m.op_r(OpCompositeConstruct, tb4, {is1, is1, is1, is1}), is2v = m.op_r(OpCompositeConstruct, tb4, {is2, is2, is2, is2});
    auto vec = [&](float a, float b, float c, float d) { return m.c_composite(tv4, {m.c_f32(a), m.c_f32(b), m.c_f32(c), m.c_f32(d)}); };
    auto pick = [&](Id p0, Id p1, Id p2) { return m.op_r(OpSelect, tv4, {is1v, p1, m.op_r(OpSelect, tv4, {is2v, p2, p0})}); };
    m.op(OpStore, {pos, pick(vec(-1, -1, 0.5f, 1), vec(3, -1, 0.5f, 1), vec(-1, 3, 0.5f, 1))});
    // vertices at pixel (0,0), (2W,0), (0,2H)
    for (uint32_t L = 0; L < 32; ++L) {
        if (!(locations >> L & 1)) continue;
        const Id o = m.variable(m.t_ptr(SCOutput, tv4), SCOutput);
        m.decorate(o, DecLocation, {L});
        iface.push_back(o);
        const Linear& a = attr[L];
        auto at = [&](float px, float py) {
            return vec(a.a[0] + a.bx[0] * px + a.by[0] * py, a.a[1] + a.bx[1] * px + a.by[1] * py,
                       a.a[2] + a.bx[2] * px + a.by[2] * py, a.a[3] + a.bx[3] * px + a.by[3] * py);
        };
        m.op(OpStore, {o, pick(at(0, 0), at(2 * kW, 0), at(0, 2 * kH))});
    }
    m.op(OpReturn, {});
    m.end_function();
    m.entry_point(ExecVertex, fn, "main", iface);
    return m.binary();
}

// A geometry shader taking points: writes each vertex's position and parameter outputs (the locations in
// `params`) to the capture buffer, at vertex (primitive) index * 33 vec4s: position, then parameter L at 1 + L.
std::vector<uint32_t> capture_gs(uint32_t params) {
    using namespace d1::spv;
    Module m;
    m.capability(CapShader);
    m.capability(Capability(2));  // Geometry
    const Id tvoid = m.t_void(), tf = m.t_f32(), ti = m.t_i32(), tu = m.t_u32(), tv4 = m.t_vec(tf, 4);
    const Id arr1 = m.t_array(tv4, 1);
    const Id p_in = m.t_ptr(SCInput, arr1), p_in_v = m.t_ptr(SCInput, tv4);
    std::vector<Id> iface;
    std::vector<std::pair<uint32_t, Id>> ins;  // (slot in the record, variable)
    const Id pos = m.variable(p_in, SCInput);
    m.decorate(pos, DecBuiltIn, {BuiltInPosition});
    ins.push_back({0, pos});
    for (uint32_t l = 0; l < 32; ++l)
        if (params >> l & 1) {
            const Id v = m.variable(p_in, SCInput);
            m.decorate(v, DecLocation, {l});
            ins.push_back({1 + l, v});
        }
    const Id prim = m.variable(m.t_ptr(SCInput, ti), SCInput);
    m.decorate(prim, DecBuiltIn, {7});  // PrimitiveId
    const Id rarr = m.t_runtime_array(tv4);
    m.decorate(rarr, DecArrayStride, {16});
    const Id blk = m.t_struct({rarr});
    m.decorate(blk, DecBlock);
    m.member_decorate(blk, 0, DecOffset, {0});
    const Id buf = m.variable(m.t_ptr(SCStorageBuffer, blk), SCStorageBuffer);
    m.decorate(buf, DecDescriptorSet, {2u});
    m.decorate(buf, DecBinding, {0u});
    for (auto& [k, v] : ins) iface.push_back(v);
    iface.push_back(prim), iface.push_back(buf);
    const Id fn = m.begin_function(tvoid, m.t_func(tvoid));
    const Id base = m.op_r(OpIMul, tu, {m.op_r(OpBitcast, tu, {m.op_r(OpLoad, ti, {prim})}), m.c_u32(Gpu::kVec4PerVert)});
    const Id p_buf_v = m.t_ptr(SCStorageBuffer, tv4);
    for (auto& [k, v] : ins) {
        const Id val = m.op_r(OpLoad, tv4, {m.op_r(OpAccessChain, p_in_v, {v, m.c_u32(0)})});
        const Id at = m.op_r(OpAccessChain, p_buf_v, {buf, m.c_u32(0), m.op_r(OpIAdd, tu, {base, m.c_u32(k)})});
        m.op(OpStore, {at, val});
    }
    m.op(OpReturn, {});
    m.end_function();
    m.entry_point(ExecutionModel(3), fn, "main", iface);  // Geometry
    m.execution_mode(fn, ExecutionMode(19));               // InputPoints
    m.execution_mode(fn, ExecutionMode(27));               // OutputPoints
    m.execution_mode(fn, ExecutionMode(26), {1});          // OutputVertices
    m.execution_mode(fn, ExecutionMode(0), {1});           // Invocations
    return m.binary();
}

struct Verdict { bool ran = false, ok = true, lost = false; uint32_t bad_pixels = 0, sensitive = 0, compared = 0; std::string why; };

class Checker {
public:
    Gpu g;
    // what was checked (one program, one set of inputs)
    Verdict check(const Program& prog, const ShaderDesc& d, const Result& r, std::mt19937& rng, bool front) {
        Verdict v;
        Inputs in;
        std::uniform_real_distribution<float> unit(0.0f, 1.0f);
        std::uniform_int_distribution<int> coin(0, 3), small(0, 7), steps(-32, 32), grad(-8, 8);
        for (uint32_t c = 0; c < 16; ++c) {
            in.cb[c].resize(kCbDwords);
            for (auto& x : in.cb[c]) x = coin(rng) ? std::bit_cast<uint32_t>(unit(rng) * 4.0f - 2.0f) : uint32_t(small(rng));
        }
        for (uint32_t t = 0; t < 16; ++t) {
            in.tex[t].w = in.tex[t].h = Gpu::kTex;
            in.tex[t].rgba.resize(Gpu::kTex * Gpu::kTex * 4);
            for (auto& x : in.tex[t].rgba) x = unit(rng);
        }
        const uint32_t flat = r.ps_flat_inputs;
        for (uint32_t L = 0; L < 32; ++L)
            for (int c = 0; c < 4; ++c) {
                in.attr[L].a[c] = float(steps(rng)) / 16.0f;
                in.attr[L].bx[c] = (flat >> L & 1) ? 0.0f : float(grad(rng)) / 128.0f;
                in.attr[L].by[c] = (flat >> L & 1) ? 0.0f : float(grad(rng)) / 128.0f;
            }
        // ---- the original: descriptors in simulated memory, as the usage slots place them
        interp::Env env;
        env.front_facing = front;
        for (uint32_t t = 0; t < 16; ++t) env.textures.push_back(in.tex[t]);
        std::vector<uint64_t> cb_addr(16);
        for (uint32_t c = 0; c < 16; ++c) cb_addr[c] = env.mem.add(in.cb[c]);
        auto tsharp = [&](uint32_t api, uint32_t* o) {
            std::memset(o, 0, 32);
            o[0] = 1 + (api & 15), o[2] = (Gpu::kTex - 1) | (Gpu::kTex - 1) << 14, o[3] = 9u << 28;
        };
        auto vsharp = [&](uint32_t api, uint32_t* o) {
            const uint64_t a = cb_addr[api & 15];
            o[0] = uint32_t(a), o[1] = (uint32_t(a >> 32) & 0xFFFF) | 16u << 16, o[2] = kCbDwords / 4, o[3] = 0;  // (stride 16 and num_records in elements, as the engine's constant buffers)
        };
        uint32_t ud[80] = {};
        int ext_reg = -1;
        std::vector<std::pair<uint32_t, uint64_t*>> table_ptrs;
        std::vector<uint64_t> tables;
        for (const UsageSlot& s : d.slots) {
            uint32_t* at = s.start_reg < 76 ? ud + s.start_reg : nullptr;
            if (!at) continue;
            switch (s.type) {
            case kUsageImmResource: tsharp(s.api_slot, at); break;
            case kUsageImmSampler: break;  // (an S# of zeros: the harness's filtering)
            case kUsageImmConstBuffer: vsharp(s.api_slot, at); break;
            case kUsagePtrExtendedUserData: ext_reg = s.start_reg; break;
            case kUsageSubPtrFetchShader: case kUsagePtrVertexBufferTable: break;  // (the fetch is the harness's)
            case kUsagePtrResourceTable: case kUsagePtrSamplerTable: case kUsagePtrConstBufferTable: {
                std::vector<uint32_t> tab(16 * 8);
                for (uint32_t i = 0; i < 16; ++i) {
                    if (s.type == kUsagePtrResourceTable) tsharp(s.api_slot + i, &tab[8 * i]);
                    else if (s.type == kUsagePtrConstBufferTable) vsharp(s.api_slot + i, &tab[4 * i]);
                }
                const uint64_t a = env.mem.add(tab);
                at[0] = uint32_t(a), at[1] = uint32_t(a >> 32);
                break;
            }
            default: v.why = "usage slot type " + std::to_string(s.type); return v;
            }
        }
        if (ext_reg >= 0) {
            const uint64_t a = env.mem.add(std::vector<uint32_t>(ud + 16, ud + 80));
            ud[ext_reg] = uint32_t(a), ud[ext_reg + 1] = uint32_t(a >> 32);
        }
        std::memcpy(env.user_sgpr, ud, 64);
        if (d.stage == Stage::Vertex) return check_vertex(prog, r, rng, in, env);
        uint32_t wave = 0;
        env.attribute = [&](uint32_t l, uint32_t attr, uint32_t chan) {
            uint32_t x, y;
            lane_pixel(wave, l, x, y);
            const Linear& a = in.attr[attr & 31];
            return a.a[chan] + a.bx[chan] * (float(x) + 0.5f) + a.by[chan] * (float(y) + 0.5f);
        };
        env.flat = [&](uint32_t, uint32_t attr, uint32_t chan) { return in.attr[attr & 31].a[chan]; };
        interp::Output ref[4], up[4], down[4], keep[4];
        for (wave = 0; wave < 4; ++wave) {
            for (uint32_t l = 0; l < 64; ++l) {
                uint32_t x, y;
                lane_pixel(wave, l, x, y);
                env.frag_coord[l][0] = float(x) + 0.5f, env.frag_coord[l][1] = float(y) + 0.5f;
                env.frag_coord[l][2] = 0.5f, env.frag_coord[l][3] = 1.0f;
            }
            env.ulp_nudge = 0;
            ref[wave] = interp::run_pixel(prog, env, d.ps_input_addr, ~0ull);
            if (!ref[wave].problems.empty()) { v.why = "interpreter: " + ref[wave].problems[0]; return v; }
            env.ulp_nudge = 1;
            up[wave] = interp::run_pixel(prog, env, d.ps_input_addr, ~0ull);
            env.ulp_nudge = -1;
            down[wave] = interp::run_pixel(prog, env, d.ps_input_addr, ~0ull);
            env.ulp_nudge = 0, env.keep_denormals = true;
            keep[wave] = interp::run_pixel(prog, env, d.ps_input_addr, ~0ull);
            env.keep_denormals = false;
        }
        // ---- the recompiled shader on the device
        auto* ring = static_cast<uint32_t*>(g.ring.map);
        for (uint32_t c = 0; c < 16; ++c) std::memcpy(ring + c * kCbDwords, in.cb[c].data(), kCbDwords * 4);
        auto* stg = static_cast<float*>(g.staging.map);
        for (uint32_t t = 0; t < 16; ++t) std::memcpy(stg + t * Gpu::kTex * Gpu::kTex * 4, in.tex[t].rgba.data(), Gpu::kTex * Gpu::kTex * 16);
        VkPipeline pipe = pipeline(r, in, front);
        if (!pipe) { v.why = "pipeline not created"; return v; }
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        vkResetCommandBuffer(g.cb, 0);
        vkBeginCommandBuffer(g.cb, &bi);
        for (uint32_t t = 0; t < 16; ++t) {
            g.barrier(g.tex[t], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy c{};
            c.bufferOffset = VkDeviceSize(t) * Gpu::kTex * Gpu::kTex * 16;
            c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, c.imageExtent = {Gpu::kTex, Gpu::kTex, 1};
            vkCmdCopyBufferToImage(g.cb, g.staging.b, g.tex[t], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
            g.barrier(g.tex[t], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        VkRenderingAttachmentInfo ca[8]{};
        uint32_t ncol = 0;
        for (uint32_t a = 0; a < 8; ++a)
            if (r.color_outputs >> a & 1) ncol = a + 1;
        for (uint32_t a = 0; a < ncol; ++a) {
            ca[a].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            if (!(r.color_outputs >> a & 1)) continue;
            g.barrier(g.att[a], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            ca[a].imageView = g.att_view[a], ca[a].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            ca[a].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, ca[a].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            ca[a].clearValue.color = {{kSentinel, kSentinel, kSentinel, kSentinel}};
        }
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {kW, kH}}, ri.layerCount = 1, ri.colorAttachmentCount = ncol, ri.pColorAttachments = ca;
        vkCmdBeginRendering(g.cb, &ri);
        vkCmdBindPipeline(g.cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        vkCmdBindDescriptorSets(g.cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g.layout, 0, 1, &g.set, 0, nullptr);
        uint32_t pc[32] = {};  // the pixel stage's slots (16..31): view and sampler = API slot
        for (uint32_t c = 0; c < 16; ++c) pc[16 + c] = c | c << 16;
        vkCmdPushConstants(g.cb, g.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, kSlotWordsBytes, pc);
        VkDescriptorBufferInfo cbd[16];
        VkWriteDescriptorSet cbw[16];
        uint32_t ncb = 0;
        for (uint32_t c = 0; c < 16; ++c) {  // the pixel stage's constant buffers: bindings 16 + slot
            if (!(r.cb_mask >> c & 1)) continue;
            cbd[ncb] = {g.ring.b, VkDeviceSize(c) * kCbDwords * 4, kConstBufferBytes};
            cbw[ncb] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            cbw[ncb].dstBinding = 16 + c, cbw[ncb].descriptorCount = 1, cbw[ncb].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            cbw[ncb].pBufferInfo = &cbd[ncb];
            ++ncb;
        }
        if (ncb) vkCmdPushDescriptorSet(g.cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g.layout, kConstBufferSet, ncb, cbw);
        vkCmdDraw(g.cb, 3, 1, 0, 0);
        vkCmdEndRendering(g.cb);
        for (uint32_t a = 0; a < ncol; ++a) {
            if (!(r.color_outputs >> a & 1)) continue;
            g.barrier(g.att[a], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            VkBufferImageCopy c{};
            c.bufferOffset = VkDeviceSize(512 * 1024) + VkDeviceSize(a) * kW * kH * 16;
            c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, c.imageExtent = {kW, kH, 1};
            vkCmdCopyImageToBuffer(g.cb, g.att[a], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g.staging.b, 1, &c);
        }
        vkEndCommandBuffer(g.cb);
        VkCommandBufferSubmitInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        cbi.commandBuffer = g.cb;
        VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        si.commandBufferInfoCount = 1, si.pCommandBufferInfos = &cbi;
        vkResetFences(g.ctx.device, 1, &g.fence);
        vkQueueSubmit2(g.ctx.queue, 1, &si, g.fence);
        if (vkWaitForFences(g.ctx.device, 1, &g.fence, VK_TRUE, 20'000'000'000ull) != VK_SUCCESS) {
            v.ran = v.lost = true, v.ok = false, v.why = "the GPU did not finish (does the shader end?)";
            return v;
        }
        vkDestroyPipeline(g.ctx.device, pipe, nullptr);
        // ---- compare
        v.ran = true;
        const float* got = stg + (512 * 1024) / 4;
        if (const char* pr = std::getenv("D1_NG_PROBE")) {  // registers at the done export: interpreter vs device (MRT0)
            unsigned long long id;
            unsigned pv[4];
            if (std::sscanf(pr, "%llx:%u,%u,%u,%u", &id, &pv[0], &pv[1], &pv[2], &pv[3]) == 5)
                for (uint32_t l = 0; l < 4; ++l) {
                    uint32_t x, y;
                    lane_pixel(0, l, x, y);
                    const float* gp = got + (y * kW + x) * 4;
                    for (int c = 0; c < 4; ++c)
                        std::printf("pixel %u,%u v%u: interpreter %g, device %g\n", x, y, pv[c],
                                    std::bit_cast<float>(ref[0].vgprs_at_done[pv[c] * 64 + l]), gp[c]);
                }
        }
        auto close = [](float e, float o, bool half) {
            if (std::isnan(e) && std::isnan(o)) return true;
            return std::fabs(e - o) <= (half ? 2e-3f : 2e-5f) * std::max(1.0f, std::fabs(e));
        };
        for (uint32_t wv = 0; wv < 4; ++wv)
            for (uint32_t l = 0; l < 64; ++l) {
                uint32_t x, y;
                lane_pixel(wv, l, x, y);
                const bool alive = ref[wv].alive >> l & 1;
                // a pixel whose result moves with the transcendentals' last bit is not compared
                bool sensitive = (up[wv].alive >> l & 1) != alive || (down[wv].alive >> l & 1) != alive || (keep[wv].alive >> l & 1) != alive;
                for (uint32_t a = 0; a < 8 && !sensitive; ++a)
                    for (int c = 0; c < 4 && alive && (r.color_outputs >> a & 1); ++c)
                        if (!close(ref[wv].mrt[a][l][c], up[wv].mrt[a][l][c], ref[wv].mrt_compressed[a]) ||
                            !close(ref[wv].mrt[a][l][c], down[wv].mrt[a][l][c], ref[wv].mrt_compressed[a]) ||
                            !close(ref[wv].mrt[a][l][c], keep[wv].mrt[a][l][c], ref[wv].mrt_compressed[a]))
                            sensitive = true;
                if (sensitive) { ++v.sensitive; continue; }
                ++v.compared;
                bool bad = false;
                for (uint32_t a = 0; a < 8 && !bad; ++a) {
                    if (!(r.color_outputs >> a & 1)) continue;
                    const float* gp = got + a * kW * kH * 4 + (y * kW + x) * 4;
                    for (int c = 0; c < 4 && !bad; ++c) {
                        if (!alive) { bad = gp[c] != kSentinel; continue; }
                        const float e = ref[wv].mrt[a][l][c], o = gp[c];
                        if (!close(e, o, ref[wv].mrt_compressed[a])) bad = true;
                        if (bad && v.why.empty()) {
                            char b[160];
                            std::snprintf(b, sizeof b, "pixel %u,%u MRT%u.%c: expected %g, got %g", x, y, a, "xyzw"[c], e, o);
                            v.why = b;
                        }
                    }
                }
                if (bad) {
                    ++v.bad_pixels, v.ok = false;
                    if (v.why.empty()) v.why = std::string("pixel ") + std::to_string(x) + "," + std::to_string(y) + (alive ? " written" : " should be discarded");
                }
            }
        return v;
    }

private:
    Verdict check_vertex(const Program& prog, const Result& r, std::mt19937& rng, const Inputs& in, interp::Env& env) {
        Verdict v;
        if (!g.vertex_capture) { v.why = "device without geometry-shader stores"; return v; }
        if (r.attribs.size() > Gpu::kMaxAttribs) { v.why = "more than 16 vertex attributes"; return v; }
        // attributes: dyadic floats, small integers for integer inputs (as the recompiler types them)
        std::uniform_int_distribution<int> steps(-64, 64), small(0, 255);
        auto* vb = static_cast<uint32_t*>(g.verts.map);
        std::vector<uint8_t> kind(r.attribs.size());  // 0 float, 1 uint, 2 sint
        std::uniform_int_distribution<int> coin(0, 1);
        for (size_t i = 0; i < r.attribs.size(); ++i) {
            const VertexAttrib& a = r.attribs[i];
            kind[i] = a.nfmt == 5 ? 2 : a.nfmt == 4 ? 1 : 0;
            // an attribute whose format the V# gives at draw time (MUBUF) is declared float here (the stored
            // program does not say); programs that use it as integers (bone indices) get small integers' bits
            // on half the sets of inputs
            const bool int_bits = kind[i] || (a.dfmt == 0xFF && coin(rng));
            for (uint32_t vx = 0; vx < Gpu::kVerts; ++vx)
                for (uint32_t c = 0; c < 4; ++c)
                    vb[(i * Gpu::kVerts + vx) * 4 + c] = int_bits ? uint32_t(small(rng)) : std::bit_cast<uint32_t>(float(steps(rng)) / 16.0f);
            for (uint32_t c = 0; c < a.components; ++c) {
                std::array<uint32_t, 64> vals{};
                for (uint32_t vx = 0; vx < 64; ++vx) vals[vx] = vb[(i * Gpu::kVerts + vx) * 4 + c];
                env.fetched.push_back({uint32_t(a.vgpr) + c, vals});
            }
        }
        env.ulp_nudge = 0;
        const interp::Output ref = interp::run_vertex(prog, env);
        if (!ref.problems.empty()) { v.why = "interpreter: " + ref.problems[0]; return v; }
        if (!ref.pos_written) { v.why = "no position export"; return v; }
        env.ulp_nudge = 1;
        const interp::Output up = interp::run_vertex(prog, env);
        env.ulp_nudge = -1;
        const interp::Output down = interp::run_vertex(prog, env);
        env.ulp_nudge = 0, env.keep_denormals = true;
        const interp::Output keep = interp::run_vertex(prog, env);
        env.keep_denormals = false;
        // ---- the device
        auto* ring = static_cast<uint32_t*>(g.ring.map);
        for (uint32_t c = 0; c < 16; ++c) std::memcpy(ring + c * kCbDwords, in.cb[c].data(), kCbDwords * 4);
        auto* stg = static_cast<float*>(g.staging.map);
        for (uint32_t t = 0; t < 16; ++t) std::memcpy(stg + t * Gpu::kTex * Gpu::kTex * 4, in.tex[t].rgba.data(), Gpu::kTex * Gpu::kTex * 16);
        float* cap = static_cast<float*>(g.capture.map);
        for (uint32_t i = 0; i < Gpu::kVerts * Gpu::kVec4PerVert * 4; ++i) cap[i] = kSentinel;
        VkPipeline pipe = pipeline_vertex(r, kind);
        if (!pipe) { v.why = "pipeline not created"; return v; }
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        vkResetCommandBuffer(g.cb, 0);
        vkBeginCommandBuffer(g.cb, &bi);
        for (uint32_t t = 0; t < 16; ++t) {
            g.barrier(g.tex[t], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy c{};
            c.bufferOffset = VkDeviceSize(t) * Gpu::kTex * Gpu::kTex * 16;
            c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, c.imageExtent = {Gpu::kTex, Gpu::kTex, 1};
            vkCmdCopyBufferToImage(g.cb, g.staging.b, g.tex[t], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
            g.barrier(g.tex[t], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {1, 1}}, ri.layerCount = 1;
        vkCmdBeginRendering(g.cb, &ri);
        vkCmdBindPipeline(g.cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        vkCmdBindDescriptorSets(g.cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g.vlayout, 0, 1, &g.set, 0, nullptr);
        vkCmdBindDescriptorSets(g.cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g.vlayout, 2, 1, &g.capset, 0, nullptr);
        uint32_t pc[32] = {};  // the vertex stage's slots (0..15): view and sampler = API slot
        for (uint32_t c = 0; c < 16; ++c) pc[c] = c | c << 16;
        vkCmdPushConstants(g.cb, g.vlayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, kSlotWordsBytes, pc);
        VkDescriptorBufferInfo cbd[16];
        VkWriteDescriptorSet cbw[16];
        uint32_t ncb = 0;
        for (uint32_t c = 0; c < 16; ++c) {  // the vertex stage's constant buffers: bindings 0 + slot
            if (!(r.cb_mask >> c & 1)) continue;
            cbd[ncb] = {g.ring.b, VkDeviceSize(c) * kCbDwords * 4, kConstBufferBytes};
            cbw[ncb] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            cbw[ncb].dstBinding = c, cbw[ncb].descriptorCount = 1, cbw[ncb].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            cbw[ncb].pBufferInfo = &cbd[ncb];
            ++ncb;
        }
        if (ncb) vkCmdPushDescriptorSet(g.cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g.vlayout, kConstBufferSet, ncb, cbw);
        for (size_t i = 0; i < r.attribs.size(); ++i) {
            const VkDeviceSize off = VkDeviceSize(i) * Gpu::kVerts * 16;
            vkCmdBindVertexBuffers(g.cb, uint32_t(i), 1, &g.verts.b, &off);
        }
        vkCmdDraw(g.cb, Gpu::kVerts, 1, 0, 0);
        vkCmdEndRendering(g.cb);
        vkEndCommandBuffer(g.cb);
        VkCommandBufferSubmitInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        cbi.commandBuffer = g.cb;
        VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        si.commandBufferInfoCount = 1, si.pCommandBufferInfos = &cbi;
        vkResetFences(g.ctx.device, 1, &g.fence);
        vkQueueSubmit2(g.ctx.queue, 1, &si, g.fence);
        if (vkWaitForFences(g.ctx.device, 1, &g.fence, VK_TRUE, 20'000'000'000ull) != VK_SUCCESS) {
            v.ran = v.lost = true, v.ok = false, v.why = "the GPU did not finish (does the shader end?)";
            return v;
        }
        vkDestroyPipeline(g.ctx.device, pipe, nullptr);
        // ---- compare: the position, and every parameter the program exports
        v.ran = true;
        if (ref.params_written != r.param_exports) {
            v.ok = false, v.why = "parameter exports differ from the interpreter's";
            return v;
        }
        auto close = [](float e, float o) {
            if (std::isnan(e) && std::isnan(o)) return true;
            return std::fabs(e - o) <= 2e-5f * std::max(1.0f, std::fabs(e));
        };
        if (std::getenv("D1_CHECK_DUMP")) {  // (debugging: one vertex's outputs, D1_CHECK_VERTEX, default 0)
            const uint32_t x = std::getenv("D1_CHECK_VERTEX") ? uint32_t(std::atoi(std::getenv("D1_CHECK_VERTEX"))) & 63 : 0;
            const float* gx = cap + x * Gpu::kVec4PerVert * 4;
            for (uint32_t k = 0; k < 33; ++k)
                if (k == 0 || (r.param_exports >> (k - 1) & 1))
                    std::printf("vertex %u %s%u: interpreter %.9g %.9g %.9g %.9g, device %.9g %.9g %.9g %.9g\n", x, k ? "param" : "pos", k ? k - 1 : 0,
                                k ? ref.param[k - 1][x][0] : ref.pos[x][0], k ? ref.param[k - 1][x][1] : ref.pos[x][1],
                                k ? ref.param[k - 1][x][2] : ref.pos[x][2], k ? ref.param[k - 1][x][3] : ref.pos[x][3],
                                gx[k * 4], gx[k * 4 + 1], gx[k * 4 + 2], gx[k * 4 + 3]);
        }
        if (const char* dv = std::getenv("D1_CHECK_DUMP"); dv && *dv != '1')
            for (const char* p = dv; *p;) {
                const int reg = std::atoi(p);
                std::printf("vertex 0 v%d at the end: %g (%#x)\n", reg, std::bit_cast<float>(ref.vgprs_at_done[reg * 64]), ref.vgprs_at_done[reg * 64]);  // (interpreter)
                while (*p && *p != ',') ++p;
                if (*p) ++p;
            }
        for (uint32_t l = 0; l < 64; ++l) {
            const float* gv = cap + l * Gpu::kVec4PerVert * 4;
            auto want = [&](const interp::Output& o, uint32_t k, int c) { return k == 0 ? o.pos[l][c] : o.param[k - 1][l][c]; };
            if (ref.oob_lanes >> l & 1) { ++v.sensitive; continue; }
            bool bad = false;
            uint32_t compared = 0;
            for (uint32_t k = 0; k < 33; ++k) {
                if (k > 0 && !(r.param_exports >> (k - 1) & 1)) continue;
                for (int c = 0; c < 4; ++c) {
                    const float e = want(ref, k, c);
                    // an output that moves with the transcendentals' last bit is not compared
                    if (!close(e, want(up, k, c)) || !close(e, want(down, k, c)) || !close(e, want(keep, k, c))) continue;
                    ++compared;
                    if (!close(e, gv[k * 4 + c]) && !bad) {
                        bad = true;
                        if (v.why.empty()) {
                            char b[160];
                            std::snprintf(b, sizeof b, "vertex %u %s%u.%c: expected %g, got %g", l, k ? "param" : "position", k ? k - 1 : 0,
                                          "xyzw"[c], e, gv[k * 4 + c]);
                            v.why = b;
                        }
                    }
                }
            }
            if (bad) ++v.bad_pixels, v.ok = false;
            else if (!compared) ++v.sensitive;
            else ++v.compared;
        }
        return v;
    }
    VkPipeline pipeline_vertex(const Result& r, const std::vector<uint8_t>& kind) {
        const std::vector<uint32_t> gs = capture_gs(r.param_exports);
        VkShaderModule mods[2] = {};
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mi.codeSize = r.spirv.size() * 4, mi.pCode = r.spirv.data();
        if (vkCreateShaderModule(g.ctx.device, &mi, nullptr, &mods[0]) != VK_SUCCESS) return VK_NULL_HANDLE;
        mi.codeSize = gs.size() * 4, mi.pCode = gs.data();
        if (vkCreateShaderModule(g.ctx.device, &mi, nullptr, &mods[1]) != VK_SUCCESS) return VK_NULL_HANDLE;
        VkPipelineShaderStageCreateInfo st[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
        st[0].stage = VK_SHADER_STAGE_VERTEX_BIT, st[0].module = mods[0], st[0].pName = "main";
        st[1].stage = VK_SHADER_STAGE_GEOMETRY_BIT, st[1].module = mods[1], st[1].pName = "main";
        std::vector<VkVertexInputBindingDescription> vbd;
        std::vector<VkVertexInputAttributeDescription> vad;
        for (size_t i = 0; i < r.attribs.size(); ++i) {
            vbd.push_back({uint32_t(i), 16, VK_VERTEX_INPUT_RATE_VERTEX});
            const VkFormat f = kind[i] == 2 ? VK_FORMAT_R32G32B32A32_SINT : kind[i] == 1 ? VK_FORMAT_R32G32B32A32_UINT : VK_FORMAT_R32G32B32A32_SFLOAT;
            vad.push_back({r.attribs[i].location, uint32_t(i), f, 0});
        }
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = uint32_t(vbd.size()), vi.pVertexBindingDescriptions = vbd.data();
        vi.vertexAttributeDescriptionCount = uint32_t(vad.size()), vi.pVertexAttributeDescriptions = vad.data();
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
        VkViewport vp{0, 0, 1, 1, 0, 1};
        VkRect2D sc{{0, 0}, {1, 1}};
        VkPipelineViewportStateCreateInfo vps{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vps.viewportCount = 1, vps.pViewports = &vp, vps.scissorCount = 1, vps.pScissors = &sc;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.rasterizerDiscardEnable = VK_TRUE, rs.polygonMode = VK_POLYGON_MODE_FILL, rs.lineWidth = 1.0f;
        VkPipelineRenderingCreateInfo rci{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        VkGraphicsPipelineCreateInfo gi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rci};
        gi.stageCount = 2, gi.pStages = st, gi.pVertexInputState = &vi, gi.pInputAssemblyState = &ia;
        gi.pViewportState = &vps, gi.pRasterizationState = &rs, gi.layout = g.vlayout;
        VkPipeline p = VK_NULL_HANDLE;
        vkCreateGraphicsPipelines(g.ctx.device, VK_NULL_HANDLE, 1, &gi, nullptr, &p);
        vkDestroyShaderModule(g.ctx.device, mods[0], nullptr);
        vkDestroyShaderModule(g.ctx.device, mods[1], nullptr);
        return p;
    }
    VkPipeline pipeline(const Result& r, const Inputs& in, bool front) {
        const std::vector<uint32_t> vs = harness_vs(r.ps_inputs | r.ps_flat_inputs, in.attr);
        VkShaderModule mods[2] = {};
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mi.codeSize = vs.size() * 4, mi.pCode = vs.data();
        if (vkCreateShaderModule(g.ctx.device, &mi, nullptr, &mods[0]) != VK_SUCCESS) return VK_NULL_HANDLE;
        mi.codeSize = r.spirv.size() * 4, mi.pCode = r.spirv.data();
        if (vkCreateShaderModule(g.ctx.device, &mi, nullptr, &mods[1]) != VK_SUCCESS) return VK_NULL_HANDLE;
        VkPipelineShaderStageCreateInfo st[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
        st[0].stage = VK_SHADER_STAGE_VERTEX_BIT, st[0].module = mods[0], st[0].pName = "main";
        st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT, st[1].module = mods[1], st[1].pName = "main";
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkViewport vp{0, 0, float(kW), float(kH), 0, 1};
        VkRect2D sc{{0, 0}, {kW, kH}};
        VkPipelineViewportStateCreateInfo vps{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vps.viewportCount = 1, vps.pViewports = &vp, vps.scissorCount = 1, vps.pScissors = &sc;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL, rs.cullMode = VK_CULL_MODE_NONE, rs.lineWidth = 1.0f;
        // the triangle (0,0) (2W,0) (0,2H) winds clockwise in framebuffer coordinates
        rs.frontFace = front ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState cba[8]{};
        VkFormat fmts[8]{};
        uint32_t ncol = 0;
        for (uint32_t a = 0; a < 8; ++a)
            if (r.color_outputs >> a & 1) ncol = a + 1;
        for (uint32_t a = 0; a < ncol; ++a) {
            cba[a].colorWriteMask = 0xF;
            fmts[a] = (r.color_outputs >> a & 1) ? VK_FORMAT_R32G32B32A32_SFLOAT : VK_FORMAT_UNDEFINED;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = ncol, cb.pAttachments = cba;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        VkPipelineRenderingCreateInfo rci{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rci.colorAttachmentCount = ncol, rci.pColorAttachmentFormats = fmts;
        VkGraphicsPipelineCreateInfo gi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rci};
        gi.stageCount = 2, gi.pStages = st, gi.pVertexInputState = &vi, gi.pInputAssemblyState = &ia;
        gi.pViewportState = &vps, gi.pRasterizationState = &rs, gi.pMultisampleState = &ms, gi.pColorBlendState = &cb;
        gi.pDepthStencilState = &ds, gi.layout = g.layout;
        VkPipeline p = VK_NULL_HANDLE;
        vkCreateGraphicsPipelines(g.ctx.device, VK_NULL_HANDLE, 1, &gi, nullptr, &p);
        vkDestroyShaderModule(g.ctx.device, mods[0], nullptr);
        vkDestroyShaderModule(g.ctx.device, mods[1], nullptr);
        return p;
    }
};

}  // namespace

namespace d1::gcn::check {

struct Session::Impl {
    Checker ck;
};
Session::Session() : impl_(std::make_unique<Impl>()) {}
Session::~Session() = default;
bool Session::init(char* err, size_t n) { return impl_->ck.g.init(err, n); }
std::string Session::device() const {
    char b[320];
    const auto& c = impl_->ck.g.ctx;
    std::snprintf(b, sizeof b, "%s (driver %u.%u)", c.name, c.props.driverVersion >> 14, c.props.driverVersion & 0x3FFF);
    return b;
}

Outcome Session::run(const std::vector<uint8_t>& code, const std::vector<uint8_t>& hdr, bool vs, uint32_t seed, int seeds,
                     bool branchy_only) {
    Outcome o;
    ShaderDesc d;
    if (!desc_of(hdr, vs, d)) { o.why = "shader object too short"; return o; }
    d.id = 1;  // (D1_NG_PROBE=1:...)
    uint32_t prog_size = uint32_t(code.size());
    if (vs) {  // the fetch shader is stored after the program
        uint32_t fetch_off = 0;
        std::memcpy(&fetch_off, hdr.data() + 4, 4);
        if (fetch_off < code.size()) d.fetch = code.data() + fetch_off, d.fetch_size = uint32_t(code.size() - fetch_off), prog_size = fetch_off;
    }
    d.code = code.data(), d.code_size = uint32_t(code.size());
    const Result r = recompile(d);
    if (branchy_only && !r.uses_branches) { o.why = "no branches"; o.skip = true; return o; }
    if (!r.problems.empty()) { o.why = "recompiler: " + r.problems[0]; return o; }
    if (!vs && !r.color_outputs) { o.why = "no colour output"; return o; }
    const Program prog = decode(code.data(), prog_size);
    std::mt19937 rng(seed);
    bool ok = true, ran = false;
    std::string why;
    for (int s = 0; s < seeds; ++s) {
        const Verdict v = impl_->ck.check(prog, d, r, rng, s % 2 == 0);  // front-facing, then back-facing
        if (!v.ran) { why = v.why; break; }
        ran = true, o.lost = v.lost;
        o.compared += v.compared, o.sensitive += v.sensitive;
        if (!v.ok) { ok = false, why = v.why + " (" + std::to_string(v.bad_pixels) + (vs ? " vertices" : " pixels") + ", inputs " + std::to_string(s) + ")"; break; }
    }
    if (!ran) { o.why = why; return o; }
    if (!o.compared && ok) { o.why = vs ? "every vertex depends on transcendental precision" : "every pixel depends on transcendental precision"; return o; }
    o.kind = ok ? Outcome::Match : Outcome::Differ;
    o.why = why;
    return o;
}

}  // namespace d1::gcn::check

// d1-shadertool check <dir> [pixel|vertex|all|branchy] [seeds]
int shader_check(const char* dir, const char* which, int seeds) {
    // lavapipe: the level of detail by the spec's formula, not its approximation (image_get_lod is compared)
#ifdef _WIN32
    _putenv_s("GALLIVM_PERF", "no_rho_approx,no_brilinear,no_quad_lod");
#else
    setenv("GALLIVM_PERF", "no_rho_approx,no_brilinear,no_quad_lod", 1);
#endif
    d1::gcn::check::Session ck;
    char err[256] = {};
    if (!ck.init(err, sizeof err)) {
        std::printf("Vulkan: %s\n", err);
        return 1;
    }
    std::printf("device: %s\n", ck.device().c_str());
    std::vector<std::string> names;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string n = e.path().filename().string();
        const bool px = n.rfind("k8_", 0) == 0, vx = n.rfind("k9_", 0) == 0;
        const std::string w = which;
        const bool want = (px && w != "vertex") || (vx && (w == "vertex" || w == "all" || w == "branchy"));
        if (want && n.size() > 5 && n.substr(n.size() - 5) == ".code") names.push_back(n.substr(0, n.size() - 5));
    }
    std::sort(names.begin(), names.end());
    const char* only = std::getenv("D1_CHECK_ONLY");
    const size_t limit = std::getenv("D1_CHECK_LIMIT") ? size_t(std::atoi(std::getenv("D1_CHECK_LIMIT"))) : SIZE_MAX;
    uint64_t checked = 0, passed = 0, failed = 0, skipped = 0, sens_pixels = 0, cmp_pixels = 0, vs_checked = 0, vs_passed = 0;
    std::map<std::string, uint64_t> skip_why;
    const auto t0 = std::chrono::steady_clock::now();
    for (const std::string& n : names) {
        if (only && n.find(only) == std::string::npos) continue;
        if (checked + skipped >= limit) break;
        const auto code = slurp(std::string(dir) + "/" + n + ".code");
        const auto hdr = slurp(std::string(dir) + "/" + n + ".hdr");
        const bool vs = n[1] == '9';
        const auto o = ck.run(code, hdr, vs, uint32_t(std::hash<std::string>{}(n)), seeds, std::string(which) == "branchy");
        if (o.lost) {
            std::printf("STOPPED at %s: %s\n", n.c_str(), o.why.c_str());
            return 3;
        }
        if (o.skip) continue;
        sens_pixels += o.sensitive, cmp_pixels += o.compared;
        if (o.kind == d1::gcn::check::Outcome::NotChecked) {
            ++skipped, ++skip_why[o.why];
            if (std::getenv("D1_CHECK_VERBOSE")) std::printf("not checked %s: %s\n", n.c_str(), o.why.c_str());
            continue;
        }
        ++checked, vs_checked += vs;
        if (o.kind == d1::gcn::check::Outcome::Match) ++passed, vs_passed += vs;
        else {
            ++failed;
            std::printf("MISMATCH %s: %s\n", n.c_str(), o.why.c_str());
        }
        if (checked % 200 == 0) {
            std::printf("... %llu checked, %llu match (%.0f s)\n", (unsigned long long)checked, (unsigned long long)passed,
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
            std::fflush(stdout);
        }
    }
    std::printf("%llu programs checked with %d sets of inputs each: %llu match, %llu differ; %llu not checked\n",
                (unsigned long long)checked, seeds, (unsigned long long)passed, (unsigned long long)failed, (unsigned long long)skipped);
    std::printf("of them vertex programs: %llu checked, %llu match\n", (unsigned long long)vs_checked, (unsigned long long)vs_passed);
    std::printf("pixels and vertices compared: %llu; not compared (depend on transcendental precision): %llu\n",
                (unsigned long long)cmp_pixels, (unsigned long long)sens_pixels);
    for (auto& [w, c] : skip_why) std::printf("%8llu  not checked: %s\n", (unsigned long long)c, w.c_str());
    return failed ? 1 : 0;
}
